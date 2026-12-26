#pragma once

#include "TrackFolder.h"
#include <juce_core/juce_core.h>
#include <array>
#include <map>
#include <optional>
#include <vector>

struct ClickSettings
{
    static constexpr std::array sounds {"Beep", "Woodblock", "Tick"};
    int sound = 0, volume = 100;
    bool separateOutput = false;
    bool operator==(const ClickSettings&) const = default;
};

struct NamedEditingView;

struct AnalysisPanelLayout
{
    static constexpr int defaultPanels = 1 << 3;
    static constexpr int maximumMask = (1 << 16) - 1;
    static constexpr int defaultHeight = 148, minimumHeight = 104, maximumHeight = 320;
    std::vector<std::pair<juce::String, int>> tracks;
    std::vector<juce::String> pausedTracks;
    bool masterPaused = false;
    std::vector<std::pair<juce::String, int>> trackHeights;
    std::vector<std::pair<juce::String, juce::String>> references;
    int master = defaultPanels;
    int masterHeight = defaultHeight;
    bool operator==(const AnalysisPanelLayout&) const = default;
};

struct ProjectView
{
    std::vector<int> trackHeights, selectedClips;
    int masterHeight = 0, expandedHeight = 0, scrollY = 0;
    int selectedTrack = -1, selectedClip = -1;
    double zoom = 100, scrollTime = 0, playhead = 0;
    bool loop = false, punch = false, showMixer = false;
    bool showDeviceDock = false;
    bool showMuse = false, museGuitar = false, museSourceNotes = false;
    bool museFullChords = false, museChordShapes = true, museWheel = false;
    int museGuitarPosition = 0, museScaleMode = 0, museTuning = 0;
    int museLabels = 0;
    juce::String museTrack;
    bool museIdeas = false, museEasyShapes = false, museFollowChords = true, museArpeggio = false;
    int musePhraseScope = 0, museMood = 0;
    juce::var museSketch;
    bool showChords = false, showMasterEq = false, showMasterSpectrum = false, showAssistant = false;
    bool showProjectHistory = false, showOverrides = false, showArrangementNavigator = false;
    bool usesCompactTrackLayout = false;
    bool snap = false, follow = true, click = false, countIn = true, masterSelected = false;
    bool relativeClipSnap = false, zeroCrossingSnap = false, autoCrossfade = false;
    bool suspendClipGroups = false;
    int nudgeAmount = 2;
    int snapDivision = 0, countInBars = 1, ripple = 0, mixerScrollX = -1;
    ClickSettings clickSettings;
    int pianoHeight = 0, pianoDivision = 16, pianoScroll = -1;
    std::optional<bool> pianoDrumGrid;
    juce::String pianoTrack, pianoClip, selectedMidi, masterBefore;
    std::vector<juce::String> selectedMidiClips;
    juce::String milestoneBase;
    std::vector<std::pair<juce::String, int>> automationRows;
    std::map<juce::Uuid, juce::StringArray> inlineLaneOrders;
    bool reverseMasterAutomation = false;
    std::vector<juce::String> hiddenTakes, hiddenTracks;
    std::vector<TrackFolder> trackFolders;
    std::vector<juce::String> compactMixerTracks, mixerTrackEqualizers;
    std::vector<juce::String> trackAnalysis, pinnedTracks;
    AnalysisPanelLayout analysisPanels;
    bool showMasterAnalysis = false;
    bool compactMixerMaster = false;
    std::vector<NamedEditingView> editingViews;
    bool operator==(const ProjectView&) const;
};

struct NamedEditingView
{
    static constexpr int limit = 8;
    juce::String name;
    ProjectView layout;
    std::vector<juce::String> trackOrder, rangeTracks;
    double rangeStart = 0, rangeEnd = 0;
    bool operator==(const NamedEditingView&) const = default;
};

inline bool ProjectView::operator==(const ProjectView&) const = default;

juce::var encodeProjectView(const ProjectView&);
ProjectView decodeProjectView(const juce::var&);
