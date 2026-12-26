#pragma once

#include "../../Shared/Ui/AudioToolView.h"
#include "../AiChatView.h"
#include "../AiCommand.h"
#include "../AiQueue.h"
#include "../AnalysisLane.h"
#include "../AppPreferences.h"
#include "../AppSettingsView.h"
#include "../ArrangementNavigator.h"
#include "../AutoScoreLane.h"
#include "../AutomationLaneHeader.h"
#include "../ChordTrackView.h"
#include "../ClipProperties.h"
#include "../DawMenu.h"
#include "PlaybackDevices.h"
#include "TrackSidebarDivider.h"
#include "../EffectsRack.h"
#include "../ComputerKeyboard.h"
#include "../LayoutMotion.h"
#include "../MasterOutput.h"
#include "../MasterVisualizer.h"
#include "../MidiInputClock.h"
#include "../MidiSurface.h"
#include "../MixerView.h"
#include "../Muse.h"
#include "../OscControl.h"
#include "../OverrideTrackView.h"
#include "../PianoRoll.h"
#include "../PluginHost.h"
#include "../PluginLibraryView.h"
#include "../PluginPicker.h"
#include "../PluginSidechainView.h"
#include "../ProjectHistoryView.h"
#include "../ProjectLoadingView.h"
#include "../ExportViews.h"
#include "../RecordReadyView.h"
#include "../RecordingDevices.h"
#include "../RenderQueuePreset.h"
#include "../RhythmStyleChoice.h"
#include "../Session.h"
#include "../SoundLibrary.h"
#include "../TakeLaneHeader.h"
#include "../TakeManagerView.h"
#include "../Timeline/BarRuler.h"
#include "../Timeline/Timeline.h"
#include "../TimelineControls.h"
#include "../TrackFolderButton.h"
#include "../TrackPatchFiles.h"
#include "../TrackInputOptions.h"
#include "../TransportControls.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <deque>
#include <map>
#include <set>
#include <thread>
#include <tuple>
#include <variant>

namespace studio
{
class AudioPreviewPane;
class AutoLooperView;
class DrummerView;
class SoundLibraryView;
class TrackSettings;
struct LibraryHandoffOptions;
struct LibraryDestination;
class SoundToolView;
struct InitialSetupDraft;
struct NewProjectDraft;
struct ProjectSaveResult;
}

namespace projectExchange { enum class Format; }
namespace studio::stemSeparation { enum class Execution; }

namespace studio { class ClipLauncherView; }
namespace studio::guitartab { class Lane; }

namespace studio::app
{
class Editor final : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropContainer, private juce::Timer,
                     private juce::MidiInputCallback, private juce::ChangeListener
{
    class ArrangementOverlay final : public juce::Component
    {
    public:
        explicit ArrangementOverlay(Editor& editor) : owner(editor) { setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { owner.paintArrangementOverlay(g); }

    private:
        Editor& owner;
    };

    struct TrackClipboard
    {
        struct Row
        {
            int height = collapsedTrackHeight;
            std::bitset<PluginRuntime::maxSlots + 1> loaded;
        };
        Arrangement content;
        std::vector<Row> layout;
        bool empty() const { return content.tracks.empty(); }
    };

    using TakeLaneKey = std::pair<juce::Uuid, int>;
    struct TrackLaneDrop
    {
        int y;
        bool changesTrackOrder = false;
        std::optional<juce::Uuid> beforeTrack, beforeMaster, folder, beforeTopLevel;
    };
    struct TrackLaneDrag
    {
        juce::Uuid track;
        uint64_t revision;
        juce::Point<int> pointer;
        std::optional<TrackLaneDrop> drop;
        bool movingFolder = false;
        juce::Image preview;
    };

public:
    explicit Editor(const juce::File& preferencesFile, bool discoverBundledPlugins = false);
    ~Editor() override;

    // Layout.cpp
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void updateInlineDrag(juce::Point<int>);
    void paintInlineDrag(juce::Graphics&) const;
    void scrollInlineDrag();
    void paintArrangementOverlay(juce::Graphics& g);
    bool hasIndividualLaneFocus() const;
    bool isHeaderSelected(int index) const;
    void paintTrackSelection(juce::Graphics& g) const;
    void focusChildLane(juce::Component* header);
    void selectLaneAt(int y);
    void paintFolderLinks(juce::Graphics& g) const;
    void saveTrackSidebarWidth();

#if defined(UDAW_ENABLE_TESTS)
    bool testTrackSidebarResize();
#endif

    static constexpr int narrowTransportWidth = 1360;
    void resized() override;

    // Shortcuts.cpp
    bool keyPressed(const juce::KeyPress& key) override;
    bool showKeyboardMenu();
    int contextualEditCommand(int command);
    const shortcuts::Profile& keyBindings() const;
    juce::String shortcutTooltip(const char* label, int id) const;
    void updateShortcutTooltips();

    // FileDrop.cpp
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    struct LooperSaveState
    {
        std::pair<uint64_t, uint64_t> revision;
        int countIn = 0, passes = 1;
        bool operator==(const LooperSaveState&) const = default;
    };

    // Startup.cpp
    void requestQuit(std::optional<LooperSaveState> discardLooperRevision = {});

    // Commands.cpp
    void runCommand(int command);

    // CommandState.cpp
    bool enabledCommand(int command);
    bool checkedCommand(int command) const;

    // Startup.cpp
    std::vector<juce::File> recentProjects() const;
    const juce::File& currentProject() const;
    bool reportsUnavailableInput() const;
    std::function<void()> onToggleFullScreen;
    std::function<void()> onMenuChanged;
    void showFirstRunSetup(std::function<void()> finished);
    void restoreLastProject(bool skipPlugins = false, ProjectLoadingView* splash = nullptr, std::function<void()> ready = {});
    void offerStartupRecovery(bool openHub = false);
    void requestOpenProject(const juce::File& file, bool skipPlugins = false);

#if defined(UDAW_ENABLE_TESTS)
    void useColourScheme(AppPreferences::ColourScheme scheme);
    bool testSaveButton();
    bool testProjectLoading(const juce::File& startup, const juce::File& next);

    #if JUCE_WINDOWS
    bool testRepeatedProjectSwitch(const juce::File& first, const juce::File& second);
    #endif

    bool editMasterInsertForTest(const juce::String& name);
    bool testSaveAs();

    #if JUCE_WINDOWS
    bool testUnsavedAutoLooperQuit();
    #endif

    bool testQueuedTakeSave();
    bool testRecovery();
    bool testRelinkedRecovery(const juce::File& base);
    bool waitForProjectSaveTest();
    bool waitForRecoverySaveTest();
    bool testStartupRecoveryOffer();
    bool testPluginTimelineAutomation();
    bool testDeviceTouchWindow();
    bool testAutomationTargetStatus();
    bool testOutputControlDialog();
    bool testMonitorDialog();
    bool testHardwareInsertDialog();
    bool testPopupMenuAlignment();
    bool testCommandPalette();
    bool testSettingsDialog();
    bool testTrackInstrumentShortcuts();
    bool testMidiGeneratorMenu();
    bool testRecordReady();
    bool testColourSchemes();
    bool testArranger();
    bool testArrangerPedalboard();
    bool testArrangerTrackOrganization();
    bool testArrangerAutomationMixer(const Arrangement& project, juce::Time eventTime);
    bool testArrangerTrackHeaders();
    bool testMixerVisibility(bool visible) const;
    bool testMixerReferenceControls();
    bool testVcaGroups();
    bool testTransportDeck();
    bool testAnalyzerOverview();
    void feedVisualizerExample(int mode, bool feedAnalysis = false);
    bool captureVisualizerExample(const juce::File& folder, int mode, bool animate = true);
    bool testMasterEqualizerVisibility() const;
    bool closeTestNewProjectDialog();
    bool testWorkspaceSetup(const juce::File& testDirectory);
    int testTrackPatchBrowser(const juce::File& folder);
    bool testMuse();
    bool testGuitarHarmony();
    bool testAssistantNewProject(const juce::File& folder);
    bool testAssistantChat();

    #if JUCE_WINDOWS
    int testDialogPlacement(const juce::File& fixture);
    #endif

    bool testInitialSetupDialog();
    bool testNewProjectDialog();
    #if JUCE_WINDOWS
    bool testStartHub(const juce::File& expectedProject);
    #endif
    bool testDeviceDrag(const juce::File& folder);
    bool testDeviceDock(const juce::File& folder);
    bool testSmoothAnimation();
    bool testProjectHistory(const juce::File& file);
    bool testSongTimeBarSeeking();
    bool testRulerRangeResize();
    bool testWorkspaceRestore(const juce::File& file);
    bool testMidiSurface();
    bool testHostMacros();
    bool testHostModulation();
    bool testSelectedTrackImport();
    bool testExchangeReview(const juce::File& fixture);
    bool testComputerKeyboard();
    bool testInlineTakeLanes();
    bool testMidiEditor();
    bool testMidiTimingTransformWindow();
    bool testMidiProcessingSettings();
    bool testMidiScaleLockWindow();
    bool testDrumCycles();
    bool testSoundLibraryHandoff();
    bool testInlineOrder(int row);
    bool testAutoScoreLane();
    bool testGuitarTabLane(int row, int other, std::optional<juce::Uuid> midi, int audio);
    bool testChordBeatClick();
    bool testEqualizer();
    bool testEditingDialogLayouts();
    static bool testChannelSettingsLayout(juce::Component& form, bool hasInput, bool looper = false);
    bool testMovableMaster(const juce::File& file);
    bool testMasterSettings();
    bool testInternalRecordingWindow();
    bool testSelectedRenderWindow();
    bool testSidechainWindow();
    bool testInlineInserts(TrackInsertPanel& rack);
    bool testWaveformEditorWindow();
    bool testBatchSampleWindow();
    bool testReverseReverbWindow();
    bool testStemSeparationWindow();
    bool testNotePitchWindow();
    bool testClipPitchEnvelopeWindow();
    bool testNewTrackClipDropWindow();
    bool testZeroCrossingSnapWindow();
    bool testSamplerRootWindow();
    bool testClipLauncherWindow();
    bool testSamplerKeyboardWindow();
    bool testLauncherTransportWindow();
    bool testSamplerPadWindow();
    bool testLauncherCaptureWindow();
    bool testClipMute();
#endif

private:
    using EditorAction = std::function<void(Editor&)>;
    using FileAction = std::function<void(Editor&, const juce::File&)>;

    // Transport.cpp
    void chooseTimeSignature();
    void updateCountInMenu();
    void chooseCountIn();
    void updateSnap();
    static juce::String snapLabel(int note);
    void chooseSnap();

    // FileDrop.cpp
    static std::optional<double> attachmentPoint(const Arrangement& project, int selected, int command);
    void attachClip(int command);

    // Monitoring.cpp
    juce::String inputProblem(const juce::String& device, int channel, bool stereo = false) const;

    // Analysis.cpp
    void updateTrackSpectra(bool analyse);

    using AnalyzerMode = MasterVisualizer::Mode;

    struct AnalyzerJob
    {
        uint64_t revision = 0, plugins = 0;
        TimeRange passage;
        int modes = 0;
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::shared_ptr<const AnalyzerRender> result;
        juce::String error;
        bool running = false;
    };
    juce::Uuid mixerAnalyzerChannel() const;
    juce::String analysisTrackName(const juce::Uuid& id) const;
    std::optional<juce::Uuid> analyzerReference(const juce::Uuid& channel) const;
    void bindAnalyzer(MasterVisualizer& panel, std::optional<juce::Uuid> fixedChannel);
    void showAnalyzerReferences(const juce::Uuid& channel, juce::Component& anchor);
    void previewAnalyzer(const juce::Uuid& channel, std::optional<juce::Uuid> reference, TimeRange range, double frequency);
    void updateAnalyzerRender(const juce::Uuid& id, int modes, TimeRange passage, TimeRange visible,
                              uint64_t revision, uint64_t plugins, double time,
                              const std::shared_ptr<const std::vector<double>>& beats, std::span<MasterVisualizer* const> panels);
    void updateOfflineAnalyzers(const std::map<juce::Uuid, std::vector<MasterVisualizer*>>& panels,
                                juce::Rectangle<int> viewportArea);
    void updateAnalysisLanes(bool analyse);

    // Timer.cpp
    void timerCallback() override;

    // Transport.cpp
    void seekPlayhead(double value, bool follow = false);
    void refreshPlayhead(double position, int countIn);
    void updateSongTime(double position);
    void fitTimeline();
    void syncNavigatorPosition();
    void updateNavigator(const Arrangement& project);

    // PinnedTracks.cpp
    bool masterIsInline() const;
    int timelineAreaBottom() const;
    void togglePinnedTracks(const std::vector<juce::Uuid>& ids);
    void restorePinnedTracks(const ProjectView& view);
    void refreshPinnedTracks(const Arrangement& project);
    int pinnedTrackRowHeight() const;
    void layoutPinnedTracks(juce::Rectangle<int>& area);
    void paintPinnedTracks(juce::Graphics& g);

    // ControlState.cpp
    void syncMasterView();
    int effectsRackChannel() const;
    void setDeviceDockVisible(bool);
    void refreshDeviceDock();
    const Track& rackTrack(const Arrangement& project) const;
    void updateEffectsRack(const Arrangement& project);
    void updateControls();

    // Transport.cpp
    void followPlayhead(bool force = false);
    void jump(int bars);

    // TrackLayout.cpp
    void animateLayout(double time);
    void finishLayoutAnimation();
    bool resizeMaster(int height, bool animate = false);
    void toggleDisplayOption(bool AppPreferences::Settings::* option);
    enum class TrackHeightAction { smaller, larger, superCompact, compact, standard, expanded };
    void setAllTrackViewHeights(TrackHeightAction);
    void zoom(int direction);
    void cycleTrackView(int index);
    void setTrackViewHeight(int index, int height);
    void scrollTrackIntoView(int track);
    void scrollTimelineRowsIntoView(int y, int bottom);

    struct AnalysisRow
    {
        AnalysisLane plot;
        AnalysisLaneHeader header;
        int initialHeight = AnalysisPanelLayout::defaultHeight;
        bool resizeChanged = false;
    };

    // Analysis.cpp
    int analysisMask(const juce::Uuid& id) const;

    AnalysisRow& ensureAnalysisLane(const juce::Uuid& id);
    bool resizeAnalysis(const juce::Uuid& id, int requested);
    void toggleAnalysis(const juce::Uuid& id, bool remember = true);
    void restoreAnalysisLanes(const ProjectView& view);

    // TrackHeaders.cpp
    int trackHeaderIndent(int row) const;
    void layoutHeaders();
    int trackIndex(const juce::Uuid& id) const;

    // Automation.cpp
    bool automationLaneCommandEnabled(int command, int track) const;
    int automationTrack(const juce::Uuid& id) const;
    void layoutMasterAutomation();
    void runAutomationLaneCommand(int command);
    void confirmRemoveAutomation(const juce::Uuid& id, AutomationParameter parameter);
    void showPluginLane(const PluginLaneKey& key, const PluginTimelineLane& lane, uint64_t revision);
    void armPluginLaneTouch(const juce::Uuid& trackId);
    void revealTouchedPluginLane();
    const PluginSlot* findPluginLaneSlot(const Arrangement& project, const PluginLaneKey& key) const;
    void editPluginLaneCurve(const PluginLaneKey& key, const std::function<void(PluginAutomation&)>& change);
    void showPluginLaneMenu(const PluginLaneKey& key, std::optional<double> point = {});
    void syncPluginLaneHeaders(const Arrangement& project, bool taking);
    void syncAutomationHeaders(const Arrangement& project, bool taking);

    // TrackHeaders.cpp
    void syncHeaders(const Arrangement& project, bool taking);
    void selectTrack(int index);
    std::optional<Track> selectedTrackData() const;

    // ClipEdits.cpp
    bool clipEditingAllowed(bool position = false) const;
    void addEditLockMenu(DawMenu& menu, int first, EditLock selectedLock);
    std::optional<std::pair<int, int>> crossfadePair(const Arrangement& project) const;
    void applyCrossfade();
    void showBatchFades();

    // TakeManagement.cpp
    std::optional<Clip> selectedTake() const;
    std::optional<std::pair<int, int>> compTransitionPair(const Arrangement& project) const;
    void showCompTransition();
    void clearAudition();
    void auditionSelectedTake();
    void commitSelectedTake(bool useRange);
    void confirmFlattenComp();
    void commitTake(int index, TimeRange range);
    void auditionMidiTake(const MidiClip& clip);
    void commitMidiTake(const juce::Uuid& id, TimeRange range);
    static bool hasManagedTakes(const Arrangement& project, int row);
    static std::vector<ManagedTake> managedTakes(const Arrangement& project, int row);

    TimeRange takeComparisonRange(const juce::Uuid& track) const;

    struct InlineTakeTarget { ManagedTake take; TimeRange span; };
    std::optional<InlineTakeTarget> findInlineTake(const std::vector<ManagedTake>& takes, int lane, TimeRange phrase) const;
    bool setTakeStar(const ManagedTake& take);
    bool endInlineTakeAudition();
    void toggleInlineTakes(int row);

    enum class InlineTakeAction { audition, star, comp };
    void runInlineTakeAction(const TakeLaneKey& key, InlineTakeAction action);
    void syncTakeHeaders(const Arrangement& project, bool taking);
    void showTakePicker(std::optional<CompSource> source = {}, double length = 0);

    // TrackActions.cpp
    void toggleFreeze();
    void chooseTrackColour();

    // Ruler.cpp
    void finishTimeEdit(const juce::String& error);
    void saveReusableSection(TimeRange range);
    void pasteReusableSection();
    void editTimelineTime(Session::TimeEdit action);
    void changeRange(TimeRange range);
    void jumpToMarker(const TimelineMarker& marker);
    void editMarker(TimelineMarker marker, int index = -1);
    static std::vector<TempoChange>::const_iterator nextOverrideSection(const Arrangement& project, int number);
    static TempoChange overrideDraft(const Arrangement& project, int number);
    void changeLocalTiming(std::optional<double> bpm, std::optional<TimeSignature> meter);
    void splitOverrideSection(int number);
    void showOverrideMenu(int section, int target);
    void editOverrideSection(int number);
    void showRulerMenu(double time, int x);

    enum AutomationMenuCommand
    {
        automationPower = 1, automationLinear, automationStepped, automationSmooth,
        automationSize, automationRemovePoint, automationHide, automationRemoveLane
    };

    // Automation.cpp
    void showAutomationMenu(const juce::Uuid& id, AutomationParameter parameter, std::optional<double> point = {});
    void runAutomationMenuCommand(int command, const juce::Uuid& id, AutomationParameter parameter,
                                  std::optional<double> point, uint64_t revision);
    static constexpr int pasteTrackAtEndItem = 4108;

    // TrackMenu.cpp
    void addProjectTrackActions(DawMenu& menu, bool background, bool fromMixer);
    void addGlobalTrackActions(UiMenu& menu);
    bool runGlobalTrackMenuCommand(int command);
    void showAnalysisMenu(const juce::Uuid& id);
    void showVcaGroups(const juce::Uuid&);
    void showTrackMenu(int index, bool fromMixer = false);

    // ClipMenu.cpp
    void showClipMenu(juce::Point<int> pointer);

    // ClipEdits.cpp
    void showClipTiming();
    void healSplit();
    void editClipSync(int command);
    void nudgeClips(int direction);
    void showClipOverrides(juce::Point<int> pointer);
    void repeatAudioClip();
    void showAudioStretch();

    using AudioEdit = std::function<juce::String(Clip&, int64_t)>;
    using AudioBatchEdit = std::function<juce::String(std::vector<std::pair<int, Clip>>&, int64_t)>;
    void promptText(const char* title, const char* label, juce::String initial, int limit,
                    const char* allowed, std::function<void(juce::String)> callback);
    void launchRecordingEdit(const char* title, std::unique_ptr<juce::Component> form);
    void renameAudioRegion();
    void showAudioLoop();
    void disableAudioLoop();
    void setLoopTempo(double beats);
    void showNormalizeClipPeak();
    void showLoopTempo();

    // ClipProcessing.cpp
    void showAudioTranspose();
    static std::optional<int> parseInteger(juce::String value, int minimum, int maximum);
    void showPitchCorrection();
    void showPitchDetail();
    void showWarpMarkers();
    void showSliceTransients();

    // AudioRepair.cpp
    std::optional<std::pair<int, TimeRange>> waveformRepairTarget(const Arrangement& project) const;
    void repairWaveform();
    std::optional<std::pair<int, TimeRange>> spectralRepairTarget(const Arrangement& project) const;
    std::optional<int> recordingToolTarget(const Arrangement& project, bool editing) const;

    // ClipProcessing.cpp
    void auditionClipEdit(juce::Component::SafePointer<SoundToolView> view, const std::shared_ptr<uint64_t>& owner,
                          Clip clip, uint64_t revision, AudioEdit render, std::optional<Clip> guide = {});
    void showClipProcessHistory();
    void showNotePitch();
    void showTakeAlignment();
    void showPerformanceTempo();

    // GuitarTabs.cpp
    bool musicScoreVisible(int row) const;
    void toggleMusicScore(int row);
    void toggleNotation(int row, bool score);
    bool guitarTabsVisible(int row) const;
    void toggleGuitarTabs(int row);
    void syncGuitarTabs(const Arrangement&);
    void layoutGuitarTabs();
    void connectGuitarTabs();

    // AudioConversion.cpp
    void syncAutoScoreHeaders(const Arrangement& project, bool taking);
    void generateAutoScore(int row);
    void showStemSeparation();
    void presentStemWindow();
    void showAudioToMidi(std::optional<int> audioTrack = {});

    // AudioRepair.cpp
    void showRecordingCleanup();
    static bool canRestoreSpectralSource(const Clip& clip);
    void restoreSpectralSource();
    void showSpectralRepair();
    void showRemoveSilence();

    // WaveformEditor.cpp
    void showWaveformEditor(int index);
    void showClipPitchEnvelope(Clip opening, int index, uint64_t revision);
    void presentWaveformEditor(Clip clip, int index, uint64_t revision, TimeRange timeRange, int64_t openingBytes);
    void showSelectionEffects();
    void showReverseReverb();

    // Quantize.cpp
    void showAudioQuantize(bool groove, std::optional<MidiClip> midi = {});
    void showLinkedTracks();
    void showLinkedQuantize();
    static int64_t grooveCell(TempoMap timing, double at, int division);
    static std::map<int64_t, double> grooveReference(const Arrangement& project, int index, int division);
    static juce::String quantizeAudioClip(Clip& clip, TempoMap timing, int division, double amount,
                                         const std::optional<std::map<int64_t, double>>& reference, int64_t budget);
    static std::vector<WarpPoint> quantizeWarp(const Clip& clip, TempoMap timing, int division, double amount,
                                               const std::optional<std::map<int64_t, double>>& reference);
    void matchMidiGroove(Arrangement project, MidiClip clip, int referenceTrack, int division, double amount);

    // AudioRendering.cpp
    void previewReverse();
    void combineAudioClips(Session::ClipSequence sequence);
    void unpackCompoundClip();
    void startAudioStretch(int index, Clip clip, double duration, uint64_t revision);
    void renderAudioEdit(const char* status, AudioEdit render);
    std::vector<std::pair<int, Clip>> audioSelection(const Arrangement& project) const;
    void startClipRender(std::vector<std::pair<int, Clip>> edits, uint64_t revision, const char* status, AudioEdit render);
    void startAudioEditBatch(std::vector<std::pair<int, Clip>> edits, uint64_t revision, const char* status, AudioBatchEdit render);

    // TrackActions.cpp
    RecordingInput newAudioTrackInput();
    void addTrack(bool midi = false, bool group = false, bool drums = false);
    void addSynthTrack();
    void addSequencerTrack(const juce::PluginDescription& description, TrackBadge badge,
                           const char* clipName, int gateNote, int bars,
                           std::optional<double> at = {}, const juce::String& name = {});
    void removeSelectedTrack();
    void removeTrackById(const juce::Uuid& id);

    // TrackDrag.cpp
    void setMasterLanePosition(const juce::Uuid& before);
    void moveSelectedTrack(int direction);
    void dropClipsOnNewTracks(const Session::ClipTrackDrop&, uint64_t expectedRevision);
    void selectProjectTracks(bool instrumentsOnly);
    void updateTrackMarquee();
    void scrollTrackMarquee();
    juce::Rectangle<int> laneDropArea() const;
    std::optional<TrackLaneDrop> trackLaneDrop(const TrackLaneDrag& drag) const;
    void dragTrackLane(int index, const juce::MouseEvent& event, bool finished);
    void dragFolderLane(const juce::Uuid& folder, const juce::MouseEvent& event, bool finished);
    void updateTrackLaneDrag(juce::Point<int> pointer, bool finished);
    void moveTopLevelLane(const juce::Uuid& id, bool folder, const juce::Uuid& before);
    void scrollTrackLaneDrag();
    void paintTrackLaneDrag(juce::Graphics& g) const;

    // TrackActions.cpp
    void chooseTrackMoveDestination();
    void renameSelectedTrack();

    // TrackFolders.cpp
    bool folderHasTracks(const TrackFolder& folder) const;
    void applyTrackFolders(std::vector<TrackFolder> folders);
    bool moveTrackToFolder(const juce::Uuid& track, std::optional<juce::Uuid> destination,
                           const juce::String& newFolderName = {});
    bool addEmptyTrackFolder(const juce::String& name);
    void createTrackFolder(std::optional<juce::Uuid> track = std::nullopt);
    void showLinkedComps();
    void showTrackAlternatives(int requestedRow = -1, bool fromTakeBadge = false);
    void toggleTrackFolder(const juce::Uuid& id);
    void removeTrackFolder(const juce::Uuid& id);
    void showTrackFolderMenu(const juce::Uuid& id);

    // ClipSelection.cpp
    void groupClips(bool joining);
    void editClip(bool splitting);
    void removeClip();
    void showTrackRangeMenu(juce::Point<int> pointer);
    void applyTrackRange(Session::RangeEdit action, std::optional<double> destination = {});
    std::vector<MidiClip> midiSelection(const Arrangement& project) const;
    static std::pair<Session::RangeClipboard, int> midiRangeClipboard(const Arrangement& project, std::vector<MidiClip> clips);
    void editMidiGroup(bool splitting);
    void copyClipProperties();
    void pasteClipProperties();
    void copyClip();
    bool mixedSelectionEditable(bool position) const;
    bool applyMixedSelection(const Arrangement& project, const std::vector<std::pair<int, Clip>>& audio,
                              const std::vector<MidiClip>& midi, Session::MixedClipEdit action);
    void editMixedSelection(Session::MixedClipEdit action, double delta = 0.0);
    void copyMixedSelection(bool duplicate, bool cut = false);
    void cutClipSelection();
    void showMixedClipMenu(juce::Point<int> pointer);

    // TrackClipboard.cpp
    TrackClipboard captureTrackClipboard(const Arrangement& project, const std::vector<juce::Uuid>& selected);
    void storeTrackClipboard(TrackClipboard captured);
    bool copyTracksToClipboard(const std::vector<juce::Uuid>& selected, bool cut);
    void copyTrackSelection(bool cut);
    juce::String pasteTrackClipboard(const TrackClipboard& clipboardTracks, std::optional<juce::Uuid> before,
                                     bool& unloaded);

    enum class TrackPastePosition { beforeSelection, afterSelection, end };
    void pasteTrackSelection(TrackPastePosition position);
    void duplicateTrack(bool settingsOnly, std::optional<TimeRange> comp = {});
    void selectInsertedTracks(const std::vector<juce::Uuid>& ids, const std::vector<int>& heights);
    void splitStereoTrack(bool keepSource);
    juce::String pasteLabel() const;
    void paste();
    void stepHistory(bool redoEdit);
    void applyHistoryChange(const std::function<bool()>& change);

    // Inserts.cpp
    void configureInlineInserts(TrackHeader& header, int index);
    juce::var startDeviceDrag(const juce::Uuid& track, const juce::Uuid& slot) const;
    juce::String checkDeviceDrop(const Arrangement&, const DeviceDrag&, const DeviceDrop&) const;
    juce::String receiveDeviceDrop(const DeviceDrag&, const DeviceDrop&, bool commit);
    void applyDeviceDrop(const DeviceDrag&, const DeviceDrop&);
    void editTrackInsert(int index, int row, InsertAction action);
    bool canChangeTrackInstrument(const Track& track) const;
    void chooseTrackInstrument(int index);
    void editTrackInstrument(int index);
    std::shared_ptr<bool> analogPresetsOpen(const juce::Uuid& id);
    void editChannelPlugin(const Track& opening, const PluginSlot& slot);
    void chooseTrackInsert(int index, juce::Component& anchor);
    bool applyTrackInserts(int index, const Track& track, uint64_t revision, int selection, int previousLatency);

    // TrackSettings.cpp
    static PluginSidechainView::Sources pluginKeySources(const Arrangement& project, const juce::Uuid& destination);
    void showTrackSettings(int index);

    TrackInputOptions audioInputOptions(const Track& track, int rate, bool includeLoopback = true);

    // ControlSurfaces.cpp
    void handleIncomingMidiMessage(juce::MidiInput* input, const juce::MidiMessage& message) override;
    juce::String midiInputProblem(const Track& track) const;
    juce::String assignedInputProblem(const Track& track) const;
    juce::String recordingProblem(const Arrangement& project) const;
    bool usesComputerMidi(const std::vector<Track>&, const Track&) const;
    void updateComputerKeyboard(const Arrangement&);
    void toggleVirtualKeyboard();
    void updateMidiRouting(const Arrangement& project);
    void configureMidiSurface();
    void refreshSurfaceOutput();
    void learnSurfaceInput(const juce::String& input);
    void showMidiSurface();
    int surfaceTrack(const SurfaceBinding& binding, const Arrangement& project) const;
    static int lastSurfaceBank(const Arrangement& project);
    void processOscControl();
    void processSurfaceEvents();
    bool processSurfaceSignal(const SurfaceSignal& signal);
    void updateSurfaceFeedback();

    // PianoRoll.cpp
    std::optional<MidiClip> findMidiClip(const std::optional<juce::Uuid>& id) const;

#if defined(UDAW_ENABLE_TESTS)
public:
    bool testTrackInsertAheadOfAutomation();

private:
#endif

    void midiEdited();

    struct DrummerJob
    {
        Arrangement backing;
        juce::Uuid track;
        DrummerOptions options;
        double rate = 48000;
        uint64_t revision = 0;
        std::vector<MidiClip> clips;
        std::atomic<bool> cancelled {false}, ready {false};
        bool failed = false;
    };

    struct DrummerSongAudition
    {
        std::shared_ptr<std::atomic<bool>> cancelled;
        std::shared_ptr<const std::vector<Drummer::BarEnergy>> energy;
        uint64_t revision = 0;
        int first = 0, bars = 0;
        double rate = 0;
        float gain = 1;
        bool active = false, wasPlaying = false, startWhenReady = false;
    };

    // Inserts.cpp
    void launchBounce(std::unique_ptr<InstrumentBounce> job, const char* status);
    void startBounce(bool muteSource);
    void showMergeTracks();
    void bounceRange(bool processed);
    juce::String startSelectedRender(TimeRange, const std::vector<juce::Uuid>&, const SelectedRenderOptions&,
                                    const juce::File& output = {});
    void finishBounce();

    // Drummer.cpp
    void bindDrummerSongPreview(DrummerView& view, const juce::Uuid& track);
    bool playDrummerWithSong(DrummerView& view, const juce::Uuid& track, const DrummerOptions& options, float gain,
                             const std::shared_ptr<DrummerSongAudition>& audition);
    void previewDrummer(DrummerView& view, const juce::Uuid& track, DrummerOptions options);
    static RhythmTracks backingRhythmTracks(const Arrangement& project, const juce::Uuid& destination);

    // MidiGenerators.cpp
    void showMidiGenerator(bool bass, std::optional<MidiClip> region = {});
    void showInstrumentAutomation();
    void showMidiRandomizer();
    void showMidiCleanup();
    void showAutoPiano(std::optional<MidiClip> region = {});

    // Drummer.cpp
    void startDrummer(const juce::Uuid& track, DrummerOptions options);
    void finishDrummer();

    // PianoRoll.cpp
    void closePianoRoll();
    static double midiNoteResizeLimit(const Arrangement& project, const MidiClip& clip);
    void syncPianoRoll(const Arrangement& project, bool taking);
    void openPianoRoll(int track, const std::optional<juce::Uuid>& id, double time);
    void openDrumEditor(int track);
    void toggleTrackPianoRoll(int track);
    void showInlineMidiEditor(int track, const juce::Uuid& owner, std::optional<juce::Uuid> clip);

    // MidiEditing.cpp
    void showMidiMenu(int track, const std::optional<juce::Uuid>& id, double time);
    void editMidiRegion(MidiClip clip, bool transpose);
    void splitMidi(const MidiClip& clip);
    void duplicateMidi(MidiClip clip);
    void showNoteTransform(const juce::Uuid& id, const std::set<int>& notes, double grid);
    void showMidiEventList(const juce::Uuid& id);
    void importMidiFile(const juce::File& file);
    void exportSelectedTrackMidi();
    void chooseMidiFile(bool exportFile, std::optional<juce::Uuid> clip = {}, std::optional<juce::Uuid> track = {}, TimeRange range = {});

    // MidiGenerators.cpp
    void showChordDetection();
    void chooseChord(double beat, bool popup);
    void editChord(ChordEvent chord);

    // Mixer.cpp
    void setEqualizer(const std::optional<juce::Uuid>& id, const GraphicEq& eq, bool undoable);
    void showMixerEqualizer(int index);
    void showEqualizer(int index);

    // Assistant.cpp
    ai::Selection assistantSelection(const Arrangement& project) const;
    void showAssistant();
    void setAssistantVisible(bool open);
    void setAssistantFloating(bool floating);
    juce::Component* visibleSidePanel();

    // ProjectHistory.cpp
    void refreshProjectHistory();
    void refreshEditHistory();
    void setProjectHistoryVisible(bool open);
    void showProjectHistory();
    void showSaveMilestone();
    bool saveNamedMilestone(const juce::String& name, const juce::String& note);
    void restoreMilestone(const ProjectMilestone& milestone);
    void finishHistoryCopy(const juce::File& file, const juce::String& error);
    void saveEditCopy(int row, uint64_t revision, uint64_t settings);
    void saveMilestoneCopy(const ProjectMilestone& milestone);

    // Assistant.cpp
    void updateAssistant(const Arrangement& project, bool taking);
    void refineMix();
    void cancelMixAnalysis();
    bool checkMixRevision(uint64_t id, uint64_t revision);
    bool requestAssistantEdit(const juce::String& command, bool arrange = false);
    void startNextAssistantEdit();
    void presentAssistantPlan(ai::Plan plan);

    // AssistantActions.cpp
    juce::String applyAssistantEditorAction(ai::EditorAction& edit, uint64_t clipboardRevision, bool& changed);
    void applyAssistantEdit(const juce::File& projectsFolder = {});
    void createAssistantProject(const juce::String& name, const juce::File& folder);

    // Assistant.cpp
    void recordAssistantTurn(uint64_t id, const juce::String& request, const juce::String& response,
                             ai::ConversationOutcome outcome);
    void finishAssistantTurn(const juce::String& message, ai::ConversationOutcome outcome = ai::ConversationOutcome::replied);
    void saveAssistantHistory();
    void resetAssistant(bool keepHistory = false);

    // Muse.cpp
    void setMuseVisible(bool visible, bool animate = false);

    TimeRange musePhrase(const Arrangement& project, bool audition) const;
    void analyseMuse();
    void auditionMuse(const MuseSketch& steps, bool arpeggio, bool includePhrase);
    void stopMuseAudition();
    void updateMusePlayback(double time);
    void writeMuseSketch(const MuseSketch& steps, double beat, bool asMidi, bool arpeggio);
    void restoreMuse(const Arrangement& project, const ProjectView& view);

    // Mixer.cpp
    void showMixer();
    void showReferenceComparison();
    void showLevelMeters();

#if defined(UDAW_ENABLE_TESTS)
    bool testSignalPath();
#endif

    // Routing.cpp
    void updateSignalPath();
    std::array<juce::String, CueSend::pairCount> cueOutputPairs(bool advanced) const;
    void showRecordReady();
    void applyRecordReady(RecordReadyView& view, RecordReadyView::Choice choice, bool start);
    void showOutputControl();
    void showCueMixes();
    void showHardwareInsert();
    void showRoutingMatrix();
    void showSignalPath(std::optional<juce::Uuid> focus = {});

    // EditingViews.cpp
    void rememberProjectPanels();

    NamedEditingView captureEditingView(juce::String name) const;
    bool recallEditingView(size_t index);
    void showEditingViews();

    // Mixer.cpp
    void setMixerVisible(bool visible, bool animate = false);
    void setMixerComponentsVisible(bool visible);
    int referenceMonitorIndex(const Track& master) const;
    void selectMixerReference(std::optional<bool> listenToReference = std::nullopt);
    void updateMixerReference();
    void updateMixer(const Arrangement& project, bool taking);
    bool recordGain(int index, float gain, bool first);
    void adjustChannelFader(int index, MixSettings::Fader, float value, bool first);
    void syncConsoleFaders(int index, const MixSettings&);
    void selectMixerChannel(int index);

    // Monitoring.cpp
    void stopMonitoring();
    juce::String openCapture(const Arrangement& project, const std::set<int>& tracks, std::vector<RecordRoute>& routes);

    // AutoLooper.cpp
    AutoLooperView& autoLooper() const;
    void releaseAutoLooperInput();
    bool configureAutoLooperInput();

    struct FinishedTake;
    void showRecoveredAudio(const Session::RecordingReport& report);
    void applyFinishedLooperTake(const FinishedTake& take);
    void updateAutoLooper();

    LooperSaveState looperSaveState() const;
    bool hasUnsavedAutoLooperTakes() const;
    void showAutoLooperSettings();
    void startLooperCleanup(Session::AutoLooperEdits edits, juce::Component::SafePointer<TrackSettings> origin = {},
                            bool live = false, juce::String missedFrames = {});
    void showAutoLooper();
    void syncAutoLooperTempo();
    void refreshAutoLooperMetronome();
    void showAutoLooperAddMenu(juce::Component& anchor);
    void addAutoLooperTakes(int choice, bool updateProjectTempo);
    juce::File personalLoopsFolder() const;
    juce::File autoLoopsFolder() const;
    void saveAutoLooper(int countIn, int passes);
    void showSavedAutoLoops(juce::Component& anchor);
    void openSavedAutoLoop(const juce::File& file);

    // PerformanceTools.cpp
    void updateGuitarHarmony();
    void showSceneLauncher(std::optional<TimeRange> selected = {});
    void showClipLauncher();
    void refreshClipLauncher(const Arrangement&);
    void refreshClipLauncherPlayback();
    void bindLauncherCapture(ClipLauncherView&);
    void showSongSections();
    void showGuitarHarmony();
    void showTuner();

    // Monitoring.cpp
    juce::String lastMonitoringError;
    void updateMonitoring(const Arrangement& project);

    // Recording.cpp
    void toggleRecording(bool liveLoop = false, bool asTake = false);
    void retryTake();
    void stopTake();

    struct FinishedTake
    {
        juce::String error;
        std::vector<int> tracks;
        Session::RecordingReport report;
    };
    static void finishTakeInBackground(std::thread& worker, Session& source, std::function<void(FinishedTake)> complete);
    void finishTake();
    void applyFinishedTake(const FinishedTake& take, std::optional<double> retry, bool previewLayoutChanged,
                           bool overdubbing, bool midiCaptureFull);

    // FileDrop.cpp
    void choosePath(const juce::String& title, const juce::File& initial, const juce::String& filter,
                    int mode, FileAction action, bool audioPreview = false, std::function<void(Editor&)> cancelled = {});

    // Sampler.cpp
    void stopSoundPreview();
    void previewTrackSound(Track track, std::optional<Clip> source = {}, std::shared_ptr<const MidiPattern> pattern = {},
                           bool sync = false, bool preparedPlugins = false, bool loop = false,
                           std::function<void(bool)> finished = {});
    void launchLiveSoundTool(const char* title, std::unique_ptr<juce::Component> form,
                             std::unique_ptr<juce::DialogWindow>& window);
    void decodeSamplerFile(juce::File file, std::function<void(Editor&, SampleInstrument)> done,
                           std::function<void(Editor&, juce::String)> failed = {});
    void loadSamplerForTrack(const juce::Uuid& track, const juce::File& file, uint64_t revision);
    void sendClipToSampler();
    void showSampler(std::optional<int> detectedRoot = {}, bool analysedClip = false);
    void showSamplerPads(const juce::File& initialFile = {});

    // SamplerKeyboard.cpp
    void showSamplerKeyboardMap(const Track&, const std::optional<SampleInstrument>&, const juce::StringArray& files = {});
    void previewSamplerNote(const Track&, SampleInstrument, int note);

    // InstrumentTools.cpp
    void showGuitarRig();
    void showPatchMacros();
    void showHostMacros();
    void showHostModulation();
    void refreshHostMacroMidi();
    bool processHostMacroMidi(const SurfaceSignal&);
    void auditionDrumPattern(const juce::Uuid& destination, MidiPattern pattern);
    bool placeDrumDesign(const DrumSteps& design, const std::optional<juce::Uuid>& openRegion,
                         const juce::Uuid& destination, uint64_t revision);
    void showDrumSteps(std::optional<MidiClip> region = {});
    void showDrummerRegion(MidiClip region);
    void showDrumPads();
    void showRhythmLoops();

    // SoundLibrary.cpp
    static juce::File libraryFile();
    static juce::File patchFolder();
    static LibraryPreferences readLibraryPreferences();
    static void refreshLoopLibrary(juce::Component::SafePointer<SoundLibraryView> view);
    void manageLibraryFolders(juce::Component::SafePointer<SoundLibraryView> view);
    void loadLibraryLoop(juce::Component::SafePointer<SoundLibraryView> view, LibrarySound item,
                         LibraryHandoffOptions, int bars, bool preview);
    LibraryDestination soundLibraryDestination() const;

    // TrackPatches.cpp
    bool canUseTrackPatches(const Track& track) const;
    void copyTrackPatch();
    void pasteTrackPatch();

    trackPatchFiles::Save savePatchForTrack(const juce::Uuid& id);
    void showSaveTrackPatch(const juce::File& folder = patchFolder());
    void showPluginLibrary();
    void usePluginLibraryItem(PluginLibraryView& library, int index, const juce::Uuid& id, PluginLibraryView::Item item);
    void showTrackPatches(const juce::File& requestedFolder = {});

    // FileDrop.cpp
    void chooseImportAudio();

    // Export.cpp
    void showExportSettings(bool stems = false, bool single = false);
    void showRenderQueue();
    void chooseExportStems(std::optional<juce::Uuid> track, TimeRange range, const ExportSettingsView::Options& choice);
    void chooseExportMix(const ExportSettingsView::Options& choice);

    struct ProjectCopy;
    void beginProjectCopy(const juce::File& source, const juce::File& destination, bool archive,
                          std::function<void(const juce::String&)> complete = {});
    struct ExportJob;
    void startExport(const juce::File& file, const ExportSettingsView::Options& choice, bool stems = false,
                     std::optional<juce::Uuid> track = {}, TimeRange range = {});
    void startRenderQueue(const juce::File& folder, uint64_t revision, RenderQueuePreset preset);
    void launchExport(std::unique_ptr<ExportJob> job);
    void updateExport();

    // FileDrop.cpp
    void chooseClipReplacement();
    void chooseBatchSample();
    juce::Component::SafePointer<juce::DialogWindow> showBatchSample(const juce::File&, const Arrangement&,
                                                                     int anchor, const std::vector<int>& selection);
    void chooseAudioToAppend();

    // ProjectSetup.cpp
    void showStartHub();
    void showProjectBrowser();
    void chooseProjectToOpen(bool skipPlugins = false);
    void chooseProjectExchange(bool exporting, projectExchange::Format format);
    void chooseTrackImport();
    void presentTrackImport(std::shared_ptr<const studio::TrackImportCatalog>);
    void showExchangeReport(const juce::String& heading, const juce::String& details,
                            const juce::StringArray& warnings, bool failed = false, const juce::File& exported = {});

    // Settings.cpp
    juce::String currentPlaybackOutput() const;
    void saveOutputVolume();
    void updateOutputLevel();
    void showOutputVolumeHint();
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void updateOutputDeviceLabel();
    void updateOutputRouteCaption();
    static juce::String outputRouteCaption(const juce::String& route, const juce::Font& font, int width);
    void showLowLatencySettings();
    void updateOutputTooltip();
    juce::String playbackSetupXml() const;

    // Shortcuts.cpp
    juce::String commandUnavailable(int id);
    void showCommandPalette();

    // Settings.cpp
    void showAppSettings(AppSettingsView::Page page = AppSettingsView::Page::general);
    void applyColourScheme();
    void showProjectSettings();

    // ProjectOpen.cpp
    bool offerPreviousSave(const juce::File& file, bool startup, const juce::String& error, bool skipPlugins,
                           const ProjectSaveOrigin& failedOrigin);

    struct ExchangeOpening
    {
        juce::File project;
        uint64_t revision, settingsRevision;
    };
    ExchangeOpening currentExchangeOpening() const;
    bool reviewProjectExchange(const juce::File&, PreparedProject&&, const juce::String& error, ExchangeOpening);
    void installReviewedExchange(const juce::File&, PreparedProject&, ExchangeOpening);

    struct ReplacementState
    {
        uint64_t revision, settings, plugins, views;
        bool operator==(const ReplacementState&) const = default;
    };
    ReplacementState replacementState() const;
    struct RecoverySnapshot
    {
        juce::File file;
        std::shared_ptr<juce::InterProcessLock> lock;
    };

    struct ProjectOpenJob;
    void beginProjectOpen(const juce::File& file, bool startup, bool skipPlugins, ProjectLoadingView* splash = nullptr,
                          std::function<void()> finished = {}, const juce::File& relinkFolder = {});
    void updateProjectOpen();
    bool openProject(const juce::File& file, bool startup = false, std::optional<RecoverySnapshot> recovery = {}, bool previous = false,
                     const juce::Uuid& milestone = juce::Uuid::null(), const juce::File& relinkFolder = {},
                     bool skipPlugins = false, std::optional<ProjectSaveOrigin> previousOrigin = {});
    bool finishOpenProject(const juce::File& file, bool startup, std::optional<RecoverySnapshot> recovery, bool previous,
                           const juce::Uuid& milestone, const juce::File& relinkFolder, bool skipPlugins,
                           ProjectLoadInfo& info, const juce::String& error, std::optional<ProjectSaveOrigin> previousOrigin = {});

    // ProjectSetup.cpp
    juce::StringArray probeRecordingInput(const juce::String& route);
    juce::String saveInitialSetup(const InitialSetupDraft& form);
    void showInitialSetup(std::function<void()> finished = {});
    void showWorkspaceOptions();
    void chooseProjectTemplate();
    juce::String createAndOpenProject(const NewProjectDraft& draft);
    void showNewProject(const juce::File& projectTemplate = {}, const juce::File& initialFolder = {});
    #if defined(UDAW_ENABLE_TESTS) && JUCE_WINDOWS
    std::optional<std::pair<juce::File, juce::File>> templateChoiceForTest;
    juce::File exchangeChoiceForTest;
    #endif

    // ProjectSave.cpp
    using CaptureCheck = std::function<juce::String()>;
    void prepareLiveSave(ProjectSaveMode mode, bool warn,
                         std::function<void(ProjectSaveSnapshot, CaptureCheck)> start,
                         std::function<void()> failedToStart,
                         std::function<void(const juce::String&)> cancelled = {});
    void savePortableCopy();
    void saveProjectTemplate();
    juce::String projectCopyName() const;
    void chooseProjectFolder(const char* title, const juce::String& suggestedName, FileAction save);
    void saveProject(EditorAction afterSave = {}, bool saveAs = false);

    ProjectView projectView(bool includeEditingViews = true) const;
    void showProjectSaveActivity(bool active);
    void writeProject(const juce::File& file, const EditorAction& afterSave, bool saveAs = false, bool notifyOnSuccess = true);
    bool saveCompletedTake(const EditorAction& afterSave = {});
    void finishProjectSave(ProjectSaveResult result, const EditorAction& afterSave, uint64_t savedView, bool notifyOnSuccess);
    void confirmBeforeReplacing(EditorAction action);

    // Recovery.cpp
    void openRecovery(const RecoverySnapshot& snapshot, const juce::File& relinkFolder = {});
    static juce::String recoveryLockName(const juce::File& folder);
    juce::File recoveryFile() const;
    std::optional<RecoverySnapshot> availableRecovery() const;
    void deleteRecovery(const juce::File& file);

    struct RecoverySaveJob;
    void clearRecovery(const juce::File& keep = {});
    void advanceRecoverySave();
    void finishRecoverySave();
    void updateRecovery(bool immediate = false);
    void offerRecovery(bool startup, std::function<void()> finished = {});

    // ProjectSave.cpp
    void refreshDirty();

    // FileDrop.cpp
    void importFile(const juce::File& file);

    // Transport.cpp
    void togglePlayback();

    // ControlState.cpp
    void setStatus(const juce::String& message);
    void showProjectFailure(const juce::String& title, const juce::String& message, bool offerSaveAs = false);
    void showFileSaved(const juce::String& message, const juce::File& file, bool isProject = false);
    static juce::String savedFileMessage(const juce::String& name);
    void layoutToast();

    // Timer.cpp
    void updatePerformance();

    AppPreferences preferences;
    const juce::File assistantHistoryFolder;
    AppPreferences::Settings appPreferences;
    const std::shared_ptr<PluginCatalog> pluginCatalog;
    const juce::File looperSettingsFile;
    const juce::File recoveryRoot, recoveryFolder;
    juce::InterProcessLock recoveryLock;
    bool ownsRecoveryFolder = false;
    std::optional<RecoverySnapshot> claimedRecovery;
    juce::File recoveryFallback;
    std::unique_ptr<RecoverySaveJob> recoveryJob;
    bool reportedRecoveryFailure = false;
    std::thread recoveryThread;
    Session session;
    Session looperSession {Session::Purpose::autoLooper};
    std::thread takeFinishThread, looperFinishThread, looperEditThread;
    std::atomic<bool> looperEditCancelled {false};
    std::optional<std::pair<Session::AutoLooperEdits, juce::String>> pendingLooperCleanup;
    PlaybackDevices devices;
    RecordingDevices captureDevices;
    RecordingDevices looperCapture;
    std::vector<RecordRoute> looperRoutes;
    uint64_t looperGeneration = 0;
    bool looperUsesProjectTempo = true;
    RecordingDevices::Catalog inputCatalog;
    Timeline timeline { session };
    ScrollView viewport;

    struct PinnedOverview final : juce::Component
    {
        void paint(juce::Graphics& g) override { if (draw) draw(g); }
        void mouseDown(const juce::MouseEvent& event) override { if (clicked) clicked(event); }
        std::function<void(juce::Graphics&)> draw;
        std::function<void(const juce::MouseEvent&)> clicked;
    } pinnedOverview;
    struct EditorScrollbar final : juce::ScrollBar, private juce::ScrollBar::Listener
    {
        explicit EditorScrollbar(bool vertical) : juce::ScrollBar(vertical) { addListener(this); }
        ~EditorScrollbar() override { removeListener(this); }
        void scrollBarMoved(juce::ScrollBar*, double start) override { if (onPositionChanged) onPositionChanged(start); }
        std::function<void(double)> onPositionChanged;
    } pinnedScrollbar {true}, timelineScrollbar {false};
    std::set<juce::Uuid> pinnedTrackIds;
    std::vector<juce::Uuid> pinnedOverviewRows;
    PlayheadFade playheadFade;
    int pinnedScrollRow = 0;
    ArrangementNavigator arrangementNavigator;
    ArrangementNavigator::Minimap songOverview {true};
    std::map<juce::Uuid, std::unique_ptr<AnalysisRow>> analysisLanes;
    std::map<juce::Uuid, int> analysisPanelMasks;
    std::set<juce::Uuid> pausedAnalysis;
    std::map<juce::Uuid, juce::Uuid> analyzerReferences;
    std::map<juce::Uuid, AnalyzerJob> analyzerJobs;
    std::shared_ptr<const Session::ExportRequest> analyzerMix;
    uint64_t analyzerMixPlugins = 0;
    std::shared_ptr<std::atomic<bool>> analysisPreviewCancel;
    std::shared_ptr<const std::vector<double>> analyzerBeats;
    TimeRange analyzerBeatView;
    uint64_t analyzerBeatRevision = 0;
    juce::Uuid lastMixerAnalyzerChannel = juce::Uuid::null();
    int masterAnalysisHeight = AnalysisPanelLayout::defaultHeight, shownMasterAnalysisHeight = 0, shownMasterHeight = collapsedTrackHeight;
    bool showMasterAnalysis = false, captureMasterAnalysis = false;
    std::set<juce::Uuid> analysisCaptureTargets;
    EffectsRack effectsRack;
    ComputerKeyboard computerKeyboard;
    TrackListArea headers;
    juce::Component::SafePointer<juce::Component> focusedLane;
    TrackSidebarDivider trackSidebarDivider;
    int preferredTrackSidebarWidth = AppPreferences::defaultTrackSidebarWidth;
    int trackSidebarWidthLimit = AppPreferences::maximumTrackSidebarWidth;
    struct TrackMarquee { juce::Point<int> anchor, cursor; };
    std::optional<TrackMarquee> trackMarquee;
    std::optional<TrackLaneDrag> trackLaneDrag;
    struct InlineDrag
    {
        juce::Uuid owner = juce::Uuid::null();
        juce::String source, target;
        juce::Point<int> pointer;
        juce::Image preview;
        uint64_t revision = 0;
        int lineY = 0;
        bool after = false, cancelled = false;
    };
    std::optional<InlineDrag> inlineDrag;
    bool reverseMasterAutomation = false;
    BarRuler bar;
    ChordLane chordLane;
    OverrideLane overrideLane;
    juce::TooltipWindow tooltips {this, 550};
    std::vector<std::unique_ptr<TrackHeader>> trackHeaders;
    std::vector<std::unique_ptr<TrackFolderButton>> folderHeaders;
    PluginPicker insertPicker {pluginCatalog}, instrumentPicker {pluginCatalog};
    std::map<std::pair<juce::Uuid, AutomationParameter>, std::unique_ptr<AutomationLaneHeader>> automationHeaders;
    std::map<PluginLaneKey, std::unique_ptr<AutomationLaneHeader>> pluginLaneHeaders;
    std::optional<juce::Uuid> pluginLaneTouchTrack;
    std::map<juce::Uuid, std::unique_ptr<AutoScoreHeader>> autoScoreHeaders;
    std::shared_ptr<std::atomic<bool>> autoScoreCancel;
    std::unique_ptr<juce::ThreadPool> guitarTabWorkers;
    std::map<juce::Uuid, std::shared_ptr<guitartab::Lane>> guitarTabLanes;
    std::map<TakeLaneKey, std::unique_ptr<TakeLaneHeader>> takeHeaders;
    std::optional<TakeLaneKey> inlineTakeAudition;
    std::set<juce::Uuid> armed;
    using Action = TransportButton::Action;
    class DeckButton final : public TransportButton
    {
    public:
        using TransportButton::TransportButton;
        bool deckStyle = true;
        void paintButton(juce::Graphics&, bool hovered, bool down) override;
    };

    DeckButton saveButton {Action::save, "Save project", "Save project (Ctrl+S)"},
        mixerButton {Action::mixer, "Mixer", "Show mixer"},
        consoleButton {Action::console, "Mixing Console", "Mixing Console"},
        museButton {Action::muse, "Muse", "Show Muse"},
        tunerButton {Action::tuner, "Tuner", "Tuner"},
        autoLooperButton {Action::autoLooper, "Auto Looper", "Open Auto Looper"},
        assistantButton {Action::assistant, "AI commands", "Show AI commands"},
        back {Action::rewind, "Rewind", "Rewind one bar (Left)"},
        forward {Action::fastForward, "Fast-forward", "Fast-forward one bar (Right)"},
        stop {Action::stop, "Stop", "Stop / return to start"}, play {Action::play, "Play", "Play (Space)"},
        record {Action::record, "Record", "Record armed tracks"},
        clickButton {Action::metronome, "Metronome", "Toggle metronome", true},
        meterMenu {Action::options, "Metronome options", "Choose time signature, click sound, and click level", true},
        countInButton {Action::countIn, "Count-in", "Toggle recording count-in", true},
        countInMenu {Action::options, "Count-in duration", "Choose bars before recording", true},
        snapButton {Action::snap, "Snap", "Snap clip moves and trims to the grid", true},
        snapMenu {Action::options, "Snap division", "Choose clip snap division", true},
        zoomOut {Action::zoomOut, "Zoom Out", "Zoom out horizontally (Ctrl+-)"},
        zoomIn {Action::zoomIn, "Zoom In", "Zoom in horizontally (Ctrl++)"},
        followButton {Action::follow, "Follow Playhead", "Follow the playhead during playback"};
    TrackHeader masterHeader {-1};
    juce::Uuid masterBefore = juce::Uuid::null();
    PluginSpinner projectSaveSpinner;
    MasterOutputView masterOutput;
    std::array<Timeline::MasterAutomationPlot, 2> masterPlots {{{timeline, AutomationParameter::gain},
                                                               {timeline, AutomationParameter::balance}}};
    std::array<int, 2> requestedMasterLanes {};
    int shownMasterAutomationHeight = 0;
    TransportClock clock;
    OutputVolumeLook outputFaderLook;
    OutputVolumeFace outputFace;
    OutputSpeaker outputSpeaker;
    ValueHintSlider outputVolume;
    juce::BubbleMessageComponent outputVolumeHint {0};
    juce::Label outputDeviceLabel, outputLevelLabel;
    std::optional<juce::uint32> volumeChangeTime;
    juce::uint32 lastOutputTooltip = 0;
    int lowLatencyMs = 5;
    SongTimeBar songTimeBar;
    std::optional<uint64_t> songTimeRevision;
    double songTimeEnd = 0;
    juce::Label performance;
    juce::TextButton newProjectButton {"New Project"};
    ArrangementOverlay arrangementOverlay {*this};
    StatusToast toast, fileToast{true};
    juce::Rectangle<int> notificationArea;
    ExportProgressView exportProgress;
    ProjectLoadingView projectLoading {false};
    std::unique_ptr<ProjectOpenJob> projectOpenJob;
    std::thread projectOpenThread;
    bool interactiveProjectLoading = false, quitAfterProjectOpen = false;
    std::unique_ptr<ExportJob> exportJob;
    std::thread exportThread;
    AiChatView assistant;
    AiChatDivider assistantDivider;
    std::unique_ptr<AiChatWindow> assistantWindow;
    juce::Rectangle<int> assistantWindowPosition;
    int assistantWidth = sidePanelWidth, assistantWidthLimit = sidePanelWidth;
    bool assistantFloating = false;
    ProjectHistoryView projectHistory;
    juce::Uuid milestoneBase = juce::Uuid::null();
    std::optional<ai::Plan> assistantPlan;
    static constexpr size_t maxQueuedAssistantCommands = 12;
    std::deque<ai::QueuedCommand> assistantQueue;
    std::optional<ai::QueuedCommand> activeAssistant;
    bool assistantAwaitingProjectName = false;
    ai::ConversationHistory assistantHistory;
    uint64_t assistantSequence = 0;
    TrackClipboard trackClipboard;
    uint64_t trackClipboardRevision = 0;
    std::optional<Track> trackPatchClipboard;
    bool pastingTrackPatch = false;
    std::vector<Clip> clipboard;
    std::optional<ClipProperties> copiedClipProperties;
    std::optional<MidiClip> midiClipboard;
    Session::RangeClipboard rangeClipboard;
    int nudgeAmount = 2;
    std::optional<Session::TimeClipboard> timeClipboard;
    PianoRoll pianoRoll;
    std::optional<juce::Uuid> pianoRollOwner, pianoRollClip;
    std::unique_ptr<DrummerJob> drummerJob;
    std::thread drummerThread;
    std::unique_ptr<InstrumentBounce> bounceJob;
    std::thread bounceThread;
    juce::Array<juce::MidiDeviceInfo> midiCatalog;
    std::set<juce::String> midiEnabled;
    MidiSurfaceQueue surfaceQueue;
    std::optional<uint64_t> hostMacroMidiRevision;
    std::optional<SurfaceKey> hostMacroGestureKey;
    uint64_t hostMacroGestureRevision = 0;
    double hostMacroGestureTime = 0;
    MidiInputClock midiInputClock;
    OscControl oscControl;
    juce::String surfaceLearningDevice;
    juce::Component::SafePointer<juce::DialogWindow> surfaceWindow;
    std::unique_ptr<juce::MidiOutput> surfaceOutput;
    std::vector<SurfaceBinding> surfaceBindings;
    std::vector<int> surfacePrevious, surfaceSent;
    int surfaceBank = 0, surfaceGestureBinding = -1, surfaceGestureTrack = -1;
    uint32_t surfaceGestureAt = 0;
    uint32_t lastMidiScan = 0;
    unsigned int spectrumTick = 0;
    std::optional<juce::VBlankAttachment> playbackFrames;
    double lastPlaybackFrameMs = 0;
    bool capturingSpectrum = false;
    std::set<juce::Uuid> trackSpectrumTargets;
    juce::File projectFile;
    juce::String projectDisplayName;
    bool openedPreviousSave = false;
    bool openedWithoutPlugins = false, safeStartup = false;
    bool stretchBusy = false;
    juce::ThreadPool previewWorker {1};
    juce::ThreadPool analyzerWorker {1};
    std::shared_ptr<std::atomic<bool>> mixAnalysisCancel;
    std::unique_ptr<AudioPreviewPane> filePreview;
    std::unique_ptr<juce::FileChooser> chooser;
   #if defined(UDAW_ENABLE_TESTS)
    std::function<studio::stemSeparation::Execution(const juce::StringArray&, const std::atomic<bool>&)> stemSeparationTestRun;
   #endif
    std::unique_ptr<juce::DialogWindow> stemWindow;
    juce::File stemSeparationPython;
    std::shared_ptr<std::atomic<bool>> stemSeparationCancel;
    struct MixerBackdrop final : juce::Component
    {
        MixerBackdrop() { setOpaque(true); setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { g.fillAll(mixerBackgroundColour()); }
    } mixerBackdrop;
    TrackBadgeButton mixerBadge;
    juce::Label mixerTitle {{}, "Mixer"};
    TrackIcon mixerClose {TrackIcon::Kind::remove, "Hide mixer", "Hide mixer"};
    TrackIcon mixerMix {TrackIcon::Kind::referenceSource, "Listen to the live mix", "Listen to the live mix"};
    TrackIcon mixerReference {TrackIcon::Kind::referenceSource, "Set up Reference A/B", "Set up Reference A/B"};
    enum QuickAction { newFolderAction, smallerAction, largerAction, showRowsAction, chordsAction, overridesAction, overviewAction, quickActionCount };
    std::array<TrackIcon, quickActionCount> trackQuickActions {{
        {TrackIcon::Kind::newFolder, "New track folder", "New track folder..."},
        {TrackIcon::Kind::compactRows, "Decrease track heights one step", "Decrease track heights one step"},
        {TrackIcon::Kind::expandRows, "Increase track heights one step", "Increase track heights one step"},
        {TrackIcon::Kind::showRows, "Show all tracks", "Show all tracks"},
        {TrackIcon::Kind::scaleNotes, "Chord track", "Show chord track"},
        {TrackIcon::Kind::curveStepped, "Override track", "Show override track"},
        {TrackIcon::Kind::songOverview, "Song overview", "Song overview"}
    }};
    MixerView mixerView;
    std::unique_ptr<juce::DocumentWindow> consoleWindow;
    void toggleMixingConsole();
    void updateConsoleButtons();
    void refreshConsole(const Arrangement&, bool, std::optional<int>);
    void updateConsoleMeters(const Meters&);
    EqualizerView* consoleSpectrum(juce::Uuid& id) const;
    void connectInsertRack(TrackInsertPanel&, int);
   #if defined(UDAW_ENABLE_TESTS)
    bool testMixingConsole();
    static bool testFaderGestures();
    int controlRefreshCount = 0;
   #endif
    juce::Component::SafePointer<juce::DialogWindow> waveformEditorWindow, pitchEnvelopeWindow;
    MuseLane muse;
    struct MusePlayback
    {
        uint64_t request = 0;
        TimeRange range;
        double firstBeat = 0, beats = 0;
        std::vector<ChordEvent> chords;
        bool pending = false;
    };
    std::optional<MusePlayback> musePlayback;
    std::vector<ChordEvent> museTimelineChords;
    MasterVisualizer masterVisualizer;
    LayoutMotionTimer layoutTimer;
    std::map<juce::Uuid, LayoutMotion> trackMotions;
    std::optional<LayoutMotion> mixerMotion, masterMotion, museMotion;
    std::optional<int> animatedMasterHeight;
    std::optional<juce::Uuid> trackToReveal;
    double mixerProgress = 0.0, museProgress = 0.0;
    bool mixerOpen = false;
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;
    juce::Component::SafePointer<juce::DialogWindow> recordReadyWindow;
    juce::Component::SafePointer<juce::DialogWindow> patchWindow, trackPatchSaveWindow, workspaceWindow, initialSetupWindow;
    bool writingProject = false;
    bool saveAfterPendingWrite = false;
    bool quitAfterProjectSave = false;
    bool quitAfterLooperTake = false;
    int recordingRecoveryDialogs = 0;
    bool quitAfterRecordingRecovery = false;
    LooperSaveState savedLooperTakeState {};
    std::unique_ptr<juce::DialogWindow> levelMeterWindow;
    std::unique_ptr<juce::DialogWindow> signalPathWindow;
    std::unique_ptr<juce::DialogWindow> hardwareInsertWindow;
    uint32_t lastSignalPathRefresh = 0;
    std::unique_ptr<AudioToolWindow> tunerWindow, autoLooperWindow;
    std::unique_ptr<juce::DialogWindow> guitarHarmonyWindow;
    std::unique_ptr<juce::DialogWindow> sectionsWindow;
    std::unique_ptr<juce::DialogWindow> sceneWindow, clipLauncherWindow, launcherPerformanceWindow;
    juce::Component::SafePointer<juce::DialogWindow> looperSettingsWindow;
    std::map<juce::Uuid, std::shared_ptr<bool>> analogPresetPanels;
    std::optional<juce::Uuid> tunerTrack;
    juce::String tunerSource;
    int tunerTicks = 0;
    juce::Component::SafePointer<juce::DialogWindow> equalizerWindow;
    std::optional<juce::Uuid> equalizerTrack;
    juce::Component::SafePointer<juce::DialogWindow> preferencesWindow;
    juce::Component::SafePointer<juce::DialogWindow> projectSettingsWindow;
    juce::Component::SafePointer<juce::DialogWindow> newProjectWindow;
    juce::Component::SafePointer<juce::DialogWindow> projectFolderWindow;
    juce::Component::SafePointer<juce::DialogWindow> projectBrowserWindow, startHubWindow;
    std::unique_ptr<juce::DialogWindow> rhythmLoopWindow, macroWindow, hostMacroWindow, drumPadWindow;
    std::unique_ptr<juce::DialogWindow> samplerWindow, pluginLibraryWindow;
    const juce::Uuid deviceDragOwner;
    uint64_t soundPreviewRequest = 0;
    juce::Component::SafePointer<juce::DialogWindow> exportWindow;
    juce::Component::SafePointer<juce::DialogWindow> midiGeneratorWindow;
    juce::Component::SafePointer<juce::DialogWindow> chordDetectionWindow;
    uint64_t savedRevision = 0, savedSettingsRevision = 0, savedPluginChanges = 0, shownPluginChanges = 0, lastCpuTicks = 0;
    std::array<uint64_t, 4> recoveredKey {};
    uint64_t editingViewRevision = 0, savedEditingViewRevision = 0;
    std::vector<NamedEditingView> editingViews;
    uint32_t lastRecoveryCheck = juce::Time::getMillisecondCounter();
    bool recoverySaveRequested = false;
    std::vector<std::tuple<int, juce::Uuid, juce::String, int, bool, bool, bool, bool, bool>> monitorPlan;
    std::vector<std::tuple<int, juce::String, int, bool, bool, int>> openCapturePlan;
    std::vector<RecordRoute> openCaptureRoutes;
    uint64_t inputPlaybackGeneration = 0;
    double lastTimelineEnd = 0, lastPerformanceAt = 0;
    bool showedMidiCaptureFull = false;
    int lastCountIn = 0, countInBars = 1, snapNote = 0, masterHeight = collapsedTrackHeight, auditionClip = -1, transportEdge = 0;
    std::optional<juce::Uuid> auditionMidiClip;
    bool editorClosing = false;
    bool confirming = false, wasPlaying = false, quitAfterTake = false, masterSelected = false;
    std::optional<double> retryPosition;
    bool returningMasterView = false;
};
}
