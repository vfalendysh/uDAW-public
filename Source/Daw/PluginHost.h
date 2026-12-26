#pragma once

#include "HostMacros.h"

#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>

#if defined(UDAW_ENABLE_TESTS)
namespace plugin_tests { struct PluginCases; }
#endif

class PluginRuntime final : private juce::AudioProcessorListener, private juce::AudioPlayHead
{
public:
    struct Parameter
    {
        juce::String id, name;
        float value = 0;
    };
    struct ParameterDetails : Parameter
    {
        juce::String displayValue, unit;
        float defaultValue = 0;
        int steps = 0;
    };
    static constexpr int blockSize = 512, maxSlots = 12;
    static constexpr int maxChainLatency = 16384;
    static constexpr size_t maxPresetBytes = 4 * 1024 * 1024;

    static juce::StringArray installedModules(bool bundledOnly = false);
    static juce::FileSearchPath searchLocations();
    static juce::FileSearchPath defaultSearchLocations();
    static juce::File discoverySettingsFile();
    static juce::Array<juce::File> readCustomLocations(const juce::var& settings);
    static juce::Array<juce::File> readIndividualModules(const juce::var& settings);
    static juce::Array<juce::File> configuredIndividualModules();
    static bool isPluginModule(const juce::File&);
    static bool isExternalFormat(const juce::PluginDescription&);
    static bool isInstalledModule(const juce::File&);
    static bool isInstalledModule(const juce::File&, const juce::FileSearchPath&);
    static bool sameExternalClass(const juce::PluginDescription&, const juce::PluginDescription&);
    static bool sameVst3Class(const juce::PluginDescription&, const juce::PluginDescription&);
    static constexpr const char* soundMeadowName = "uDAW Sound Meadow Pedalboard";
    static constexpr const char* formerSoundMeadowName = "uDAW Ivory Coast";
    static bool isSoundMeadow(const juce::PluginDescription&);
    static bool patchPluginAvailable(const juce::String& description, const juce::String& classId,
                                     bool instrument, const juce::Array<juce::PluginDescription>& enabled);
    static juce::Array<juce::PluginDescription> stockEffects();
    static juce::Array<juce::PluginDescription> stockInstruments();
    static juce::Array<juce::var> pedalCapabilities();
    static juce::Array<juce::var> pedalboardPatches();
    static std::shared_ptr<const juce::MemoryBlock> pedalboardPatchState(const PluginSlot&, size_t group, size_t patch);
    static bool isStockPlugin(const juce::PluginDescription&);
    static bool isStockPlugin(const PluginSlot&);
    static bool isStockEffect(const juce::PluginDescription&);
    static bool isStockEffect(const PluginSlot&);
    static bool autoLoadsInsert(const PluginSlot&, bool includeBundled);
    static void loadStockInserts(Track&, double rate, bool includeBundled = false);
    static void loadProjectInserts(Track&, double rate);
    static std::optional<juce::PluginDescription> installedUdawPlugin(const juce::String& name, bool instrument = false);
    static juce::Array<juce::PluginDescription> inspect(const juce::File&, bool instrument = false,
                                                       juce::String* error = nullptr);
    static juce::Array<juce::PluginDescription> inspectModule(const juce::File&, juce::String* error = nullptr);
    static void invalidateDiscoveryCache();
    static std::shared_ptr<PluginRuntime> load(const PluginSlot&, double rate, bool offline, juce::String& error,
                                               bool instrument = false, bool retryMissing = true);
    static std::shared_ptr<PluginRuntime> cloneForOffline(const PluginSlot&, double rate, juce::String& error, bool instrument = false);
    static bool cloneTrackPlugins(Track&, double rate);
    static bool setSidechainSource(PluginSlot&, const juce::Uuid&, double rate, juce::String& error,
                                   studio::SidechainTap tap = studio::SidechainTap::preEffects);
    static int chainLatency(const Track&);
    ~PluginRuntime() override;

    void prepare(double rate);
    void reset();
    bool continuesAcrossLoops() const noexcept { return loopAwareEffect; }
    void requestReset() { resetGeneration.fetch_add(1, std::memory_order_relaxed); }
    void process(float* left, float* right, int frames, int64_t sample, double rate, TempoMap timing,
                 juce::MidiBuffer* notes = nullptr, std::span<const PluginAutomation> automation = {},
                 const float* sideLeft = nullptr, const float* sideRight = nullptr, bool transportPlaying = true,
                 bool delayMidiRecovery = false, bool useMidiBufferAsScratch = false,
                 std::span<const studio::HostMacroParameterOffset> macroOffsets = {},
                 juce::Optional<juce::AudioPlayHead::LoopPoints> loopPoints = {});
    bool needsMidiChase() const noexcept { return deferredNoteOverflow; }
    bool hasCurrentMidiChase() const noexcept
    {
        return retainsMissedControls && deferredNoteOverflow && deferredNoteGeneration == resetGeneration.load(std::memory_order_relaxed);
    }
    // Room for a complete pattern's worth of ordered controller messages while the plug-in is locked.
    static constexpr size_t maxDeferredControls = MidiPattern::maxEvents;
    static size_t deferredControlBufferBytes();
    bool canChaseMidi() const noexcept;
    std::vector<Parameter> automatableParameters() const;
    std::vector<ParameterDetails> describeParameters(size_t limit) const;
    bool hasAutomationParameter(const juce::String&) const;
    std::optional<ParameterDetails> describeAutomationParameter(const juce::String&) const;
    bool setPatchParameter(const juce::String& idOrName, float normalized);
    bool patchParameterGesture(const juce::String& id, bool begin);
    bool hasActiveEditor() const { return instance->getActiveEditor() != nullptr; }
    bool canEmbedEditor() const { return builtIn && instance->hasEditor(); }
    bool isReferenceMonitor() const;
    std::optional<bool> referenceListening() const;
    void processReferenceMonitor(float* left, float* right, int frames, double outputRate, bool allowReference);
    void clearParameterTouch() { touchedParameter.store(-1, std::memory_order_relaxed); }
    std::optional<Parameter> takeParameterTouch();
    struct TouchEvent
    {
        enum class Kind { begin, value, end };
        Kind kind = Kind::begin;
        int parameter = -1;
        int64_t sample = 0;
        float value = 0;
    };
    void armTouchWrite(bool);
    void closeTouchWrite();
    bool takeTouchEvent(TouchEvent&);
    bool takeTouchOverflow();
    std::optional<Parameter> touchParameter(int index) const;
    bool supportsSidechain() const { return auxiliaryAvailable; }
    int sidechainChannels() const { return auxiliaryChannels; }
    struct ProjectState
    {
        juce::MemoryBlock state, preset;
        uint64_t changes = 0;
    };
    bool requiresExclusiveStateCapture() const noexcept { return !concurrentStateRead; }
    ProjectState captureProjectState(bool includePreset) const;
    juce::MemoryBlock captureState() const;
    void restorePreviewState(const juce::MemoryBlock&, uint64_t previousChanges);
    juce::MemoryBlock captureVst3Preset() const;
    struct CabinetResponse
    {
        juce::String name;
        std::array<float, 192> peaks {};
    };
    // Updated at load and on the message thread when the floating editor closes.
    void rememberCabinetResponse(const juce::MemoryBlock&);
    std::shared_ptr<const CabinetResponse> cabinetResponse() const { return response; }
    juce::PluginDescription description() const { return instance->getPluginDescription(); }
    static juce::String presetClassId(const juce::MemoryBlock&);
    uint64_t changes() const;
    bool playsContinuousScene() const noexcept { return scenePlayback && scenePlayback->getValue() >= .5f; }
    bool quarantined() const { return processingFailed.load(std::memory_order_relaxed); }
    bool takeProcessingFailure() { return reportFailure.exchange(false, std::memory_order_relaxed); }
    bool hasInvalidAudio() const { return invalidAudio.load(std::memory_order_relaxed); }
    bool takeInvalidAudio() { return invalidAudio.exchange(false, std::memory_order_relaxed); }
    bool needsTailRefresh() const { return tailPending.load(std::memory_order_relaxed); }
    void refreshTail();
    double tailSeconds(double tempo = 0) const;
    double tempoDelayTailSeconds(std::span<const PluginAutomation>, bool realtime) const;
    double reflectionTailSeconds(const TempoMap&, double begin, double inputTail) const;
    bool allowsExtendedTail() const { return reflectionTail != ReflectionTail::none; }
    bool isTempoDelay() const { return tempoDelay; }
    int latencySamples() const;
    bool canProcess() const;
    struct EditorDeleter
    {
        void operator()(juce::AudioProcessorEditor* editor) const noexcept;
    };
    using EditorPtr = std::unique_ptr<juce::AudioProcessorEditor, EditorDeleter>;
    EditorPtr createEditor(juce::String* error = nullptr);
    void supplyEditorTempo(double bpm);
    bool toggleLiveLoop();
    bool toggleEchoChamberFreeze();
    bool queuePedalboardExpression(float normalized);
    bool queuePedalboardCommand(int controller, int value);
    std::optional<juce::Point<int>> editorPosition;

private:
#if defined(UDAW_ENABLE_TESTS)
    friend int runPluginTest(const juce::File&);
    friend struct plugin_tests::PluginCases;
#endif
    PluginRuntime(std::unique_ptr<juce::AudioPluginInstance>, bool offline, bool instrument = false);
    juce::Optional<PositionInfo> getPosition() const override;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override;
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override;
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override;
    void beginTouchWrite(int index);
    bool writeTouchValue(int index, float);
    void publishTouch(TouchEvent);
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override;

    std::unique_ptr<juce::AudioPluginInstance> instance;
    struct RuntimeParameter
    {
        juce::String id, name;
        juce::HostedAudioProcessorParameter* control = nullptr;
        int steps = 0;
    };
    const RuntimeParameter* findAutomationParameter(const juce::String&) const;
    static ParameterDetails describeParameter(const RuntimeParameter&);
    std::vector<RuntimeParameter> parameters;
    struct PreviousParameterValue { juce::HostedAudioProcessorParameter* control; float value; };
    std::vector<PreviousParameterValue> previousValues;
    const bool builtIn, preservesVst3Parameters, helixInstrument;
    bool cabinetLoader = false, loopAwareEffect = false;
    std::shared_ptr<const CabinetResponse> response;
    bool concurrentStateRead = false;
    std::atomic<uint64_t> automationEpoch {0};
    using CapturedParameters = std::vector<std::pair<juce::String, float>>;
    CapturedParameters captureVst3Parameters() const;
    static std::unique_ptr<juce::XmlElement> encodeVst3Parameters(const CapturedParameters&);
    void restoreVst3Parameters(const juce::XmlElement*);
    enum class ReflectionTail { none, fixed, tempoScaled };
    static constexpr auto reflectionTempoTailVersion = "0.6.322";
    const ReflectionTail reflectionTail;
    double reflectionTailBound() const;
    static double scaleReflectionTail(double bound, double tempo);
    const bool auxiliaryAvailable;
    const int auxiliaryChannels;
    const bool pedalboard, orderedPedalboardControl, echoChamber;
    const bool tempoDelay, legacyDelayTail;
    const std::array<juce::HostedAudioProcessorParameter*, 4> tempoDelayControls;
    juce::HostedAudioProcessorParameter* const scenePlayback;
    juce::AudioBuffer<float> instrumentOutputs;
    std::array<std::array<float, blockSize>, 2> auxiliary {};
    juce::MidiBuffer midi, helixNotes;
    struct DeferredNote { std::array<juce::uint8, 3> bytes; int size; };
    std::array<DeferredNote, 128> notesDuringContention {};
    const bool retainsMissedControls;
    juce::Array<juce::uint8> controlsDuringContention;
    std::array<juce::uint8, 16> deliveredSustain {};
    size_t deferredNoteCount = 0;
    bool deferredNoteOverflow = false;
    uint64_t deferredNoteGeneration = 0;
    std::array<float, 2> lastProcessedOutput {}, lastFallbackOutput {};
    int fadeOutRemaining = 0, fadeInRemaining = 0;
    bool hasProcessedOutput = false, processingInterrupted = false;
    uint64_t lastProcessedGeneration = 0;
    PositionInfo position;
    std::atomic<uint64_t> skippedBlocks {0};
    std::atomic<uint64_t> generation {0};
    std::atomic<double> tail {0};
    void quarantine(float* left, float* right, int frames) noexcept;
    std::atomic<bool> processingFailed {false}, reportFailure {false};
    std::atomic<bool> invalidAudio {false};
    std::atomic<bool> tailPending {false};
    std::atomic<int> latency {0};
    std::atomic<int> touchedParameter {-1};
    std::atomic<int64_t> touchClock {-1};
    std::atomic<int> touchIndex {-1};
    std::atomic<float> touchBase {0}, touchValue {0};
    std::atomic<bool> touchArmed {false}, touchOverflow {false};
    std::array<TouchEvent, 256> touchEvents;
    juce::AbstractFifo touchQueue {static_cast<int>(touchEvents.size())};
    std::atomic<int> pedalboardExpression {-1};
    std::array<int, 257> pedalboardCommands {};
    juce::AbstractFifo pedalboardCommandQueue {static_cast<int>(pedalboardCommands.size())};
    std::atomic<uint64_t> resetGeneration {0};
    uint64_t appliedResetGeneration = 0;
    bool needsPanic = false;
    double preparedRate = 0;
};

int runPluginTest(const juce::File&);
int runPluginSidechainTest(const juce::File&);
int runPluginScan(const juce::StringArray& arguments);
juce::String saveFxChainPreset(const juce::File&, const Track&);
juce::String loadFxChainPreset(const juce::File&, std::vector<PluginSlot>&);
int runPluginProjectTest();
