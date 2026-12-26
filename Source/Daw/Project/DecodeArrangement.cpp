#include "ProjectInternal.h"
#include "../HostModulation.h"
#include "../SidechainRouting.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "../AudioFileFormats.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace udaw::project
{
static juce::String decodeAutomation(const juce::DynamicObject& track, Track& loadedTrack, int revision, size_t lanes)
{
    if (revision < stagedAutomationVersion) lanes = std::min(lanes, automationParametersPerStage);
    if (revision >= independentGainVersion && track.hasProperty("gainAutomationReference"))
    {
        double reference = 0;
        if (!readNumber(track, "gainAutomationReference", reference) ||
            reference < MixSettings::minimumGainAutomationReference || reference > 2)
            return "The project contains an invalid automation gain reference.";
        loadedTrack.mix.gainAutomationReference = static_cast<float>(reference);
    }
    for (size_t lane = 0; lane < lanes; ++lane)
    {
        const auto& field = automationFields[lane];
        if ((lane >= static_cast<size_t>(AutomationParameter::tone) && revision < effectsAutomationVersion) ||
            !track.hasProperty(field.property))
            continue;
        const auto* points = track.getProperty(field.property).getArray();
        if (points == nullptr || points->size() > 1024)
            return "The project contains an invalid automation envelope.";
        auto& envelope = loadedTrack.automation[lane];
        for (const auto& value : *points)
        {
            const auto* pair = value.getArray();
            if (pair == nullptr || pair->size() != 2)
                return "The project contains an invalid automation point.";
            const auto& timeValue = pair->getReference(0);
            const auto& amountValue = pair->getReference(1);
            const auto isNumber = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
            const auto time = static_cast<double>(timeValue);
            const auto amount = static_cast<double>(amountValue);
            if (!isNumber(timeValue) || !isNumber(amountValue) || !std::isfinite(time) || !std::isfinite(amount) ||
                time < 0 || time > Session::maxTime || (!envelope.empty() && time <= envelope.back().time) ||
                amount < field.low || amount > field.high)
                return "The project contains an invalid automation point.";
            envelope.push_back({time, static_cast<float>(amount)});
        }
    }
    if (revision >= automationLanesVersion && track.hasProperty("automationVisibility"))
    {
        const auto& value = track.getProperty("automationVisibility");
        const auto mask = static_cast<int>(value);
        if (!value.isInt() || mask < 0 || static_cast<AutomationLaneMask>(mask) >= (1u << lanes))
            return "The project contains invalid automation visibility.";
        loadedTrack.automationVisibility = static_cast<AutomationLaneMask>(mask);
    }
    if (revision >= automationLanesVersion && track.hasProperty("hiddenAutomationLanes"))
    {
        const auto& value = track.getProperty("hiddenAutomationLanes");
        const auto mask = static_cast<int>(value);
        if (!value.isInt() || mask < 0 || static_cast<AutomationLaneMask>(mask) >= (1u << lanes))
            return "The project contains invalid hidden automation lanes.";
        loadedTrack.hiddenAutomationLanes = static_cast<AutomationLaneMask>(mask) & ~loadedTrack.automationVisibility.value_or(0);
    }
    if (revision >= automationLanesVersion && track.hasProperty("automationLaneSettings"))
    {
        const auto* laneRows = track.getProperty("automationLaneSettings").getArray();
        if (laneRows == nullptr || laneRows->size() > static_cast<int>(lanes))
            return "The project contains invalid automation lane settings.";
        AutomationLaneMask seen = 0;
        for (const auto& row : *laneRows)
        {
            const auto* fields = row.getArray();
            if (!fields || fields->size() != 5 || !(*fields)[0].isInt() || !(*fields)[1].isInt() ||
                !(*fields)[2].isBool() || !(*fields)[3].isBool() || !(*fields)[4].isInt())
                return "The project contains invalid automation lane settings.";
            const auto lane = static_cast<int>((*fields)[0]);
            const auto height = static_cast<int>((*fields)[1]);
            const auto shape = static_cast<int>((*fields)[4]);
            if (!juce::isPositiveAndBelow(lane, static_cast<int>(lanes)) ||
                height < AutomationLaneSettings::minimumHeight || height > AutomationLaneSettings::maximumHeight ||
                !juce::isPositiveAndBelow(shape, static_cast<int>(AutomationShape::smooth) + 1))
                return "The project contains invalid automation lane settings.";
            const auto bit = automationLaneBit(static_cast<AutomationParameter>(lane));
            if ((seen & bit) != 0)
                return "The project contains duplicate automation lane settings.";
            seen |= bit;
            loadedTrack.automationLanes[static_cast<size_t>(lane)] = {height, static_cast<bool>((*fields)[2]),
                static_cast<bool>((*fields)[3]), static_cast<AutomationShape>(shape)};
        }
    }
    // Legacy envelopes replaced the fader. Keep both the stored points and the audible mix at load time.
    if (revision < independentGainVersion) loadedTrack.preserveAbsoluteGainAutomation();
    return {};
}

juce::String decodeArrangement(const juce::DynamicObject* root, int revision, const AudioAssetLoader& loadAsset, PluginStateAssets* states, Arrangement& loaded,
                               bool allowAlternatives, bool allowOfflineFx, bool allowCompound,
                               juce::StringArray* recoveredDynamicsTracks)
{
    const auto legacy = revision == 1;
    if (root == nullptr)
        return "The project arrangement is invalid.";
    if (root->hasProperty("hostModulation"))
    {
        auto decoded = studio::decodeHostModulation(root->getProperty("hostModulation"));
        if (!decoded) return "The project contains an invalid host modulation graph.";
        if (!decoded->sources.empty()) loaded.hostModulation = std::make_shared<const studio::HostModulationGraph>(std::move(*decoded));
    }
    if (const auto& folders = root->getProperty("folderHistory"); folders.isArray())
        loaded.folderHistory = decodeProjectView(object({{"trackFolders", folders}})).trackFolders;
    const auto numericCue = [](const juce::var& number) { return number.isDouble() || number.isInt() || number.isInt64(); };
    if (revision >= cueMixVersion && root->hasProperty("cueMasters"))
    {
        const auto* values = root->getProperty("cueMasters").getArray();
        if (!values || values->size() != static_cast<int>(CueSend::pairCount)) return "The project cue mixes are invalid.";
        for (int bus = 0; bus < values->size(); ++bus)
        {
            const auto& value = (*values)[bus];
            const auto gain = static_cast<double>(value);
            if (!numericCue(value) || !std::isfinite(gain) || gain < 0 || gain > 1) return "The project cue mixes are invalid.";
            loaded.cueMasters[static_cast<size_t>(bus)] = static_cast<float>(gain);
        }
    }
    if (revision >= outputControlVersion && root->hasProperty("outputControl"))
    {
        const auto invalid = "The project output control is invalid.";
        const auto* data = root->getProperty("outputControl").getDynamicObject();
        if (!data || !data->getProperty("enabled").isBool() || !data->getProperty("device").isString())
            return invalid;
        const auto* mixes = data->getProperty("mixes").getArray();
        if (!mixes || mixes->size() > OutputControl::maxChannels / 2) return invalid;
        auto& control = loaded.outputControl;
        control.enabled = static_cast<bool>(data->getProperty("enabled"));
        control.device = data->getProperty("device").toString();
        for (const auto& entry : *mixes)
        {
            const auto* mix = entry.getDynamicObject();
            if (!mix || !mix->getProperty("channel").isInt() || !numericCue(mix->getProperty("level")) ||
                !mix->getProperty("click").isBool())
                return invalid;
            const auto* sources = mix->getProperty("sources").getArray();
            if (!sources || sources->size() > 65) return invalid;
            OutputControl::Mix decoded {static_cast<int>(mix->getProperty("channel")), static_cast<float>(mix->getProperty("level")),
                                        static_cast<bool>(mix->getProperty("click")), {}};
            for (const auto& value : *sources)
            {
                const auto* source = value.getDynamicObject();
                if (!source || !source->getProperty("track").isString() || !source->getProperty("point").isInt() ||
                    !numericCue(source->getProperty("level")) || !numericCue(source->getProperty("pan")))
                    return invalid;
                const auto track = source->getProperty("track").toString();
                const juce::Uuid id(track);
                if (id.toString() != track) return invalid;
                decoded.sources.push_back({id, static_cast<OutputControl::Point>(static_cast<int>(source->getProperty("point"))),
                                           static_cast<float>(source->getProperty("level")), static_cast<float>(source->getProperty("pan"))});
            }
            control.mixes.push_back(std::move(decoded));
        }
        if (!control.valid()) return invalid;
    }
    const auto* rows = root->getProperty("clips").getArray();
    if (rows == nullptr)
        return "The project clip list is missing.";

    loaded.clips.reserve(static_cast<size_t>(rows->size()));
    if (legacy && rows->size() > 64)
        return "The project has more than 64 tracks.";
    if (!legacy)
    {
        const auto* tracks = root->getProperty("tracks").getArray();
        double master = 0;
        if (tracks == nullptr || tracks->size() > 64 || !readNumber(*root, "master", master) || master < 0 || master > 2)
            return "The project mixer settings are invalid.";
        loaded.master.mix.gain = static_cast<float>(master);
        if (const auto& colour = root->getProperty("masterColourPreset"); colour.isInt())
            loaded.master.colourPreset = juce::jlimit(-1, Track::colourPresets - 1, static_cast<int>(colour));
        if (revision >= 6)
        {
            double balance = 0;
            const auto& muted = root->getProperty("masterMuted");
            if (!readNumber(*root, "masterBalance", balance) || balance < -1 || balance > 1 || !muted.isBool())
                return "The project master output settings are invalid.";
            loaded.master.mix.pan = static_cast<float>(balance);
            loaded.master.mix.muted = static_cast<bool>(muted);
        }
        if (revision >= 3 && (!readNumber(*root, "bpm", loaded.bpm) || loaded.bpm < 30 || loaded.bpm > 300))
            return "The project tempo is invalid.";
        if (revision >= 7)
        {
            const auto& beats = root->getProperty("beatsPerBar");
            const auto& unit = root->getProperty("beatUnit");
            loaded.signature = { static_cast<int>(beats), static_cast<int>(unit) };
            if (!beats.isInt() || !unit.isInt() || !loaded.signature.isValid())
                return "The project time signature is invalid.";
            if (root->hasProperty("masterEffects"))
            {
                const auto* effects = root->getProperty("masterEffects").getDynamicObject();
                double eq = 0, compression = 0, reverb = 0;
                if (!effects || !effects->getProperty("effectsEnabled").isBool() ||
                    !readNumber(*effects, "eq", eq) || eq < -12 || eq > 12 ||
                    !readNumber(*effects, "compression", compression) || compression < 0 || compression > 1 ||
                    !readNumber(*effects, "reverb", reverb) || reverb < 0 || reverb > 1)
                    return "The project master effects settings are invalid.";
                auto& mix = loaded.master.mix;
                mix.eq = static_cast<float>(eq);
                mix.compression = static_cast<float>(compression);
                mix.reverb = static_cast<float>(reverb);
                mix.effectsEnabled = static_cast<bool>(effects->getProperty("effectsEnabled"));
                if (revision >= graphicEqVersion && !decodeGraphicEq(*effects, mix.graphicEq))
                    return "The project contains invalid Master equalizer settings.";
                if (revision >= dynamicsVersion && !decodeDynamics(*effects, mix.dynamics))
                    return "The project contains invalid Master dynamics settings.";
                if (revision >= sharedReverbVersion && effects->hasProperty("sharedReverbReturn"))
                {
                    double amount = 0;
                    if (!readNumber(*effects, "sharedReverbReturn", amount) || amount < 0 || amount > 1)
                        return "The project contains an invalid shared reverb return.";
                    mix.sharedReverbReturn = static_cast<float>(amount);
                }
                if (revision >= sharedDelayVersion && effects->hasProperty("sharedDelayReturn"))
                {
                    double amount = 0;
                    if (!readNumber(*effects, "sharedDelayReturn", amount) || amount < 0 || amount > 1)
                        return "Invalid Master delay return.";
                    mix.sharedDelayReturn = static_cast<float>(amount);
                }
                if (const auto error = decodeInserts(*effects, loaded.master, states, true); error.isNotEmpty())
                    return error;
                if (revision >= masterAutomationAndMidiChanceVersion)
                    if (const auto error = decodeAutomation(*effects, loaded.master, revision, masterAutomationLaneCount); error.isNotEmpty())
                        return error;
            }
        }
        std::set<juce::Uuid> trackIds;
        for (const auto& entry : *tracks)
        {
            const auto* track = entry.getDynamicObject();
            double gain = 0, pan = 0, eq = 0, compression = 0, reverb = 0;
            if (track == nullptr || !track->getProperty("name").isString() ||
                !track->getProperty("muted").isBool() || !track->getProperty("solo").isBool() ||
                !readNumber(*track, "gain", gain) || gain < 0 || gain > 2 ||
                !readNumber(*track, "pan", pan) || pan < -1 || pan > 1 ||
                !readNumber(*track, "eq", eq) || eq < -12 || eq > 12 ||
                !readNumber(*track, "compression", compression) || compression < 0 || compression > 1 ||
                !readNumber(*track, "reverb", reverb) || reverb < 0 || reverb > 1)
                return "The project contains invalid track settings.";
            const auto& effects = track->getProperty("effectsEnabled");
            const auto& colour = track->getProperty("colour");
            if (revision >= 5 && (!effects.isBool() || !colour.isInt() ||
                                  !juce::isPositiveAndBelow(static_cast<int>(colour), 64)))
                return "The project has invalid track FX settings.";
            const MixSettings mix { static_cast<float>(gain), static_cast<float>(pan), static_cast<float>(eq),
                                    static_cast<float>(compression), static_cast<float>(reverb),
                                    static_cast<bool>(track->getProperty("muted")), static_cast<bool>(track->getProperty("solo")),
                                    revision < 5 || static_cast<bool>(effects) };
            const auto& input = track->getProperty("input");
            const auto& channel = track->getProperty("channel");
            if (revision >= 3 && (!input.isString() || !channel.isInt() ||
                                  !juce::isPositiveAndBelow(static_cast<int>(channel), 256)))
                return "The project contains invalid input routing.";
            Track loadedTrack {track->getProperty("name").toString(), mix,
                revision >= 3 ? input.toString() : juce::String{}, revision >= 3 ? static_cast<int>(channel) : 0, {}};
            if (revision >= cueMixVersion && track->hasProperty("cueSends"))
            {
                const auto* values = track->getProperty("cueSends").getArray();
                if (!values || values->size() != static_cast<int>(CueSend::pairCount) ||
                    static_cast<bool>(track->getProperty("group"))) return "The project cue mixes are invalid.";
                for (int bus = 0; bus < values->size(); ++bus)
                {
                    const auto* pairs = (*values)[bus].getArray();
                    if (!pairs || pairs->size() != 2 || !numericCue((*pairs)[0]) || !numericCue((*pairs)[1]))
                        return "The project cue mixes are invalid.";
                    CueSend send{static_cast<float>((*pairs)[0]), static_cast<float>((*pairs)[1])};
                    if (!send.valid()) return "The project cue mixes are invalid.";
                    loadedTrack.cueSends[static_cast<size_t>(bus)] = send;
                }
            }
            if (revision >= duplicatedInputVersion && track->hasProperty("duplicateInput"))
            {
                const auto& duplicate = track->getProperty("duplicateInput");
                if (!duplicate.isBool()) return "The project contains invalid input routing.";
                loadedTrack.duplicateInput = static_cast<bool>(duplicate);
            }
            if (revision >= stereoInputVersion && track->hasProperty("stereoInput"))
            {
                const auto& stereo = track->getProperty("stereoInput");
                if (!stereo.isBool() || (static_cast<bool>(stereo) &&
                    ((revision < recordingModeVersion && loadedTrack.inputDevice.isEmpty()) ||
                     (loadedTrack.inputChannel >= 255 && !loadedTrack.duplicateInput) || track->hasProperty("midiInput"))))
                    return "The project contains an invalid stereo input pair.";
                loadedTrack.stereoInput = static_cast<bool>(stereo);
            }
            if (loadedTrack.duplicateInput && !loadedTrack.stereoInput)
                return "The project contains invalid input routing.";
            if (revision >= graphicEqVersion && !decodeGraphicEq(*track, loadedTrack.mix.graphicEq))
                return "The project contains invalid track equalizer settings.";
            if (revision >= dynamicsVersion && !decodeDynamics(*track, loadedTrack.mix.dynamics))
                return "The project contains invalid track dynamics settings.";
            if (revision >= sharedReverbVersion && track->hasProperty("sharedReverbSend"))
            {
                double amount = 0;
                if (!readNumber(*track, "sharedReverbSend", amount) || amount < 0 || amount > 1)
                    return "The project contains an invalid shared reverb send.";
                loadedTrack.mix.sharedReverbSend = static_cast<float>(amount);
            }
            if (revision >= sharedDelayVersion && track->hasProperty("sharedDelaySend"))
            {
                double amount = 0;
                if (!readNumber(*track, "sharedDelaySend", amount) || amount < 0 || amount > 1)
                    return "Invalid track delay send.";
                loadedTrack.mix.sharedDelaySend = static_cast<float>(amount);
            }
            if (revision >= inputEffectVersion && track->hasProperty("inputEffect"))
            {
                const auto effect = track->getProperty("inputEffect");
                const auto print = track->getProperty("printInputEffect");
                if (!effect.isInt() || !juce::isPositiveAndBelow(static_cast<int>(effect), static_cast<int>(InputEffect::count)) ||
                    !print.isBool())
                    return "The project contains invalid recording input effects.";
                loadedTrack.inputEffect = static_cast<InputEffect>(static_cast<int>(effect));
                loadedTrack.printInputEffect = static_cast<bool>(print) && loadedTrack.inputEffect != InputEffect::none;
            }
            if (revision >= midiProjectVersion && track->hasProperty("midiInput"))
            {
                const auto& midiInput = track->getProperty("midiInput");
                const auto& midiName = track->getProperty("midiInputName");
                if (!midiInput.isString() || !midiName.isString())
                    return "The project contains invalid MIDI routing.";
                loadedTrack.isMidi = true;
                loadedTrack.midiInput = midiInput.toString();
                loadedTrack.midiInputName = midiName.toString();
                if (track->hasProperty("midiScaleLock"))
                {
                    const auto mode = track->getProperty("midiScaleLock");
                    if (!mode.isInt() || !studio::validScaleLock(static_cast<studio::ScaleLockMode>(static_cast<int>(mode))))
                        return "The project contains an invalid MIDI scale lock.";
                    loadedTrack.midiScaleLock = static_cast<studio::ScaleLockMode>(static_cast<int>(mode));
                }
                if (track->hasProperty("midiProcessing"))
                {
                    const auto* processing = track->getProperty("midiProcessing").getDynamicObject();
                    const auto* slots = processing ? processing->getProperty("slots").getArray() : nullptr;
                    if (!slots || slots->size() > static_cast<int>(studio::MidiProcessorSettings::maxSlots) ||
                        !processing->getProperty("recordProcessed").isBool())
                        return "The project contains invalid MIDI processor settings.";
                    for (const auto& item : *slots)
                    {
                        const auto* slot = item.getDynamicObject();
                        if (!slot || !slot->getProperty("id").isString() || !slot->getProperty("type").isString() ||
                            !slot->getProperty("state").isString() || !slot->getProperty("bypassed").isBool())
                            return "The project contains an invalid MIDI processor slot.";
                        const auto id = slot->getProperty("id").toString();
                        const juce::Uuid identifier(id);
                        if (identifier.toString() != id) return "The project contains an invalid MIDI processor slot ID.";
                        loadedTrack.midiProcessors.slots.push_back({identifier, slot->getProperty("type").toString(),
                            slot->getProperty("state").toString(), static_cast<bool>(slot->getProperty("bypassed"))});
                    }
                    if (static_cast<bool>(processing->getProperty("recordProcessed")))
                        loadedTrack.midiProcessors.tap = studio::MidiProcessorSettings::Tap::processed;
                    if (!loadedTrack.midiProcessors.valid()) return "The project contains invalid MIDI processor settings.";
                }
                if (revision >= regionSettingsVersion && track->hasProperty("followSectionTranspose"))
                {
                    const auto& follow = track->getProperty("followSectionTranspose");
                    if (!follow.isBool()) return "The project contains invalid MIDI routing.";
                    loadedTrack.followSectionTranspose = static_cast<bool>(follow);
                }
                if (track->hasProperty("instrument") &&
                    !decodePlugin(track->getProperty("instrument"), loadedTrack.instrument.emplace(), states))
                    return "The project contains an invalid MIDI instrument.";
                if (revision >= synthProjectVersion && track->hasProperty("synth") &&
                    (loadedTrack.instrument || !decodeSynth(track->getProperty("synth"), loadedTrack.synth.emplace())))
                    return "The project contains an invalid synth patch.";
                if (revision >= drumsProjectVersion && track->hasProperty("drummer"))
                {
                    const auto* drums = track->getProperty("drummer").getDynamicObject();
                    if (!drums || !drums->getProperty("kit").isBool() || !drums->getProperty("follow").isBool() ||
                        !drums->getProperty("style").isInt())
                        return "The project contains invalid drummer settings.";
                    loadedTrack.drumKit = static_cast<bool>(drums->getProperty("kit"));
                    loadedTrack.drummerFollow = static_cast<bool>(drums->getProperty("follow"));
                    loadedTrack.drummerStyle = static_cast<int>(drums->getProperty("style"));
                    if (!juce::isPositiveAndBelow(loadedTrack.drummerStyle,
                                                 revision >= rhythmStylesVersion ? RhythmStyles::count : RhythmStyles::legacyCount) ||
                        (loadedTrack.drumKit && (loadedTrack.instrument || loadedTrack.synth)))
                        return "The project contains invalid drummer settings.";
                }
            }
            loadedTrack.colourIndex = revision >= 5 ? static_cast<int>(colour) : static_cast<int>(loaded.tracks.size());
            if (revision >= groupRoutingVersion)
            {
                if (track->hasProperty("group"))
                {
                    const auto group = track->getProperty("group");
                    if (!group.isBool() || (static_cast<bool>(group) &&
                        (loadedTrack.isMidi || loadedTrack.stereoInput || loadedTrack.inputDevice.isNotEmpty())))
                        return "The project contains an invalid group bus.";
                    loadedTrack.isGroup = static_cast<bool>(group);
                }
                if (track->hasProperty("outputGroup"))
                {
                    const auto& id = track->getProperty("outputGroup");
                    loadedTrack.outputGroup = juce::Uuid(id.toString());
                    if (loadedTrack.isGroup || !id.isString() || loadedTrack.outputGroup.isNull() ||
                        loadedTrack.outputGroup.toString() != id.toString())
                        return "The project contains an invalid group destination.";
                }
            }
            if (track->hasProperty("internalInputSource"))
            {
                const auto& id = track->getProperty("internalInputSource");
                loadedTrack.internalInputSource = juce::Uuid(id.toString());
                if (!loadedTrack.acceptsAudio() || !id.isString() || loadedTrack.internalInputSource.isNull() ||
                    loadedTrack.internalInputSource.toString() != id.toString() || loadedTrack.inputDevice.isNotEmpty())
                    return "The project contains an invalid internal recording source.";
                loadedTrack.inputChannel = 0;
                loadedTrack.duplicateInput = false;
                loadedTrack.monitor = false;
            }
            if (!readEditLock(*track, loadedTrack.editLock, revision))
                return "The project contains an invalid track edit lock.";
            if (revision >= linkedEditingVersion && track->hasProperty("editGroup"))
            {
                const auto& group = track->getProperty("editGroup");
                loadedTrack.editGroup = juce::Uuid(group.toString());
                if (!loadedTrack.acceptsAudio() || !group.isString() || loadedTrack.editGroup.isNull() ||
                    loadedTrack.editGroup.toString() != group.toString())
                    return "The project contains an invalid audio edit group.";
            }
            if (revision >= 8)
            {
                const auto& id = track->getProperty("id");
                const auto& badge = track->getProperty(track->hasProperty("extendedBadge") ? "extendedBadge" : "badge");
                loadedTrack.id = juce::Uuid(id.toString());
                if (!id.isString() || loadedTrack.id.isNull() || loadedTrack.id.toString() != id.toString() ||
                    !trackIds.insert(loadedTrack.id).second || !badge.isInt() ||
                    !juce::isPositiveAndBelow(static_cast<int>(badge), static_cast<int>(TrackBadge::count)))
                    return "The project contains an invalid track identity or icon.";
                loadedTrack.badge = static_cast<TrackBadge>(static_cast<int>(badge));
            }
            if (revision >= 9)
            {
                const auto& monitor = track->getProperty("monitor");
                const auto& frozen = track->getProperty("frozen");
                if (!monitor.isBool() || !frozen.isBool() ||
                    !readNumber(*track, "recordOffset", loadedTrack.recordingOffset) ||
                    std::abs(loadedTrack.recordingOffset) > 0.5)
                    return "The project contains invalid monitoring or freeze settings.";
                loadedTrack.monitor = static_cast<bool>(monitor);
                loadedTrack.frozen = static_cast<bool>(frozen);
                if (!loadedTrack.acceptsAudio() && loadedTrack.frozen)
                    return "The project contains an invalid frozen track.";
                if (track->hasProperty("colourPreset"))
                {
                    const auto& preset = track->getProperty("colourPreset");
                    loadedTrack.colourPreset = static_cast<int>(preset);
                    if (!preset.isInt() || loadedTrack.colourPreset < -1 || loadedTrack.colourPreset >= Track::colourPresets)
                        return "The project contains an invalid track colour.";
                }
                if (const auto error = decodeAutomation(*track, loadedTrack, revision, loadedTrack.automation.size()); error.isNotEmpty())
                    return error;
            }
            if (revision >= soundDesignVersion && track->hasProperty("guitarRig"))
            {
                const auto* data = track->getProperty("guitarRig").getDynamicObject();
                auto& rig = loadedTrack.guitarRig.emplace();
                std::array<int, 4> models {};
                std::array<float, 3> levels {};
                if (!data || !decodeNumbers(data->getProperty("models"), models) ||
                    !decodeNumbers(data->getProperty("levels"), levels) ||
                    !decodeNumbers(data->getProperty("amounts"), rig.amounts) ||
                    !decodeNumbers(data->getProperty("order"), rig.order))
                    return "The project contains an invalid guitar rig.";
                rig.amp = models[0]; rig.cabinet = models[1]; rig.microphone = models[2]; rig.pedals = models[3];
                rig.gain = levels[0]; rig.tone = levels[1]; rig.level = levels[2];
                if (!rig.valid() || !loadedTrack.acceptsAudio()) return "The project contains an invalid guitar rig.";
            }
            if (track->hasProperty("hostMacros"))
                if (!(loadedTrack.hostMacros = studio::decodeHostMacros(track->getProperty("hostMacros"))))
                    return "The project contains an invalid host macro bank.";
            if (revision >= soundDesignVersion && track->hasProperty("macros"))
            {
                const auto* data = track->getProperty("macros").getDynamicObject();
                const auto* corners = data ? data->getProperty("corners").getArray() : nullptr;
                auto& macros = loadedTrack.patchMacros.emplace();
                std::array<float, 2> position {};
                if (!data || !corners || corners->size() != 4 || !decodeNumbers(data->getProperty("values"), macros.values) ||
                    !decodeNumbers(data->getProperty("position"), position))
                    return "The project contains invalid patch macros.";
                for (int i = 0; i < corners->size(); ++i)
                    if (!decodeNumbers(corners->getReference(i), macros.corners[static_cast<size_t>(i)]))
                        return "The project contains invalid patch macros.";
                macros.x = position[0]; macros.y = position[1];
                if (!macros.valid()) return "The project contains invalid patch macros.";
            }
            if (revision >= soundDesignVersion && track->hasProperty("sampler"))
            {
                const auto* data = track->getProperty("sampler").getDynamicObject();
                if (!data || !loadedTrack.isMidi || loadedTrack.instrument || loadedTrack.synth || loadedTrack.drumKit)
                    return "The project contains an invalid sampler.";
                if (const auto error = decodeSampler(*data, loadAsset, loadedTrack.sampleInstrument.emplace()); error.isNotEmpty())
                    return error;
            }
            if (revision >= 4)
                if (const auto error = decodeInserts(*track, loadedTrack, states); error.isNotEmpty())
                    return error;
            if (revision >= busSendsVersion && track->hasProperty("busSends"))
            {
                const auto* sends = track->getProperty("busSends").getArray();
                if (loadedTrack.isGroup || !sends || sends->size() > static_cast<int>(BusSend::maxSlots))
                    return "The project contains invalid bus sends.";
                for (const auto& sendValue : *sends)
                {
                    const auto* row = sendValue.getArray();
                    if (!row || (row->size() != 3 && (revision < flexibleRoutingVersion || row->size() != 4)) ||
                        !(*row)[0].isInt() || !(*row)[1].isString() ||
                        !((*row)[2].isDouble() || (*row)[2].isInt()))
                        return "The project contains invalid bus sends.";
                    const auto slot = static_cast<int>((*row)[0]);
                    const auto id = (*row)[1].toString();
                    const auto bus = juce::Uuid(id);
                    const auto sendLevel = static_cast<double>((*row)[2]);
                    const auto point = row->size() == 4 && (*row)[3].isInt() ? static_cast<int>((*row)[3])
                                      : row->size() == 3 ? 0 : -1;
                    if (!juce::isPositiveAndBelow(slot, static_cast<int>(BusSend::maxSlots)) ||
                        !juce::isPositiveAndBelow(point, static_cast<int>(BusSend::pointNames.size())) ||
                        bus.isNull() || bus.toString() != id || !std::isfinite(sendLevel) || sendLevel < 0 || sendLevel > 1 ||
                        !loadedTrack.sends[static_cast<size_t>(slot)].bus.isNull() ||
                        std::any_of(loadedTrack.sends.begin(), loadedTrack.sends.end(), [&](const BusSend& other) { return other.bus == bus; }))
                        return "The project contains invalid bus sends.";
                    loadedTrack.sends[static_cast<size_t>(slot)] = {bus, static_cast<float>(sendLevel), static_cast<BusSend::Point>(point)};
                }
            }
            if (revision >= flexibleRoutingVersion && track->hasProperty("dynamicsKey"))
            {
                const auto& field = track->getProperty("dynamicsKey");
                const auto key = juce::Uuid(field.toString());
                if (!field.isString() || key.isNull() || key == loadedTrack.id || key.toString() != field.toString())
                    return "The project contains an invalid sidechain source.";
                loadedTrack.dynamicsKey = key;
                if (track->hasProperty("dynamicsKeyTap"))
                {
                    const auto& tap = track->getProperty("dynamicsKeyTap");
                    if (!tap.isInt() || !studio::validSidechainTap(static_cast<studio::SidechainTap>(static_cast<int>(tap))))
                        return "The project contains an invalid dynamics sidechain tap.";
                    loadedTrack.dynamicsKeyTap = static_cast<studio::SidechainTap>(static_cast<int>(tap));
                }
            }
            if (revision >= autoScoreVersion && track->hasProperty("autoScore"))
            {
                const auto* data = track->getProperty("autoScore").getDynamicObject();
                const auto* notes = data ? data->getProperty("notes").getArray() : nullptr;
                if (!loadedTrack.acceptsAudio() || !notes || notes->size() > static_cast<int>(studio::maximumScoreNotes) ||
                    !data->getProperty("visible").isBool()) return "The project contains an invalid auto score.";
                auto score = std::make_shared<studio::AutoScore>();
                score->reserve(static_cast<size_t>(notes->size()));
                const auto numeric = [](const juce::var& n) { return n.isDouble() || n.isInt() || n.isInt64(); };
                for (const auto& item : *notes)
                {
                    const auto* values = item.getArray();
                    if (!values || values->size() != 3 || !numeric((*values)[0]) || !numeric((*values)[1]) || !(*values)[2].isInt())
                        return "The project contains an invalid auto score.";
                    score->push_back({static_cast<double>((*values)[0]), static_cast<double>((*values)[1]), static_cast<int>((*values)[2])});
                }
                if (!studio::validAutoScore(*score)) return "The project contains an invalid auto score.";
                loadedTrack.autoScore = std::move(score);
                loadedTrack.autoScoreVisible = static_cast<bool>(data->getProperty("visible"));
            }
            loaded.tracks.push_back(std::move(loadedTrack));
        }
    }
    const auto availableBus = [&](const juce::Uuid& id) {
        return id.isNull() || std::any_of(loaded.tracks.begin(), loaded.tracks.end(), [&](const Track& bus) {
            return bus.isGroup && bus.id == id;
        });
    };
    for (auto& track : loaded.tracks)
    {
        if (!availableBus(track.outputGroup) || std::any_of(track.sends.begin(), track.sends.end(), [&](const BusSend& send) {
                return !availableBus(send.bus);
            }))
            return "A track refers to an unavailable group bus.";
        if (track.dynamicsKey.isNull()) continue;
        const auto key = std::find_if(loaded.tracks.begin(), loaded.tracks.end(),
            [&](const Track& source) { return source.id == track.dynamicsKey; });
        if (key == loaded.tracks.end())
        {
            // A stereo replacement in earlier builds could remove the key track.
            if (recoveredDynamicsTracks) recoveredDynamicsTracks->add(track.name);
            track.dynamicsKey = juce::Uuid::null();
        }
        else if (!key->acceptsAudio() && !key->isGroup) return "The project contains an invalid sidechain source.";
    }
    if (!studio::sidechainRoutingValid(loaded.tracks, loaded.master))
        return "The project contains a sidechain feedback route.";
    for (const auto& entry : *rows)
    {
        const auto* row = entry.getDynamicObject();
        if (row == nullptr)
            return "The project contains an invalid clip.";
        const auto& sourceField = row->getProperty("source");
        const auto& name = row->getProperty("name");
        const auto& muted = row->getProperty("muted");
        const auto idText = sourceField.toString();
        const juce::Uuid id(idText);
        Clip clip;
        double gain = 0;
        if (!sourceField.isString() || id.isNull() || id.toString() != idText || !name.isString() ||
            !muted.isBool() || !readNumber(*row, "start", clip.start) || !readNumber(*row, "in", clip.in) ||
            !readNumber(*row, "out", clip.out) || !readNumber(*row, "gain", gain) ||
            clip.start < 0 || clip.in < 0 || clip.out <= clip.in || clip.end() > Session::maxTime + 1.0e-9 ||
            gain < 0 || gain > (revision >= extendedClipGainVersion ? Clip::maxGain : Clip::legacyMaxGain))
            return "The project contains invalid clip settings.";

        if (row->hasProperty("launcherSource"))
        {
            const auto& field = row->getProperty("launcherSource");
            const auto text = field.toString();
            clip.launcherSource = juce::Uuid(text);
            if (!field.isString() || clip.launcherSource.isNull() || clip.launcherSource.toString() != text)
                return "The project contains an invalid launcher source ID.";
        }

        juce::File external;
        const bool externalAudio = revision >= linkedAudioVersion && row->hasProperty("externalAudio");
        const bool legacyWav = revision >= 7 && row->hasProperty("externalWav");
        if (externalAudio || legacyWav)
        {
            const auto& path = row->getProperty(externalAudio ? "externalAudio" : "externalWav");
            if ((externalAudio && legacyWav) || !path.isString() || !juce::File::isAbsolutePath(path.toString()))
                return "The project contains an invalid linked audio path.";
            external = juce::File(path.toString());
            if (externalAudio ? !AudioFileFormats::canImport(external) : !external.hasFileExtension("wav"))
                return "The project contains an invalid linked audio path.";
        }
        auto localName = legacyAssetName(id);
        if (revision >= 9 && row->hasProperty("asset"))
        {
            const auto& asset = row->getProperty("asset");
            localName = asset.toString();
            if (external != juce::File{} || !asset.isString() || !validAssetName(localName) ||
                (revision < originalAssetsVersion && !localName.endsWithIgnoreCase(".wav")))
                return "The project contains an invalid audio filename.";
        }
        // Some older saves included streamed media only inside an offline FX take.
        const auto diskAudio = row->getProperty("diskAudio") == juce::var(true);
        if (const auto error = loadAsset(id, name.toString(), external, localName, clip.source, diskAudio, false); error.isNotEmpty())
            return error;
        if (revision >= audioLoopVersion && row->hasProperty("audioLoop"))
        {
            const auto* data = row->getProperty("audioLoop").getDynamicObject();
            auto& loop = clip.loop.emplace();
            if (!data || !readNumber(*data, "begin", loop.begin) || !readNumber(*data, "end", loop.end) ||
                (revision >= loopTempoVersion && data->hasProperty("cycleBeats") && !readNumber(*data, "cycleBeats", loop.cycleBeats)) ||
                !clip.validSourceBounds())
                return "The project contains an invalid audio loop.";
        }
        if (clip.out > clip.sourceLimit() + 1.0e-9)
            return "A clip trim extends beyond its source audio.";
        clip.out = juce::jmin(clip.out, clip.sourceLimit());
        if (clip.out <= clip.in)
            return "A project clip has an empty trim range.";
        clip.gain = static_cast<float>(gain);
        clip.muted = static_cast<bool>(muted);
        if (legacy)
        {
            clip.track = static_cast<int>(loaded.tracks.size());
            MixSettings mix;
            mix.gain = clip.gain;
            mix.muted = clip.muted;
            loaded.tracks.push_back({clip.source->name, mix, {}, 0, {}});
            loaded.tracks.back().colourIndex = clip.track;
            clip.gain = 1;
            clip.muted = false;
        }
        else
        {
            const auto& track = row->getProperty("track");
            if (!track.isInt() || !juce::isPositiveAndBelow(static_cast<int>(track), static_cast<int>(loaded.tracks.size())))
                return "A project clip refers to an invalid track.";
            clip.track = static_cast<int>(track);
            if (!loaded.tracks[static_cast<size_t>(clip.track)].acceptsAudio())
                return "An audio clip refers to a track that cannot play audio clips.";
        }
        if (revision >= 9)
        {
            const auto& lane = row->getProperty("lane");
            if (!lane.isInt() || !readNumber(*row, "fadeIn", clip.fadeIn) || !readNumber(*row, "fadeOut", clip.fadeOut) ||
                clip.fadeIn < 0 || clip.fadeOut < 0)
                return "The project contains invalid clip fades.";
            if (revision >= fadeOffsetsVersion)
            {
                const auto validOffset = [&](const char* key, double& offset, double fade) {
                    return !row->hasProperty(key) || (readNumber(*row, key, offset) && offset >= 0 && offset < fade);
                };
                if (!validOffset("fadeInOffset", clip.fadeInOffset, clip.fadeIn) ||
                    !validOffset("fadeOutOffset", clip.fadeOutOffset, clip.fadeOut))
                    return "The project contains invalid clip fade offsets.";
            }
            else
            {
                if (clip.fadeIn > clip.duration() + 1.0e-6 || clip.fadeOut > clip.duration() + 1.0e-6)
                    return "The project contains invalid clip fades.";
                clip.fadeIn = std::min(clip.fadeIn, clip.duration());
                clip.fadeOut = std::min(clip.fadeOut, clip.duration());
            }
            clip.lane = static_cast<int>(lane);
            if (clip.lane < Clip::frozenLane || clip.lane > Clip::maxTakeLane ||
                (clip.lane == Clip::frozenLane && !loaded.tracks[static_cast<size_t>(clip.track)].frozen))
                return "The project contains an invalid take lane.";
            clip.normalizeFades();
        }
        if (!readTakeMetadata(*row, revision, clip.starred, clip.compSource))
            return "The project contains invalid take metadata.";
        if (revision >= clipOverridesVersion && row->hasProperty("clipOverrides"))
        {
            const auto* settings = row->getProperty("clipOverrides").getDynamicObject();
            if (!settings) return "The project contains invalid clip overrides.";
            const auto& inShape = settings->getProperty("fadeInShape");
            const auto& outShape = settings->getProperty("fadeOutShape");
            const auto& polarity = settings->getProperty("invertedPolarity");
            if (!inShape.isInt() || !outShape.isInt() || !polarity.isBool())
                return "The project contains invalid clip overrides.";
            clip.fadeInShape = static_cast<FadeShape>(static_cast<int>(inShape));
            clip.fadeOutShape = static_cast<FadeShape>(static_cast<int>(outShape));
            clip.invertedPolarity = static_cast<bool>(polarity);
            if (!clip.validPlaybackSettings()) return "The project contains invalid clip overrides.";
        }
        if (revision >= regionSettingsVersion && row->hasProperty("clipName"))
        {
            const auto& clipName = row->getProperty("clipName");
            if (!clipName.isString() || clipName.toString().length() > 120)
                return "The project contains an invalid clip name.";
            clip.name = clipName.toString();
        }
        if (revision >= clipSyncPointVersion && row->hasProperty("syncPoint"))
        {
            double point = 0;
            if (!readNumber(*row, "syncPoint", point) || point < 0 || point > clip.source->duration() || clip.loop)
                return "The project contains an invalid clip sync point.";
            clip.syncPoint = point;
        }
        if (revision >= clipGroupsVersion && row->hasProperty("clipGroup"))
        {
            const auto& group = row->getProperty("clipGroup");
            clip.clipGroup = juce::Uuid(group.toString());
            if (!group.isString() || clip.clipGroup.isNull() || clip.clipGroup.toString() != group.toString())
                return "The project contains an invalid clip group.";
        }
        if (!readEditLock(*row, clip.editLock, revision)) return "The project contains an invalid clip edit lock.";
        if (revision >= clipGainEnvelopeVersion && row->hasProperty("gainEnvelope"))
        {
            constexpr auto invalid = "The project contains an invalid clip gain envelope.";
            const auto* points = row->getProperty("gainEnvelope").getArray();
            if (!points || points->size() > static_cast<int>(Clip::maxGainPoints)) return invalid;
            for (const auto& encodedPoint : *points)
            {
                std::array<double, 2> point {};
                if (!decodeNumbers(encodedPoint, point) || point[1] < 0 || point[1] > 4) return invalid;
                clip.gainEnvelope.push_back({point[0], static_cast<float>(point[1])});
            }
            if (!clip.validGainEnvelope()) return invalid;
        }
        if (revision >= offlineFxVersion && row->hasProperty("offlineFx"))
        {
            constexpr auto invalid = "The project contains an invalid offline FX chain.";
            const auto* data = row->getProperty("offlineFx").getDynamicObject();
            if (!allowOfflineFx || !data) return invalid;
            Track chain;
            if (const auto error = decodeInserts(*data, chain, states); error.isNotEmpty()) return invalid;
            Arrangement dry;
            if (const auto error = decodeArrangement(data->getProperty("dry").getDynamicObject(), revision, loadAsset, states, dry, false, false, false);
                error.isNotEmpty()) return error;
            const bool edited = revision >= editedOfflineTakeVersion && dry.clips.size() == 2 && !chain.plugins.empty();
            if (dry.tracks.size() != 1 || (!edited && dry.clips.size() != 1) || dry.clips.front().lane != 0 || !dry.midiClips.empty()) return invalid;
            auto prior = edited ? dry.clips.back().source : nullptr;
            if (prior && (prior->rate != clip.source->rate || prior->samples.getNumSamples() != clip.source->samples.getNumSamples() ||
                          prior->samples.getNumChannels() != clip.source->samples.getNumChannels())) return invalid;
            clip.offlineFx = std::make_shared<const OfflineFxTake>(OfflineFxTake{std::move(dry.clips.front()), std::move(chain.plugins), std::move(prior)});
        }
        // Earlier writers could label the project with the offline FX version when
        // the only processing history was on a take's dry clip.
        if (row->hasProperty("processHistory"))
        {
            constexpr auto invalid = "The project contains invalid clip processing history.";
            const auto* data = row->getProperty("processHistory").getDynamicObject();
            if (!data) return invalid;
            const auto* original = data->getProperty("original").getDynamicObject();
            const auto* steps = data->getProperty("steps").getArray();
            if (!original || !steps || steps->isEmpty() || steps->size() > static_cast<int>(studio::ClipProcessHistory::limit)) return invalid;
            const auto idText = original->getProperty("source").toString();
            const juce::Uuid rawId(idText);
            const auto rawName = original->getProperty("name");
            if (rawId.isNull() || rawId.toString() != idText || !rawName.isString()) return invalid;
            juce::File rawExternal;
            auto rawAsset = original->getProperty("asset").toString();
            if (const auto& link = original->getProperty("externalAudio"); !link.isVoid())
            {
                if (!link.isString() || rawAsset.isNotEmpty() || !juce::File::isAbsolutePath(link.toString())) return invalid;
                rawExternal = juce::File(link.toString());
                if (!AudioFileFormats::canImport(rawExternal)) return invalid;
            }
            else if (!validAssetName(rawAsset)) return invalid;
            studio::ClipProcessHistory history;
            if (const auto error = loadAsset(rawId, rawName.toString(), rawExternal, rawAsset, history.original, false, false); error.isNotEmpty()) return error;
            if (history.original->rate != clip.source->rate || history.original->samples.getNumSamples() != clip.source->samples.getNumSamples() ||
                history.original->samples.getNumChannels() != clip.source->samples.getNumChannels()) return invalid;
            history.rendered = clip.source->id;
            for (const auto& entry : *steps)
            {
                const auto* item = entry.getDynamicObject();
                if (!item) return invalid;
                const auto& kind = item->getProperty("kind");
                const auto& enabled = item->getProperty("enabled");
                studio::ClipProcessStep step;
                if (!kind.isInt() || !enabled.isBool() || !readNumber(*item, "in", step.first) || !readNumber(*item, "out", step.last)) return invalid;
                step.kind = static_cast<studio::ClipProcessKind>(static_cast<int>(kind));
                step.enabled = static_cast<bool>(enabled);
                double amount = 0;
                if (step.kind == studio::ClipProcessKind::cleanup)
                {
                    const auto& hum = item->getProperty("hum");
                    const auto& clicks = item->getProperty("clicks");
                    if (!hum.isInt() || !clicks.isBool() || !readNumber(*item, "profileStart", step.cleanup.profileStart) ||
                        !readNumber(*item, "profileLength", step.cleanup.profileLength) || !readNumber(*item, "reduction", amount)) return invalid;
                    step.cleanup.hum = static_cast<int>(hum);
                    step.cleanup.clicks = static_cast<bool>(clicks);
                    step.cleanup.reduction = static_cast<float>(amount);
                }
                else if (step.kind == studio::ClipProcessKind::pitchEnvelope)
                {
                    const auto* points = item->getProperty("pitchEnvelope").getArray();
                    if (!points || points->size() > static_cast<int>(studio::maxClipPitchPoints)) return invalid;
                    const auto number = [](const juce::var& value) { return value.isDouble() || value.isInt() || value.isInt64(); };
                    for (const auto& point : *points)
                    {
                        const auto* pair = point.getArray();
                        if (!pair || pair->size() != 2 || !number((*pair)[0]) || !number((*pair)[1])) return invalid;
                        step.pitchEnvelope.push_back({static_cast<double>((*pair)[0]), static_cast<float>((*pair)[1])});
                    }
                }
                else
                {
                    if (!readNumber(*item, "semitones", amount)) return invalid;
                    step.semitones = static_cast<float>(amount);
                }
                if (item->hasProperty("noteDetail"))
                {
                    const auto* data = item->getProperty("noteDetail").getDynamicObject();
                    if (!data || !data->getProperty("midi").isInt() || !data->getProperty("preserveTransitions").isBool())
                        return invalid;
                    double cents = 0, strength = 0, drift = 0, vibrato = 0;
                    if (!readNumber(*data, "cents", cents) || !readNumber(*data, "strength", strength) ||
                        !readNumber(*data, "drift", drift) || !readNumber(*data, "vibrato", vibrato))
                        return invalid;
                    step.noteDetail = studio::NotePitchDetail{static_cast<int>(data->getProperty("midi")),
                        static_cast<float>(cents), static_cast<float>(strength), static_cast<float>(drift), static_cast<float>(vibrato),
                        static_cast<bool>(data->getProperty("preserveTransitions"))};
                }
                if (!step.valid(history.original->duration())) return invalid;
                history.steps.push_back(step);
            }
            clip.processHistory = std::make_shared<const studio::ClipProcessHistory>(std::move(history));
        }
        if (revision >= compoundAudioVersion && row->hasProperty("compoundAudio"))
        {
            constexpr auto invalid = "The project contains an invalid compound audio clip.";
            const auto* data = row->getProperty("compoundAudio").getDynamicObject();
            double origin = 0;
            if (!allowCompound || !data || !readNumber(*data, "origin", origin) || origin < 0 || origin >= Session::maxTime)
                return invalid;
            const auto* content = data->getProperty("events").getDynamicObject();
            const auto* count = content == nullptr ? nullptr : content->getProperty("clips").getArray();
            if (!count || count->size() < 2 || count->size() > static_cast<int>(CompoundAudioClip::maxEvents)) return invalid;
            Arrangement events;
            if (const auto error = decodeArrangement(content, revision, loadAsset, states, events, false, true, false); error.isNotEmpty()) return error;
            const auto tolerance = 1.0 / clip.source->rate;
            if (events.tracks.size() != 1 || !events.midiClips.empty() ||
                std::any_of(events.clips.begin(), events.clips.end(), [&](const auto& event) {
                    return event.lane != 0 || event.track != 0 || event.start < origin - tolerance ||
                           event.end() > origin + clip.source->duration() + tolerance;
                })) return invalid;
            clip.compound = std::make_shared<const CompoundAudioClip>(CompoundAudioClip{origin, std::move(events.clips)});
        }
        loaded.clips.push_back(std::move(clip));
    }
    if (revision >= 9)
    {
        const auto* markers = root->getProperty("markers").getArray();
        if (!readNumber(*root, "rangeStart", loaded.range.start) || !readNumber(*root, "rangeEnd", loaded.range.end) ||
            loaded.range.start < 0 || loaded.range.end < loaded.range.start || loaded.range.end > Session::maxTime ||
            markers == nullptr || markers->size() > 256)
            return "The project contains an invalid ruler range or markers.";
        for (const auto& value : *markers)
        {
            const auto* data = value.getDynamicObject();
            TimelineMarker marker;
            if (data == nullptr || !data->getProperty("name").isString() ||
                !readNumber(*data, "time", marker.time) || marker.time < 0 || marker.time > Session::maxTime)
                return "The project contains an invalid marker.";
            marker.name = data->getProperty("name").toString();
            if (data->hasProperty("end"))
            {
                double end = 0;
                if (!readNumber(*data, "end", end) || end <= marker.time || end > Session::maxTime)
                    return "The project contains an invalid named range.";
                marker.end = end;
            }
            loaded.markers.push_back(std::move(marker));
        }
        for (size_t i = 0; i < loaded.tracks.size(); ++i)
        {
            const auto caches = std::count_if(loaded.clips.begin(), loaded.clips.end(), [=](const Clip& clip) {
                return clip.track == static_cast<int>(i) && clip.lane == Clip::frozenLane;
            });
            if (caches != (loaded.tracks[i].frozen ? 1 : 0))
                return "The project contains invalid frozen audio.";
        }
    }
    if (revision >= tempoMapVersion && root->hasProperty("tempoChanges"))
    {
        const auto* changes = root->getProperty("tempoChanges").getArray();
        if (changes == nullptr || changes->size() > 128)
            return "The project tempo map is invalid.";
        for (const auto& encoded : *changes)
        {
            const auto* item = encoded.getDynamicObject();
            if (item == nullptr) return "The project tempo map is invalid.";
            const auto& bar = item->getProperty("bar");
            const auto& beats = item->getProperty("beatsPerBar");
            const auto& unit = item->getProperty("beatUnit");
            TempoChange change {static_cast<int>(bar), 120, {static_cast<int>(beats), static_cast<int>(unit)}};
            if (!bar.isInt() || !beats.isInt() || !unit.isInt() ||
                change.bar < (revision >= overrideTrackVersion ? 1 : 2) || change.bar > 40000 ||
                (!loaded.tempoChanges.empty() && change.bar <= loaded.tempoChanges.back().bar) ||
                !readNumber(*item, "bpm", change.bpm) || change.bpm < 30 || change.bpm > 300 || !change.meter.isValid())
                return "The project tempo map is invalid.";
            if (revision >= overrideTrackVersion && item->hasProperty("overrides"))
            {
                const auto* values = item->getProperty("overrides").getDynamicObject();
                if (!values) return "The project contains invalid section overrides.";
                const auto readInt = [values](const char* name, int& target) {
                    const auto& field = values->getProperty(name);
                    if (!field.isInt()) return false;
                    target = static_cast<int>(field);
                    return true;
                };
                const auto& tempo = values->getProperty("inheritTempo");
                const auto& meter = values->getProperty("inheritMeter");
                auto& section = change.overrides;
                if (!tempo.isBool() || !meter.isBool() || !readNumber(*values, "endBpm", section.endBpm) ||
                    !readInt("key", section.key.root) || !readInt("scale", section.key.scale) || !readInt("swing", section.swing) ||
                    !readInt("clickSubdivision", section.clickSubdivision) || !readInt("clickAccents", section.clickAccents) ||
                    (revision >= regionSettingsVersion && values->hasProperty("transpose") && !readInt("transpose", section.transpose)) ||
                    !section.valid())
                    return "The project contains invalid section overrides.";
                section.inheritTempo = static_cast<bool>(tempo);
                section.inheritMeter = static_cast<bool>(meter);
            }
            loaded.tempoChanges.push_back(change);
        }
        if (!loaded.tempoChanges.empty() && loaded.timing().timeAtBar(loaded.tempoChanges.back().bar) >= Session::maxTime)
            return "A tempo change is beyond the project timeline.";
        if (!loaded.tempoChanges.empty() && loaded.tempoChanges.back().overrides.endBpm != 0)
            return "A tempo ramp requires a section end.";
    }
    if (revision >= midiProjectVersion && !decodeMidiClips(*root, loaded, revision))
        return "The project contains invalid MIDI patterns.";
    if (revision >= chordProjectVersion && root->hasProperty("chords"))
    {
        const auto* chordRows = root->getProperty("chords").getArray();
        if (!chordRows || chordRows->size() > 1024)
            return "The project contains an invalid chord track.";
        for (const auto& value : *chordRows)
        {
            const auto* fields = value.getArray();
            if (!fields || fields->size() != 3 || !(*fields)[1].isInt() || !(*fields)[2].isInt() ||
                (!(*fields)[0].isDouble() && !(*fields)[0].isInt() && !(*fields)[0].isInt64()))
                return "The project contains an invalid chord.";
            const ChordEvent chord {static_cast<double>((*fields)[0]), static_cast<int>((*fields)[1]), static_cast<int>((*fields)[2])};
            if (!chord.valid() || loaded.timing().timeAtQuarter(chord.beat) >= Session::maxTime ||
                (!loaded.chords.empty() && chord.beat <= loaded.chords.back().beat))
                return "The project contains an invalid chord.";
            loaded.chords.push_back(chord);
        }
    }
    if (revision >= trackAlternativesVersion && root->hasProperty("trackAlternatives"))
    {
        constexpr auto error = "The project contains invalid track alternatives.";
        const auto* entries = root->getProperty("trackAlternatives").getArray();
        if (!allowAlternatives || !entries || entries->size() > 64) return error;
        for (const auto& entry : *entries)
        {
            const auto* row = entry.getDynamicObject();
            if (!row) return error;
            const auto trackId = row->getProperty("track").toString();
            const auto id = juce::Uuid(trackId);
            const auto track = std::find_if(loaded.tracks.begin(), loaded.tracks.end(), [&](const auto& item) { return item.id == id; });
            const auto* stored = row->getProperty("stored").getArray();
            const auto& active = row->getProperty("active");
            const auto validName = [](const juce::var& value) {
                return value.isString() && value.toString().trim().isNotEmpty() && value.toString().length() <= 120;
            };
            const auto maximum = revision >= recordingAlternativesVersion ? TrackAlternatives::maximumStored : TrackAlternatives::legacyMaximumStored;
            if (id.isNull() || id.toString() != trackId || track == loaded.tracks.end() || track->isGroup ||
                !stored || stored->size() > static_cast<int>(maximum) || !validName(active) ||
                loaded.trackAlternatives.contains(id)) return error;
            TrackAlternatives choices;
            choices.activeName = active.toString();
            if (revision >= recordingAlternativesVersion && row->hasProperty("lastRecordingTake"))
            {
                const auto& number = row->getProperty("lastRecordingTake");
                choices.lastRecordingTake = static_cast<int>(number);
                if (!number.isInt() || choices.lastRecordingTake < 1 || choices.lastRecordingTake > 1000000000)
                    return error;
            }
            for (const auto& saved : *stored)
            {
                const auto* choice = saved.getDynamicObject();
                if (!choice || !validName(choice->getProperty("name"))) return error;
                const auto name = choice->getProperty("name").toString();
                if (choices.activeName.equalsIgnoreCase(name) || std::any_of(choices.stored.begin(), choices.stored.end(),
                    [&](const auto& candidate) { return candidate.name.equalsIgnoreCase(name); })) return error;
                Arrangement content;
                if (const auto issue = decodeArrangement(choice->getProperty("content").getDynamicObject(), revision, loadAsset, states, content, false);
                    issue.isNotEmpty()) return issue;
                if (content.tracks.size() != 1 || content.tracks.front().id != id || content.tracks.front().isMidi != track->isMidi ||
                    content.tracks.front().isGroup || content.tracks.front().frozen ||
                    std::any_of(content.clips.begin(), content.clips.end(), [](const auto& clip) { return clip.lane != 0; }) ||
                    std::any_of(content.midiClips.begin(), content.midiClips.end(), [](const auto& clip) { return clip.takeLane != 0; })) return error;
                auto group = juce::Uuid::null();
                if (revision >= takeManagementVersion && choice->hasProperty("compGroup"))
                {
                    const auto& value = choice->getProperty("compGroup");
                    group = juce::Uuid(value.toString());
                    if (!value.isString() || group.isNull() || value.toString() != group.toString()) return error;
                }
                choices.stored.push_back({name, std::make_shared<const AlternativeContent>(AlternativeContent{
                    std::move(content.clips), std::move(content.midiClips)}), group});
            }
            loaded.trackAlternatives.emplace(id, std::move(choices));
        }
    }
    if (root->hasProperty("hardwareInsert") &&
        (revision < hardwareInsertVersion || !decodeHardwareInsert(root->getProperty("hardwareInsert"), loaded)))
        return "The project hardware insert route is invalid.";
    if (root->hasProperty("vcaGroups") && !studio::loadVcaGroups(root->getProperty("vcaGroups"), loaded))
        return "Invalid VCA group assignments.";
    if (root->hasProperty("clipLauncher"))
        return decodeClipLauncher(root->getProperty("clipLauncher"), loadAsset, loaded);
    return {};
}
}
