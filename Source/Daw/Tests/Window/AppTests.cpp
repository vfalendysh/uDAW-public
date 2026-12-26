#include "../../Application/App.h"

#if defined(UDAW_ENABLE_TESTS)
#include "../../Application/AppHelpers.h"
#include "../../Application/StartupProject.h"
#include "../../Application/Window.h"
#include "../../AutoLooperView.h"
#include "../../GuitarPatches.h"
#include "../../InsertActions.h"
#include "../../ProjectFiles.h"
#include "../../ProjectLoadingView.h"
#include "../../Session.h"
#include <algorithm>
#include <cstdio>
#include <iterator>

namespace studio::app
{
struct App::ProjectSwitchTest
{
    juce::File first, next;
    juce::String masterInsert;
    double started, opened = 0;
    bool requested = false;
};

void App::runProjectOpenTest()
{
    const auto args = getCommandLineParameterArray();
    if (args.size() < 3 || args.size() > 5 || !juce::File::isAbsolutePath(args[1]) ||
        !juce::File::isAbsolutePath(args[2]) || (args.size() >= 4 && !juce::File::isAbsolutePath(args[3])))
    {
        setApplicationReturnValue(211);
        quit();
        return;
    }
    const juce::File project(args[1]), config(args[2]);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    if (args.size() >= 4)
    {
        window = std::make_unique<Window>(config, false, std::make_unique<ProjectLoadingView>(true));
        checkProjectSwitch({project, juce::File(args[3]), args[4], start});
        return;
    }
    Window loading(config, false, std::make_unique<ProjectLoadingView>(true));
    std::fprintf(stderr, "Created diagnostic window at %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - start);
    std::fflush(stderr);
    const auto opened = loading.testProjectLoading(project, project);
    std::fprintf(stderr, "Project open test %s at %.0f ms\n", opened ? "passed" : "failed",
                 juce::Time::getMillisecondCounterHiRes() - start);
    setApplicationReturnValue(opened ? 0 : 211);
    quit();
}

void App::checkProjectSwitch(ProjectSwitchTest test)
{
    juce::Timer::callAfterDelay(100, [this, test = std::move(test)]() mutable {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (test.requested && window->projectForTest() == test.next)
        {
            std::fprintf(stderr, "Switched projects in one window at %.0f ms.\n", now - test.started);
            setApplicationReturnValue(0);
            quit();
            return;
        }
        if (now - test.started > 15000)
        {
            std::fprintf(stderr, "Timed out waiting for %s.\n", test.requested ? "the second project" : "the first project");
            setApplicationReturnValue(211);
            quit();
            return;
        }
        if (!test.requested && window->isVisible() && window->projectForTest() == test.first)
        {
            if (test.opened == 0)
            {
                test.opened = now;
                if (test.masterInsert.isNotEmpty() && !window->editMasterInsertForTest(test.masterInsert))
                {
                    std::fprintf(stderr, "Could not open the master insert: %s.\n", test.masterInsert.toRawUTF8());
                    setApplicationReturnValue(211);
                    quit();
                    return;
                }
            }
            else if (now - test.opened > 1400)
            {
                std::fprintf(stderr, "First project open, requesting the second at %.0f ms.\n", now - test.started);
                std::fflush(stderr);
                window->openProjectForTest(test.next);
                test.requested = true;
            }
        }
        checkProjectSwitch(std::move(test));
    });
}

#if JUCE_WINDOWS
namespace
{
HWND firstShownWindow = nullptr;
bool showedUntitledWindow = false;

LRESULT CALLBACK checkStartupShow(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION)
    {
        const auto& message = *reinterpret_cast<const CWPSTRUCT*>(lp);
        const bool showing = (message.message == WM_SHOWWINDOW && message.wParam != FALSE) ||
            (message.message == WM_WINDOWPOSCHANGING &&
             (reinterpret_cast<const WINDOWPOS*>(message.lParam)->flags & SWP_SHOWWINDOW) != 0);
        if (showing && GetParent(message.hwnd) == nullptr)
        {
            wchar_t nativeTitle[256] {};
            GetWindowTextW(message.hwnd, nativeTitle, static_cast<int>(std::size(nativeTitle)));
            const juce::String title(nativeTitle);
            if (title.startsWith(windowTitle({})))
            {
                if (firstShownWindow == nullptr)
                    firstShownWindow = message.hwnd;
                showedUntitledWindow |= title == windowTitle("Untitled project");
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

bool testHostedPlugInWindows()
{
    juce::Component owner;
    owner.setName("uDAW plug-in editor test host");
    owner.setBounds(80, 80, 660, 520);
    owner.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
    owner.setVisible(true);
    const auto dispatchUntil = [](const auto& ready, uint32_t timeout) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < timeout)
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
    };
    auto session = std::make_unique<Session>();
    if (session->addTrack("Plug-in editor fixture") != 0) return false;
    auto track = session->arrangement().tracks.front();
    juce::String error;
    for (const auto* name : {"uDAW Echo Chamber", "uDAW Guitar Pedalboard"})
    {
        const auto description = PluginRuntime::installedUdawPlugin(name);
        if (!description) return false;
        auto slot = loadNewPlugin(*description, session->sampleRate(), false, error);
        if (!slot.live) return false;
        track.plugins.push_back(std::move(slot));
    }
    if (!session->setTrackSettings(0, track) ||
        runInsertAction(track.plugins, 0, InsertAction::down, track.mix, owner, panel, error) != 1 ||
        !session->setTrackSettings(0, track)) return false;

    const auto closed = std::make_shared<int>(0);
    for (const auto& slot : track.plugins)
        if (showPluginEditor(slot, owner, panel, {}, [closed] { ++*closed; }).isNotEmpty()) return false;
    juce::Component::SafePointer<HostedPluginWindow> board, echo;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i)))
        {
            if (window->getName() == insertDisplayName(track.plugins[0])) board = window;
            if (window->getName() == insertDisplayName(track.plugins[1])) echo = window;
        }
    if (!board || !echo) return false;
    const auto ownerHandle = static_cast<HWND>(owner.getWindowHandle());
    board->setVisible(false);
    const auto usable = owner.isEnabled() && IsWindowEnabled(ownerHandle) && !board->isCurrentlyModal() &&
        !echo->isCurrentlyModal() && HostedPluginWindow::raiseExisting(*track.plugins[0].live) && board->isVisible();
    echo->closeButtonPressed();
    board->closeButtonPressed();
    if (!dispatchUntil([&] { return !board && !echo && *closed == 2; }, 2000) || !usable) return false;

    const auto& pedalboard = track.plugins[0].live;
    const PluginHistoryEdit edit {pedalboard, std::make_shared<const juce::MemoryBlock>(pedalboard->captureState())};
    session->renameTrack(0, "Renamed while editing");
    if (!session->keepPluginEditorState(track.id, edit) || !session->undo()) return false;
    const auto restored = session->arrangement().tracks.front();
    if (!(restored.name == "Renamed while editing" && restored.plugins.size() == 2 &&
        restored.plugins[0].name == track.plugins[0].name && restored.plugins[0].live &&
        restored.plugins[1].name == track.plugins[1].name && owner.isEnabled() && IsWindowEnabled(ownerHandle))) return false;
    if (showPluginEditor(restored.plugins[0], owner, panel, {}, {}, restored.id).isNotEmpty() ||
        showPluginEditor(restored.plugins[1], owner, panel).isNotEmpty()) return false;
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i)))
        {
            if (window->getName() == insertDisplayName(restored.plugins[0])) board = window;
            if (window->getName() == insertDisplayName(restored.plugins[1])) echo = window;
        }
    if (!board || !echo) return false;
    HostedPluginWindow::closeMissing(owner, Arrangement{});
    if (!dispatchUntil([&] { return !board; }, 2000) || !echo) return false;
    HostedPluginWindow::disposeOwned(owner);
    if (echo) return false;

    for (const auto* name : {"uDAW Vinyl Crackle", "uDAW Acoustic Spaces"})
    {
        const auto description = PluginRuntime::installedUdawPlugin(name);
        if (!description) return false;
        auto slot = loadNewPlugin(*description, session->sampleRate(), false, error);
        if (!slot.live || showPluginEditor(slot, owner, panel, {}, {}, track.id).isNotEmpty()) return false;
        juce::Component::SafePointer<HostedPluginWindow> effect;
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* window = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i));
                window && window->getName() == insertDisplayName(slot))
                effect = window;
        if (!effect || !effect->getPeer()) return false;
        effect->getPeer()->performAnyPendingRepaintsNow();
        const auto module = juce::String(name) + ".vst3";
        if (GetModuleHandleW(module.toWideCharPointer()) == nullptr) return false;
        HostedPluginWindow::closeMissing(owner, Arrangement{});
        slot.live.reset();
        if (!dispatchUntil([&] { return !effect && GetModuleHandleW(module.toWideCharPointer()) == nullptr; }, 2000))
            return false;
    }
    return true;
}

bool testAutoLooperClearConfirmation()
{
    AutoLooperView view;
    TransportButton* clear = nullptr;
    for (auto* child : view.getChildren())
        if (child->getTitle() == tr("Clear")) clear = dynamic_cast<TransportButton*>(child);
    if (!clear || clear->isEnabled()) return false;

    Session::AutoLooperProgress captured;
    captured.hasLoop = true;
    view.update(captured, false);
    int cleared = 0;
    view.onClear = [&] { ++cleared; };

    const auto dispatchUntil = [](const auto& ready) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < 2000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else
                juce::Thread::sleep(1);
        }
        return ready();
    };
    const auto respond = [&](const juce::String& button) {
        clear->onClick();
        juce::AlertWindow* prompt = nullptr;
        if (!dispatchUntil([&] {
            prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            return prompt != nullptr;
        }) || prompt->getName() != tr("Clear the current loop?") || cleared != 0)
            return false;

        const auto closed = std::make_shared<bool>(false);
        juce::ModalComponentManager::getInstance()->attachCallback(prompt,
            juce::ModalCallbackFunction::create([closed](int) { *closed = true; }));
        prompt->triggerButtonClick(button);
        return dispatchUntil([&] { return *closed; });
    };

    return respond(tr("Cancel")) && cleared == 0 && clear->isEnabled() &&
           respond(tr("Clear")) && cleared == 1;
}
}

int App::runProjectSwitchWorkflowTest()
{
    const juce::TemporaryFile sandbox(".mydaw-project-switch");
    const auto base = sandbox.getFile();
    const juce::ScopeGuard cleanup{[&] { base.deleteRecursively(); }};
    const auto config = base.getChildFile("Preferences.json");
    const auto first = base.getChildFile("First").getChildFile(projectFiles::manifest);
    const auto second = base.getChildFile("Second").getChildFile(projectFiles::manifest);
    for (const auto& file : {first, second})
    {
        Session fixture;
        const auto track = fixture.addTrack();
        fixture.renameTrack(track, file.getParentDirectory().getFileName());
        auto master = fixture.arrangement().master;
        for (const auto* name : {"uDAW Cabinet IR Loader", "uDAW Guitar Pedalboard"})
        {
            auto description = PluginRuntime::installedUdawPlugin(name);
            if (!description) return 211;
            if (description->name == "uDAW Cabinet IR Loader")
                description->manufacturerName = "External fixture";
            master.plugins.push_back({description->name, description->createXml()->toString()});
        }
        int clip = -1;
        if (!fixture.setMasterSettings(master) ||
            fixture.pasteClip(studio::guitarPatchAuditionPhrase(fixture.sampleRate()), track, 0, clip).isNotEmpty() ||
            fixture.saveProject(file).isNotEmpty()) return 212;
    }
    if (!AppPreferences(config).rememberProject(first)) return 212;
    Window test(config, false, std::make_unique<ProjectLoadingView>(true));
    if (!test.testRepeatedProjectSwitch(first, second))
    {
        std::fprintf(stderr, "Project switch failed while playback and two hosted editors were active.\n");
        return 213;
    }
    std::fprintf(stderr, "Four same-window project switches closed both hosted editors and stopped playback.\n");
    return 0;
}
#endif

int App::runWindowTest()
{
    const auto projectArg = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                .getChildFile("My Song 1").getChildFile("Project.UDaW");
    if (startupProject({projectArg.getFullPathName()}) != projectArg ||
        startupProject({"--safe-start"}) != juce::File{} || startupProject({"Project.udaw"}) != juce::File{} ||
        startupProject({projectArg.getFullPathName(), "--other"}) != juce::File{} ||
        startupProject({projectArg.withFileExtension("wav").getFullPathName()}) != juce::File{}) return 1991;
    const juce::TemporaryFile sandbox(".mydaw-test");
    const auto base = sandbox.getFile();
    const juce::ScopeGuard cleanup{[&] {
        if (base.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            base.deleteRecursively();
    }};
    const auto config = base.getChildFile("Preferences.json");
    AppPreferences preferences(config);
    #if JUCE_WINDOWS
    if (!testHostedPlugInWindows()) return 196;
    if (!testAutoLooperClearConfirmation()) return 199;
    const auto placementFile = base.getChildFile("Placement").getChildFile("Preferences.json");
    AppPreferences placementPrefs(placementFile);
    const auto& displays = juce::Desktop::getInstance().getDisplays().displays;
    const auto area = displays.getLast().userArea;
    const auto normal = area.withSizeKeepingCentre(std::min(1220, area.getWidth()), std::min(740, area.getHeight()));
    for (const bool maximised : {false, true})
    {
        const auto bounds = (maximised ? "fs " : "") + normal.toString();
        if (!placementPrefs.saveWindowPlacement(bounds, false))
            return 1311;
        Window launched(placementFile);
        const auto hwnd = static_cast<HWND>(launched.getPeer()->getNativeHandle());
        if (!IsWindowVisible(hwnd) || (IsZoomed(hwnd) != FALSE) != maximised ||
            !area.contains(launched.getBounds().getCentre()))
            return 1312;
        if (maximised)
        {
            launched.setFullScreen(false);
            if (!area.contains(launched.getBounds().getCentre()) || launched.getWidth() != normal.getWidth())
                return 1313;
        }
    }
    if (!placementPrefs.saveWindowPlacement("fs " + normal.toString(), true))
        return 1314;
    {
        Window launched(placementFile);
        const auto hwnd = static_cast<HWND>(launched.getPeer()->getNativeHandle());
        if (!IsWindowVisible(hwnd) || (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) != 0 ||
            !area.contains(launched.getBounds().getCentre()))
            return 1315;
        SendMessageW(hwnd, WM_KEYDOWN, VK_F11, 0);
        if (!IsZoomed(hwnd) || (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == 0)
            return 1316;
    }
    #endif
    const auto older = base.getChildFile("Older").getChildFile("Project.mydaw");
    const auto last = base.getChildFile("Latest & Test").getChildFile(projectFiles::manifest);
    Session fixture;
    ProjectView startupView;
    startupView.showMixer = true;
    if (fixture.saveProject(older).isNotEmpty() || fixture.addTrack("MyDaw missing capture fixture") < 0 ||
        fixture.saveProject(last, true, startupView).isNotEmpty() ||
        !preferences.rememberProject(older) || !preferences.rememberProject(last, AppPreferences::State::ProjectPanels{true, true}))
        return 107;
    #if JUCE_WINDOWS
    {
        const auto hub = base.getChildFile("Start Hub");
        const auto hubConfig = hub.getChildFile("Preferences.json");
        const auto snapshot = hub.getChildFile("Recovery").getChildFile(projectFiles::autosave);
        if (!AppPreferences(hubConfig).rememberProject(last) ||
            fixture.saveProject(snapshot, true, {}, nullptr, last, ProjectSaveMode::recovery).isNotEmpty())
            return 233;
        Window launched(hubConfig, false, {}, false, false, true);
        if (!launched.testStartHub(last) || !snapshot.existsAsFile()) return 233;
    }
    #endif
    {
        const auto loadingConfig = base.getChildFile("Project loading").getChildFile("Preferences.json");
        if (!AppPreferences(loadingConfig).rememberProject(last)) return 135;
        const auto captureFolder = juce::SystemStats::getEnvironmentVariable("UDAW_SPLASH_SCREENSHOTS", {});
        for (size_t i = 0; i < colourPalettes.size(); ++i)
        {
            const auto& expected = colourPalettes[i];
            interfaceColours = colourPalettes.front();
            auto preview = createStartupScreen(static_cast<AppPreferences::ColourScheme>(i));
            if (panel != expected.panel || background != expected.background) return 135;
            preview->update(ProjectLoadPhase::workspace, -1);
            int labels = 0, bars = 0;
            for (auto* child : preview->getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*>(child))
                {
                    const auto colour = label->findColour(juce::Label::textColourId);
                    if (colour != (label->getHeight() == 24 ? expected.secondary : expected.foreground)) return 135;
                    ++labels;
                }
                if (auto* bar = dynamic_cast<juce::ProgressBar*>(child))
                {
                    if (bar->findColour(juce::ProgressBar::backgroundColourId) != expected.background ||
                        bar->findColour(juce::ProgressBar::foregroundColourId) != expected.active) return 135;
                    ++bars;
                }
            }
            if (labels != 3 || bars != 1) return 135;
            if (juce::File::isAbsolutePath(captureFolder))
            {
                const auto image = preview->createComponentSnapshot(preview->getLocalBounds());
                auto file = juce::File(captureFolder).getChildFile(juce::String(AppPreferences::colourSchemeNames[i]) + ".png").createOutputStream();
                if (!file || !file->setPosition(0) || file->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(image, *file)) return 135;
            }
        }
        auto splash = createStartupScreen(AppPreferences(loadingConfig).read().settings.colourScheme);
        const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(capture))
        {
            const auto image = splash->createComponentSnapshot(splash->getLocalBounds());
            auto file = juce::File(capture).getSiblingFile("Startup Splash.png").createOutputStream();
            if (!file || !file->setPosition(0) || file->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(image, *file)) return 135;
        }
        Window loading(loadingConfig, false, std::move(splash));
        if (!loading.testProjectLoading(last, older)) return 135;
    }
    {
        #if JUCE_WINDOWS
        firstShownWindow = nullptr;
        showedUntitledWindow = false;
        const auto hook = SetWindowsHookExW(WH_CALLWNDPROC, checkStartupShow, nullptr, GetCurrentThreadId());
        if (hook == nullptr)
            return 134;
        #endif
        Window test(config);
        #if JUCE_WINDOWS
        UnhookWindowsHookEx(hook);
        if (showedUntitledWindow || firstShownWindow != static_cast<HWND>(test.getPeer()->getNativeHandle()))
            return 134;
        if (!test.testFrameTheme())
            return 137;
        #endif
        if (const auto result = test.testWindow(last, older); result != 0)
            return result;
    }
    // Reuse the saved preferences, but keep the clean restart independent of
    // timed recovery snapshots from the preceding unsaved editing fixtures.
    const auto restartFolder = base.getChildFile("Clean Restart");
    const auto restartConfig = restartFolder.getChildFile(config.getFileName());
    if (restartFolder.createDirectory().failed() || !config.copyFileTo(restartConfig))
    {
        std::fputs("Could not prepare the clean restart preferences.\n", stderr);
        return 108;
    }
    Window restarted(restartConfig);
    if (restarted.hasOpenProject() || restarted.getName() != windowTitle("Untitled project"))
        return 108;
    if (!restarted.testNewProjectDialog())
        return 126;
    {
        const auto drop = base.getChildFile("Device Drag");
        Window deviceDrag(drop.getChildFile("Preferences.json"));
        if (!deviceDrag.testDeviceDrag(drop.getChildFile("Projects"))) return 234;
    }
    if (!restarted.testAssistantChat())
        return 127;
    {
        const auto folder = base.getChildFile("AI New Project");
        Window assistantProject(folder.getChildFile("Preferences.json"), false);
        if (!assistantProject.testAssistantNewProject(folder.getChildFile("Projects"))) return 231;
    }
    if (!restarted.testGuitarHarmony()) return 166;
    if (const auto result = restarted.testTrackPatchBrowser(base.getChildFile("Track Patch Browser")); result != 0) return result;
    if (!restarted.testClipMute())
        return 112;
    if (!restarted.testEqualizer())
        return 124;
    if (!restarted.testMidiEditor())
        return 125;
    {
        const auto takes = base.getChildFile("Inline Takes").getChildFile("Preferences.json");
        Window inlineTakes(takes, false);
        if (!inlineTakes.testInlineTakeLanes()) return 198;
    }
    if (!restarted.testAutoScoreLane()) return 207;
    if (!restarted.testChordBeatClick())
        return 129;
    if (!restarted.testMidiSurface())
        return 126;
    {
        const auto keyboard = base.getChildFile("Computer Keyboard").getChildFile("Preferences.json");
        Window player(keyboard);
        if (!player.testComputerKeyboard()) return 235;
    }
    {
        const auto relink = base.getChildFile("Relink Recovery");
        Window recovery(relink.getChildFile("Preferences.json"));
        if (!recovery.testRelinkedRecovery(relink.getChildFile("Project")))
            return 136;
    }
    if (!restarted.testMasterSettings()) return 111;
    {
        const auto folder = base.getChildFile("Movable Master");
        Window master(folder.getChildFile("Preferences.json"), false);
        if (!master.testMovableMaster(folder.getChildFile("Project").getChildFile(projectFiles::manifest)))
            return 230;
    }
    if (!restarted.testProjectHistory(base.getChildFile("History Test").getChildFile("Project.mydaw"))) return 130;
    #if JUCE_WINDOWS
    const auto placementProject = base.getChildFile("Dialog Placement").getChildFile(projectFiles::manifest);
    const auto audio = base.getChildFile("Placement.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = audio.createOutputStream();
        const auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                                   .withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> samples(1, 48000);
        samples.clear();
        if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples())) return 152;
    }
    Session placementFixture;
    if (placementFixture.importAudio(audio, 0).isNotEmpty() || placementFixture.saveProject(placementProject).isNotEmpty())
        return 152;
    for (const auto& display : displays)
    {
        const auto displayConfig = base.getChildFile(display.userArea.toString()).getChildFile("Preferences.json");
        AppPreferences displayPrefs(displayConfig);
        const auto& workspace = display.userArea;
        const auto bounds = workspace.withSizeKeepingCentre(std::min(1220, workspace.getWidth()), std::min(740, workspace.getHeight()));
        if (!displayPrefs.rememberProject(placementProject) || !displayPrefs.saveWindowPlacement(bounds.toString(), false))
            return 152;
        Window placement(displayConfig);
        if (!workspace.contains(placement.getBounds().getCentre())) return 153;
        if (const auto result = placement.testDialogPlacement(placementProject); result != 0) return result;
    }
    #endif
    return restarted.testSongTimeBarSeeking() ? 0 : 131;
}
}
#endif
