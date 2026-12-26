#pragma once

#include "../DawMenu.h"
#include "../AppPreferences.h"
#include <memory>

namespace studio
{
class ProjectLoadingView;
}

namespace studio::app
{
class Window;

class App final : public juce::JUCEApplication
{
public:
    App();
    ~App() override;

    const juce::String getApplicationName() override;
    const juce::String getApplicationVersion() override;
    void initialise(const juce::String& arguments) override;
    void shutdown() override;
    void systemRequestedQuit() override;

private:
#if defined(UDAW_ENABLE_TESTS)
    bool runTestCommand(const juce::String& command);
    void runProjectOpenTest();
    struct ProjectSwitchTest;
    void checkProjectSwitch(ProjectSwitchTest test);
    static int runWindowTest();
#if JUCE_WINDOWS
    static int runProjectSwitchWorkflowTest();
#endif
#endif

    static std::unique_ptr<ProjectLoadingView> createStartupScreen(AppPreferences::ColourScheme);

    DawLookAndFeel look;
    std::unique_ptr<Window> window;
    std::unique_ptr<ProjectLoadingView> startupScreen;
};
}
