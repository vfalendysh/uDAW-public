#pragma once

#include "../AppPreferences.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

#if JUCE_WINDOWS
 #include "../WindowsFrameTheme.h"
 #include <initializer_list>
 #include <map>
 #include <set>
 #include <tuple>
 #include <utility>
 #include <vector>
 // Keep Win32 aliases out of the editor and JUCE headers included by clients.
 #undef MessageBox
 #undef small
 #undef near
 #undef far
#endif

namespace studio
{
class ProjectLoadingView;
}

namespace studio::app
{
class Editor;

class Window final : public juce::DocumentWindow
{
public:
    explicit Window(const juce::File& preferencesFile, bool skipStartupPlugins = false,
                    std::unique_ptr<ProjectLoadingView> splash = {}, bool initialSetup = false,
                    bool discoverBundledPlugins = false, bool openHub = false);
    ~Window() override;

    void closeButtonPressed() override;
    void requestQuit();

#if defined(UDAW_ENABLE_TESTS)
    #if JUCE_WINDOWS
    bool testFrameTheme();
    #endif
    int testWindow(const juce::File& last, const juce::File& older);
    bool hasOpenProject() const;
    const juce::File& projectForTest() const;
    void openProjectForTest(const juce::File& file);
    bool editMasterInsertForTest(const juce::String& name);
    bool testProjectLoading(const juce::File& startup, const juce::File& next);
    bool testNewProjectDialog();
    bool testDeviceDrag(const juce::File& folder);
    #if JUCE_WINDOWS
    bool testStartHub(const juce::File& expectedProject);
    bool testRepeatedProjectSwitch(const juce::File& first, const juce::File& second);
    int testDialogPlacement(const juce::File& file);
    #endif
    bool testProjectHistory(const juce::File& file);
    bool testSongTimeBarSeeking();
    bool testAssistantChat();
    bool testAssistantNewProject(const juce::File& folder);
    bool testGuitarHarmony();
    int testTrackPatchBrowser(const juce::File& folder);
    bool testMasterSettings();
    bool testMovableMaster(const juce::File& file);
    bool testEqualizer();
    bool testMidiEditor();
    bool testInlineTakeLanes();
    bool testAutoScoreLane();
    bool testChordBeatClick();
    bool testMidiSurface();
    bool testComputerKeyboard();
    bool testRelinkedRecovery(const juce::File& base);
    bool testClipMute();
#endif

private:
    Editor& editor() const;
    void toggleFullScreen();

    #if JUCE_WINDOWS
    HBITMAP menuBitmap(const char* glyph);
    void setMenuIcon(HMENU popup, UINT position, const char* glyph);
    void appendMenuCommands(HMENU popup, std::initializer_list<std::pair<int, const wchar_t*>> commands, juce::String& usedKeys);
    void installWindowsMenu();
    void populateRecentMenu();
    static LRESULT CALLBACK menuProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                     UINT_PTR subclass, DWORD_PTR reference);

    HWND handle = nullptr;
    HMENU menu = nullptr;
    HMENU recentMenu = nullptr;
    HMENU viewMenu = nullptr;
    std::set<HMENU> viewSubmenus;
    std::map<int, juce::String> menuCaptions;
    std::map<std::tuple<juce::String, int, juce::uint32>, HBITMAP> menuBitmaps;
    windowsFrame::MenuBarPainter menuBarPainter;
    std::vector<juce::File> recentMenuPaths;
    juce::String normalWindowPlacement;
    WINDOWPLACEMENT windowPlacement {};
    LONG_PTR windowStyle = 0;
    bool fullScreen = false;
    #endif

    AppPreferences windowPreferences;
    std::unique_ptr<ProjectLoadingView> startupScreen;
};
}
