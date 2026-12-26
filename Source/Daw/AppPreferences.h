#pragma once

#include "MidiSurface.h"
#include "OscControl.h"
#include "AiSettings.h"
#include "ProjectView.h"
#include "SongMetadata.h"
#include "TempoMap.h"
#include "DawShortcuts.h"
#include "RecordingInput.h"
#include "MeterAppearance.h"
#include "PlayheadStyle.h"
#include "../Shared/Ui/UiLanguage.h"
#include <juce_core/juce_core.h>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <vector>

class AppPreferences
{
public:
    enum class ColourScheme { defaultScheme, oceanBlue, violet, highContrast, vivid, acidGreen, windowsLight, studioSand, slateMist };
    static constexpr std::array colourSchemeNames {"Default", "Ocean Blue", "Violet", "High Contrast", "Vivid", "Acid Green",
                                                   "Windows Light", "Studio Sand", "Slate Mist"};
    static constexpr int masterVisualizationCount = 18, tunerVisualizationCount = 10;
    static constexpr int minimumTrackSidebarWidth = 320, defaultTrackSidebarWidth = 388, maximumTrackSidebarWidth = 640;

    enum class NotificationPosition { top, bottom, transport, off };
    static constexpr std::array notificationPositionNames {"Top", "Bottom", "By the transport", "Off"};

    struct Settings
    {
        bool autoOpenLastProject = true;
        bool copyAudio = true;
        bool saveAfterTake = false;
        bool transportAtBottom = true;
        bool deckButtons = true;
        bool digitalDisplay = true;
        NotificationPosition notificationPosition = NotificationPosition::top;
        bool showTimeInBars = false;
        bool showTransportTimeBar = false;
        bool gridOverTracks = true;
        bool allowMasterLaneMove = true;
        bool showPerformanceStats = true;
        bool smoothAnimation = false;
        ColourScheme colourScheme = ColourScheme::defaultScheme;
        studio::MeterAppearance meters;
        studio::PlayheadStyle playheadStyle = studio::PlayheadStyle::standard;
        studio::PlayheadColour playheadColour = studio::PlayheadColour::theme;
        juce::String language = "en";
        juce::String playbackSetup;
        int outputVolume = 100;
        int masterVisualization = 3, tunerVisualization = 0;
        bool showMasterVisualization = true;
        bool showAnalyzerOverview = false;
        bool smallTrackIcons = false;
        std::optional<juce::StringArray> enabledInputs;
        studio::RecordingInput defaultRecordingInput;
        bool useDefaultRecordingInput = false;
        bool initialSetupComplete = false;
        MidiSurfaceSettings surface;
        OscSettings remote;
        ai::Settings assistant;
        SongMetadata defaultMetadata;
        studio::shortcuts::Profile keyBindings;
        bool operator==(const Settings&) const = default;
    };

    struct LooperTransport
    {
        double tempo = 120;
        TimeSignature meter;
        ClickSettings click;
        bool useProjectTempo = true, metronome = false, countInEnabled = true;
        int countInBars = 1, loopBars = 4, passes = 1;
        bool operator==(const LooperTransport&) const = default;
    };

    struct State
    {
        Settings settings;
        LooperTransport looperTransport;
        std::vector<juce::File> recentProjects;
        struct ProjectPanels
        {
            bool mixer = false, masterEq = false;
            bool operator==(const ProjectPanels&) const = default;
        };
        std::map<juce::File, ProjectPanels> projectPanels;
        std::map<juce::File, ProjectView> projectWorkspaces;
        juce::String windowPlacement;
        int trackSidebarWidth = defaultTrackSidebarWidth;
        bool fullScreen = false;
    };

    static constexpr int recentLimit = 10;
    static juce::File defaultFile();
    explicit AppPreferences(juce::File path);
    State read() const;
    bool saveSettings(const Settings&);
    bool saveOutputVolume(int percent);
    bool saveTunerVisualization(int mode);
    bool saveMasterVisualization(int mode, bool visible);
    bool saveAnalyzerOverview(bool visible);
    bool saveDisplayOption(bool Settings::* option, bool visible);
    bool saveLooperTransport(const LooperTransport&);
    bool rememberProject(const juce::File& project, std::optional<State::ProjectPanels> panels = {},
                         std::optional<ProjectView> workspace = {});
    bool saveWindowPlacement(juce::String placement, bool fullScreen);
    bool saveTrackSidebarWidth(int width);

private:
    bool change(const std::function<bool(State&)>&);
    juce::File file;
    juce::InterProcessLock writeLock;
};

int runPreferencesTest();
