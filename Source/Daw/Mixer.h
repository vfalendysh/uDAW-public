#pragma once

#include "HostMacroMix.h"
#include "HostModulationMix.h"

#include "../Shared/Dsp/DynamicsDSP.h"

#include "Session.h"
#include "HardwareInsertEngine.h"
#include "MidiVoice.h"
#include "../Inserts/BuiltIn/DrumKit.h"
#include "SoundProcessors.h"
#include "TrackAnalysis.h"

struct GroupRouting;
namespace studio { struct SidechainRoute; }

struct MixerInput
{
    using Tracks = std::array<std::array<const float*, 2>, 64>;
    virtual void read(Tracks&, int offset, int frames) = 0;
    bool audible = false;
protected:
    ~MixerInput() = default;
};

struct MixerTimelineInput
{
    virtual int read(MixerInput::Tracks&, int64_t frame, int frames) = 0;
protected:
    ~MixerTimelineInput() = default;
};

class Mixer
{
public:
    Mixer(double sampleRate, size_t trackCount, bool limitOutput = true);
    void reset(bool keepPendingMidi = false, bool keepLoudness = false);
    void prepareSelectedRender(const Arrangement&);
    void resetMidi();
    void resetTrackMidi(size_t track, bool preserveControls = false);
    void releaseLiveMidi(size_t track);
    std::optional<studio::LiveMidiEvent> processLiveMidi(size_t track, const studio::MidiProcessorSettings&,
                                                       studio::MidiProcessorTime, const juce::MidiMessage&, bool monitor);
    bool acceptsLiveMidi(size_t track, const juce::MidiMessage&, size_t count = 1);
    bool takeMidiOverload() { return std::exchange(midiOverload, false); }
    void enqueueMidi(int track, const juce::MidiMessage&, int sampleOffset = 0);
    void moveTrack(int from, int to);
    void removeTrack(int index);
    void clearPeak();
    void clearOutput();
    void idle(int frames);
    Meters levels() const;
    void copyLevels(std::span<TrackLevels> tracks, TrackLevels& master, bool& clipped) const;
    void enableTrackSpectrum(size_t track, bool enabled);
    MasterSpectrum::Snapshot trackSpectrum(size_t track) const;
    void enableTrackAnalysis(int track, bool enabled);
    void readTrackAnalysis(int track, studio::TrackAnalysisSnapshot&);
    void resetTrackAnalysis(int track);
    // Installed only by offline renderers. Pointers are valid for the duration of the callback.
    using AnalysisTap = std::function<void(int track, int64_t start, const float* left, const float* right, int count)>;
    void setAnalysisTap(AnalysisTap tap) { analysisTap = std::move(tap); }
    static constexpr int blockSize = 512;
    static std::pair<int, int> monitorLatency(const Arrangement&, int track, bool timeline, const LowLatencyRouting& = {});
    struct MonitorBypass
    {
        std::array<uint16_t, 64> tracks {};
        uint16_t master = 0;
    };
    static MonitorBypass monitorBypass(const Arrangement&, bool align, const LowLatencyRouting&);
    static juce::StringArray bypassedMonitorInserts(const Arrangement&, bool align, const LowLatencyRouting&);
    int renderedInputLatency(const Arrangement&, int track) const;
    void setLowLatencyRouting(const LowLatencyRouting& settings) { lowLatency = settings; }
    void setHardwareOutputs(const HardwareOutputLayout&);
    void setHardwareInsertBlock(studio::HardwareInsertBlock* block) { hardwareInsert = block; }
    int hardwareProgramLatency() const { return previousLatency.master + previousLatency.mix; }
    void useRealtimeDiskReads() { realtimeDisk = true; }
    bool prefetchRecordings(const Arrangement&, int channels, int64_t firstFrame, int count,
                            int selectedTrack, int selectedLane) const;
    static bool prefetchClip(const Clip&, int64_t firstFrame, int64_t endFrame, double rate, TempoMap);
    void invalidateLauncherCompensation() { nextOutputFrame = -1; }
    void reserveMidiClips(size_t count) { scheduledMidiClips.reserve(count); }
    juce::String mediaReadError() const;
    void render(const Arrangement&, float* const*, int channels, int count, int64_t start, bool timeline = true,
                MixerInput* input = nullptr, int inputOffset = 0, MixerTimelineInput* timelineInput = nullptr,
                bool liveTransport = false, const std::bitset<64>& silentClips = {}, bool standardStereo = false,
                const studio::LauncherMixSources* launcher = nullptr, studio::MixerInternalCapture* capture = nullptr,
                juce::Range<int64_t> loop = {});
    void setAudition(int track, int lane) { auditionTrack = track; auditionLane = lane; }
    void setSynthPreview(const juce::Uuid& id, const SynthSettings& patch) { synthPreview.emplace(id, patch); }
    void clearSynthPreview(const juce::Uuid& id)
    {
        if (synthPreview && synthPreview->first == id) synthPreview.reset();
    }
    static int64_t endFrame(const Arrangement&, double sampleRate, int auditionTrack = -1, int auditionLane = 0,
                            int outputChannels = 2, bool realtime = false, const HardwareOutputLayout* = nullptr,
                            bool extendContinuousScenes = false);
    static void silence(float* const*, int channels, int count);
    static juce::String renderClip(const Clip&, float* left, float* right, int frames, int64_t start, double rate, TempoMap timing = {120, {}, {}});

private:
    using Block = std::array<float, blockSize>;
    struct LatencyPlan
    {
        std::array<int, 64> channel {}, input {}, dryDelay {}, sendDelay {};
        std::array<int, 64> cueDelay {}, keyDryDelay {};
        std::array<std::array<int, BusSend::maxSlots>, 64> auxiliaryDelay {}, keyAuxiliaryDelay {};
        std::array<uint16_t, 64> skipped {};
        std::bitset<64> processedKeys;
        uint16_t skippedMaster = 0;
        int master = 0, mix = 0;
        bool operator==(const LatencyPlan&) const = default;
    };
    struct CompensationDelay
    {
        struct Sample
        {
            float left = 0, right = 0, gain = 1, pan = 0;
            std::array<float, 2> at(BusSend::Point) const;
        };
        CompensationDelay();
        void reset() { cursor = ready = 0; }
        void push(Sample);
        std::array<float, 2> tap(int delay, BusSend::Point = BusSend::Point::postPan) const;
        std::vector<Sample> samples;
        int cursor = 0, ready = 0;
    };
    struct KeyDelay
    {
        KeyDelay();
        void reset() { cursor = ready = 0; }
        void push(float left, float right);
        float tap(int delay) const;
        std::array<float, 2> read(int delay) const;
        std::vector<std::array<float, 2>> samples;
        int cursor = 0, ready = 0;
    };
    struct KeySignal
    {
        const KeyDelay* raw = nullptr;
        const CompensationDelay* processed = nullptr;
        BusSend::Point point = BusSend::Point::preFader;
        int arrival = 0;
        std::array<float, 2> read(int delay) const;
        float tap(int delay) const;
    };
    struct NativeEffects
    {
        explicit NativeEffects(double rate);
        void reset();
        juce::Reverb reverb;
        float low[2] {};
        std::array<DynamicsProcessorState, DynamicsSettings::names.size()> dynamics;
        std::array<DynamicsProcessor, DynamicsSettings::names.size()> dynamicsOrder = DynamicsSettings::defaultOrder;
        bool quick = true;
        bool usedReverb = false;
    };
    // Keep an entire take's burst, plus a release for every key and pedal.
    static constexpr size_t liveCapacity = MidiPattern::maxEvents + 16 * (128 + 4);
    struct PendingEvent
    {
        int frame;
        std::array<juce::uint8, 3> data {};
        juce::uint8 size;
        bool note() const { return (data[0] & 0xe0) == 0x80; }
    };
    bool midiOverload = false;
    struct Channel
    {
        explicit Channel(double rate);
        void reset(bool keepPendingMidi = false, bool keepLoudness = false);
        NativeEffects mixerEffects, preEffects, postEffects;
        GraphicEqFilter equalizer;
        MidiVoiceBank voices;
        AnalogSynth analog;
        DrumKit drums;
        SampleVoices sampler;
        GuitarRigProcessor guitar;
        std::vector<PendingEvent> pendingMidi;
        studio::LiveMidiProcessor liveMidi;
        bool releasePendingInput = false;
        int64_t nextMidiFrame = -1;
        int64_t idleSynthFrame = 0;
        int synthArpRate = -1;
        std::array<float, 2> peaks {};
        Block groupLeft {}, groupRight {};
        CompensationDelay compensation;
        KeyDelay key, program;
        juce::Uuid previousKey = juce::Uuid::null();
        studio::SidechainTap previousKeyTap = studio::SidechainTap::preEffects;
        std::unique_ptr<MasterSpectrum> spectrum;
        std::unique_ptr<studio::TrackAnalysis> analysis;
        bool usedGraphicEq = false;
    };
    void processNativeEffects(NativeEffects&, const Track&, const MixSettings&, AutomationStage,
                              Block& left, Block& right, int count, int64_t start, const KeySignal* key = nullptr,
                              int keyDelay = 0, int macroChannel = -2);
    void processAutomationStage(NativeEffects&, const Track&, AutomationStage, Block& left, Block& right,
                                 int count, int64_t start);
    void processEffects(Channel&, const Track&, const Arrangement&, Block& left, Block& right,
                        int count, int64_t start, uint16_t skipped, bool timeline, bool transportPlaying,
                        const GroupRouting&, const LatencyPlan&, size_t trackIndex,
                        const KeySignal* key = nullptr, int keyDelay = 0);
    void processSelectedKeyBus(const Arrangement&, const GroupRouting&, const LatencyPlan&, size_t track,
                               Block& left, Block& right, int count, int64_t start, bool timeline, bool transportPlaying);
    static int keyArrival(const Arrangement&, const LatencyPlan&, studio::SidechainRoute);
    KeySignal keySignal(const Arrangement&, const LatencyPlan&, studio::SidechainRoute) const;

    static LatencyPlan latencyPlan(const Arrangement&, const GroupRouting&, bool align, const LowLatencyRouting&,
                                   const studio::HardwareInsertBlock* = nullptr);
    void renderBlock(const Arrangement&, const GroupRouting&, const LatencyPlan&, float* const*,
                     int channels, int count, int64_t start, bool timeline, int midiOffset,
                     const MixerInput::Tracks* inputs, MixerTimelineInput* timelineInput, bool transportPlaying,
                     const std::bitset<64>& silentClips, const studio::LauncherMixSources* launcher, studio::MixerInternalCapture* capture,
                     int hardwareOffset = -1);
    struct OutputTap
    {
        int firstChannel;
        OutputControl::Point point;
        float leftGain, rightGain;
    };
    struct OutputTaps
    {
        std::array<OutputTap, OutputControl::maxChannels / 2> values {};
        size_t size = 0;
    };
    void prepareOutputTaps(const Arrangement&, int channels);
    void mixOutputTaps(const OutputTaps&, float* const*, int frame, const CompensationDelay::Sample&,
                       const std::array<float, 2>& beforeEffects = {}) const;
    HardwareOutputLayout hardwareOutputs;
    studio::HardwareInsertBlock* hardwareInsert = nullptr;
    std::unique_ptr<std::array<OutputTaps, 65>> outputTaps;
    bool advancedOutput = false;
    juce::Range<int64_t> loopFrames;
    juce::Optional<juce::AudioPlayHead::LoopPoints> loopPoints;
    const double rate;
    const bool limitOutput;
    const float toneCoefficient, attack, release;
    struct ClipMix { Block left {}, right {}; };
    std::vector<std::array<ClipMix, 2>> clipMix;
    std::vector<std::unique_ptr<Channel>> strips;
    std::array<std::unique_ptr<Channel>, 64> selectedKeyBuses;
    std::unique_ptr<studio::HostModulationMix> keyModulation;
    Channel masterStrip;
    std::unique_ptr<studio::HostMacroMix> hostMacros = std::make_unique<studio::HostMacroMix>();
    std::unique_ptr<studio::HostModulationMix> hostModulation = std::make_unique<studio::HostModulationMix>();
    AnalysisTap analysisTap;
    std::unique_ptr<juce::AudioBuffer<float>> diskScratch = std::make_unique<juce::AudioBuffer<float>>(2, 2048);
    bool realtimeDisk = false;
    void checkOfflinePlugin(const PluginSlot&);
    juce::String failedPlugin;
    const AudioSource* unreadableMedia = nullptr;
    juce::MidiBuffer scheduledMidiEvents, scheduledNoteOns, pendingMidiScratch;
    MidiControllerChase chasedControllers;
    std::vector<const MidiClip*> scheduledMidiClips;
    juce::Reverb sharedReverb;
    bool usedSharedReverb = false;
    std::array<std::vector<float>, 2> delayLine;
    double delayLength = 0;
    int delayPosition = 0, delayFilled = 0;
    std::array<float, 2> outputPeaks {};
    bool clipped = false;
    LatencyPlan previousLatency;
    LowLatencyRouting lowLatency;
    int64_t nextOutputFrame = -1;
    std::optional<std::pair<juce::Uuid, SynthSettings>> synthPreview;
    int auditionTrack = -1, auditionLane = 0;
};

struct StereoWaveform
{
    std::vector<WaveformPeak> points;
    double duration = 0;
    double secondsPerPoint = 0;

    static StereoWaveform render(const Arrangement&, double rate, const std::atomic<bool>& cancelled);
};
