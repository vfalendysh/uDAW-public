#pragma once

#include "../Session.h"
#include "../PlayheadStyle.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace studio::app
{
class Timeline final : public juce::Component, public juce::TooltipClient
{
public:
    static constexpr double minimumPixelsPerSecond = 6.25, maximumPixelsPerSecond = 1600.0;

    enum class AudioTrimTool { select, slip, roll, stretch, crossfade, gain };

    explicit Timeline(Session& model);

    double playheadPosition = 0;
    PlayheadAppearance playheadAppearance;

    bool setRecordingPreviews(const Session::RecordingPreviews& next);
    void fit(int width, int height, double masterDuration);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;

    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseEnter(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    juce::String tooltipAt(juce::Point<int> point) const;
    juce::String audioPath(const Clip& clip) const;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    bool cancelNewTrackClipDrop();
    juce::Rectangle<int> newTrackDropBounds() const;

    void toggleClipMute(int index, bool group = false);
    void toggleMidiMute(MidiClip clip);

    void select(int index, int track = -1);
    void selectMany(const std::vector<int>& indices, int track);
    void selectMidi(const juce::Uuid& id, int track);
    void selectMidiMany(std::vector<juce::Uuid> ids, int track);
    void selectClipSets(const std::vector<int>& indices, std::vector<juce::Uuid> ids, int track);
    std::vector<int> selection() const;
    const std::vector<juce::Uuid>& midiSelection() const;
    bool hasMixedSelection() const;
    void selectTrackClips();
    bool canSelectAllClips() const;
    void selectAllClips();
    bool isMidiClipSelected(const juce::Uuid& id) const;

    bool hasEditRange() const;
    void clearEditRange();
    bool hasMultipleTracksSelected() const;
    bool isTrackSelected(int index) const;
    bool isMidiTrack(int index) const;
    std::vector<juce::Uuid> trackSelection() const;
    void selectTracks(const std::vector<juce::Uuid>& ids);

    bool trackHidden(int track) const;
    bool trackHiddenIndividually(int track) const;
    const TrackFolder* folderAt(int track) const;
    struct FolderPlacement { size_t index; int y, height; std::vector<int> members; };
    const std::vector<FolderPlacement>& folderLayout() const;
    const std::vector<TrackFolder>& folders() const;
    bool canCreateFolder() const;
    void updateFolders(std::vector<TrackFolder> folders);
    bool hasHiddenTracks() const;
    void hideTracks(const std::vector<juce::Uuid>& tracks);
    void showTrack(const juce::Uuid& id);
    void showAllTracks();

    void extendTrackSelection(int index, bool range);

    void syncRows(const Arrangement& project);
    void restoreRows(const Arrangement& project, const ProjectView& view);
    bool isExpanded(int track) const;
    bool setRowHeight(int track, int requested);
    bool setRowHeights(std::span<const int> requested);
    void setSmallTrackIcons(bool enabled);
    int trackCount() const;
    const juce::Uuid& trackId(int track) const;

    void setMasterRow(juce::Uuid before, int height);
    int masterRowTop() const;
    juce::Uuid masterRowAnchor() const;

    void setAnalysisRows(std::set<juce::Uuid> rows);
    const std::set<juce::Uuid>& shownAnalysis() const;
    int analysisHeight(const juce::Uuid& id) const;
    void setAnalysisHeight(const juce::Uuid& id, int height);
    void restoreAnalysisHeights(std::map<juce::Uuid, int> heights);
    juce::Rectangle<int> analysisBounds(int track) const;
    juce::Rectangle<int> trackFamilyBounds(int row) const;

    struct LaneOrderRow
    {
        int track, top, bottom;
        juce::Uuid id;
    };

    std::vector<LaneOrderRow> laneOrderRows(int source) const;
    std::optional<juce::Uuid> masterMoveAnchor(int direction) const;
    int trackTop(int track) const;
    int trackHeight(int track) const;
    int targetTrackHeight(int track) const;
    int nextViewHeight(int track) const;
    bool showAnimatedHeights(std::map<juce::Uuid, int> overrides);

    bool setNotationTracks(std::set<juce::Uuid> tabs, std::set<juce::Uuid> scores);
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> inlineLanes(int row) const;
    bool moveInlineLane(int row, const juce::String& source, const juce::String& target, bool after);
    const std::map<juce::Uuid, juce::StringArray>& inlineOrders() const { return laneOrders; }
    void setInlineOrders(std::map<juce::Uuid, juce::StringArray> orders);
    juce::Rectangle<int> musicScoreBounds(int track) const;
    juce::Rectangle<int> guitarTabBounds(int track) const;
    bool setPianoRollTrack(std::optional<juce::Uuid> track);
    juce::Rectangle<int> autoScoreBounds(int track) const;
    int pianoRollTop(int track) const;
    bool setPianoRollHeight(int height);
    int pianoRollHeight() const;
    void saveExtraRows(ProjectView& view) const;
    int pianoRollRow() const;

    void toggleTakes(int track);
    int takeLaneCount(int track) const;
    const std::set<int>& visibleTakeLanes(int track) const;
    bool showsTakes(int track) const;
    juce::Rectangle<int> takeLaneBounds(int track, int lane) const;
    void revealTakes(int track);

    // Pinned and inline Master use the same envelope renderer and gestures as track lanes.
    class MasterAutomationPlot final : public juce::Component
    {
    public:
        MasterAutomationPlot(Timeline& owner, AutomationParameter lane) : timeline(owner), parameter(lane) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        std::function<void()> selectMaster;
        int scrollX = 0;
    private:
        void refreshPoints();
        Timeline& timeline;
        AutomationParameter parameter;
    };
    std::array<int, 2> masterLaneHeights() const;
    std::array<int, 2> shownMasterLanes {};
    AutomationLaneMask automationVisibility(int track) const;
    std::span<const AutomationLaneMask> automationVisibility() const;
    AutomationLaneMask existingAutomationLanes(int track) const;
    bool automationEditable(int track, AutomationParameter parameter) const;
    bool hasExpandedAutomationLanes() const;
    bool showsAutomation(int track, AutomationParameter parameter) const;
    juce::Rectangle<int> automationBounds(int track, AutomationParameter parameter) const;
    juce::Rectangle<int> pluginLaneBounds(int track, int insert, const juce::String& parameter,
                                           const juce::Uuid& slot = juce::Uuid::null()) const;

    void paintCollapsedFolder(juce::Graphics& g, const Arrangement& project, const FolderPlacement& folder,
                              juce::Rectangle<int> bounds) const;

    bool hasPluginLanes(int track) const;
    int trackAt(int y) const;

    std::function<void(juce::Graphics&, int, juce::Rectangle<int>, TempoMap, double)> paintGuitarTab, paintMusicScore;
    std::function<void()> onSelectionChange, onLayoutChange, onEdited;
    std::function<void(juce::Point<int>)> onClipMenu, onClipOverrides;
    std::function<bool()> canDragToSampler, canDragToClipLauncher;
    struct LauncherDrag
    {
        std::variant<int, juce::Uuid> event;
        uint64_t revision;
    };
    std::optional<LauncherDrag> launcherDrag;
    bool launcherDragPending = false;
    SampleInstrument samplerDragSample;
    bool samplerDragPending = false;
    std::function<void(juce::Point<int>)> onRangeMenu;
    std::function<void(double)> onRangeMove;
    std::function<void(double)> onSeek;
    std::function<void()> onClipsMoved, onDropRejected;
    std::function<void(const Session::ClipTrackDrop&, uint64_t)> onNewTrackClipDrop;
    std::function<void(const juce::String&)> onNewTrackClipDropRejected;
    std::function<void(int, TimeRange)> onTakeSwipe;
    std::function<void(CompSource, double)> onCompSource;
    std::function<void(const juce::Uuid&, TimeRange)> onMidiTakeSwipe;
    std::function<void(int, Clip, TimeRange, uint64_t)> onStretchEdge;
    std::function<void(const juce::String&)> onTrimMessage;
    std::function<void(int)> onCycleView;
    std::function<void(int)> onTrackMenu;
    std::function<void(int, std::optional<juce::Uuid>, double)> onPianoRoll, onMidiMenu;
    std::function<void(int)> onWaveformEditor;
    std::function<void(const juce::Uuid&, AutomationParameter, std::optional<double>)> onAutomationMenu;
    std::function<void(const PluginLaneKey&, std::optional<double>)> onPluginAutomationMenu;

    std::optional<juce::Uuid> selectedMidi;
    int selected = -1, selectedTrack = -1;
    int expandedHeight;
    double pixelsPerSecond = 100;
    std::optional<int> snapDivision;
    TempoMap timing() const { return tempo.map(); }
    double snapTime(double time) const;
    double snapClipMove(double from, double to) const;
    bool relativeClipSnap = false, zeroCrossingSnap = false;
    bool snapAudioCuts() const { return zeroCrossingSnap && snapDivision.has_value(); }
    void flashAudioCutCrossing(double time);
    bool gridOverTracks = true;
    RippleMode ripple = RippleMode::off;
    bool rangeTool = false;
    bool autoCrossfade = false, suspendClipGroups = false;
    AudioTrimTool trimTool = AudioTrimTool::select;
    TimeRange editRange;
    std::vector<juce::Uuid> rangeTracks;
    std::map<juce::Uuid, juce::File> projectAudioFiles;
    int xAt(double time) const;
    double timeAt(int x) const;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    std::function<void(int)> onZoom;

private:
    std::optional<int> findAlignment(const Arrangement& project, double start, double end,
                                     std::optional<juce::Uuid> movingMidi) const;

    static constexpr int guitarTabHeight = 175, musicScoreHeight = 124;
    static constexpr int takeHeight = 54;
    static constexpr int compactAutomationHeight = 50;

    bool notationAt(int track, juce::Point<int>) const;
    void layoutInlineLanes(int track);
    void completeClipDrop(const juce::MouseEvent& event);
    void applyClipDrop(ClipDropAction action, int target = -1, double adjustment = 0);

    struct ClipControls
    {
        juce::Rectangle<int> caption, mute, settings;
    };

    using MuteTarget = std::variant<std::monostate, int, juce::Uuid>;

    static ClipControls clipControls(juce::Rectangle<int> clip);
    static juce::Rectangle<int> compSourceBadge(const ClipControls& controls);
    void paintClipControls(juce::Graphics& g, juce::Rectangle<int> visible, const ClipControls& controls,
                           const juce::String& title, const MuteTarget& target, bool muted, bool enabled,
                           const std::optional<CompSource>& source) const;

    int clipAt(const std::vector<Clip>& clips, juce::Point<int> position) const;
    bool isMidiRow(int track) const;
    MuteTarget audioMuteAt(const std::vector<Clip>& clips, juce::Point<int> position) const;
    int audioSettingsAt(const std::vector<Clip>& clips, juce::Point<int> position) const;
    void updateClipSettingsHover(int clip);
    void pressMute(MuteTarget clip, uint64_t revision);
    void updateMuteHover(MuteTarget clip);

    int trackBottom(int row) const;
    int displayedPosition(int row) const;
    int shiftedTrack(int row, int shift) const;
    juce::Uuid masterAnchor() const;
    void resizeRows();
    bool applyRowHeight(const juce::Uuid& id, int height);

    void toggleClipAt(const Arrangement& project, juce::Point<int> point);
    void selectBox(const Arrangement& project, juce::Rectangle<int> box, bool add);
    void beginMixedDrag(const Arrangement& project, double anchor);
    void updateMixedDrag(double offset);

    juce::Rectangle<int> clipBounds(const Clip& clip) const;
    juce::Rectangle<int> midiBounds(const MidiClip& clip, int track, TempoMap timing) const;
    juce::Rectangle<int> mediaBounds(int track, int lane, double start, double end) const;
    juce::Rectangle<int> recordingBounds(int track, int pass, TimeRange range) const;
    void paintRecordingPreviews(juce::Graphics& g, juce::Rectangle<int> visible) const;
    const MidiClip* midiAt(const Arrangement& project, int track, juce::Point<int> point) const;
    const MidiClip* midiMuteAt(const Arrangement& project, int track, juce::Point<int> point) const;
    static void drawEditLock(juce::Graphics& g, juce::Rectangle<int> bounds);

    juce::Point<float> gainPosition(const Clip& clip, juce::Rectangle<int> bounds, AutomationPoint point) const;
    std::optional<size_t> gainPointAt(const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> at) const;
    void drawClipGain(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds, bool editing) const;
    void beginGainGesture(Clip clip, int index, uint64_t revision, juce::Rectangle<int> bounds, juce::Point<int> position);
    void updateGainGesture(juce::Point<int> position);

    void paintMidiClip(juce::Graphics& g, juce::Rectangle<int> visible, const MidiClip& clip,
                       const Track& track, int row, TempoMap timing, bool canMute) const;

    void paintMidiNotes(juce::Graphics& g, juce::Rectangle<int> visible, const MidiClip& clip,
                        juce::Rectangle<int> body, juce::Colour tint, TempoMap timing) const;

    juce::Rectangle<int> fadeHandle(const Clip& clip, juce::Rectangle<int> bounds, bool right) const;
    void drawFades(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> bounds, bool marked) const;
    double snappedTime(int x) const;
    void beginTrimGesture(const Arrangement& project, int index, juce::Rectangle<int> bounds, int x);
    void updateTrimGesture(double delta);

    int automationBottom(int track) const;
    std::optional<PluginLaneKey> pluginLaneAt(int track, juce::Point<int> position) const;
    std::optional<AutomationParameter> automationAt(int track, juce::Point<int> position) const;
    int automationY(int track, AutomationParameter parameter, float value) const;
    float automationValue(int track, AutomationParameter parameter, int y) const;
    void drawAutomation(juce::Graphics& g, int index, const Track& track, AutomationParameter parameter) const;
    template<class ValueToY>
    void drawAutomationCurve(juce::Graphics& g, juce::Rectangle<int> area, const Envelope& points, float baseline,
                             AutomationShape shape, juce::Colour ink, const ValueToY& y, bool compact,
                             std::optional<double> moving, AutomationParameter display) const;

    static float pluginLaneY(juce::Rectangle<int> area, float value);
    static float pluginLaneValue(juce::Rectangle<int> area, int y);
    static const PluginAutomation* pluginCurve(const PluginSlot& slot, const juce::String& parameter);
    void drawPluginLane(juce::Graphics& g, int index, const Track& track, int insert, const juce::String& parameter) const;
    void beginPluginPointEdit(const Arrangement& project, int row, const PluginLaneKey& key, const juce::MouseEvent& event);
    void drawAutomationValue(juce::Graphics& g, juce::Rectangle<int> area, juce::Point<int> point,
                             AutomationParameter parameter, float value) const;

    void handleAutomationDown(const juce::MouseEvent& event, int track, const Track& data, AutomationParameter parameter);
    void drawWaveform(juce::Graphics& g, const Clip& clip,
                      juce::Rectangle<int> bounds, juce::Rectangle<int> visible, TempoMap timing) const;

    enum class Drag { none, move, left, right, fadeIn, fadeOut };

    static bool isTrimDrag(Drag mode);
    Drag audioDragAt(const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> point) const;
    static Drag midiDragAt(juce::Rectangle<int> bounds, int x);

    struct TrimGesture
    {
        int index;
        uint64_t revision;
        Clip original;
        bool rightEdge;
        std::optional<std::pair<int, Clip>> neighbor;
        TimeRange stretched;
    };
    std::optional<TrimGesture> trimGesture;
    struct GainGesture { int index; uint64_t revision; Clip clip; size_t point; juce::Rectangle<int> bounds; };
    std::optional<GainGesture> gainGesture;
    struct AutomationDrag { int track; AutomationParameter parameter; double previous; bool edited; };
    Session& session;
    std::map<juce::Uuid, int> heights, animatedHeights;
    std::set<juce::Uuid> returningTrackViews;
    std::vector<juce::Uuid> rowIds;
    std::vector<bool> frozenTracks, midiTracks, visibleScores;
    std::vector<int> trackTops, displayedRows;
    int rowsHeight = 0, inlineMasterHeight = 0, inlineMasterTop = -1;
    bool smallTrackIcons = false;
    juce::Uuid masterBefore = juce::Uuid::null();
    std::vector<TrackFolder> trackFolders;
    std::vector<int> folderRows;
    std::vector<FolderPlacement> folderPlacements;
    std::set<int> selectedClips;
    std::set<juce::Uuid> selectedTrackRows;
    std::optional<juce::Uuid> trackSelectionAnchor;
    std::set<juce::Uuid> hiddenTakes;
    std::set<juce::Uuid> hiddenTrackIds;
    std::set<juce::Uuid> analysisRows;
    std::map<juce::Uuid, int> analysisHeights;
    std::map<int, std::set<int>> takeRows;
    Session::RecordingPreviews recordingPreviews;
    std::array<int, 64> recordingLanes {};
    Track masterAutomation;
    void dragAutomationPoint(const juce::MouseEvent&);
    std::map<juce::Uuid, AutomationLaneMask> legacyAutomationRows;
    std::vector<AutomationLaneMask> automationMasks, existingAutomationMasks;
    std::vector<std::array<AutomationLaneSettings, automationLaneCount>> automationLayouts;
    struct PluginLaneLayout
    {
        int insert;
        juce::String parameter;
        bool compact;
        juce::Uuid slot;
        int top = 0;
        int height() const
        {
            return compact ? compactAutomationHeight : AutomationLaneSettings::defaultHeight;
        }
    };
    std::vector<std::vector<PluginLaneLayout>> pluginLaneLayouts;
    struct InlineLayout
    {
        int score = -1, tabs = -1, roll = -1, autoScore = -1, bottom = 0;
        std::array<int, automationLaneCount> automation {};
        std::vector<std::pair<juce::String, juce::Rectangle<int>>> visible;
    };
    std::vector<InlineLayout> inlineLayouts;
    std::map<juce::Uuid, juce::StringArray> laneOrders;
    std::set<juce::Uuid> guitarTabTracks, musicScoreTracks;
    std::optional<juce::Uuid> pianoRollTrack;
    TempoDisplay tempo;
    int midiEditorHeight;
    struct NewTrackDropPreview
    {
        Session::ClipTrackDrop drop;
        std::vector<std::pair<int, TimeRange>> spans;
        std::vector<int> tracks;
        uint64_t revision = 0;
        juce::String error;
    };
    static constexpr int newTrackDropHeight = 44;
    std::optional<NewTrackDropPreview> newTrackDropPreview;
    bool updateNewTrackClipDrop(const juce::MouseEvent&);
    void completeNewTrackClipDrop();
    void paintNewTrackClipDrop(juce::Graphics&, const Arrangement&) const;
    std::vector<std::pair<int, Clip>> moveOriginals, movePreview;
    struct ClipMarquee { juce::Point<int> anchor; juce::Rectangle<int> bounds; bool add; uint64_t revision; };
    std::optional<ClipMarquee> clipMarquee;
    std::optional<double> mixedDragAnchor;
    uint64_t moveRevision = 0, moveGesture = 0;
    bool linkedTrim = false;
    std::optional<Clip> trimPreview;
    std::optional<MidiClip> midiDrag;
    std::vector<MidiClip> midiDragOriginals, midiPreview;
    struct VisibleClips
    {
        std::vector<int> audio;
        std::vector<juce::Uuid> midi;
    };
    bool collectVisibleClips(VisibleClips* result) const;
    void setMidiSelection(std::vector<juce::Uuid> ids);
    std::vector<juce::Uuid> selectedMidiClips;
    std::unordered_set<juce::Uuid> selectedMidiIds;
    uint64_t midiDragRevision = 0;
    Drag midiDragMode = Drag::move;
    std::optional<AutomationDrag> automationDrag;
    struct PluginPointDrag
    {
        int track;
        PluginLaneKey key;
        PluginAutomation curve;
        uint64_t revision;
        size_t point;
    };
    std::optional<PluginPointDrag> pluginPointDrag;
    Clip original;
    MuteTarget hoveredMute, pressedMute;
    uint64_t pressedMuteRevision = 0;
    struct ClipSettingsPress { int clip; uint64_t revision; };
    std::optional<ClipSettingsPress> pressedClipSettings;
    int hoveredClipSettings = -1;
    struct TakeSwipe { std::variant<int, juce::Uuid> clip; uint64_t revision; double anchor; TimeRange limits, range; juce::Rectangle<int> bounds; };
    std::optional<TakeSwipe> takeSwipe;
    std::optional<std::pair<int, double>> rangeAnchor;
    std::optional<double> rangeMovePreview;
    std::optional<int> alignmentGuide;
    std::optional<double> audioCutCrossing;
    uint64_t audioCutGuideRevision = 0;
    bool dragChanged = false;
    Drag drag = Drag::none;
};
}
