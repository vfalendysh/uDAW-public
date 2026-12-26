#include "TimelineControls.h"
#include "InsertActions.h"
#include "../Shared/PresetLibraryIo.h"
#include "../Shared/Ui/PluginPresetPanel.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "../Shared/UserWorkspace.h"

#if JUCE_WINDOWS
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <future>
#include <thread>

namespace
{
using namespace studio;

bool cancelsBlockedPatchIo()
{
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, nullptr, 0)) return false;
    const juce::ScopeGuard closeReader {[&] { CloseHandle(read); }};
    std::packaged_task<bool()> request([read] {
        char byte = 0;
        DWORD transferred = 0;
        return !ReadFile(read, &byte, 1, &transferred, nullptr) && GetLastError() == ERROR_OPERATION_ABORTED;
    });
    auto completed = request.get_future();
    std::thread worker(std::move(request));
    const auto began = juce::Time::getMillisecondCounter();
    while (completed.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready &&
           juce::Time::getMillisecondCounter() - began < 500)
        cancelPresetLibraryIo(worker);
    CloseHandle(write);
    worker.join();
    return completed.get();
}

bool dispatchUntil(const auto& ready)
{
    const auto start = juce::Time::getMillisecondCounter();
    while (!ready() && juce::Time::getMillisecondCounter() - start < 2000)
    {
        MSG message {};
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        else juce::Thread::sleep(1);
    }
    return ready();
}

juce::Component::SafePointer<HostedPluginWindow> visibleEditor(const PluginSlot& slot)
{
    auto& desktop = juce::Desktop::getInstance();
    for (int index = 0; index < desktop.getNumComponents(); ++index)
        if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(index));
            window && window->isShowing() && window->getName() == insertDisplayName(slot))
            return window;
    return {};
}

bool nativeEditorResponds(HostedPluginWindow& window)
{
    const auto handle = static_cast<HWND>(window.getWindowHandle());
    if (!handle || !IsWindowEnabled(handle) || window.isCurrentlyBlockedByAnotherModalComponent()) return false;
    bool childResponded = false;
    EnumChildWindows(handle, [](HWND child, LPARAM context) -> BOOL {
        if (!IsWindowVisible(child) || !IsWindowEnabled(child)) return TRUE;
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(child, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 500, &result)) return TRUE;
        *reinterpret_cast<bool*>(context) = true;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&childResponded));
    return childResponded;
}

bool requestCabinetClose(HostedPluginWindow& window)
{
    const auto root = static_cast<HWND>(window.getWindowHandle());
    if (!root || !SetWindowTextW(root, L"Cabinet IR Loader")) return false;
    // A plug-in editor is embedded by HWND without a host JUCE parent.
    juce::Component embeddedEditor;
    embeddedEditor.setSize(1, 1);
    embeddedEditor.addToDesktop(0, root);
    const auto peer = static_cast<HWND>(embeddedEditor.getWindowHandle());
    if (!peer || GetAncestor(peer, GA_ROOT) != root) return false;
    closePluginEditorWindow(embeddedEditor);
    return true;
}

// The VST3 surface is a native child window, outside JUCE's component snapshot.
// Capture just this test window, never the desktop or another application's UI.
bool saveGuideImage(juce::Component& editor, const juce::String& name)
{
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_EDITOR_GUIDE_IMAGES", {});
    if (directory.isEmpty()) return true;
    if (!juce::File::isAbsolutePath(directory)) return false;
    const juce::File folder(directory);
    if (folder.createDirectory().failed()) return false;
    const auto start = juce::Time::getMillisecondCounter();
    dispatchUntil([&] { return juce::Time::getMillisecondCounter() - start > 160; });
    const auto hwnd = static_cast<HWND>(editor.getWindowHandle());
    RECT r {};
    if (!hwnd || !GetClientRect(hwnd, &r) || r.right < 32 || r.bottom < 32) return false;
    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = r.right;
    info.bmiHeader.biHeight = -r.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    const auto dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    const juce::ScopeGuard releaseDC {[&] { DeleteDC(dc); }};
    const auto bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) return false;
    const auto old = SelectObject(dc, bitmap);
    const juce::ScopeGuard releaseBitmap {[&] { SelectObject(dc, old); DeleteObject(bitmap); }};
    if (!PrintWindow(hwnd, dc, PW_CLIENTONLY | 2)) return false;
    GdiFlush();
    juce::Image image(juce::Image::RGB, r.right, r.bottom, true, juce::SoftwareImageType{});
    {
        juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);
        const auto* src = static_cast<const unsigned char*>(pixels);
        for (int y = 0; y < r.bottom; ++y)
            for (int x = 0; x < r.right; ++x, src += 4)
                data.setPixelColour(x, y, juce::Colour(src[2], src[1], src[0]));
    }
    auto stream = folder.getChildFile(juce::File::createLegalFileName(name) + ".png").createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(image, *stream);
}

juce::String checkEditor(const juce::PluginDescription& description, juce::Component& owner)
{
    constexpr auto rate = 48000.0;
    juce::String error;
    const auto slot = loadNewPlugin(description, rate, description.isInstrument, error);
    if (!slot.live) return "load failed: " + error;
    std::atomic<int> rendered {0};
    std::jthread playback([&](std::stop_token stop) {
        constexpr auto frames = PluginRuntime::blockSize;
        std::array<float, frames> left, right;
        juce::MidiBuffer notes;
        notes.ensureSize(128);
        for (int64_t sample = 0; !stop.stop_requested(); sample += frames)
        {
            left.fill(0.08f);
            right = left;
            notes.clear();
            if (description.isInstrument)
            {
                if (sample == 0) notes.addEvent(juce::MidiMessage::noteOn(1, 60, 0.7f), 0);
                if (sample == frames * 40) notes.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            }
            slot.live->process(left.data(), right.data(), frames, sample, rate, {120, {}, {}}, &notes);
            ++rendered;
            juce::Thread::sleep(5);
        }
    });
    const juce::ScopeGuard cleanupOwner{[&] { HostedPluginWindow::disposeOwned(owner); }};
    if (!dispatchUntil([&] { return rendered.load() > 0; })) return "playback did not start";
    if ((error = showPluginEditor(slot, owner, panel)).isNotEmpty()) return "editor open failed: " + error;
    auto first = visibleEditor(slot);
    if (!first || first->isCurrentlyModal() || owner.isCurrentlyBlockedByAnotherModalComponent() ||
        !IsWindowEnabled(static_cast<HWND>(owner.getWindowHandle())) || !nativeEditorResponds(*first))
        return "modeless editor or its owner blocked";

    if (!saveGuideImage(*first, description.name)) return "editor documentation snapshot failed";
    if (juce::SystemStats::getEnvironmentVariable("UDAW_TEST_HOST_FOCUS", {}) == "1")
    {
        const auto activate = [&](juce::Component& view) {
            const auto frame = static_cast<HWND>(view.getWindowHandle());
            view.toFront(true);
            SetForegroundWindow(frame);
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 15000.0;
            while (GetForegroundWindow() != frame && juce::Time::getMillisecondCounterHiRes() < deadline)
            {
                if (dispatchUntil([&] { return GetForegroundWindow() == frame; })) break;
            }
            return GetForegroundWindow() == frame;
        };
        owner.setWantsKeyboardFocus(true);
        for (int pass = 0; pass < 3; ++pass)
        {
            juce::Component other;
            if (!activate(*first)) return "could not activate the editor for focus check";
            if (pass == 1)
            {
                other.setName("Other foreground window");
                other.setBounds(80, 80, 320, 200);
                other.setWantsKeyboardFocus(true);
                other.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
                other.setVisible(true);
                if (!activate(other)) return "could not activate the second window";
            }
            auto& expected = pass == 1 ? other : owner;
            const auto target = static_cast<HWND>(expected.getWindowHandle());
            const auto dialog = static_cast<HWND>(first->getWindowHandle());
            if (!PostMessageW(dialog, WM_CLOSE, 0, 0) ||
                !dispatchUntil([&] { return !first && GetForegroundWindow() == target &&
                                              GetFocus() == target && expected.hasKeyboardFocus(true); }))
                return pass == 1 ? "background close took focus" : "close did not restore owner keyboard focus";
            if ((error = showPluginEditor(slot, owner, panel)).isNotEmpty()) return "focus test reopen failed: " + error;
            first = visibleEditor(slot);
            if (!first) return "no editor after focus test";
        }
        std::fprintf(stderr, "Verified two foreground closes and one background close for %s.\n",
                     description.name.toRawUTF8());
    }
    auto settings = std::make_unique<juce::Component>();
    settings->setSize(400, 220);
    juce::Component::SafePointer<juce::DialogWindow> dialog(launchSettingsDialog(std::move(settings), owner, "Plug-in test settings"));
    const juce::ScopeGuard cleanupDialog{[&] {
        if (!dialog) return;
        HostedPluginWindow::disposeOwned(*dialog);
        dialog->closeButtonPressed();
        dispatchUntil([&] { return !dialog; });
    }};
    if ((error = showPluginEditor(slot, *dialog->getContentComponent(), panel)).isNotEmpty())
        return "raise from settings failed: " + error;
    if (visibleEditor(slot) != first.getComponent() || !nativeEditorResponds(*first))
        return "existing editor is blocked when raised from modal settings";
    first->closeButtonPressed();
    if (!dispatchUntil([&] { return !first; }) || !dialog || !dialog->isCurrentlyModal() ||
        dialog->isCurrentlyBlockedByAnotherModalComponent()) return "closing the editor did not restore settings input";

    if ((error = showPluginEditor(slot, *dialog->getContentComponent(), panel)).isNotEmpty())
        return "new editor from settings failed: " + error;
    first = visibleEditor(slot);
    if (!first || !nativeEditorResponds(*first)) return "new editor is blocked in modal settings";
    first->closeButtonPressed();
    dialog->closeButtonPressed();
    if (!dispatchUntil([&] { return !first && !dialog; })) return "editor and settings did not close";

    if ((error = showPluginEditor(slot, owner, panel)).isNotEmpty()) return "editor reopen failed: " + error;
    first = visibleEditor(slot);
    if (!first || !nativeEditorResponds(*first)) return "reopened editor is blocked";
    first->closeButtonPressed();
    if ((error = showPluginEditor(slot, owner, panel)).isNotEmpty()) return "immediate reopen failed: " + error;
    auto reopened = visibleEditor(slot);
    if (!reopened || reopened == first.getComponent() || !dispatchUntil([&] { return !first; }) ||
        !reopened || !nativeEditorResponds(*reopened)) return "immediate reopen lost the editor";
    if (description.name == "uDAW Cabinet IR Loader")
    {
        if (!requestCabinetClose(*reopened) || !dispatchUntil([&] { return !reopened; }))
            return "Cabinet IR's native close request did not close the hosted editor";
    }
    else
        reopened->closeButtonPressed();
    if (!dispatchUntil([&] { return !reopened; })) return "reopened editor did not close";
    const auto last = rendered.load();
    if (!dispatchUntil([&] { return rendered.load() > last; })) return "playback stalled during editor changes";
    return {};
}
}

int runPluginWindowTest(const juce::String& modulePath)
{
    if (!cancelsBlockedPatchIo())
    {
        std::fprintf(stderr, "Could not cancel a blocked patch-library I/O fixture.\n");
        return 2;
    }
    // Keep the direct one-module and full-sweep commands. CTest distributes
    // the same sorted set across four processes so a slow desktop can finish.
    const bool grouped = modulePath.startsWith("--group=");
    const int group = grouped ? modulePath.substring(8).getIntValue() : 1;
    const int stride = grouped ? 4 : 1;
    if (group < 1 || group > stride || (grouped && modulePath != "--group=" + juce::String(group))) return 1;
    const auto single = !grouped && modulePath.isNotEmpty();
    if (single && !juce::File::isAbsolutePath(modulePath)) return 1;
    auto modules = single ? juce::Array<juce::File>{juce::File(modulePath)} :
        userWorkspace::bundledInserts().findChildFiles(juce::File::findFilesAndDirectories, false, "*.vst3");
    if (modules.size() < stride) return 1;
    if (grouped)
    {
        std::sort(modules.begin(), modules.end(), [](const auto& a, const auto& b) {
            return a.getFullPathName().compare(b.getFullPathName()) < 0;
        });
        std::fprintf(stderr, "Editor group %d of %d, %d modules installed.\n", group, stride, modules.size());
    }
    juce::Component owner;
    owner.setName("uDAW plug-in window test");
    owner.setBounds(80, 80, 660, 520);
    owner.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
    owner.setVisible(true);
    bool passed = true;
    for (int i = group - 1; i < modules.size(); i += stride)
    {
        const auto& module = modules.getReference(i);
        juce::String error;
        const auto descriptions = PluginRuntime::inspectModule(module, &error);
        if (descriptions.isEmpty())
        {
            std::fprintf(stderr, "%s: %s\n", module.getFileName().toRawUTF8(), error.toRawUTF8());
            passed = false;
        }
        for (const auto& description : descriptions)
        {
            const auto problem = checkEditor(description, owner);
            std::fprintf(stderr, "%s: %s\n", description.name.toRawUTF8(), problem.isEmpty() ? "passed" : problem.toRawUTF8());
            passed &= problem.isEmpty();
        }
    }
    return passed ? 0 : 2;
}
#endif
