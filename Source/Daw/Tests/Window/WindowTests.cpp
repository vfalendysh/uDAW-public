#include "../../Application/Window.h"

#if defined(UDAW_ENABLE_TESTS)
#include "../../Application/AppHelpers.h"
#include "DispatchWindowMessages.h"
#include "../../DawMenu.h"
#include "../../Editor/Editor.h"
#include "../../ProjectLoadingView.h"
#include "../../RenderQueueView.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <algorithm>
#include <cstdio>
#include <iterator>

namespace studio::app
{
#if JUCE_WINDOWS
namespace
{
bool writeFrameScreenshot(HWND window, LONG clientTop, const juce::File& file)
{
    // The compositor owns the caption. The window DC can only supply the menu.
    juce::Thread::sleep(250);
    DwmFlush();
    RECT bounds {};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
        !IsWindowVisible(window) || IsIconic(window))
        return false;
    const int width = bounds.right - bounds.left;
    const int height = clientTop - bounds.top;
    if (width <= 0 || height <= 0) return false;
    // Only read the visible title and menu strip of the test window.
    for (LONG x = bounds.left + 8; x < bounds.right - 8; x += 16)
        for (LONG y = bounds.top + 8; y < clientTop; y += 12)
            if (GetAncestor(WindowFromPoint({x, y}), GA_ROOT) != window)
                return false;
    const auto screen = GetDC(nullptr);
    if (!screen) return false;
    const juce::ScopeGuard releaseScreen{[&] { ReleaseDC(nullptr, screen); }};
    const auto captureDC = CreateCompatibleDC(screen);
    if (captureDC == nullptr) return false;
    const juce::ScopeGuard deleteDC{[&] { DeleteDC(captureDC); }};

    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    const auto dib = CreateDIBSection(captureDC, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (dib == nullptr) return false;
    const juce::ScopeGuard deleteBitmap{[&] { DeleteObject(dib); }};
    const auto previous = SelectObject(captureDC, dib);
    if (previous == nullptr) return false;
    const juce::ScopeGuard restoreBitmap{[&] { SelectObject(captureDC, previous); }};
    if (!BitBlt(captureDC, 0, 0, width, height, screen, bounds.left, bounds.top, SRCCOPY) || !GdiFlush())
        return false;

    juce::Image image(juce::Image::RGB, width, height, false);
    {
        const juce::Image::BitmapData imagePixels(image, juce::Image::BitmapData::writeOnly);
        const auto* captured = static_cast<const juce::uint32*>(pixels);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                imagePixels.setPixelColour(x, y, juce::Colour(*captured++ | 0xff000000u));
    }
    auto stream = file.createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
        juce::PNGImageFormat().writeImageToStream(image, *stream);
}
}

bool Window::testFrameTheme()
{
    if (handle == nullptr || GetMenu(handle) == nullptr) return false;
    // Windows high-contrast colours replace the scheme, so there is nothing of uDAW's to measure.
    if (!windowsFrame::customised()) return true;
    const auto capturePath = juce::SystemStats::getEnvironmentVariable("UDAW_FRAME_SCREENSHOTS", {});
    const auto capture = juce::File::isAbsolutePath(capturePath);
    const auto captureDirectory = capture ? juce::File(capturePath) : juce::File{};
    if (capture && captureDirectory.createDirectory().failed())
    {
        std::fprintf(stderr, "Could not create the native frame screenshot directory.\n");
        return false;
    }

    const juce::ScopeGuard restore{[this] { editor().useColourScheme(AppPreferences::ColourScheme::defaultScheme); }};
    for (const auto scheme : {AppPreferences::ColourScheme::oceanBlue, AppPreferences::ColourScheme::windowsLight})
    {
        editor().useColourScheme(scheme);
        RedrawWindow(handle, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        bool found = false;
        const auto bar = windowsFrame::menuBarInWindow(handle, found);
        RECT client {}, frame {};
        if (!found || !GetClientRect(handle, &client) || !GetWindowRect(handle, &frame)) return false;
        MapWindowPoints(handle, nullptr, reinterpret_cast<POINT*>(&client), 2);
        const auto edgeY = client.top - frame.top - 1;
        const auto dc = GetWindowDC(handle);
        if (dc == nullptr) return false;
        // Sample the empty bar to the right of Help, and the row between the bar and the client area.
        const auto barPixel = GetPixel(dc, bar.right - 6, (bar.top + bar.bottom) / 2);
        const auto edgePixel = GetPixel(dc, (bar.left + bar.right) / 2, edgeY);
        ReleaseDC(handle, dc);
        const auto screenshotName = scheme == AppPreferences::ColourScheme::oceanBlue ? "oceanBlue.png" : "windowsLight.png";
        const auto savedScreenshot = !capture ||
            writeFrameScreenshot(handle, client.top, captureDirectory.getChildFile(screenshotName));
        const auto expected = windowsFrame::toColorRef(interfaceColours.background);
        if (barPixel != expected || edgePixel != expected)
        {
            std::fprintf(stderr, "Menu bar colour for scheme %d: bar %06lx, edge %06lx, expected %06lx.\n",
                         static_cast<int>(scheme), static_cast<unsigned long>(barPixel),
                         static_cast<unsigned long>(edgePixel), static_cast<unsigned long>(expected));
            return false;
        }
        BOOL dark = FALSE;
        if (windowsFrame::windowsBuild() >= 18985 &&
            (DwmGetWindowAttribute(handle, 20, &dark, sizeof(dark)) != S_OK || (dark != FALSE) == interfaceColours.light))
            return false;
        if (!savedScreenshot)
        {
            std::fprintf(stderr, "Could not save the native frame screenshot %s.\n", screenshotName);
            return false;
        }
    }
    return true;
}
#endif

int Window::testWindow(const juce::File& last, const juce::File& older)
{
    if (editor().currentProject() != last || getName() != windowTitle(last.getParentDirectory().getFileName()) ||
        !editor().reportsUnavailableInput() || !editor().testMasterEqualizerVisibility())
        return 75;
    // Pump the review's modal events before the main fixture accumulates unsaved
    // edits. Otherwise its timed recovery snapshot can change the restart test.
    {
        const auto exchange = last.getParentDirectory().getChildFile("Exchange Review");
        Window review(exchange.getChildFile("Preferences.json"));
        if (!review.editor().testExchangeReview(exchange)) return 242;
    }
    if (!editor().testSoundLibraryHandoff()) return 2066;
    #if JUCE_WINDOWS
    if (handle == nullptr || menu == nullptr || GetMenu(handle) != menu || GetMenuItemCount(menu) != 7)
        return 71;
    {
        juce::PopupMenu actions, tools;
        tools.addItem(1, "Clean up MIDI...");
        actions.addSubMenu("MIDI tools", tools);
        const auto dismissed = std::make_shared<bool>(false);
        actions.showMenuAsync({}, [dismissed](int result) { *dismissed = result == 0; });
        if (!isCurrentlyBlockedByAnotherModalComponent()) return 710;
        SendMessageW(handle, WM_ENTERMENULOOP, FALSE, 0);
        SendMessageW(handle, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(GetSubMenu(menu, 0)), 0);
        SendMessageW(handle, WM_EXITMENULOOP, FALSE, 0);
        if (!dispatchWindowMessagesUntil([&] { return *dismissed && !isCurrentlyBlockedByAnotherModalComponent(); }))
            return 711;
    }
    // Check the actual Windows labels as well as the menu layout. French originally
    // assigned R to both Keyboard shortcuts and Release notes.
    {
        setUiLanguage("fr");
        installWindowsMenu();
        const juce::ScopeGuard restoreLanguage{[this] { setUiLanguage("en"); installWindowsMenu(); }};
        const auto help = GetSubMenu(menu, 6);
        std::set<juce::juce_wchar> used;
        for (int id : {helpUserGuide, appShortcuts, helpReleaseNotes, helpSoftwareUpdates, helpAbout})
        {
            wchar_t text[256] {};
            if (!GetMenuStringW(help, static_cast<UINT>(id), text, static_cast<int>(std::size(text)), MF_BYCOMMAND))
                return 79;
            const auto caption = juce::String(text).upToFirstOccurrenceOf("\t", false, false);
            const auto marker = caption.indexOfChar('&');
            if (marker < 0 || marker + 1 >= caption.length() ||
                !used.insert(juce::CharacterFunctions::toLowerCase(caption[marker + 1])).second ||
                (id == appShortcuts && !caption.removeCharacters("&").startsWith("Raccourcis")))
                return 79;
        }
    }
    const auto file = GetSubMenu(menu, 0);
    const auto importMenu = GetSubMenu(file, 12);
    const auto exportMenu = GetSubMenu(file, 13);
    MENUITEMINFOW openItem {sizeof(MENUITEMINFOW), MIIM_BITMAP | MIIM_FTYPE};
    MENUITEMINFOW exportItem {sizeof(MENUITEMINFOW), MIIM_BITMAP};
    MENUITEMINFOW pluginManagerItem {sizeof(MENUITEMINFOW), MIIM_BITMAP};
    if (!GetMenuItemInfoW(file, fileOpen, FALSE, &openItem) || openItem.hbmpItem == nullptr || openItem.fType != MFT_STRING ||
        !GetMenuItemInfoW(exportMenu, fileExport, FALSE, &exportItem) || exportItem.hbmpItem == nullptr ||
        !GetMenuItemInfoW(GetSubMenu(menu, 1), appPluginManager, FALSE, &pluginManagerItem) || pluginManagerItem.hbmpItem == nullptr)
        return 132;
    if (GetMenuItemCount(file) != 20 || GetMenuItemID(file, 0) != fileNewProject ||
        GetMenuItemID(file, 1) != fileNewTemplate || GetMenuItemID(file, 2) != fileOpen ||
        GetMenuItemID(file, 3) != fileStartHub || GetSubMenu(file, 4) != recentMenu ||
        GetMenuItemID(file, 5) != fileOpenWithoutPlugins ||
        GetMenuItemID(file, 7) != fileSave || GetMenuItemID(file, 8) != fileSaveAs ||
        GetMenuItemID(file, 9) != fileSaveTemplate || GetMenuItemID(file, 10) != filePortableCopy ||
        GetMenuItemID(file, 15) != fileProjectSettings || GetMenuItemID(file, 16) != fileInitialSetup ||
        GetMenuItemID(file, 17) != fileInitializeEnvironment || GetMenuItemID(file, 19) != fileQuit ||
        GetMenuItemCount(importMenu) != 7 || GetMenuItemID(importMenu, 0) != fileImport || GetMenuItemID(importMenu, 1) != fileImportMidi ||
        GetMenuItemID(importMenu, 2) != fileImportDawProject || GetMenuItemID(importMenu, 3) != fileImportAaf ||
        GetMenuItemID(importMenu, 4) != fileImportOtio || GetMenuItemID(importMenu, 5) != fileImportArdour ||
        GetMenuItemID(importMenu, 6) != fileImportTracks ||
        GetMenuState(GetSubMenu(menu, 2), trackRhythmLoops, MF_BYCOMMAND) == UINT(-1) || GetMenuItemCount(exportMenu) != 10 ||
        GetMenuItemID(exportMenu, 0) != fileExport || GetMenuItemID(exportMenu, 1) != fileExportStems ||
        GetMenuItemID(exportMenu, 2) != fileExportMidi || GetMenuItemID(exportMenu, 3) != fileExportDawProject ||
        GetMenuItemID(exportMenu, 4) != fileExportAaf || GetMenuItemID(exportMenu, 5) != fileExportOtio ||
        GetMenuItemID(exportMenu, 6) != fileExportArdour ||
        (GetMenuState(exportMenu, 7, MF_BYPOSITION) & MF_SEPARATOR) == 0 || GetMenuItemID(exportMenu, 8) != fileRenderQueue ||
        GetMenuItemID(exportMenu, 9) != editBounceProcessedRange)
        return 132;
    for (const auto position : {6, 11, 14, 18})
        if ((GetMenuState(file, position, MF_BYPOSITION) & MF_SEPARATOR) == 0)
            return 132;
    const auto tracks = GetSubMenu(menu, 2);
    bool foundPatchSave = false;
    for (int i = 0; i < GetMenuItemCount(tracks); ++i)
        if (const auto submenu = GetSubMenu(tracks, i); submenu && GetMenuItemID(submenu, 0) == trackPatches)
            foundPatchSave = GetMenuItemID(submenu, 1) == trackSavePatch &&
                GetMenuItemID(submenu, 3) == trackCopyPatch && GetMenuItemID(submenu, 4) == trackPastePatch;
    if (!foundPatchSave || GetMenuState(tracks, trackCopy, MF_BYCOMMAND) == UINT(-1) ||
        GetMenuState(tracks, trackPasteAfter, MF_BYCOMMAND) == UINT(-1)) return 193;
    if (!editor().testWorkspaceSetup(last.getParentDirectory().getChildFile("Test workspace selection"))) return 194;
    SendMessageW(handle, WM_COMMAND, fileNewProject, 0);
    if (!editor().closeTestNewProjectDialog())
        return 128;
    if (!editor().checkedCommand(viewFollow))
        return 72;
    SendMessageW(handle, WM_COMMAND, viewFollow, 0);
    SendMessageW(handle, WM_COMMAND, viewFullScreen, 0);
    RECT bounds {};
    MONITORINFO monitor {};
    monitor.cbSize = sizeof(monitor);
    if (!fullScreen || GetMenu(handle) != nullptr || (GetWindowLongPtrW(handle, GWL_STYLE) & WS_CAPTION) != 0 ||
        !GetWindowRect(handle, &bounds) || !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !EqualRect(&bounds, &monitor.rcMonitor))
        return 109;
    SendMessageW(handle, WM_KEYDOWN, VK_F11, 0);
    if (fullScreen || GetMenu(handle) != menu || (GetWindowLongPtrW(handle, GWL_STYLE) & WS_CAPTION) == 0)
        return 110;
    if (editor().checkedCommand(viewFollow))
        return 73;
    SendMessageW(handle, WM_COMMAND, viewFollow, 0);
    HMENU timelineMenu = nullptr;
    for (int i = 0; i < GetMenuItemCount(menu); ++i)
        if (const auto view = GetSubMenu(menu, i); view && GetMenuState(view, viewFollow, MF_BYCOMMAND) != UINT(-1))
            for (int j = 0; j < GetMenuItemCount(view); ++j)
                if (const auto timeline = GetSubMenu(view, j);
                    timeline && GetMenuState(timeline, viewBarTimes, MF_BYCOMMAND) != UINT(-1))
                    timelineMenu = timeline;
    if (!timelineMenu) return 195;
    const auto initialBarTimes = editor().checkedCommand(viewBarTimes);
    if (!initialBarTimes) SendMessageW(handle, WM_COMMAND, viewBarTimes, 0);
    const auto hasRightCheck = [&](bool checked) {
        SendMessageW(handle, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(timelineMenu), 0);
        wchar_t buffer[256] {};
        MENUITEMINFOW entry {sizeof(MENUITEMINFOW), MIIM_STRING | MIIM_STATE};
        entry.dwTypeData = buffer;
        entry.cch = static_cast<UINT>(std::size(buffer));
        return GetMenuItemInfoW(timelineMenu, viewBarTimes, FALSE, &entry) &&
            (entry.fState & MFS_CHECKED) == 0 &&
            juce::String(buffer).endsWith(juce::String("\t") + juce::String::charToString(0x2713)) == checked;
    };
    const auto checkedCaption = hasRightCheck(true);
    SendMessageW(handle, WM_COMMAND, viewBarTimes, 0);
    const auto uncheckedCaption = hasRightCheck(false);
    if (initialBarTimes) SendMessageW(handle, WM_COMMAND, viewBarTimes, 0);
    if (!checkedCaption || !uncheckedCaption) return 195;
    if (recentMenu == nullptr)
        return 76;
    if (!editor().testWorkspaceRestore(last) || !editor().testSmoothAnimation())
        return 80;
    SendMessageW(handle, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(recentMenu), 0);
    if (GetMenuItemCount(recentMenu) != 5 || GetMenuItemID(recentMenu, 1) != recentCommandBase + 1 ||
        GetMenuItemID(recentMenu, 3) != fileProjectBrowser || GetMenuItemID(recentMenu, 4) != fileRecover)
        return 77;
    SendMessageW(handle, WM_COMMAND, recentCommandBase + 1, 0);
    if (editor().currentProject() != older || editor().recentProjects() != std::vector{older, last})
        return 78;
    if (!editor().testSaveButton())
        return 113;
    if (!editor().testRecovery())
        return 114;
    if (!editor().testSaveAs())
        return 133;
    SendMessageW(handle, WM_COMMAND, appSettings, 0);
    #else
    juce::ignoreUnused(older);
    editor().runCommand(appSettings);
    #endif
    if (!editor().testSettingsDialog()) { std::fputs("Settings dialog test failed.\n", stderr); return 79; }
    if (!editor().testCommandPalette() || !editor().testPopupMenuAlignment())
    {
        std::fputs("Menu and command palette test failed.\n", stderr);
        return 79;
    }
    if (!editor().testInitialSetupDialog()) return 79;
    if (!editor().testColourSchemes() || !editor().testRecordReady() ||
        !editor().testOutputControlDialog() ||
        !RenderQueueView::testDuplicatePresetJobs())
        return 79;
    if (!editor().testMonitorDialog())
    {
        std::fputs("Monitor and cue mixes dialog test failed.\n", stderr);
        return 79;
    }
    if (!editor().testHardwareInsertDialog())
    {
        std::fputs("Hardware insert dialog test failed.\n", stderr);
        return 79;
    }
    #if JUCE_WINDOWS
    const auto findMenuItem = [](auto&& self, HMENU current, int id) -> HMENU {
        for (int i = 0; i < GetMenuItemCount(current); ++i)
        {
            if (GetMenuItemID(current, i) == static_cast<UINT>(id)) return current;
            if (auto child = GetSubMenu(current, i))
                if (auto parent = self(self, child, id)) return parent;
        }
        return nullptr;
    };
    const auto toolsMenu = GetSubMenu(menu, 4);
    const auto viewMenu = GetSubMenu(menu, 5);
    const auto routing = findMenuItem(findMenuItem, viewMenu, viewRoutingMatrix);
    const auto helpMenu = GetSubMenu(menu, 6);
    if (!helpMenu || findMenuItem(findMenuItem, menu, appShortcuts) != helpMenu || !routing || routing == viewMenu ||
        findMenuItem(findMenuItem, toolsMenu, viewRefineMix) != toolsMenu ||
        findMenuItem(findMenuItem, viewMenu, viewRefineMix) ||
        GetMenuItemCount(routing) != 5 || GetMenuItemID(routing, 0) != viewSignalPath ||
        GetMenuItemID(routing, 2) != viewCueMixes || GetMenuItemID(routing, 3) != viewOutputControl ||
        GetMenuItemID(routing, 4) != viewHardwareInsert)
        return 79;
    for (const auto id : {editCutSelection, appSettings, viewFollow, viewCommandPalette, fileInitialSetup})
    {
        wchar_t label[128] {};
        MENUITEMINFOW item {sizeof(MENUITEMINFOW), MIIM_STRING | MIIM_BITMAP};
        item.dwTypeData = label;
        item.cch = static_cast<UINT>(std::size(label));
        const auto parent = findMenuItem(findMenuItem, menu, id);
        if (!parent || !GetMenuItemInfoW(parent, static_cast<UINT>(id), FALSE, &item) || !item.hbmpItem ||
            ((id == viewFollow || id == viewCommandPalette) &&
             !juce::String(label).endsWith("\t" + shortcuts::menuHint(editor().keyBindings(), id))))
            return 79;
    }
    #endif
    if (!editor().testPluginTimelineAutomation()) return 173;
    if (!editor().testArranger()) return 74;
    {
        Window touch(last.getParentDirectory().getChildFile("Device Touch").getChildFile("Preferences.json"));
        if (!touch.editor().testDeviceTouchWindow()) return 238;
    }
    {
        // Keep the target fixture's lane visibility and undo history out of the arranger checks.
        Window targets(last.getParentDirectory().getChildFile("Automation Targets").getChildFile("Preferences.json"));
        if (!targets.editor().testAutomationTargetStatus()) return 236;
        if (!targets.editor().testHostMacros()) return 237;
        if (!targets.editor().testVcaGroups()) return 241;
        if (!targets.editor().testHostModulation()) return 239;
        if (!targets.editor().testSelectedTrackImport()) return 240;
    }
    {
        const juce::TemporaryFile config(".json");
        auto fixture = std::make_unique<Editor>(config.getFile());
        fixture->setSize(1000, 650);
        if (!fixture->testTrackInsertAheadOfAutomation())
        {
            std::fputs("Track insertion beside a visible automation lane failed.\n", stderr);
            return 178;
        }
    }
    if (!editor().testTrackInstrumentShortcuts()) return 172;
    if (!editor().testMidiGeneratorMenu()) return 171;
    #if JUCE_WINDOWS
    if (!editor().testQueuedTakeSave()) return 225;
    if (!editor().testUnsavedAutoLooperQuit()) return 226;
    #endif
    return 0;
}

bool Window::hasOpenProject() const { return editor().currentProject() != juce::File{}; }
const juce::File& Window::projectForTest() const { return editor().currentProject(); }
void Window::openProjectForTest(const juce::File& file) { editor().requestOpenProject(file); }
bool Window::editMasterInsertForTest(const juce::String& name) { return editor().editMasterInsertForTest(name); }
bool Window::testProjectLoading(const juce::File& startup, const juce::File& next)
{
    return !isVisible() && editor().testProjectLoading(startup, next) && isVisible() && !startupScreen;
}
bool Window::testNewProjectDialog() { return editor().testNewProjectDialog(); }
bool Window::testDeviceDrag(const juce::File& folder) { return editor().testDeviceDrag(folder); }
#if JUCE_WINDOWS
bool Window::testStartHub(const juce::File& expectedProject) { return editor().testStartHub(expectedProject); }
bool Window::testRepeatedProjectSwitch(const juce::File& first, const juce::File& second)
{
    return editor().testRepeatedProjectSwitch(first, second);
}
int Window::testDialogPlacement(const juce::File& file) { return editor().testDialogPlacement(file); }
#endif
bool Window::testProjectHistory(const juce::File& file) { return editor().testProjectHistory(file); }
bool Window::testSongTimeBarSeeking() { return editor().testSongTimeBarSeeking(); }
bool Window::testAssistantChat() { return editor().testAssistantChat(); }
bool Window::testAssistantNewProject(const juce::File& folder) { return editor().testAssistantNewProject(folder); }
bool Window::testGuitarHarmony() { return editor().testGuitarHarmony(); }
int Window::testTrackPatchBrowser(const juce::File& folder) { return editor().testTrackPatchBrowser(folder); }
bool Window::testMasterSettings() { return editor().testMasterSettings(); }
bool Window::testMovableMaster(const juce::File& file) { return editor().testMovableMaster(file); }
bool Window::testEqualizer() { return editor().testEqualizer(); }
bool Window::testMidiEditor() { return editor().testMidiEditor(); }
bool Window::testInlineTakeLanes() { return editor().testInlineTakeLanes(); }
bool Window::testAutoScoreLane() { return editor().testAutoScoreLane(); }
bool Window::testChordBeatClick() { return editor().testChordBeatClick(); }
bool Window::testMidiSurface() { return editor().testMidiSurface(); }
bool Window::testComputerKeyboard() { return editor().testComputerKeyboard(); }
bool Window::testRelinkedRecovery(const juce::File& base) { return editor().testRelinkedRecovery(base); }
bool Window::testClipMute()
{
    return editor().testClipMute() && editor().testClipLauncherWindow() && editor().testLauncherTransportWindow() &&
           editor().testLauncherCaptureWindow();
}
}
#endif
