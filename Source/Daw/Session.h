#pragma once

#include "../Shared/Dsp/PitchTuner.h"
#include "../Shared/Ui/TrackBadge.h"
#include "../Shared/Dsp/DynamicsSettings.h"
#include "InputEffect.h"
#include "SoundDesign.h"
#include "AudioLoop.h"
#include "ClipProcessing.h"

#include "ProjectView.h"
#include <map>

#include "../Shared/Dsp/GraphicEq.h"
#include "../Inserts/BuiltIn/AnalogSynth.h"
#include "AutoBass.h"
#include "AutoScore.h"
#include "AutomationFields.h"
#include "ChordTrack.h"
#include "Drummer.h"
#include "TransientAnalysis.h"
#include "HostMacros.h"
#include "VcaGroups.h"
#include "PluginAutomation.h"
#include "CueRouting.h"
#include "OutputControl.h"
#include "MonitorRouting.h"
#include "HardwareInsert.h"
#include "SidechainTap.h"
#include "SongMetadata.h"
#include "MidiPattern.h"
#include "MidiProcessors.h"
#include "MidiScaleLock.h"
#include "TempoMap.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <deque>
#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <variant>
#include <vector>

struct AutoPianoOptions;
struct PerformanceDownbeat;

struct ProjectAudioRates
{
    static constexpr std::array<int, 6> choices {44100, 48000, 88200, 96000, 176400, 192000};
    int working = 48000, recording = 48000, exportRate = 0, recordingBits = 32;
    int resolvedExport() const { return exportRate == 0 ? working : exportRate; }
    static juce::String label(double hz)
    {
        return juce::String(hz / 1000.0, juce::roundToInt(hz) % 1000 == 0 ? 0 : 1) + " kHz";
    }
    static bool supports(int hz)
    {
        for (const auto value : choices)
            if (hz == value) return true;
        return false;
    }
    static bool supportsBitDepth(int bits) { return bits == 16 || bits == 24 || bits == 32; }
    bool isValid() const
    {
        return supports(working) && supports(recording) && (exportRate == 0 || supports(exportRate)) && supportsBitDepth(recordingBits);
    }
    bool operator==(const ProjectAudioRates&) const = default;
};

struct MixSettings
{
    static constexpr float minimumGainAutomationReference = 1.0f / 1024.0f;
    float gain = 1, pan = 0, eq = 0, compression = 0, reverb = 0;
    bool muted = false, solo = false, effectsEnabled = true;
    GraphicEq graphicEq {};
    float sharedReverbSend = 0, sharedReverbReturn = 1;
    DynamicsSettings dynamics;
    float sharedDelaySend = 0, sharedDelayReturn = 1;
    float gainAutomationReference = 1;
    bool operator==(const MixSettings&) const = default;
    enum class Fader { gain, balance, tone, reverb, compression };

    static void setMixValue(MixSettings& mix, Fader field, float value)
    {
        switch (field)
        {
            case Fader::gain: mix.gain = juce::Decibels::decibelsToGain(value); break;
            case Fader::balance: mix.pan = value / 100.0f; break;
            case Fader::tone: mix.eq = value; break;
            case Fader::reverb: mix.reverb = value / 100.0f; break;
            case Fader::compression: mix.compression = value / 100.0f; break;
        }
    }
};

class PluginRuntime;

struct PluginSlot
{
    juce::String name, description;
    std::shared_ptr<const juce::MemoryBlock> savedState;
    std::shared_ptr<PluginRuntime> live;
    bool bypassed = false;
    juce::String vst3ClassId, vst3Vendor;
    std::shared_ptr<const juce::MemoryBlock> vst3Preset;
    std::vector<PluginAutomation> automation;
    juce::Uuid sidechainSource {juce::Uuid::null()};
    studio::SidechainTap sidechainTap = studio::SidechainTap::preEffects;
    bool reloadInHistory = false;
    std::vector<PluginTimelineLane> timelineLanes;
    juce::Uuid id;
    bool operator==(const PluginSlot&) const = default;
};

struct PluginHistoryEdit
{
    std::shared_ptr<PluginRuntime> runtime;
    std::shared_ptr<const juce::MemoryBlock> openingState;
};

struct TimeRange
{
    double start = 0, end = 0;
    double length() const { return end - start; }
    bool valid() const { return end > start; }
    bool operator==(const TimeRange&) const = default;
};

struct TimelineMarker
{
    juce::String name;
    double time = 0;
    std::optional<double> end;
    bool operator==(const TimelineMarker&) const = default;
};

inline float automationBaseline(const MixSettings& mix, AutomationParameter parameter)
{
    switch (parameter)
    {
        case AutomationParameter::gain: return mix.gainAutomationReference;
        case AutomationParameter::balance: return mix.pan;
        case AutomationParameter::tone: return mix.eq;
        case AutomationParameter::reverb: return mix.reverb;
        case AutomationParameter::compression: return mix.compression;
        case AutomationParameter::preGain: case AutomationParameter::postGain: return 1;
        default: return 0;
    }
}
inline const Envelope emptyAutomationEnvelope;

enum class RippleMode { off, track, allTracks };
enum class ClipDropAction { keepOverlap = 1, push, insertAfter, replace };
enum class ExportFormat { wav = 1, flac, mp3, aiff, vorbis };
enum class ExportPhase { rendering, encoding, finishing, collecting, archiving };
using ExportProgress = std::function<bool(double, ExportPhase)>;

struct BusSend
{
    static constexpr size_t maxSlots = 4;
    enum class Point { postPan, preFader, postFader };
    static constexpr std::array pointNames {"Post-pan", "Pre-fader", "Post-fader"};
    juce::Uuid bus = juce::Uuid::null();
    float gain = 0.25f;
    Point point = Point::postPan;
    const char* pointName() const { return pointNames[static_cast<size_t>(point)]; }
    bool operator==(const BusSend&) const = default;
};

struct Track
{
    static constexpr int colourPresets = 64;
    juce::String name;
    MixSettings mix;
    juce::String inputDevice;
    int inputChannel = 0;
    std::vector<PluginSlot> plugins;
    juce::Uuid id {};
    int colourIndex = 0;
    TrackBadge badge = TrackBadge::initial;
    std::array<Envelope, static_cast<size_t>(AutomationParameter::count)> automation;
    double recordingOffset = 0;
    bool monitor = false, frozen = false;
    int colourPreset = -1;
    bool isMidi = false;
    juce::String midiInput, midiInputName;
    studio::MidiProcessorSettings midiProcessors;
    studio::ScaleLockMode midiScaleLock = studio::ScaleLockMode::highlight;
    std::optional<PluginSlot> instrument;
    std::optional<SynthSettings> synth;
    bool drumKit = false, drummerFollow = true;
    int drummerStyle = 0;
    bool stereoInput = false;
    bool duplicateInput = false;
    juce::Uuid internalInputSource{juce::Uuid::null()};
    InputEffect inputEffect = InputEffect::none;
    bool printInputEffect = false;
    bool isGroup = false;
    juce::Uuid outputGroup = juce::Uuid::null();
    std::array<BusSend, BusSend::maxSlots> sends;
    juce::Uuid dynamicsKey = juce::Uuid::null();
    studio::SidechainTap dynamicsKeyTap = studio::SidechainTap::preEffects;
    std::array<AutomationLaneSettings, automationLaneCount> automationLanes;
    std::optional<AutomationLaneMask> automationVisibility;
    AutomationLaneMask hiddenAutomationLanes = 0;
    bool followSectionTranspose = false;
    std::optional<SampleInstrument> sampleInstrument;
    std::optional<GuitarRig> guitarRig;
    std::optional<PatchMacros> patchMacros;
    std::optional<studio::HostMacroBank> hostMacros;
    juce::Uuid editGroup {juce::Uuid::null()};
    EditLock editLock = EditLock::none;
    CueSends cueSends;
    std::shared_ptr<const studio::AutoScore> autoScore;
    bool autoScoreVisible = true;

    AutomationLaneMask existingAutomationLanes(AutomationLaneMask legacyVisibility = 0) const
    {
        auto lanes = hiddenAutomationLanes | automationVisibility.value_or(legacyVisibility);
        for (size_t lane = 0; lane < automationLaneCount; ++lane)
            if (!automation[lane].empty() || automationLanes[lane] != AutomationLaneSettings{})
                lanes |= 1u << lane;
        return lanes;
    }

    bool hasStagedAutomation() const
    {
        if (((automationVisibility.value_or(0) | hiddenAutomationLanes) & ~mixerAutomationLaneBits) != 0)
            return true;
        for (size_t lane = automationParametersPerStage; lane < automationLaneCount; ++lane)
            if (!automation[lane].empty() || automationLanes[lane] != AutomationLaneSettings{}) return true;
        return false;
    }

    const Envelope& activeAutomation(AutomationParameter parameter) const
    {
        const auto lane = static_cast<size_t>(parameter);
        return automationLanes[lane].bypassed ? emptyAutomationEnvelope : automation[lane];
    }

    bool hasGainAutomation() const { return !activeAutomation(AutomationParameter::gain).empty(); }
    void preserveAbsoluteGainAutomation()
    {
        if (automation[static_cast<size_t>(AutomationParameter::gain)].empty()) return;
        if (mix.gain >= MixSettings::minimumGainAutomationReference) mix.gainAutomationReference = mix.gain;
        else if (hasGainAutomation()) mix.gain = 1;
    }
    bool acceptsAudio() const { return !isMidi && !isGroup; }
    bool usesSidechain(const juce::Uuid& source) const
    {
        return !source.isNull() && (dynamicsKey == source ||
            std::any_of(plugins.begin(), plugins.end(), [&](const auto& slot) { return slot.sidechainSource == source; }));
    }
    float sendGainTo(const juce::Uuid& bus) const
    {
        if (!mix.effectsEnabled || bus.isNull()) return 0;
        for (const auto& send : sends)
            if (send.bus == bus) return send.gain;
        return 0;
    }
    bool usesInputPair() const { return stereoInput && !duplicateInput; }
    bool hasInternalInput() const { return !internalInputSource.isNull(); }
    bool hasOnScreenMidiInput() const { return isMidi && drumKit; }

    InputEffect recordedInputEffect() const
    {
        return printInputEffect && !hasInternalInput() ? inputEffect : InputEffect::none;
    }
};

struct WaveformPeak
{
    std::array<float, 2> low {}, high {};

    void include(const juce::AudioBuffer<float>& samples, int first, int count)
    {
        for (int channel = 0; channel < samples.getNumChannels(); ++channel)
        {
            const auto index = static_cast<size_t>(channel);
            const auto range = juce::FloatVectorOperations::findMinAndMax(samples.getReadPointer(channel, first), count);
            low[index] = std::min(low[index], range.getStart());
            high[index] = std::max(high[index], range.getEnd());
        }
    }
};

inline auto* pluginAutomationSlot(auto& track, int insert)
{
    if (insert == -1) return track.instrument ? &*track.instrument : nullptr;
    return juce::isPositiveAndBelow(insert, static_cast<int>(track.plugins.size())) ?
        &track.plugins[static_cast<size_t>(insert)] : nullptr;
}

class DiskRecording;

struct AudioSource
{
    juce::String name;
    juce::Uuid id;
    juce::AudioBuffer<float> samples;
    double rate = 0;
    std::vector<WaveformPeak> peaks;
    juce::File externalFile;
    juce::File backingFile;
    int64_t backingSize = 0;
    juce::Time backingModified;
    juce::String format = "WAV";
    int bitDepth = 32;
    bool floatingPoint = true;

    std::shared_ptr<DiskRecording> disk;
    bool temporaryRecording = false;
    int frameCount() const;
    int channels() const;
    bool readSamples(juce::AudioBuffer<float>& output, int destination, int from, int count) const;
    double duration() const { return frameCount() / rate; }
};

enum class FadeShape { linear, smooth, slowStart, fastStart, count };

inline float fadeAmplitude(FadeShape shape, float progress) noexcept
{
    const auto position = std::clamp(progress, 0.0f, 1.0f);
    switch (shape)
    {
        case FadeShape::smooth: return position * position * (3.0f - 2.0f * position);
        case FadeShape::slowStart: return position * position;
        case FadeShape::fastStart: return position * (2.0f - position);
        default: return position;
    }
}

struct OfflineFxTake;
struct CompoundAudioClip;

struct Clip
{
    static constexpr int frozenLane = -1;
    static constexpr int maxTakeLane = 64;
    static constexpr float legacyMaxGain = 2.0f, maxGain = 16.0f;
    static constexpr float minimumGainDb = -60.0f, maximumGainDb = 24.0f;
    static constexpr double maxLoopOffset = 14400;
    static constexpr size_t maxGainPoints = 256;
    std::shared_ptr<const AudioSource> source;
    double start = 0;
    double in = 0;
    double out = 0;
    float gain = 1;
    bool muted = false;
    int track = 0;
    double fadeIn = 0, fadeOut = 0;
    int lane = 0;
    // A section can start or end partway through an existing fade.
    double fadeInOffset = 0, fadeOutOffset = 0;
    FadeShape fadeInShape = FadeShape::linear, fadeOutShape = FadeShape::linear;
    bool invertedPolarity = false;
    juce::String name;
    std::optional<double> syncPoint;
    juce::Uuid clipGroup {juce::Uuid::null()};
    EditLock editLock = EditLock::none;
    std::optional<AudioLoop> loop;
    Envelope gainEnvelope;
    std::shared_ptr<const OfflineFxTake> offlineFx;
    std::shared_ptr<const CompoundAudioClip> compound;
    std::shared_ptr<const studio::ClipProcessHistory> processHistory;
    bool starred = false;
    std::optional<CompSource> compSource;
    juce::Uuid launcherSource {juce::Uuid::null()};

    bool hasProcessHistory() const { return processHistory && source && processHistory->rendered == source->id; }

    const juce::String& displayName() const { return name.isNotEmpty() ? name : source->name; }

    bool hasCustomFadeOrPolarity() const
    {
        return fadeInShape != FadeShape::linear || fadeOutShape != FadeShape::linear || invertedPolarity;
    }
    bool validPlaybackSettings() const
    {
        const auto valid = [](FadeShape shape) {
            return juce::isPositiveAndBelow(static_cast<int>(shape), static_cast<int>(FadeShape::count));
        };
        return std::isfinite(gain) && gain >= 0 && gain <= maxGain && valid(fadeInShape) && valid(fadeOutShape) &&
               name.length() <= 120 && (!syncPoint || (source && std::isfinite(*syncPoint) &&
                   *syncPoint >= 0 && *syncPoint <= source->duration() && !loop)) && validGainEnvelope();
    }

    bool validGainEnvelope() const
    {
        if (gainEnvelope.size() > maxGainPoints) return false;
        auto last = -1.0;
        for (const auto& point : gainEnvelope)
        {
            if (!std::isfinite(point.time) || point.time <= last || point.time < 0 || point.time > 3600 ||
                !std::isfinite(point.value) || point.value < 0 || point.value > 4) return false;
            last = point.time;
        }
        return true;
    }

    double sourceLimit() const { return loop ? maxLoopOffset : source->duration(); }
    bool validSourceBounds() const
    {
        return source && std::isfinite(in) && std::isfinite(out) && in >= 0 && out > in && out <= sourceLimit() + 1e-9 &&
               (!loop || (std::isfinite(loop->begin) && std::isfinite(loop->end) && loop->begin >= 0 &&
                          loop->end <= source->duration() && loop->length() >= 1.0 / source->rate &&
                          (loop->cycleBeats == 0 || (std::isfinite(loop->cycleBeats) && loop->cycleBeats >= 1.0 / 64 && loop->cycleBeats <= 128))));
    }

    double sourceTime(double offset) const { return loop ? loop->sourceTime(in + offset) : in + offset; }
    double sourceOffset(double offset, TempoMap timing) const
    {
        return in + (loop && loop->followsTempo() ?
            (timing.quarterAtTime(start + offset) - timing.quarterAtTime(start)) * loop->sourceSecondsPerBeat() : offset);
    }
    double sourceTime(double offset, TempoMap timing) const
    {
        return loop ? loop->sourceTime(sourceOffset(offset, timing)) : in + offset;
    }

    double end() const { return start + (out - in); }
    double duration() const { return out - in; }
    std::optional<double> visibleSyncOffset() const
    {
        return syncPoint && *syncPoint >= in && *syncPoint < out ? std::optional{*syncPoint - in} : std::nullopt;
    }
    void rememberAudioBeforeEdit();
    bool hasEditableOfflineChain() const;
    void normalizeFades();
    Clip section(double start, double end, TempoMap timing = {120, {}, {}}) const;
    bool operator==(const Clip&) const = default;
};

struct OfflineFxTake
{
    Clip dry;
    std::vector<PluginSlot> chain;
    std::shared_ptr<const AudioSource> beforeEdit;
};

struct CompoundAudioClip
{
    static constexpr size_t maxEvents = 4096;
    double origin = 0;
    std::vector<Clip> events;
};

struct AlternativeContent
{
    std::vector<Clip> audio;
    std::vector<MidiClip> midi;
};

struct TrackAlternatives
{
    static constexpr size_t legacyMaximumStored = 7, maximumStored = 1023;
    struct Stored
    {
        juce::String name;
        std::shared_ptr<const AlternativeContent> content;
        juce::Uuid compGroup{juce::Uuid::null()};
    };
    juce::String activeName = "Main";
    std::vector<Stored> stored;
    int lastRecordingTake = 0;

    int recordingTakeCount() const
    {
        if (lastRecordingTake == 0) return 0;
        const auto previous = std::count_if(stored.begin(), stored.end(), [](const Stored& entry) { return entry.compGroup.isNull(); });
        return previous > 0 ? static_cast<int>(previous) + 1 : 0;
    }
};

namespace studio { struct ClipLauncherGrid; struct LauncherPlayback; struct LauncherMixSources; struct LauncherCapture; struct HostModulationGraph; struct TrackImportCatalog; struct TrackImportPlan; struct TrackImportResult; struct HardwareInsertEngine; }

namespace studio { struct SelectedRender; struct SelectedRenderOptions; }

struct Arrangement
{
    std::vector<Clip> clips;
    std::vector<Track> tracks;
    Track master {"Master", {}, {}, 0, {}};
    double bpm = 120;
    TimeSignature signature;
    uint64_t revision = 0;
    TimeRange range;
    std::vector<TimelineMarker> markers;
    std::vector<MidiClip> midiClips;
    std::vector<ChordEvent> chords;
    std::vector<TempoChange> tempoChanges;
    std::shared_ptr<const studio::HostModulationGraph> hostModulation;
    std::map<juce::Uuid, TrackAlternatives> trackAlternatives;
    CueMasters cueMasters = defaultCueMasters;
    OutputControl outputControl;
    studio::HardwareInsertSettings hardwareInsert;
    std::optional<std::vector<TrackFolder>> folderHistory;
    std::shared_ptr<const studio::ClipLauncherGrid> clipLauncher;
    studio::VcaBank vcaGroups;
    // Offline selections retain controller banks in project order without adding audio routes.
    std::vector<studio::HostMacroBank> renderMacroBanks;
    std::bitset<64> sidechainOnly; // Selective offline renders only.
    std::shared_ptr<const studio::SelectedRender> selectedRender;
    TempoMap timing() const { return {bpm, signature, tempoChanges}; }
};

struct AssistantMixEdit { int track; float gain, pan; bool muted, solo; };
enum class AssistantTransport { none, play, pause, stop };
struct WarpPoint { double source = 0, target = 0; };
struct LowLatencyRouting
{
    std::bitset<64> monitored;
    int budgetSamples = -1;
};

inline int transposedMidiKey(const MidiClip& clip, const Track& track, TempoMap timing, double beat, int key)
{
    return key + clip.transpose + (track.followSectionTranspose ? timing.atQuarter(beat).overrides.transpose : 0);
}
struct AssistantClipEdit { int clip; double fadeIn, fadeOut; bool muted; };
struct ArrangementGain
{
    int track;
    Envelope points;
    AutomationLaneMask visible = 0;
};

inline bool canArrangeTrack(const Track& track)
{
    constexpr auto lane = static_cast<size_t>(AutomationParameter::gain);
    return !track.isGroup && !track.frozen && track.editLock == EditLock::none &&
           !track.mix.muted && track.mix.gain > 0 && track.automation[lane].empty() &&
           !track.automationLanes[lane].bypassed;
}

struct InsertChainEdit
{
    int track = -1;
    juce::Uuid channel;
    std::vector<PluginSlot> before, after;
    bool enableEffects = false;
    std::vector<std::pair<std::shared_ptr<PluginRuntime>, uint64_t>> pluginVersions;
};
struct ProjectEdits
{
    uint64_t revision = 0;
    std::vector<AssistantMixEdit> mixes;
    std::vector<AssistantClipEdit> clips;
    std::vector<std::pair<int, bool>> midiMutes;
    std::vector<juce::String> audioTracks;
    std::vector<std::pair<int, int>> trackMoves; // Original track index and relative destination.
    std::vector<int> trackRemovals; // Original track indices.
    std::vector<InsertChainEdit> insertChains;
    std::vector<ArrangementGain> arrangementGains;
    std::vector<TimelineMarker> songSections;
    std::optional<double> tempo;
    AssistantTransport transport = AssistantTransport::none;

    bool changesProject() const
    {
        return !mixes.empty() || !clips.empty() || !midiMutes.empty() || !audioTracks.empty() || !trackMoves.empty() ||
               !trackRemovals.empty() || !insertChains.empty() || !arrangementGains.empty() || !songSections.empty() || tempo;
    }
    bool hasActions() const { return changesProject() || transport != AssistantTransport::none; }
};

struct ProjectSaveOrigin
{
    juce::File file;
    juce::String stamp;
};

struct ProjectLoadInfo
{
    ProjectView view;
    bool historyIncomplete = false;
    juce::File recoveryTarget;
    ProjectSaveOrigin manifestOrigin;
    juce::String title;
    std::map<juce::Uuid, juce::File> audioFiles;
    juce::File missingAudio;
    bool relinkedAudio = false;
    juce::StringArray recoveredDynamicsTracks;
    juce::StringArray exchangeWarnings;
};

enum class ProjectLoadPhase { manifest, audio, history, plugins, workspace };
using ProjectLoadProgress = std::function<void(ProjectLoadPhase, double)>;

enum class TrackPatchScope { full, mixAndFx };

struct PreparedProject
{
    size_t nextPluginTrack = 0;
    Arrangement arrangement;
    ProjectLoadInfo info;
    ProjectAudioRates rates;
    juce::String memo;
    SongMetadata metadata;
    std::vector<Arrangement> undo, redo;
    TrackPatchScope patchScope = TrackPatchScope::full;
    ProjectSaveOrigin saveOrigin;
};

enum class ProjectSaveMode { regular, portable, templateProject, recoverPrevious, recovery };

struct ProjectSaveSnapshot
{
    Arrangement project;
    juce::String memo;
    ProjectAudioRates rates;
    SongMetadata metadata;
    std::vector<Arrangement> undo, redo;
    uint64_t settingsRevision = 0, plugInChanges = 0;
    ProjectSaveOrigin origin;
    bool keepRecoveryFallback = false;
    std::function<bool()> continueWriting;
};

// Live VST3 states are collected on the message thread before a snapshot is written.
class ProjectSavePreparation
{
public:
    explicit ProjectSavePreparation(ProjectSaveSnapshot);
    ProjectSavePreparation(const ProjectSavePreparation&) = delete;
    ProjectSavePreparation& operator=(const ProjectSavePreparation&) = delete;
    bool captureNextPlugin();
    ProjectSaveSnapshot snapshot;

private:
    struct Plugin
    {
        std::vector<PluginSlot*> slots;
        uint64_t currentReferences = 0;
    };
    std::vector<Plugin> plugins;
    size_t nextPlugin = 0;
};

struct ProjectSummary
{
    juce::String title, memo;
    int tracks = 0;
    double tempo = 120;
};

struct ProjectMilestone
{
    juce::Uuid id = juce::Uuid::null(), parent = juce::Uuid::null();
    juce::String name, note;
    int64_t createdAt = 0;
    int tracks = 0, audioClips = 0, midiClips = 0;
};

struct TrackLevels
{
    std::array<float, 2> peaks {};
    bool stereo = false;

    float maximum() const { return std::max(peaks[0], peaks[1]); }
    bool operator==(const TrackLevels&) const = default;
};

struct Meters
{
    std::vector<TrackLevels> tracks;
    TrackLevels master {{}, true};
    bool clipped = false;
};

class Mixer;
struct MixerInput;
class RateBridge;
struct InstrumentBounce;
namespace studio { struct MixerInternalCapture; class CaptureRateTransfer; }

// A mono stream from an independently clocked input device.
class CaptureInput
{
public:
    virtual ~CaptureInput() = default;
    virtual void read(float* destination, int frames, double outputRate) noexcept = 0;
    // A false result invalidates the whole block for every track sharing this input.
    virtual bool readForTake(float* destination, int frames, double outputRate) noexcept
    {
        read(destination, frames, outputRate);
        return true;
    }
    virtual double delaySeconds() const noexcept = 0;
    virtual bool available() const noexcept = 0;
    virtual double sampleRate() const noexcept { return 0; }
    virtual void beginReadBatch(uint64_t, double /* playbackBlockSeconds */) noexcept {}
};

struct CaptureLane
{
    CaptureInput* input = nullptr;
    int channel = 0;
    uint64_t stream = 0;
    bool operator==(const CaptureLane& other) const
    {
        return input == other.input && (input != nullptr || (channel == other.channel && stream == other.stream));
    }
    bool directAvailable(int channels, uint64_t generation) const
    {
        return (stream == 0 || stream == generation) && juce::isPositiveAndBelow(channel, channels);
    }
};

struct RecordRoute
{
    int track = -1;
    int channel = 0;
    std::shared_ptr<CaptureInput> input;
    bool midi = false;
    bool stereo = false;
    std::shared_ptr<CaptureInput> rightInput;
    bool monitorAudible = true;
    bool meterInput = true;
    uint64_t directStream = 0;
    bool duplicateInput = false;
    bool computerMidi = false;
    juce::Uuid internalSource{juce::Uuid::null()};
    int internalTrack = -1;

    bool isInternal() const { return !internalSource.isNull(); }
    int channels() const { return midi ? 0 : stereo ? 2 : 1; }
    int sourceChannels() const { return isInternal() ? 0 : duplicateInput && stereo && !midi ? 1 : channels(); }
    CaptureLane lane(int index) const
    {
        if (duplicateInput) index = 0;
        return {index == 0 ? input.get() : rightInput.get(), channel + index, directStream};
    }
    int findLane(const CaptureLane& source) const
    {
        for (int index = 0; index < sourceChannels(); ++index)
            if (lane(index) == source)
                return index;
        return -1;
    }
    bool available(int directChannels, uint64_t generation) const
    {
        for (int index = 0; index < sourceChannels(); ++index)
        {
            const auto source = lane(index);
            if (source.input ? !source.input->available() : !source.directAvailable(directChannels, generation))
                return false;
        }
        return true;
    }
};

namespace studio { struct PitchDetail; }

class Session final : public juce::AudioIODeviceCallback
{
public:
    enum class Purpose { arrangement, autoLooper };
    explicit Session(Purpose = Purpose::arrangement);
    ~Session() override;
    static constexpr double maxTime = 3600.0;
    static constexpr int64_t memoryLimit = 4LL << 30;

    juce::String importAudio(const juce::File&, double start);
    juce::String appendAudio(const juce::File&, int track);
    juce::String replaceClipAudio(const juce::File&, int clip);
    enum class BatchSampleScope { selectedClips, sameSourceOnTrack };
    enum class BatchSampleAction { newLayer, replaceInPlace };
    static std::vector<int> batchSampleMatches(const Arrangement&, int anchor, const std::vector<int>& selection, BatchSampleScope);
    juce::String applyBatchSample(const juce::File&, const std::vector<int>& matches, BatchSampleAction, uint64_t expectedRevision);
    juce::String pasteClip(Clip, int track, double start, int& index);
    juce::String pasteClips(std::vector<Clip>, int track, double start, std::vector<int>& indices, bool fromSelection = false);
    juce::String pasteTrack(Track, std::vector<Clip>, int index);
    bool canSplitStereoTrack(int index, bool keepSource) const;
    juce::String splitStereoTrack(int index, bool keepSource, bool& insertsNeedReload);
    juce::String exportWav(const juce::File&, int sampleRate = 0, int bits = 24) const;
    juce::String exportStems(const juce::File& folder, std::optional<juce::Uuid> track, TimeRange,
                             int sampleRate, int bits, juce::File& exportedFolder) const;
    struct ExportRequest
    {
        juce::File destination, exported;
        std::vector<juce::File> protectedAudio;
        juce::String stemFolderName {"uDAW Stems"};
        Arrangement project;
        std::vector<size_t> tracks;
        TimeRange range;
        int working = 0, rate = 0, bits = 24;
        ExportFormat format = ExportFormat::wav;
        SongMetadata metadata;
        int vorbisQuality = 8;
        bool stems = false;
        juce::String run(const ExportProgress& progress = {});
    };
    struct RenderQueueItem
    {
        juce::String name;
        TimeRange range;
        bool mix = false, stems = false;
        std::vector<juce::Uuid> tracks;
    };
    struct RenderChecks
    {
        bool enabled = false;
        double loudness = -14.0, peak = -1.0;
        bool valid() const
        {
            return std::isfinite(loudness) && loudness >= -40 && loudness <= 0 &&
                std::isfinite(peak) && peak >= -12 && peak <= 0;
        }
    };
    struct RenderQueueRequest
    {
        juce::File destination, exported;
        std::vector<RenderQueueItem> items;
        std::optional<ExportRequest> mix, stems;
        size_t completed = 0;
        RenderChecks checks;
        juce::String run(const ExportProgress& = {});
    };
    juce::String prepareRenderQueue(RenderQueueRequest&, const juce::File&, std::vector<RenderQueueItem>,
                                    int sampleRate, int bits) const;
    juce::String prepareRenderQueue(RenderQueueRequest&, const juce::File&, std::vector<RenderQueueItem>,
                                    int sampleRate, int bits, RenderChecks) const;
    juce::String prepareExport(ExportRequest&, const juce::File&, int sampleRate, int bits,
                               ExportFormat = ExportFormat::wav, bool stems = false,
                               std::optional<juce::Uuid> track = {}, TimeRange range = {},
                               std::optional<SongMetadata> metadata = {}, int vorbisQuality = 8,
                               std::span<const juce::Uuid> filter = {}) const;
    juce::String saveProject(const juce::File&, bool copyAudio = true, const ProjectView& view = {},
                             bool* historyTrimmed = nullptr, const juce::File& recoveryTarget = {},
                             ProjectSaveMode mode = ProjectSaveMode::regular) const;
    juce::String openProject(const juce::File&, ProjectLoadInfo* = nullptr, const juce::File& relinkFolder = {},
                             bool skipPlugins = false, const ProjectSaveOrigin* previousOrigin = nullptr);
    static juce::String prepareProject(const juce::File&, PreparedProject&, const juce::File& relinkFolder = {},
                                       const ProjectLoadProgress& = {});
    static juce::String prepareDawProject(const juce::File&, PreparedProject&, const ProjectLoadProgress& = {});
    static juce::String inspectTrackImport(const juce::File&, studio::TrackImportCatalog&);
    static juce::String loadTrackImport(const studio::TrackImportCatalog&, const studio::TrackImportPlan&, PreparedProject&,
                                        std::map<juce::Uuid, juce::Uuid>& audioIds);
    juce::String installTrackImport(studio::TrackImportResult&&);
    static juce::String prepareTimelineProject(const juce::File&, PreparedProject&, const ProjectLoadProgress& = {},
                                              const std::atomic<bool>* cancel = nullptr);
    static juce::String reopenDiskAudio(const juce::File&, AudioSource&, const std::function<void(double)>& progress = {});
    static bool advanceProjectPlugins(PreparedProject&, double budgetMs);
    juce::String installProject(PreparedProject&&, bool skipPlugins);
    juce::String saveMilestone(const juce::File& project, const ProjectView&, ProjectMilestone&) const;
    juce::String savePortableProject(const juce::File& source, const juce::File& destination,
                                     const ProjectView&, bool* historyTrimmed = nullptr) const;
    ProjectSaveSnapshot snapshotForSave(ProjectSaveMode) const;
    std::optional<ProjectSaveSnapshot> snapshotAtEdit(int row, uint64_t revision, uint64_t settings) const;
    ProjectSaveSnapshot prepareProjectSave(ProjectSaveMode) const;
    static juce::String savePreparedProject(const ProjectSaveSnapshot&, const juce::File&, bool copyAudio,
                                            const ProjectView&, bool* historyTrimmed, ProjectSaveMode,
                                            const juce::File& portableSource, ProjectSaveOrigin* written = nullptr,
                                            const juce::File& recoveryTarget = {});
    void adoptProjectSave(ProjectSaveOrigin);
    struct PortableArchive
    {
        juce::String collect(const Session&, const juce::File& source, const ProjectView&);
        juce::String collect(const ProjectSaveSnapshot&, const juce::File& source, const ProjectView&);
        juce::String write(const std::function<bool()>& continueWriting = {}) const;
        ~PortableArchive();

        juce::File destination;
        bool historyTrimmed = false;

    private:
        juce::TemporaryFile staging {".udaw-archive"};
        juce::File loops;
        bool ownsStaging = false;
    };
    juce::String openMilestone(const juce::File& project, const juce::Uuid&, ProjectLoadInfo* = nullptr,
                               const juce::File& relinkFolder = {}, bool skipPlugins = false);
    static juce::String prepareMilestone(const juce::File& project, const juce::Uuid&, PreparedProject&,
                                         const juce::File& relinkFolder = {});
    static std::vector<ProjectMilestone> projectMilestones(const juce::File& project);
    static std::optional<ProjectSummary> inspectProject(const juce::File&);
    static juce::String renameProject(const juce::File&, const juce::String& title);
    static juce::File previousProjectFile(const juce::File&);
    static std::map<juce::Uuid, juce::File> projectAudioFiles(const juce::File&);
    std::vector<Clip> snapshot() const;
    Arrangement arrangement() const;
    struct SurfaceFeedback
    {
        struct Channel
        {
            juce::Uuid id;
            float gain, pan;
            bool muted, solo;
        };
        std::array<std::optional<Channel>, 8> bank;
        std::optional<Channel> selected;
        float masterGain = 1;
        int firstTrack = 0, lastBank = 0;
        bool playing = false, taking = false, looping = false;
    };
    SurfaceFeedback surfaceFeedback(int bank, int selectedTrack) const;
    uint64_t revision() const;
    void edit(int index, const Clip&, bool undoable = true);
    bool editClips(const std::vector<std::pair<int, Clip>>&, bool undoable = true);
    bool setClipEditLocks(const std::vector<int>&, const std::vector<juce::Uuid>& midi, EditLock);
    bool healAudioClips(int first, int second, int& merged);
    bool applyProjectEdits(const ProjectEdits&);
    bool applyClipDrop(const std::vector<std::pair<int, Clip>>&, ClipDropAction, int target,
                       double timeAdjustment, uint64_t expectedRevision, bool autoCrossfade = false);
    bool rippleTrim(int index, const Clip&, RippleMode, std::optional<uint64_t> expectedRevision = {});
    bool removeClips(const std::vector<int>&, RippleMode);
    enum class MixedClipEdit { move, mute, remove };
    bool editMixedClips(const std::vector<std::pair<int, Clip>>&, const std::vector<MidiClip>&,
                        MixedClipEdit, uint64_t revision, RippleMode ripple = RippleMode::off);
    enum class RangeEdit { copy, cut, remove, split, trim, silence, move };
    struct AutomationClipSpan
    {
        juce::Uuid track {juce::Uuid::null()};
        TimeRange interval;
    };
    struct RangeClipboard
    {
        struct MidiItem { int trackOffset; MidiClip clip; };
        std::vector<Clip> audio;
        std::vector<MidiItem> midi;
        std::vector<AutomationClipSpan> audioAutomation;
        std::vector<AutomationClipSpan> midiAutomation;
        bool empty() const { return audio.empty() && midi.empty(); }
    };
    juce::String editTrackRange(TimeRange, const std::vector<juce::Uuid>&, RangeEdit, RangeClipboard* = nullptr,
                                double moveStart = 0);
    juce::String pasteTrackRange(RangeClipboard, int track, double start);
    bool removeSilence(int index, const std::vector<TimeRange>& keep, uint64_t expectedRevision, int& first);
    bool addProcessedTake(int clip, TimeRange selection, std::shared_ptr<const AudioSource>, uint64_t expectedRevision, int& index,
                          std::shared_ptr<const OfflineFxTake> = {});
    bool replaceProcessedTake(int clip, std::shared_ptr<const AudioSource>, uint64_t expectedRevision, std::shared_ptr<const OfflineFxTake>);
    bool setLinkedTracks(const juce::Uuid& anchor, const std::vector<juce::Uuid>& members, uint64_t expectedRevision);
    static std::vector<int> linkedAudioClips(const Arrangement&, int anchor, bool aligned);
    bool crossfade(int first, int second);
    void remove(int index);
    int addTrack(juce::String inputDevice = {}, bool midi = false, bool group = false, bool drums = false,
                 int inputChannel = 0, bool stereoInput = false, bool duplicateInput = false, juce::String name = {});
    int applyRecordingSetup(Track draft, bool addTrack, uint64_t expectedRevision);
    bool setTrackOutput(const juce::Uuid& source, const juce::Uuid& group);
    bool applyRoutingMatrix(std::span<const Track>, uint64_t expectedRevision);
    bool setCueMixes(std::span<const Track>, CueMasters, uint64_t expectedRevision);
    bool setVcaGroups(const studio::VcaBank&, uint64_t expected, bool newGesture = true);
    bool setOutputControl(OutputControl, uint64_t expectedRevision);
    studio::MonitorSnapshot monitorSnapshot() const;
    void setMonitorControls(studio::MonitorControls);
    bool setMonitorDestination(studio::MonitorDestinationChoice);
    bool setMonitorReference(bool reference);
    studio::HardwareInsertSnapshot hardwareInsertSnapshot() const;
    juce::String setHardwareInsert(studio::HardwareInsertSettings, uint64_t expectedRevision);
    juce::String startHardwareCalibration();
    juce::String finishHardwareCalibration();
    juce::String armHardwareInsert();
    void cancelHardwareInsert();
    juce::String startHardwarePrint(TimeRange range);
    juce::String finishHardwarePrint(int& track);
    std::optional<bool> monitorReference() const;
    int addSynthTrack(double start, juce::String name = {});
    bool setMidiInstrument(const juce::Uuid&, std::optional<PluginSlot>);
    bool putMidiClip(MidiClip, std::optional<juce::Uuid> copiedFrom = {});
    bool addMuseMidi(MidiPattern, double beat, uint64_t expectedRevision);
    std::optional<juce::Uuid> compMidiTake(const juce::Uuid&, TimeRange = {});
    std::optional<juce::Uuid> duplicateLinkedMidiClip(const juce::Uuid&);
    bool makeMidiPatternIndependent(const juce::Uuid&);
    bool editMidiClips(std::vector<MidiClip> replacements, const std::vector<juce::Uuid>& removed = {},
                       std::optional<uint64_t> expectedRevision = {}, std::optional<juce::Uuid> copiedFrom = {});
    bool joinNextMidiClip(const juce::Uuid&);
    bool setFollowSectionTranspose(const juce::Uuid&, bool);
    std::optional<juce::Uuid> splitMidiClip(const juce::Uuid&, double time);
    bool removeMidiClip(const juce::Uuid&);
    bool separateMidiRepeats(const juce::Uuid&);
    juce::String installDrumPatterns(const juce::Uuid&, const DrummerOptions&, std::vector<MidiClip>, uint64_t expectedRevision);
    juce::String createBass(const juce::Uuid&, const AutoBassOptions&);
    juce::String createPiano(const juce::Uuid&, const AutoPianoOptions&);
    juce::String regenerateBandRegion(const juce::Uuid&, const BandDesign&, uint64_t revision);
    juce::String prepareInstrumentBounce(const juce::Uuid&, bool muteSource, InstrumentBounce&) const;
    juce::String finishInstrumentBounce(const InstrumentBounce&, int& destination);
    juce::String prepareTrackMerge(const std::vector<juce::Uuid>&, bool muteSources, InstrumentBounce&) const;
    juce::String finishTrackMerge(const InstrumentBounce&, int& destination);
    juce::String prepareRangeBounce(TimeRange, const std::vector<juce::Uuid>&, bool processed, InstrumentBounce&) const;
    juce::String prepareSelectedRender(TimeRange, const std::vector<juce::Uuid>&,
                                       const studio::SelectedRenderOptions&, InstrumentBounce&) const;
    juce::String importMidi(const juce::File&, double time);
    juce::String exportMidi(const juce::File&, std::optional<juce::Uuid> clip = {},
                            std::optional<juce::Uuid> track = {}, TimeRange = {}) const;
    void setMidiMonitorTracks(std::set<juce::Uuid>, juce::Uuid selected = juce::Uuid::null());
    bool canCaptureRecentMidi() const;
    std::optional<juce::Uuid> captureRecentMidi();
    void receiveMidi(const juce::String& device, const juce::MidiMessage&);
    void receiveMidiForTrack(const juce::Uuid&, const juce::MidiMessage&);
    void playInstrumentPad(const juce::Uuid&, const juce::MidiMessage&);
    static juce::String renderSamplerClip(Clip, double rate, int64_t available, TempoMap, SampleInstrument&);
    static juce::String readSampleInstrument(const juce::File&, int64_t available, SampleInstrument&);
    bool setSampleInstrument(const juce::Uuid&, SampleInstrument, uint64_t expectedRevision);
    bool setAutoScore(const juce::Uuid&, std::shared_ptr<const studio::AutoScore>, uint64_t expectedRevision);
    bool setAutoScoreVisible(const juce::Uuid&, bool visible);
    bool setGuitarRig(const juce::Uuid&, std::optional<GuitarRig>, uint64_t expectedRevision);
    bool setPatchMacros(const juce::Uuid&, const PatchMacros&, uint64_t expectedRevision, bool undoable);
    std::optional<studio::HostMacroBank> hostMacroBank(const juce::Uuid&) const;
    HostMacroMidiKeys hostMacroMidiKeys() const;
    bool setHostMacros(const juce::Uuid&, studio::HostMacroBank, uint64_t expectedRevision);
    bool setHostModulation(studio::HostModulationGraph, uint64_t expectedRevision);
    bool setHostMacroValue(const juce::Uuid&, size_t macro, float value, bool undoable);
    bool receiveHostMacroMidi(SurfaceKey, float value, bool undoable);
    std::optional<Track> trackPatchSettings(const juce::Uuid&, TrackPatchScope = TrackPatchScope::full) const;
    juce::String saveTrackPatch(const juce::Uuid&, const juce::File&, const juce::String& name,
                               TrackPatchScope = TrackPatchScope::full) const;
    static juce::String readTrackPatch(const juce::File&, Track&, int64_t available, TrackPatchScope* = nullptr);
    bool applyTrackPatch(const juce::Uuid&, const Track&, uint64_t expectedRevision,
                         TrackPatchScope = TrackPatchScope::full, bool preview = false, const Track* opening = nullptr);
    void previewMidi(const juce::Uuid& track, const juce::MidiMessage&);
    void previewPianoRollMidi(const juce::Uuid&, const juce::MidiMessage&, bool drumGrid);
    void enableMasterSpectrum(bool);
    MasterSpectrum::Snapshot masterSpectrum() const;
    void resetMasterPeakHold();
    void setTrackSpectrumTargets(const std::set<juce::Uuid>&);
    MasterSpectrum::Snapshot trackSpectrum(const juce::Uuid&) const;
    void setAnalysisTargets(const std::set<juce::Uuid>&, bool master);
    studio::TrackAnalysisSnapshot analysis(const juce::Uuid&) const;
    void resetAnalysis(const juce::Uuid&);
    bool removeTrack(int index);
    bool moveTrack(int from, int to);
    bool removeTracks(const std::vector<juce::Uuid>&);
    bool moveTracks(const std::vector<juce::Uuid>&, int direction);
    bool canMoveTrackBlock(const std::vector<juce::Uuid>&, std::optional<juce::Uuid> before) const;
    bool moveTrackBlock(const std::vector<juce::Uuid>&, std::optional<juce::Uuid> before);
    bool renameTracks(const std::vector<juce::Uuid>&, const juce::String& prefix);
    bool colourTracks(const std::vector<juce::Uuid>&, int preset);
    juce::String duplicateTracks(std::vector<Track>, bool settingsOnly, uint64_t revision, std::vector<juce::Uuid>& destinations,
                                 std::optional<TimeRange> comp = std::nullopt, std::optional<int> insertion = std::nullopt);
    static Arrangement copyTracks(const Arrangement&, const std::vector<juce::Uuid>&);
    struct ClipTrackDrop
    {
        std::vector<int> audio;
        std::vector<juce::Uuid> midi;
        double offset = 0; // Seconds for audio or quarter notes for MIDI.
        bool copy = false;
    };
    struct ClipTrackDropResult
    {
        std::vector<juce::Uuid> tracks;
        std::vector<int> audio;
        std::vector<juce::Uuid> midi;
        bool insertsPending = false;
    };
    juce::String dropClipsOnNewTracks(const ClipTrackDrop&, uint64_t expectedRevision, ClipTrackDropResult&);
    juce::String pasteTracks(Arrangement, std::optional<juce::Uuid> before, std::vector<juce::Uuid>& destinations);
    juce::String commitSeparatedStems(int index, const Clip&, uint64_t revision,
                                     std::span<const std::shared_ptr<const AudioSource>>, bool useStems,
                                     std::vector<juce::Uuid>& destinations);
    bool canCopyComp(int track, TimeRange) const;
    bool canFlattenComp(int track) const;
    bool flattenComp(const juce::Uuid& track, uint64_t expectedRevision);
    bool setTrackEditLocks(const std::vector<juce::Uuid>&, EditLock);
    juce::String createTrackAlternative(const juce::Uuid&, const juce::String& name, bool empty);
    juce::String chooseTrackAlternative(const juce::Uuid&, size_t option);
    bool renameTrackAlternative(const juce::Uuid&, const juce::String& name);
    bool removeTrackAlternative(const juce::Uuid&, size_t option);
    juce::String saveLinkedComp(const juce::Uuid&, const juce::String& name);
    juce::String recallLinkedComp(const juce::Uuid&, const juce::String& name);
    bool removeLinkedComp(const juce::Uuid&, size_t option);
    void renameTrack(int index, const juce::String& name, std::optional<juce::Uuid> expectedTrack = {});
    void setTrackBadge(int index, TrackBadge);
    void setTrackColour(int index, int preset);
    void setTrackInput(int index, const juce::String& device, int channel, bool stereo = false);
    bool toggleTrackMonitoring(int index);
    bool setTrackSettings(int index, const Track& edited, bool preview = false);
    void setSynthPreview(const juce::Uuid&, std::optional<SynthSettings>);
    bool setMasterSettings(const Track& edited, bool preview = false);
    bool keepChannelSettingsPreview(int index, const Track& opening, std::span<const PluginHistoryEdit> = {});
    bool keepPluginEditorState(const juce::Uuid& track, const PluginHistoryEdit&);
    double sampleRate() const;
    double playbackDeviceRate() const;
    uint64_t playbackGeneration() const { return deviceGeneration.load(std::memory_order_relaxed); }
    struct MonitorLatency
    {
        double input = 0, inserts = 0, compensation = 0, output = 0;
        bool sharedDevice = false;
        double total() const { return input + inserts + compensation + output; }
    };
    std::optional<MonitorLatency> monitorLatency(int track) const;
    void setMonitorDelayBudget(int ms) { monitorDelayBudget.store(std::clamp(ms, -1, 100), std::memory_order_relaxed); }
    int getMonitorDelayBudget() const { return monitorDelayBudget.load(std::memory_order_relaxed); }
    juce::StringArray bypassedMonitorInserts() const;
    struct SignalInspection
    {
        Arrangement project;
        std::bitset<64> monitors, recordings;
        LowLatencyRouting lowLatency;
        int auditionTrack = -1, auditionLane = 0;
        int workingRate = 0, playbackRate = 0, recordingRate = 0;
        bool align = false;
    };
    std::optional<SignalInspection> inspectSignalPath() const;
    void setOutputVolume(int percent) { outputGain.store(std::clamp(percent, 0, 100) / 100.0f); }
    ProjectAudioRates audioRates() const;
    bool setAudioRates(ProjectAudioRates);
    uint64_t pluginChanges() const;
    juce::String refreshPluginTails() const;
    void setTempo(double bpm);
    void setTimeSignature(TimeSignature);
    bool setTempoChange(int bar, std::optional<TempoChange>);
    juce::String applyPerformanceTempo(int clip, uint64_t revision, std::span<const PerformanceDownbeat>);
    bool splitOverrideSection(int bar);
    void setClick(bool enabled);
    bool clickEnabled() const;
    void setClickOutputSuppressed(bool suppressed) noexcept { suppressClickOutput.store(suppressed, std::memory_order_relaxed); }
    void setClickSettings(ClickSettings);
    ClickSettings getClickSettings() const;
    int countInBeats() const;
    void setTrackMix(int, const MixSettings&, bool undoable = true);
    void setMasterMix(const MixSettings&, bool undoable = true);
    std::optional<MixSettings> adjustFader(int index, MixSettings::Fader, float value, bool undoable);
    void setMaster(float, bool undoable = true);
    void setMasterBalance(float, bool undoable = true);
    void setMasterMute(bool);
    int split(int index, double at, const std::vector<int>& selection = {}, bool zeroCrossing = false,
              std::optional<double>* snappedBoundary = nullptr);
    bool sliceAudioAtOffsets(int index, std::span<const double>, uint64_t revision, std::vector<int>& result);
    int duplicate(int index);
    static constexpr int maxClipRepeats = 256;
    int repeatClip(int index, int additionalCopies);
    static juce::String renderStretchedClip(Clip&, double duration, int64_t available);
    static juce::String renderWarpedClip(Clip&, const std::vector<WarpPoint>&, int64_t available);
    static juce::String renderLinkedWarp(std::vector<std::pair<int, Clip>>&, const std::vector<WarpPoint>&, int64_t available);
    static juce::String renderReversedClip(Clip&, int64_t available);
    static juce::String bakeAudioLoop(Clip&, int64_t available, TempoMap timing = {120, {}, {}});
    static juce::String bakeClipGainEnvelope(Clip&, int64_t available, TempoMap);
    static std::shared_ptr<AudioSource> renderReversePreview(Clip, double rate, int64_t available);
    static juce::String renderTransposedClip(Clip&, float semitones, int64_t available, bool preserveSource = false);
    static juce::String renderCorrectedClip(Clip&, TempoMap, double strength, int64_t available);
    static juce::String renderDetailedPitch(Clip&, TempoMap, studio::PitchDetail, int64_t available,
                                            std::optional<TimeRange> region = {}, std::optional<int> targetNote = {},
                                            bool preserveTransitions = false);
    static std::vector<double> detectTransients(const Clip&, double minimumSpacing = 0.045, bool precise = false);
    static void buildPeaks(AudioSource&);
    enum class ClipSequence { keepPositions, endToEnd, compound };
    static juce::String renderConsolidation(std::vector<Clip>, double rate, int64_t available, Clip&,
                                           ClipSequence = ClipSequence::keepPositions, TempoMap timing = {120, {}, {}});
    bool installRenderedClips(std::vector<std::pair<int, Clip>>, uint64_t expectedRevision);
    bool addReverseReverb(int sourceIndex, Clip result, uint64_t expectedRevision, int& inserted);
    bool installConsolidation(const std::vector<int>&, Clip, uint64_t expectedRevision, int& index);
    juce::String unpackCompoundClip(int index, uint64_t expectedRevision, std::vector<int>& selected);
    int64_t audioMemoryAvailable() const;
    static std::shared_ptr<const AudioSource> renderRhythmLoop(int style, int bars, double tempo, TimeSignature, double rate);
    bool previewAudio(std::shared_ptr<const AudioSource>, bool sync = false, bool loop = false, double offset = 0);
    static std::shared_ptr<const AudioSource> renderPerformanceTempoPreview(Clip, double from, TempoMap, double rate, ClickSettings);
    bool setDrummerSongPreview(Arrangement, const juce::Uuid& track, TimeRange, float gain);
    bool startDrummerSongPlayback();
    void setDrummerSongPreviewGain(float gain);
    void clearDrummerSongPreview();
    static std::shared_ptr<const AudioSource> renderSoundPreview(Track, std::optional<Clip>, double rate, double tempo,
                                                                std::shared_ptr<const MidiPattern> = {}, bool loop = false);
    static juce::String readMidiLoop(const juce::File&, MidiPattern&);
    bool placeLoopPattern(const juce::String& name, MidiPattern, double at, std::optional<juce::Uuid> target,
                          bool drums, uint64_t revision, juce::Uuid& clipId, std::optional<DrumSteps> design = {});
    void stopPreviewOf(const AudioSource&);
    bool isPreviewingAudio() const;
    std::optional<double> audioPreviewPosition() const;
    static std::shared_ptr<const AudioSource> renderMusePreview(Arrangement, const juce::Uuid&, TimeRange, MidiPattern, double rate);
    bool undo();
    bool removeTrackFolder(const juce::Uuid&, const std::vector<TrackFolder>& current);
    void syncTrackFolders(const std::vector<TrackFolder>& current);
    bool redo();
    bool canUndo() const;
    bool canRedo() const;
    struct EditHistory
    {
        struct Field { const char* name; juce::String value; };
        struct Entry
        {
            const char* label = "Oldest retained state";
            juce::String target;
            std::vector<Field> fields;
        };
        std::vector<Entry> entries;
        int current = 0;
        uint64_t revision = 0, settingsRevision = 0;
    };
    std::optional<EditHistory> editHistorySince(uint64_t revision, uint64_t settingsRevision) const;
    bool jumpToEdit(int target, uint64_t revision, uint64_t settingsRevision);
    juce::String projectMemo() const;
    SongMetadata projectSongMetadata() const;
    uint64_t projectSettingsRevision() const;
    bool updateProjectSettings(const juce::String& memo, bool clearHistory, std::optional<SongMetadata> = {});
    void setRange(TimeRange);
    void setLoopEnabled(bool);
    void setPunchEnabled(bool);
    bool loopEnabled() const;
    bool punchEnabled() const;
    void setMarker(TimelineMarker, int index = -1);
    void removeMarker(int index);
    juce::String placeSection(int markerIndex, double destination, bool move);
    juce::String reorderSection(int from, int target);
    enum class LauncherSceneEdit { rename, earlier, later, remove };
    juce::String addLauncherScene(const juce::String& name, uint64_t expectedRevision, juce::Uuid& id);
    juce::String editLauncherScene(const juce::Uuid&, LauncherSceneEdit, const juce::String& name,
                                   uint64_t expectedRevision);
    juce::String createLauncherSceneFromSection(const TimelineMarker&, uint64_t expectedRevision, juce::Uuid& scene);
    juce::String putLauncherClip(const juce::Uuid& scene, const juce::Uuid& track,
                                 const std::variant<int, juce::Uuid>& event, uint64_t expectedRevision);
    juce::String editLauncherCell(const juce::Uuid& scene, const juce::Uuid& track, const juce::String& name,
                                  bool loop, bool clear, uint64_t expectedRevision);

    enum class SceneQuantize { immediate, beat, bar };
    struct LauncherTrackState
    {
        juce::Uuid track, activeScene, queuedScene;
        bool returning = false;
        bool operator==(const LauncherTrackState&) const = default;
    };
    std::vector<LauncherTrackState> launcherTrackStates() const;
    juce::String launchClipCells(const juce::Uuid& scene, std::optional<juce::Uuid> track, SceneQuantize);
    juce::String returnLauncherToArrangement(std::optional<juce::Uuid> track, SceneQuantize);
    struct LauncherCaptureState
    {
        size_t runs = 0;
        bool recording = false, full = false;
        bool operator==(const LauncherCaptureState&) const = default;
    };
    struct LauncherPerformance
    {
        TimeRange destination;
        uint64_t revision = 0, capture = 0;
        std::vector<Clip> audio;
        std::vector<MidiClip> midi;
    };
    juce::String recordLauncherPerformance(bool enabled);
    void clearLauncherPerformance();
    LauncherCaptureState launcherCaptureState() const;
    juce::String prepareLauncherPerformance(LauncherPerformance&) const;
    juce::String applyLauncherPerformance(LauncherPerformance, TimeRange&);
    struct SceneLauncherState
    {
        std::optional<TimeRange> playing, queued;
        size_t captured = 0;
        bool recording = false;
    };
    bool launchScene(TimeRange, SceneQuantize, bool repeat);
    bool auditionTakeRange(int track, int lane, TimeRange, bool repeat, uint64_t revision);
    void endTakeRangeAudition();
    void recordScenePerformance(bool enabled);
    void clearScenePerformance();
    SceneLauncherState sceneLauncherState() const;
    juce::String appendScenePerformance(TimeRange& inserted);
    juce::String insertGap(TimeRange);
    enum class TimeEdit { copy, cut, remove, duplicate };
    struct TimeClipboard
    {
        Arrangement content;
        TimeRange range;
    };
    juce::String editTime(TimeRange, TimeEdit, std::optional<TimeClipboard>&);
    juce::String pasteTime(const TimeClipboard&, double start, bool createTracksIfEmpty = false);
    juce::String saveReusableSection(const juce::File&, TimeRange);
    static juce::String readReusableSection(const juce::File&, TimeClipboard&);
    bool setChord(ChordEvent);
    juce::String replaceChordRange(TimeRange, std::vector<ChordEvent>, uint64_t expectedRevision);
    bool removeChord(double beat);
    bool editAutomation(int track, AutomationParameter, double time, float value, double previousTime = -1, bool undoable = true);
    bool setPluginTimelineLane(const PluginLaneKey&, const PluginTimelineLane*, uint64_t expectedRevision);
    bool removePluginTimelineLane(const PluginLaneKey&, uint64_t expectedRevision);
    bool setPluginEnvelope(const PluginLaneKey&, std::optional<PluginAutomation>, uint64_t expectedRevision);
    bool addAutomationLane(int track, AutomationParameter, AutomationLaneMask legacyVisibility = 0);
    // Distinct from -1 (missing track), so a stale track lookup cannot edit Master.
    static constexpr int masterAutomationRow = -2;
    static constexpr auto masterAutomationBits = automationLaneBit(AutomationParameter::gain) |
                                                 automationLaneBit(AutomationParameter::balance);
    Envelope masterAutomationPoints(AutomationParameter parameter) const;
    bool setAutomationVisibility(int track, AutomationLaneMask, AutomationLaneMask legacyVisibility = 0);
    bool setAutomationLaneSettings(int track, AutomationParameter, AutomationLaneSettings, bool undoable = true);
    bool setAllAutomationVisible(std::span<const AutomationLaneMask> visible, bool show);
    bool setAutomationLanesCompact(std::span<const AutomationLaneMask> visible, bool compact);
    bool removeAutomationLane(int track, AutomationParameter, AutomationLaneMask visible);
    void setDeviceTouchWrite(bool enabled);
    bool deviceTouchWriteEnabled() const;
    bool updateDeviceTouchWrite();
    void setAutomationFollowsClips(bool enabled);
    bool automationFollowsClips() const;
    bool takeAutomationFollowNotice();
    void setFaderWrite(bool enabled);
    bool faderWriteEnabled() const;
    bool writeFader(int track, float gain, bool newGesture, std::optional<AutomationLaneMask> visible = {});
    bool removeAutomation(int track, AutomationParameter, double time);
    bool compTake(int clip, TimeRange);
    void auditionTake(int track, int lane);
    void setMonitoring(std::vector<RecordRoute>, int tuneTrack = -1);
    bool canCaptureRecentAudio() const;
    juce::String captureRecentAudio(std::vector<int>& clips);
    studio::PitchTuner::Snapshot tunerSnapshot() const;
    struct FreezeRequest
    {
        Arrangement isolated;
        int index = -1;
        uint64_t revision = 0, plugins = 0;
        int64_t budget = 0, first = 0;
        double renderRate = 0;
        std::shared_ptr<AudioSource> audio;
        juce::String prepareProcessors();
        juce::String render(const ExportProgress& = {});
    };
    juce::String prepareFreeze(int track, FreezeRequest&);
    juce::String applyFreeze(const FreezeRequest&);
    juce::String freezeTrack(int track);
    bool unfreezeTrack(int track);
    Meters meters() const;
    struct RecordingPreview
    {
        int track = -1, firstLane = 0, completePasses = 0;
        TimeRange first, loop, tail;
        bool midi = false;
        float peak = 0;
    };
    struct RecordingPreviews
    {
        std::array<RecordingPreview, 64> tracks {};
        size_t count = 0;
    };
    Meters publishedMeterLevels(RecordingPreviews* = nullptr);
    void clearPeak();
    juce::String record(int track);
    juce::String record(const std::vector<RecordRoute>&, int countInBars, TimeRange overdubRange = {}, bool asTake = false);
    static constexpr int maxAutoLoopPasses = 5;
    static constexpr int maxAutoLooperLayers = 1001;
    struct AutoLooperEdits
    {
        bool alignStrum = false, fitTiming = false, smoothJoin = false;
        bool operator==(const AutoLooperEdits&) const = default;
    };
    struct AutoLooperOptions
    {
        bool stopMetronome = false;
        bool countInPerformance = false;
        AutoLooperEdits cleanup;
        int performanceCountInBars = 0;
    };
    juce::String startAutoLooper(const RecordRoute&, int countInBars, int bars, int passes = 1);
    juce::String queueAutoLooperOverdub(const RecordRoute&);
    AutoLooperOptions getAutoLooperOptions() const;
    void setAutoLooperOptions(AutoLooperOptions);
    std::array<float, 2> getAutoLooperGains() const;
    void setAutoLooperGain(int bus, float gain);
    enum class AutoLooperPhase { idle, countIn, recordingLoop, performanceCountIn, recordingPerformance, finishing, auditioning };
    struct AutoLooperProgress
    {
        AutoLooperPhase phase = AutoLooperPhase::idle;
        double fraction = 0;
        double elapsed = 0;
        float inputPeak = 0;
        int pass = 1, passes = 1;
        int countInBeat = 0;
        bool hasLoop = false, hasPerformance = false, playingPerformance = false;
        int recordedBars = 0;
        bool overdubPending = false, overdubbing = false;
        double performanceCountInFraction = 0;
        std::array<float, 2> busPeaks {};
    };
    AutoLooperProgress autoLooperProgress() const;
    AutoLooperEdits getAutoLooperEdits() const;
    juce::String editAutoLooperTake(AutoLooperEdits, const std::atomic<bool>* cancelled = nullptr, bool useLivePlan = false);
    bool needsLiveAutoLooperCleanup() const;
    juce::String editLiveAutoLooperTake(const std::atomic<bool>* cancelled = nullptr);
    void beginAutoLooperEditPreview();
    void finishAutoLooperEditPreview(bool keep);
    bool playAutoLooper();
    void stopAutoLooperPlayback();
    void clearAutoLooper();
    std::pair<uint64_t, uint64_t> autoLooperSaveRevision() const;
    juce::String addAutoLooperToTracks(bool includeLoop, bool includePerformance, std::vector<int>&,
                                     Session* destination = nullptr, bool* unloadedInserts = nullptr,
                                     bool updateProjectTempo = false);
    juce::String saveAutoLooper(const juce::File&, int countIn, int passes) const;
    juce::String saveAutoLooper(const juce::File&, int countIn, int passes, std::pair<uint64_t, uint64_t>* revision) const;
    juce::String loadAutoLooper(const juce::File&, int& countIn, int& passes);
    juce::String saveAutoLooperSettings(const juce::File&, Track, AutoLooperOptions) const;
    juce::String loadAutoLooperSettings(const juce::File&);
    void requestRecordingStop();
    bool canRetryTake() const;
    std::optional<double> requestRetryTake();
    juce::String finishRecording(int& recordedTrack);
    enum class RecordingEnd { normal, capacity, deviceLost, diskSlow };
    struct RecordingReport
    {
        RecordingEnd end = RecordingEnd::normal;
        int64_t missingFrames = 0;
        AutoLooperEdits autoLooperCleanup;
        bool midiClipsOmitted = false;
        bool dryAudioOmitted = false;
        juce::StringArray recoveredAudio;
    };
    juce::String finishRecording(std::vector<int>& recordedTracks, RecordingReport* = nullptr);
    double recordingTimeRemaining() const;
    bool hasRecording() const;
    bool hasMidiRecordingOverflow() const;
    bool isRecording() const;
    bool isLoopOverdubbing() const;
    TimeRange activeLooperRange() const;
    void seek(double);
    void jump(double seconds);
    void togglePlayback();
    void pausePlayback();
    void stop();
    double position() const;
    double songLength() const;
    bool isPlaying() const;
    uint64_t audioCallbackConflicts() const { return callbackConflicts.load(std::memory_order_relaxed); }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int,
                                         int, const juce::AudioIODeviceCallbackContext&) override;

private:
    int appendTrack(juce::String inputDevice, bool midi, bool group, bool drums);
    void removeTrackAt(int index);
    void moveTrackTo(int from, int to);
    bool applyTempoChanges(std::vector<TempoChange>);
    friend struct InstrumentBounce;
    juce::String writeProjectManifest(const juce::File& file, const juce::File& destination, bool copyAudio, const ProjectView&,
                                      bool* historyTrimmed, const juce::File& recoveryTarget, ProjectSaveMode,
                                      const ProjectMilestone* = nullptr, const juce::File& portableSource = {},
                                      TrackPatchScope = TrackPatchScope::full) const;
    static juce::String writeProjectSnapshot(const ProjectSaveSnapshot&, const juce::File& file, const juce::File& destination,
                                             bool copyAudio, const ProjectView&, bool* historyTrimmed, const juce::File& recoveryTarget,
                                             ProjectSaveMode, const ProjectMilestone*, const juce::File& portableSource,
                                             TrackPatchScope, ProjectSaveOrigin* written = nullptr);
    static ProjectSaveOrigin readProjectSaveOrigin(const juce::File&);
    static juce::String prepareProjectManifest(const juce::File& file, const juce::File& audio, PreparedProject&,
                                               const juce::File& relinkFolder, const ProjectLoadProgress&,
                                               const std::function<juce::String(juce::var&)>& importFilter = {},
                                               std::map<juce::Uuid, juce::Uuid>* importedAudio = nullptr);
    enum class AudioEdit { import, append, replace };
    juce::String editAudio(const juce::File&, AudioEdit, int index, double start);
    bool preparePastedAudio(std::vector<Clip>&) const;
    bool prepareSamplerAudio(SampleInstrument&, std::vector<Clip>&) const;
    static constexpr int64_t audioImportLimit = 1LL << 30;
    static constexpr int64_t recordingBufferLimit = 256LL << 20;
    static constexpr size_t historyLimit = 32;
    static void cacheDiskPeaks(const juce::File&, const AudioSource&);
    static juce::String readAudio(const juce::File&, int64_t& available, AudioSource&,
                                   const std::function<void(double)>& progress = {});
    int64_t availableMemory(const Arrangement* adding = nullptr) const;
    struct TrackCopyMove
    {
        std::vector<std::pair<int, Clip>> audio;
        std::vector<std::pair<int, MidiClip>> midi;
    };
    juce::String insertTrackCopies(Arrangement, int insertion, std::vector<juce::Uuid>&, const char* suffix,
                                   TrackCopyMove moves = {}, std::unique_ptr<Mixer> preparedMixer = {});
    void checkpoint(bool undoable = true);
    void resetMixer();
    void resetMixer(std::unique_ptr<Mixer> prepared);
    void resetPlugins();
    static void loadSavedMidiInstrument(Track&, double rate);
    static void loadSavedMidiInstruments(Arrangement&, double rate);
    void setWorkingRate(int);
    void configureDeviceBridge();
    void publishPosition();
    void collectStereoMeterModes(std::span<TrackLevels>) const;
    void collectInputMeterLevels(std::span<TrackLevels>) const;
    void publishMeterLevels();
    void publishTrackSpectra(int frames);
    void processWorking(const float* const*, int, float* const*, int, int, double callbackTime);
    void processDeviceBlock(const float* const*, int, float* const*, int, int, double callbackTime);
    void queueContendedCapture(const float* const*, int, int, double);
    void setRecordingStopFrame();
    friend int runRecordingStressTest(int);
    friend int runTransportTest();
    friend int runSmokeTest();
    void routeInstrumentMidi(size_t track, const juce::MidiMessage&, bool monitor, bool capture = true, bool drumGrid = false);
    void recordMidiEvent(int track, const juce::MidiMessage&, double delay = 0);
    int recordingFrame(int workingFrame) const;
    struct LiveInputBlock;
    void renderPlayback(float* const*, int channels, int count, MixerInput*);
    const Arrangement& playbackArrangement() const;
    int renderRecordBacking(float* const*, int channels, int count, MixerInput*, studio::MixerInternalCapture* = nullptr);
    studio::MixerInternalCapture internalCaptureBuffers();
    void finishInternalCapture(const studio::MixerInternalCapture&, int renderedFrames, int64_t firstFrame);
    void prefetchRecordBacking(int channels, int64_t position, int64_t elapsed, int count);
    struct Take;
    struct AutoLooperOverdub;
    struct AutoLooperMix;
    juce::String startRecording(const std::vector<RecordRoute>&, int countInBars, TimeRange, int autoPasses,
                               AutoLooperOverdub* resumeOverdub = nullptr, AutoLooperMix* resumeMix = nullptr, bool asTake = false);
    bool mayRetryTake() const;
    void stopRecordingLocked();
    void renderAutoLoop(float* const*, int channels, int count, int64_t start);
    int64_t renderStagedAutoLoop(float* const*, int channels, int count, int64_t position, bool performance);
    void renderAutoLooperPlayback(float* const*, int channels, int count);
    void copyAutoLoopSamples(Take&, int sampleOffset, int framesToRecord, bool printed,
                             const float* const* resolved = nullptr);
    void writeCaptureRateBlock(Take&, int recordingStart, int frames, int workingEnd);
    void flushCaptureRateTail(Take&);
    void scheduleLoopMidi(int64_t passFrames, int within, int pass, int count);
    void readLoopLayers(std::span<std::array<const float*, 2>>, int count, int within,
                        int pass, int64_t passFrames, int available);
    bool editableClip(int index, bool changesPosition = false) const;
    static void replaceComp(std::vector<Clip>&, Clip, TempoMap);
    juce::String commitRecordingPass(std::vector<Clip>, std::vector<MidiClip>&, bool preservePrevious);
    void resetPluginsAtBoundary();
    void changeMix(Track&, const MixSettings&, bool undoable);
    void applyTrackSettings(Track&, const Track&, bool preview = false);
    void rememberPluginHistory(Track&, std::span<const PluginHistoryEdit>);
    bool checkpointPluginEdit(const juce::Uuid&, const PluginHistoryEdit&);
    using HistoryStack = std::vector<std::shared_ptr<Arrangement>>;
    bool restore(std::unique_lock<std::mutex>&, HistoryStack& from, HistoryStack& to, size_t steps = 1);
    void renderClick(float* const*, int channels, int count, int64_t start, bool enabled, int offset = 0,
                     std::optional<TempoMap::Section> countIn = {}) const;
    void renderLooperClick(float* const*, int channels, int count, int64_t position, int64_t loopFrames, int offset = 0) const;
    struct MonitorDestination { int channel; float left, right; };
    using MonitorDestinations = std::array<MonitorDestination, OutputControl::maxChannels / 2>;
    size_t monitorDestinations(MonitorDestinations&, int channels, bool processed = false) const;
    void renderAudioPreview(float* const*, int channels, int frames);
    TimeRange playbackLoopRange() const;
    void changePlayback(bool pauseOnly);
    void beginPlayback(TimeRange preferred = {});
    juce::String finishRecordingImpl(std::vector<int>&, RecordingReport*, bool& ownsTake);
    class CaptureSpool;
    struct AutoLoopCapture
    {
        std::array<std::vector<float>, 2> samples;
        bool ready = false;
    };
    struct Take
    {
        RecordRoute route;
        std::array<std::vector<float>, 2> samples;
        std::array<std::vector<float>, 2> processed;
        std::array<std::vector<float>, 2> internalSamples;
        int internalFrames = 0;
        std::shared_ptr<studio::CaptureRateTransfer> rateTransfer;
        std::shared_ptr<CaptureSpool> spool;
        bool canKeepOnDisk = false;
        std::shared_ptr<CaptureSpool> drySpool;
        bool dryOmitted = false;
        int printedLatency = 0;
        int previewFirstLane = 0;
        int64_t start = 0;
        std::array<float, 2> peaks {};
        bool aligned = false;
        bool midiOverflow = false;
        std::vector<juce::MidiMessage> events;
        std::array<std::vector<float>, 2> layerSum;
        std::shared_ptr<AutoLoopCapture> autoLoopCapture;
        std::vector<uint8_t> layersMerged;
    };

    mutable std::mutex mutex;
    const bool looperOnly;
    Arrangement state;
    HistoryStack past, future;
    mutable ProjectSaveOrigin projectSaveOrigin;
    std::vector<std::pair<juce::Uuid, PluginHistoryEdit>> recordedPluginEdits;
    uint64_t nextRevision = 0;
    juce::String memo;
    SongMetadata projectMetadata;
    uint64_t settingsRevision = 0;
    bool skipSavedPlugins = false;
    ProjectAudioRates projectRates;
    struct FaderWritePoint { juce::Uuid track; double time; uint64_t revision; };
    std::optional<FaderWritePoint> lastFaderWrite;
    bool faderWrite = false;
    bool followClipAutomation = false, automationFollowNotice = false;
    struct DeviceTouchState;
    std::unique_ptr<DeviceTouchState> deviceTouches;
    bool serviceDeviceTouches(bool finish);
    void resetDeviceTouches();
    std::unique_ptr<Mixer> mixer;
    std::unique_ptr<RateBridge> deviceBridge;
    juce::AudioBuffer<float> bridgedInputs;
    std::vector<const float*> bridgedInputPointers;
    double rate = 48000, deviceRate = 48000, deviceInputDelay = 0, deviceOutputDelay = 0;
    int64_t frame = 0;
    struct Scene
    {
        TimeRange range;
        bool repeat = true;
        int track = -1, lane = 0;
        bool preservePlayback = false;
        SceneQuantize grid = SceneQuantize::immediate;
        std::optional<double> readyDeadline;
    };
    std::optional<Scene> activeScene, queuedScene;
    std::unique_ptr<studio::LauncherPlayback> launcherPlayback;
    std::unique_ptr<studio::LauncherCapture> launcherCapture;
    void captureLauncherFrames(const Arrangement&, int count);
    void stopLauncherCapture();
    void resetLauncherCapture();
    static double scenePerformanceDestination(const Arrangement&, double rate);
    bool hasLauncherPlayback() const;
    void clearLauncherPlayback();
    void moveLauncherAcrossLoop(int64_t from, int64_t to);
    void updateLauncherPlayback();
    int64_t nextLauncherPlaybackBoundary(int64_t limit) const;
    studio::LauncherMixSources launcherMixSources(int frames);
    std::optional<int64_t> takeAuditionStart;
    int64_t sceneBoundary = 0;
    std::array<TimeRange, 128> sceneCapture {};
    size_t sceneCaptureCount = 0;
    uint64_t sceneCaptureRevision = 0;
    bool sceneCapturing = false, sceneNewSegment = true;
    int64_t nextSceneBoundary(SceneQuantize) const;
    void resetScenePlayback();
    void recordSceneFrames(int64_t first, int count);
    std::atomic<double> visiblePosition {0.0};
    std::atomic<uint64_t> callbackConflicts {0};
    struct MeterFrame
    {
        std::array<TrackLevels, 64> tracks {};
        TrackLevels master {{}, true};
        size_t count = 0;
        bool clipped = false;
    };
    mutable std::mutex meterReadMutex;
    MeterFrame publishedMeters;
    RecordingPreviews publishedRecordingPreviews;
    std::atomic<bool> meterRefreshNeeded {true};
    std::array<bool, 64> stereoMeterModes {};
    bool meterModesValid = false;
    uint64_t meterModesRevision = 0;
    int meterModesAuditionTrack = -1, meterModesAuditionLane = 0;
    std::atomic<bool> playing {false};
    std::atomic<float> outputGain {1.0f};
    juce::SmoothedValue<float> deviceGain {1.0f};
    int directInputChannels = 0, deviceOutputChannels = 2;
    std::atomic<uint64_t> deviceGeneration {0};
    uint64_t captureReadBatch = 0;
    bool capturing = false, click = false;
    ClickSettings clickSettings;
    bool setAudioPreview(std::shared_ptr<const AudioSource>, bool sync, bool loop, double offset);
    std::shared_ptr<const AudioSource> previewSource;
    struct DrummerSongPreview
    {
        Arrangement project;
        size_t track;
        TimeRange range;
        float trackGain;
    };
    std::optional<DrummerSongPreview> drummerSongPreview;
    int previewFrame = 0, previewFadeRemaining = 0, previewFadeLength = 0;
    int64_t previewWaitFrames = 0;
    bool previewLooping = false;
    // The bank and selected strip can change on every poll. During capture
    // only the transport changes, so publish the immutable channel data once.
    struct RecordingSurface
    {
        std::vector<SurfaceFeedback::Channel> channels;
        float masterGain = 1;
        bool looping = false;
    };
    static SurfaceFeedback::Channel surfaceChannel(const Track&);
    std::atomic<std::shared_ptr<const RecordingSurface>> recordingSurface;
    std::atomic<bool> captureClockActive { false };
    std::atomic<uint64_t> captureEpoch { 0 };
    static constexpr unsigned recoveryPending = 1, recoveryStopping = 2;
    std::atomic<unsigned> captureRecoveryState { 0 };
    int missedCaptureFrames = 0;
    // Written only by the device callback and prepared before the device starts.
    struct ContendedBlock
    {
        juce::AudioBuffer<float> input;
        double time = 0;
        int frames = 0, channels = 0;
    };
    struct ContendedQueue
    {
        std::array<ContendedBlock, 4> blocks;
        size_t size = 0;
        int missed = 0;

        int pendingFrames() const
        {
            auto total = missed;
            for (size_t i = 0; i < size; ++i) total += blocks[i].frames;
            return total;
        }

        void clear() { size = 0; missed = 0; }
    };
    struct ContendedCapture
    {
        ContendedQueue beforeStop, afterStop;
        juce::AudioBuffer<float> discardedOutput;
        uint64_t epoch = 0;
    };
    std::unique_ptr<ContendedCapture> contendedCapture = std::make_unique<ContendedCapture>();
    using DeviceSamples = std::array<float, OutputControl::maxChannels>;
    std::unique_ptr<DeviceSamples> lastDeviceOutput = std::make_unique<DeviceSamples>();
    HardwareOutputLayout hardwareOutputs;
    std::unique_ptr<studio::HardwareInsertEngine> hardwareInsert;
    studio::HardwareFault hardwareRouteStatus(const studio::HardwareInsertSettings&, int& row, int& send, int& input) const;
    void resetHardwareInsert(studio::HardwareFault = studio::HardwareFault::none);
    bool processHardwareProbe(const float* const*, int inputChannels, float* const*, int channels, int frames);
    bool beginHardwareInsertBlock(const float* const*, int inputChannels, float* const*, int channels, int frames);
    void finishHardwareInsertBlock(int frames);
    int64_t hardwarePlaybackEnd(int64_t arrangementEnd) const;
    studio::MonitorControls monitorControls;
    studio::MonitorDestinationChoice monitorChoice;
    juce::SmoothedValue<float> monitorGain {1.f}, monitorMono {0.f};
    bool monitorReferenceSuspended = false;
    int monitorDeviceChannels = 0, previousMonitorOutput = -1;
    void applyMonitorOutput(float* const*, int channels, int frames, bool wasPlaying);
    struct PlaybackEndCache
    {
        const Arrangement* project = nullptr;
        uint64_t revision = 0;
        int track = -1, lane = 0, channels = 0, remaining = 0;
        int64_t end = 0;
    } playbackEnd;
    struct PlaybackTransition
    {
        const Arrangement* project = nullptr;
        uint64_t revision = 0;
        int64_t destination = 0, boundary = 0, lead = 0;
    } playbackTransition;
    std::optional<double> playbackStartDeadline, loopReadyDeadline;
    int64_t nextRecordingLookAhead = 0;
    float interruptedOutputGain = 1.0f;
    bool outputInterrupted = false;
    int inputLatency = 0, outputLatency = 0, captured = 0, captureCapacity = 0;
    double missedDeviceFraction = 0;
    int64_t countInLength = 0, countInRemaining = 0;
    TempoMap::Section countInTempo {0, 0, 1, 120, {}};
    int64_t requestedStop = -1;
    bool stopAfterCaptureRecovery = false, recordInTakeLane = false;
    double captureRate = 48000;
    bool loop = false, punch = false, recordPasses = false, loopOverdub = false;
    int autoLoopPasses = 0;
    int64_t performanceCountInFrames = 0;
    struct AutoLooperOverdub
    {
        int64_t start = 0;
        int mixedFrames = 0;
        std::array<std::vector<float>, 2> samples;
    };
    struct AutoLooperMix
    {
        std::vector<uint16_t> layers;
        std::array<std::vector<float>, 2> samples;
        void prepare(size_t frames)
        {
            layers.resize(frames);
            for (auto& channel : samples) channel.resize(frames);
        }
    };
    std::vector<AutoLooperOverdub> looperOverdubs;
    AutoLooperMix overdubMix;
    size_t finishedOverdubBuffers = 0;
    bool continuingLooper = false;
    int64_t looperPhaseOffset = 0;
    AutoLooperOptions looperOptions;
    std::array<float, 2> looperGains {1, 1};
    std::array<float, 2> looperBusPeaks {};
    bool looperClickSuppressed = false;
    std::atomic<bool> suppressClickOutput {false};
    struct AutoLooperTake
    {
        std::vector<Clip> clips;
        std::map<juce::Uuid, std::shared_ptr<const AudioSource>> drySources;
        TimeRange range;
        int passes = 1;
        TrackBadge badge {};
        bool hasLoop = false, hasPerformance = false;
        double performanceEnd = 0;
        int bars = 0;
        std::optional<Clip> backingMix;
        std::vector<double> layerOffsets;
        double performanceOffset = 0;
        void cacheBacking(double sampleRate);
    };
    struct AutoLooperCleanupPlan
    {
        int shift = 0, joinFrames = 0, joinHead = 0;
        bool knownAttack = false;
    };
    static juce::String renderAutoLooperCleanup(AutoLooperTake&, AutoLooperEdits&, double rate, int64_t budget, int layerLimit,
                                                std::optional<AutoLooperCleanupPlan>&, const std::atomic<bool>*);
    bool liveAutoLooperCleanupReady() const;
    std::shared_ptr<const AudioSource> liveAutoLooperMix;
    int64_t liveAutoLooperMixStart = 0;
    bool liveAutoLooperCleanupStarted = false;
    int automaticCleanupLayers = 0;
    std::optional<AutoLooperCleanupPlan> liveAutoLooperPlan;
    AutoLooperTake autoLooperTake;
    std::optional<AutoLooperTake> originalAutoLooperTake, autoLooperOpeningTake;
    AutoLooperEdits autoLooperEdits, autoLooperOpeningEdits;
    uint64_t autoLooperRevision = 0, looperSettingsRevision = 0;
    double autoLooperPlaybackTime = -1;
    int recordingLooperBars = 0;
    TimeRange captureRange;
    int64_t captureStart = 0, captureEnd = 0, backingOffset = 0;
    int64_t nextBackingLookAhead = 0;
    struct MidiCaptureClock { double seconds; int64_t frame; };
    std::optional<MidiCaptureClock> midiCaptureClock;
    int auditionTrack = -1, auditionLane = 0;
    juce::TimeSliceThread captureWriter { "uDAW recording writer" };
    std::vector<Take> takes;
    bool finishingRecording = false;
    RecordingReport recordingReport;
    std::vector<RecordRoute> monitoring;
    struct RecentAudioTrack
    {
        juce::AudioBuffer<float> samples;
        juce::Uuid track = juce::Uuid::null();
        int cursor = 0, ready = 0;
        int64_t position = 0;
        int64_t placementDelay = 0;
        bool advancing = false;

        void clear() { cursor = ready = 0; }
        void append(const float* left, const float* right, int frames, int64_t at, bool moving, int64_t delay);
    };
    std::vector<RecentAudioTrack> recentAudio;
    struct RecentAudioClock
    {
        int64_t position = 0;
        int offset = 0;
        bool moving = false;
    };
    std::optional<RecentAudioClock> recentAudioClock;
    void clearRecentAudio();
    LowLatencyRouting lowLatencyRouting() const;
    std::atomic<int> monitorDelayBudget {-1};
    std::vector<CaptureLane> monitorSources;
    std::vector<float> monitorPeaks;
    std::vector<std::array<int, 2>> monitorChannels;
    juce::AudioBuffer<float> monitorBuffer;
    int monitoredTunerTrack = -1;
    studio::PitchTuner inputPitch;
    std::set<juce::Uuid> midiMonitorTracks;
    struct RecentMidiEvent
    {
        juce::MidiMessage message;
        double time, seconds, delay;
    };
    void rememberMidi(const juce::MidiMessage&, double delay);
    std::deque<RecentMidiEvent> recentMidi;
    juce::Uuid recentMidiTrack {juce::Uuid::null()};
    double recentMidiTransport = 0;
    bool recentMidiWasPlaying = false;
    MasterSpectrum spectrum;
    int spectrumFrames = 0;
    bool spectrumEnabled = false;
    mutable std::mutex spectrumReadMutex;
    std::unique_ptr<MasterSpectrum::Snapshot> publishedSpectrum = std::make_unique<MasterSpectrum::Snapshot>();
    mutable std::array<std::atomic<float>, 2> masterIntervalPeaks {};
    std::set<juce::Uuid> trackSpectrumTargets;
    mutable std::mutex trackSpectrumReadMutex;
    std::vector<std::pair<juce::Uuid, MasterSpectrum::Snapshot>> publishedTrackSpectra;
    std::vector<std::pair<juce::Uuid, studio::TrackAnalysisSnapshot>> publishedAnalysis;
    std::set<juce::Uuid> analysisTargets;
    bool masterAnalysisTarget = false;
    int trackSpectrumFrames = 0;
};

int runSmokeTest();
int runProjectTest();
int runGuitarRigTest(bool compare);
int runStudioTest();
int runTransportTest();
int runRecordingStressTest(int seconds);
int runWorkflowTest();
int runClapHostTest(const juce::File&);
int runAudioImportTest(const juce::File&);
