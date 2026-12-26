#include "App.h"
#include "SoftwareUpdates.h"
#include "Window.h"
#include "../AppPreferences.h"
#include "../PluginHost.h"
#include "../PluginPreflight.h"
#include "../ProjectLoadingView.h"
#include "../../Shared/Ui/UiLanguage.h"

namespace studio::app
{
App::App() = default;
App::~App() = default;

const juce::String App::getApplicationName() { return "uDAW"; }
const juce::String App::getApplicationVersion() { return UDAW_VERSION; }

std::unique_ptr<ProjectLoadingView> App::createStartupScreen(AppPreferences::ColourScheme scheme)
{
    // The desktop splash is outside the editor's theme refresh. Its labels and
    // progress bar must start with the same palette used by subsequent paints.
    interfaceColours = colourPalettes[static_cast<size_t>(scheme)];
    return std::make_unique<ProjectLoadingView>(true);
}

void App::initialise(const juce::String& arguments)
{
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto command = arguments.trim();
    if (command.startsWith("--plugin-scan ") || command.startsWith("--plugin-preflight "))
    {
        #if JUCE_WINDOWS
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        #endif
        setApplicationReturnValue(command.startsWith("--plugin-preflight ")
            ? studio::preflight::run(getCommandLineParameterArray()) : runPluginScan(getCommandLineParameterArray()));
        quit();
        return;
    }
#if defined(UDAW_ENABLE_TESTS)
    if (runTestCommand(command))
        return;
#endif

    const auto preferencesFile = AppPreferences::defaultFile();
    const auto preferences = AppPreferences(preferencesFile).read();
    setUiLanguage(preferences.settings.language);
    startupScreen = createStartupScreen(preferences.settings.colourScheme);
    const auto placement = preferences.windowPlacement.startsWithIgnoreCase("fs ")
        ? preferences.windowPlacement.substring(3) : preferences.windowPlacement;
    const auto savedBounds = juce::Rectangle<int>::fromString(placement);
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = savedBounds.isEmpty() ? displays.getPrimaryDisplay() : displays.getDisplayForRect(savedBounds);
    if (display)
        startupScreen->setBounds(display->userArea.withSizeKeepingCentre(startupScreen->getWidth(), startupScreen->getHeight()));
    constexpr auto style = juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses;
    startupScreen->addToDesktop(style);
    startupScreen->setVisible(true);
    startupScreen->startMinimumDisplayTime();
    if (auto* peer = startupScreen->getPeer()) peer->performAnyPendingRepaintsNow();
    juce::MessageManager::callAsync([this, preferencesFile, language = preferences.settings.language, safeMode = command == "--safe-start",
                                    initialSetup = !preferences.settings.initialSetupComplete, openHub = command == "--start-hub"
#if JUCE_WINDOWS
                                    , ordinaryStartup = command.isEmpty() || command == "--start-hub"
#endif
                                    ] {
        if (startupScreen)
        {
            window = std::make_unique<Window>(preferencesFile, safeMode, std::move(startupScreen), initialSetup && !safeMode, true, openHub);
#if JUCE_WINDOWS
            if (ordinaryStartup)
                startBackgroundUpdateCheck(language);
#endif
        }
    });
}

void App::shutdown()
{
    window.reset();
    startupScreen.reset();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}
void App::systemRequestedQuit()
{
    if (window)
        window->requestQuit();
    else
        quit();
}
}
