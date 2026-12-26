#pragma once

#include "../Session.h"
#include <functional>

namespace udaw::project
{
inline constexpr auto archiveConflict = "The destination ZIP changed during export. Choose the destination again.";
std::function<bool()> archiveDestinationCheck(const juce::File&);

inline constexpr int wavProjectVersion = 10, linkedAudioVersion = 11, graphicEqVersion = 12;
inline constexpr int midiProjectVersion = 13, synthProjectVersion = 14;
inline constexpr int drumsProjectVersion = 15;
inline constexpr int chordProjectVersion = 16;
inline constexpr int effectsAutomationVersion = 17;
inline constexpr int stereoInputVersion = 18;
inline constexpr int sharedReverbVersion = 19;
inline constexpr int recordingModeVersion = 20;
inline constexpr int dynamicsVersion = 21;
inline constexpr int sharedDelayVersion = 22;
inline constexpr int inputEffectVersion = 23;
inline constexpr int recordingBitsVersion = 24;
inline constexpr int synthLayersVersion = 25;
inline constexpr int fmSynthVersion = 26;
inline constexpr int groupRoutingVersion = 27;
inline constexpr int tempoMapVersion = 28;
inline constexpr int fadeOffsetsVersion = 29;
inline constexpr int originalAssetsVersion = 30;
inline constexpr int automationLanesVersion = 31;
inline constexpr int overrideTrackVersion = 32;
inline constexpr int clipOverridesVersion = 33;
inline constexpr int extendedClipGainVersion = 34;
inline constexpr int regionSettingsVersion = 35;
inline constexpr int soundDesignVersion = 36;
inline constexpr int rhythmStylesVersion = 37;
inline constexpr int linkedEditingVersion = 38;
inline constexpr int dawProjectPresetVersion = 39;
inline constexpr int masterAutomationAndMidiChanceVersion = 40;
inline constexpr int extendedRhythmVariationVersion = 41;
inline constexpr int independentGainVersion = 42;
inline constexpr int duplicatedInputVersion = 43;
inline constexpr int clipSyncPointVersion = 44;
inline constexpr int clipGroupsVersion = 45;
inline constexpr int editLockVersion = 46;
inline constexpr int midiTakeVersion = 47;
inline constexpr int trackAlternativesVersion = 48;
inline constexpr int audioLoopVersion = 49;
inline constexpr int loopTempoVersion = 50;
inline constexpr int clipGainEnvelopeVersion = 51;
inline constexpr int offlineFxVersion = 52;
inline constexpr int linkedPatternVersion = 53;
inline constexpr int compoundAudioVersion = 54;
inline constexpr int busSendsVersion = 55;
inline constexpr int stagedAutomationVersion = 56;
inline constexpr int dynamicsChainVersion = 57;
inline constexpr int flexibleRoutingVersion = 58;
inline constexpr int bandDesignVersion = 59;
inline constexpr int pluginAutomationVersion = 60;
inline constexpr int cueMixVersion = 61;
inline constexpr int pluginSidechainVersion = 62;
inline constexpr int editedOfflineTakeVersion = 63;
inline constexpr int clipProcessHistoryVersion = 64;
inline constexpr int takeManagementVersion = 65;
inline constexpr int recordingAlternativesVersion = 66;
inline constexpr int autoScoreVersion = 67;
inline constexpr int outputControlVersion = 68;
inline constexpr int streamedAudioVersion = 69;
inline constexpr int hardwareInsertVersion = 70;
inline constexpr int pluginAssetVersion = 71;
class PluginStateAssets;
juce::var encodeHardwareInsert(const studio::HardwareInsertSettings&);
bool decodeHardwareInsert(const juce::var&, Arrangement&);
inline constexpr auto projectSizeLimit = 16LL * 1024 * 1024;
inline const auto compactJson = juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::none).withMaxDecimalPlaces(17);
inline constexpr auto masterAutomationLaneCount = static_cast<size_t>(AutomationParameter::balance) + 1;

struct AssetPath
{
    juce::File external;
    juce::File original;
    juce::String name;
    bool reuse = false;
    juce::String replacedName;
};

using AssetPathResolver = std::function<const AssetPath&(const AudioSource&)>;
using AudioAssetLoader = std::function<juce::String(const juce::Uuid&, const juce::String&, const juce::File&,
                                                  const juce::String&, std::shared_ptr<const AudioSource>&, bool, bool)>;
juce::var encodeSamplerMedia(const SamplerMedia&, const AssetPathResolver&);
juce::String decodeSamplerMedia(const juce::DynamicObject&, const AudioAssetLoader&, SamplerMedia&);
juce::var encodeSamplerPads(const SamplerPadBank&, const AssetPathResolver&);
juce::String decodeSamplerPads(const juce::DynamicObject&, const AudioAssetLoader&, SampleInstrument&);
juce::var encodeSampler(const SampleInstrument&, const AssetPathResolver&);
juce::String decodeSampler(const juce::DynamicObject&, const AudioAssetLoader&, SampleInstrument&);
using AudioRowVisitor = std::function<void(juce::DynamicObject&)>;
using StoredAssetVisitor = std::function<void(juce::DynamicObject&, const juce::Uuid&, const juce::String&)>;

juce::String legacyAssetName(const juce::Uuid& id);
bool validAssetName(const juce::String& name);
bool unchangedBackingFile(const AudioSource& source);
bool matchesCollectedAudio(const juce::File& file, const AudioSource& source);
juce::var readProjectManifest(const juce::File& file);
juce::String manifestStamp(const juce::String& contents, const juce::var& manifest);
juce::String projectStamp(const juce::File& file, juce::var* parsed = nullptr, juce::String* original = nullptr);
juce::File milestonesFolder(const juce::File& project);
juce::File milestoneManifest(const juce::File& project, const juce::Uuid& id);
std::optional<ProjectMilestone> readMilestone(const juce::File& file, const juce::var& manifest);
juce::String audioLockName(const juce::File& folder);
std::map<juce::Uuid, juce::String> storedAssets(const juce::var& json);
bool copyProjectFile(const juce::File& from, const juce::File& to, const std::function<bool()>& proceed);
juce::String copyMilestones(const juce::File& source, const juce::File& destination, std::vector<juce::File>& copied,
                            const std::function<bool()>& proceed);
bool writeManifest(const juce::File& file, const juce::String& text);
juce::String writeAsset(const AudioSource& source, const juce::File& destination, const std::function<bool()>& proceed = {});
void visitArrangementAudioRows(const juce::DynamicObject* arrangement, const AudioRowVisitor& visit, int depth = 0);
void visitStoredAssets(const juce::var& json, const StoredAssetVisitor& visit);

bool readEditLock(const juce::DynamicObject& data, EditLock& lock, int revision);
juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields);
bool readNumber(const juce::DynamicObject& row, const char* key, double& value);
void encodeGraphicEq(juce::DynamicObject& row, const GraphicEq& equalizer);
bool decodeGraphicEq(const juce::DynamicObject& row, GraphicEq& equalizer);
bool usesGraphicEq(const Arrangement& project);
void encodeDynamics(juce::DynamicObject& row, const DynamicsSettings& settings);
bool decodeDynamics(const juce::DynamicObject& row, DynamicsSettings& settings);
juce::String encodePlugin(const PluginSlot& slot, juce::var& result, PluginStateAssets* states);
juce::String encodeInserts(const Track& track, juce::Array<juce::var>& chain, PluginStateAssets* states = nullptr);
bool decodePlugin(const juce::var& value, PluginSlot& slot, PluginStateAssets* states = nullptr);
juce::String decodeInserts(const juce::DynamicObject& row, Track& track, PluginStateAssets* states = nullptr, bool master = false);
bool usesMidi(const Arrangement& state);
bool usesSynth(const Arrangement& state);
bool usesDrums(const Track& track);
bool usesDrums(const Arrangement& state);
bool usesEffectsAutomation(const Arrangement& state);
juce::var encodeSynth(const SynthSettings& synth);
bool decodeSynth(const juce::var& value, SynthSettings& synth);
void encodeTakeMetadata(juce::DynamicObject& row, bool starred, const std::optional<CompSource>& source);
bool readTakeMetadata(const juce::DynamicObject& row, int revision, bool& starred, std::optional<CompSource>& source);
juce::var encodeDrumSteps(const DrumSteps&);
std::shared_ptr<const DrumSteps> decodeDrumSteps(const juce::var&);
juce::var encodeMidiClip(const MidiClip& clip);
bool decodeMidiClips(const juce::DynamicObject& root, Arrangement& state, int revision);
juce::var encodeClipLauncher(const studio::ClipLauncherGrid&, const AssetPathResolver&);
juce::String decodeClipLauncher(const juce::var&, const AudioAssetLoader&, Arrangement&);

template<class T, size_t N>
juce::var encodeNumbers(const std::array<T, N>& values)
{
    juce::Array<juce::var> result;
    for (const auto value : values) result.add(value);
    return result;
}

template<class T, size_t N>
bool decodeNumbers(const juce::var& row, std::array<T, N>& values)
{
    const auto* fields = row.getArray();
    if (!fields || fields->size() != static_cast<int>(N)) return false;
    for (size_t i = 0; i < N; ++i)
    {
        const auto& value = fields->getReference(static_cast<int>(i));
        if constexpr (std::is_same_v<T, int>)
        {
            if (!value.isInt()) return false;
            values[i] = static_cast<int>(value);
        }
        else
        {
            if (!value.isInt() && !value.isInt64() && !value.isDouble()) return false;
            values[i] = static_cast<T>(static_cast<double>(value));
        }
    }
    return true;
}

juce::String encodeArrangement(const Arrangement& project, const AssetPathResolver& assetPath, PluginStateAssets& states, juce::var& result);
juce::String decodeArrangement(const juce::DynamicObject* root, int revision, const AudioAssetLoader& loadAsset, PluginStateAssets* states, Arrangement& loaded,
                               bool allowAlternatives = true, bool allowOfflineFx = true, bool allowCompound = true,
                               juce::StringArray* recoveredDynamicsTracks = nullptr);
}
