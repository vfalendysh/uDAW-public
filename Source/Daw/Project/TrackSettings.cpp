#include "ProjectInternal.h"
#include "PluginStateAssets.h"
#include "PluginCapture.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "../SamplerZones.h"
#include <set>
#include <algorithm>
#include <cmath>

namespace udaw::project
{
juce::var object(std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    juce::var result(new juce::DynamicObject);
    for (const auto& [key, value] : fields)
        result.getDynamicObject()->setProperty(key, value);
    return result;
}

bool readNumber(const juce::DynamicObject& row, const char* key, double& value)
{
    const auto& field = row.getProperty(key);
    if (!field.isDouble() && !field.isInt() && !field.isInt64())
        return false;
    value = static_cast<double>(field);
    return std::isfinite(value);
}

void encodeGraphicEq(juce::DynamicObject& row, const GraphicEq& equalizer)
{
    if (equalizer == GraphicEq{})
        return;
    juce::Array<juce::var> gains;
    for (const auto gain : equalizer.gains)
        gains.add(static_cast<double>(gain));
    row.setProperty("graphicEq", object({{"enabled", equalizer.enabled}, {"gains", juce::var(gains)}}));
}

bool decodeGraphicEq(const juce::DynamicObject& row, GraphicEq& equalizer)
{
    if (!row.hasProperty("graphicEq"))
        return true;
    const auto* data = row.getProperty("graphicEq").getDynamicObject();
    if (data == nullptr || !data->getProperty("enabled").isBool())
        return false;
    const auto* gains = data->getProperty("gains").getArray();
    if (gains == nullptr || static_cast<size_t>(gains->size()) != equalizer.gains.size())
        return false;
    equalizer.enabled = static_cast<bool>(data->getProperty("enabled"));
    for (int i = 0; i < gains->size(); ++i)
    {
        const auto& field = gains->getReference(i);
        const auto gain = static_cast<double>(field);
        if ((!field.isDouble() && !field.isInt() && !field.isInt64()) ||
            !std::isfinite(gain) || std::abs(gain) > GraphicEq::maxGain)
            return false;
        equalizer.gains[static_cast<size_t>(i)] = static_cast<float>(gain);
    }
    return true;
}

bool usesGraphicEq(const Arrangement& project)
{
    return project.master.mix.graphicEq != GraphicEq{} ||
           std::any_of(project.tracks.begin(), project.tracks.end(),
                       [](const Track& track) { return track.mix.graphicEq != GraphicEq{}; });
}

void encodeDynamics(juce::DynamicObject& row, const DynamicsSettings& settings)
{
    if (settings == DynamicsSettings{}) return;
    juce::Array<juce::var> chain;
    for (const auto kind : settings.order)
    {
        const auto& processor = settings[kind];
        const auto& params = processor.parameters;
        chain.add(object({{"type", static_cast<int>(kind)}, {"enabled", processor.enabled},
                          {"threshold", params.threshold}, {"ratio", params.ratio}, {"attack", params.attack},
                          {"release", params.release}, {"makeup", params.makeup}}));
    }
    row.setProperty("dynamics", object({{"quick", settings.quick}, {"processors", chain}}));
}

static bool decodeDynamicsParameters(const juce::DynamicObject& values, DynamicsParameters& params)
{
    double threshold = 0, ratio = 0, attack = 0, release = 0, makeup = 0;
    if (!readNumber(values, "threshold", threshold) || !readNumber(values, "ratio", ratio) ||
        !readNumber(values, "attack", attack) || !readNumber(values, "release", release) ||
        !readNumber(values, "makeup", makeup))
        return false;
    params = {static_cast<float>(threshold), static_cast<float>(ratio), static_cast<float>(attack),
              static_cast<float>(release), static_cast<float>(makeup)};
    return params.isValid();
}

bool decodeDynamics(const juce::DynamicObject& row, DynamicsSettings& settings)
{
    if (!row.hasProperty("dynamics")) return true;
    const auto* values = row.getProperty("dynamics").getDynamicObject();
    if (!values) return false;
    settings = {};
    if (values->hasProperty("processors"))
    {
        const auto* chain = values->getProperty("processors").getArray();
        const auto& quick = values->getProperty("quick");
        if (!chain || chain->size() != static_cast<int>(settings.order.size()) || !quick.isBool()) return false;
        settings.quick = static_cast<bool>(quick);
        size_t position = 0;
        for (const auto& entry : *chain)
        {
            const auto* data = entry.getDynamicObject();
            if (!data || !data->getProperty("type").isInt() || !data->getProperty("enabled").isBool()) return false;
            const auto slot = static_cast<int>(data->getProperty("type"));
            if (!juce::isPositiveAndBelow(slot, static_cast<int>(settings.processors.size()))) return false;
            const auto processor = static_cast<DynamicsProcessor>(slot);
            settings.order[position++] = processor;
            settings[processor].enabled = static_cast<bool>(data->getProperty("enabled"));
            if (!decodeDynamicsParameters(*data, settings[processor].parameters)) return false;
        }
    }
    else
    {
        enum LegacyMode { quick, off, compressor, limiter, gate };
        const auto& value = values->getProperty("mode");
        const auto mode = static_cast<int>(value);
        DynamicsParameters params;
        if (!value.isInt() || mode < quick || mode > gate || !decodeDynamicsParameters(*values, params)) return false;
        for (auto& processor : settings.processors) processor.parameters = params;
        settings.quick = mode != compressor;
        settings[DynamicsProcessor::compressor].enabled = mode == quick || mode == compressor;
        settings[DynamicsProcessor::limiter].enabled = mode == limiter;
        settings[DynamicsProcessor::gate].enabled = mode == gate;
    }
    return settings.isValid();
}

juce::String encodePlugin(const PluginSlot& slot, juce::var& result, PluginStateAssets* states)
try
{
    auto capture = capturePlugin(slot, slot.vst3ClassId.isNotEmpty());
    if (slot.live) validatePluginCapture(slot, capture);
    auto& captured = capture.data;
    auto& description = capture.description;
    const auto& preset = !slot.live && slot.savedState ? *slot.savedState : captured.state;
    const bool hasNativeState = hasNativePluginPayload(preset, slot.vst3ClassId.isNotEmpty());
    const auto descriptor = PluginRuntime::isExternalFormat(description) ? description.createXml()->toString() : slot.description;
    result = object({{"name", slot.name}, {"description", descriptor}, {"bypass", slot.bypassed},
                     {"slotId", slot.id.toString()}});
    if (states && preset.getSize() > PluginStateAssets::inlineBytes)
    {
        const auto key = states->remember(!slot.live && slot.savedState ? slot.savedState
            : std::make_shared<const juce::MemoryBlock>(std::move(captured.state)));
        if (key.isEmpty()) return "The saved state for " + slot.name + " is too large.";
        result.getDynamicObject()->setProperty("stateAsset", key);
    }
    else
    {
        if (preset.getSize() > 4 * 1024 * 1024)
            return "The saved state for " + slot.name + " is too large.";
        result.getDynamicObject()->setProperty("state", juce::Base64::toBase64(preset.getData(), preset.getSize()));
    }
    if (slot.reloadInHistory)
        result.getDynamicObject()->setProperty("undoReload", true);
    if (!slot.sidechainSource.isNull())
    {
        result.getDynamicObject()->setProperty("sidechainSource", slot.sidechainSource.toString());
        if (slot.sidechainTap != studio::SidechainTap::preEffects)
            result.getDynamicObject()->setProperty("sidechainTap", static_cast<int>(slot.sidechainTap));
    }
    if (!slot.automation.empty())
    {
        if (!validPluginAutomation(slot.automation)) return "The plug-in automation is invalid.";
        juce::Array<juce::var> lanes;
        for (const auto& lane : slot.automation)
        {
            juce::Array<juce::var> points;
            for (const auto& point : lane.points)
                points.add(juce::Array<juce::var>{point.time, point.value});
            auto encoded = object({{"id", lane.id}, {"enabled", lane.enabled}, {"shape", static_cast<int>(lane.shape)}, {"points", points}});
            if (!lane.smoothSlices.empty())
            {
                juce::Array<juce::var> slices;
                for (const auto& span : lane.smoothSlices)
                    slices.add(juce::Array<juce::var>{span.first, span.last, span.from, span.to});
                encoded.getDynamicObject()->setProperty("smoothSlices", slices);
            }
            lanes.add(std::move(encoded));
        }
        result.getDynamicObject()->setProperty("parameterAutomation", lanes);
    }
    if (!slot.timelineLanes.empty())
    {
        juce::Array<juce::var> lanes;
        for (const auto& lane : slot.timelineLanes)
            lanes.add(object({{"id", lane.id}, {"name", lane.name}, {"baseline", lane.baseline},
                              {"visible", lane.visible}, {"compact", lane.compact}}));
        result.getDynamicObject()->setProperty("timelineAutomation", lanes);
    }
    if (slot.vst3ClassId.isNotEmpty())
    {
        auto* item = result.getDynamicObject();
        item->setProperty("vst3ClassId", slot.vst3ClassId);
        item->setProperty("vst3Vendor", slot.vst3Vendor);
        if (slot.live)
            item->setProperty("description", description.createXml()->toString());
        const auto& exchange = slot.live || !slot.vst3Preset ? captured.preset : *slot.vst3Preset;
        if (exchange.getSize() > PluginRuntime::maxPresetBytes && !hasNativeState)
            return "The VST3 preset for " + slot.name + " is too large.";
        if (exchange.getSize() <= PluginRuntime::maxPresetBytes && PluginRuntime::presetClassId(exchange) == slot.vst3ClassId)
            item->setProperty("vst3Preset", juce::Base64::toBase64(exchange.getData(), exchange.getSize()));
    }
    return {};
}
catch (const PluginCaptureError& error)
{
    return error.message;
}

juce::String encodeInserts(const Track& track, juce::Array<juce::var>& chain, PluginStateAssets* states)
{
    for (const auto& slot : track.plugins)
    {
        juce::var row;
        if (const auto error = encodePlugin(slot, row, states); error.isNotEmpty())
            return error;
        chain.add(std::move(row));
    }
    return {};
}

bool decodePlugin(const juce::var& value, PluginSlot& slot, PluginStateAssets* states)
{
    const auto* item = value.getDynamicObject();
    if (!item || !item->getProperty("name").isString() || !item->getProperty("description").isString() ||
        !item->getProperty("bypass").isBool())
        return false;
    PluginStateAssets::Block state;
    if (item->hasProperty("stateAsset"))
    {
        if (!states || item->hasProperty("state")) return false;
        state = states->read(item->getProperty("stateAsset"));
        if (!state) return false;
    }
    else
    {
        const auto& encoded = item->getProperty("state");
        juce::MemoryOutputStream buffer;
        if (!encoded.isString() || !juce::Base64::convertFromBase64(buffer, encoded.toString()) ||
            buffer.getDataSize() > 4 * 1024 * 1024) return false;
        state = std::make_shared<juce::MemoryBlock>(buffer.getData(), buffer.getDataSize());
    }
    slot = {item->getProperty("name").toString(), item->getProperty("description").toString(),
            std::move(state),
            {}, static_cast<bool>(item->getProperty("bypass"))};
    if (item->hasProperty("slotId"))
    {
        const auto& value = item->getProperty("slotId");
        const auto id = juce::Uuid(value.toString());
        if (!value.isString() || id.isNull() || id.toString() != value.toString()) return false;
        slot.id = id;
    }
    const auto& reload = item->getProperty("undoReload");
    if (reload.isBool() && static_cast<bool>(reload))
    {
        const auto xml = juce::parseXML(slot.description);
        juce::PluginDescription description;
        if (xml && description.loadFromXml(*xml))
            slot.reloadInHistory = PluginRuntime::isStockPlugin(description) ||
                (PluginRuntime::isExternalFormat(description) && juce::File::isAbsolutePath(description.fileOrIdentifier) &&
                 PluginRuntime::isInstalledModule(juce::File(description.fileOrIdentifier)));
    }
    if (item->hasProperty("sidechainSource"))
    {
        const auto& key = item->getProperty("sidechainSource");
        slot.sidechainSource = juce::Uuid(key.toString());
        if (!key.isString() || slot.sidechainSource.isNull() || slot.sidechainSource.toString() != key.toString())
            return false;
        if (item->hasProperty("sidechainTap"))
        {
            const auto& tap = item->getProperty("sidechainTap");
            if (!tap.isInt() || !studio::validSidechainTap(static_cast<studio::SidechainTap>(static_cast<int>(tap)))) return false;
            slot.sidechainTap = static_cast<studio::SidechainTap>(static_cast<int>(tap));
        }
    }
    if (item->hasProperty("parameterAutomation"))
    {
        const auto* lanes = item->getProperty("parameterAutomation").getArray();
        if (!lanes || lanes->size() > static_cast<int>(PluginAutomation::maxLanes)) return false;
        for (const auto& entry : *lanes)
        {
            const auto* lane = entry.getDynamicObject();
            if (!lane || !lane->getProperty("id").isString() || !lane->getProperty("shape").isInt() ||
                !lane->getProperty("enabled").isBool()) return false;
            const auto* points = lane->getProperty("points").getArray();
            if (!points || points->size() > static_cast<int>(PluginAutomation::maxPoints)) return false;
            PluginAutomation restored{lane->getProperty("id").toString(), {},
                static_cast<AutomationShape>(static_cast<int>(lane->getProperty("shape"))), static_cast<bool>(lane->getProperty("enabled"))};
            const auto numeric = [](const juce::var& number) { return number.isDouble() || number.isInt() || number.isInt64(); };
            for (const auto& point : *points)
            {
                const auto* pair = point.getArray();
                if (!pair || pair->size() != 2 || !numeric((*pair)[0]) || !numeric((*pair)[1])) return false;
                restored.points.push_back({static_cast<double>((*pair)[0]), static_cast<float>((*pair)[1])});
            }
            if (lane->hasProperty("smoothSlices"))
            {
                const auto* slices = lane->getProperty("smoothSlices").getArray();
                if (!slices || slices->size() > static_cast<int>(PluginAutomation::maxPoints)) return false;
                for (const auto& value : *slices)
                {
                    const auto* span = value.getArray();
                    if (!span || span->size() != 4 || !std::all_of(span->begin(), span->end(), numeric)) return false;
                    restored.smoothSlices.push_back({static_cast<double>((*span)[0]), static_cast<double>((*span)[1]),
                                                    static_cast<double>((*span)[2]), static_cast<double>((*span)[3])});
                }
            }
            slot.automation.push_back(std::move(restored));
        }
        if (!validPluginAutomation(slot.automation)) return false;
    }
    if (item->hasProperty("timelineAutomation"))
    {
        const auto* lanes = item->getProperty("timelineAutomation").getArray();
        if (!lanes || lanes->size() > static_cast<int>(PluginAutomation::maxLanes)) return false;
        for (const auto& entry : *lanes)
        {
            const auto* lane = entry.getDynamicObject();
            if (!lane || !lane->getProperty("id").isString() || !lane->getProperty("name").isString()) return false;
            const auto& baseline = lane->getProperty("baseline");
            if (!baseline.isDouble() && !baseline.isInt() && !baseline.isInt64()) return false;
            PluginTimelineLane decoded{lane->getProperty("id").toString(), lane->getProperty("name").toString(),
                                       static_cast<float>(baseline)};
            if (lane->hasProperty("visible")) decoded.visible = static_cast<bool>(lane->getProperty("visible"));
            decoded.compact = static_cast<bool>(lane->getProperty("compact"));
            if (!decoded.valid() || std::any_of(slot.timelineLanes.begin(), slot.timelineLanes.end(),
                [&](const auto& other) { return other.id == decoded.id; })) return false;
            slot.timelineLanes.push_back(std::move(decoded));
        }
    }
    if (item->hasProperty("vst3ClassId"))
    {
        slot.vst3ClassId = item->getProperty("vst3ClassId").toString();
        slot.vst3Vendor = item->getProperty("vst3Vendor").toString().substring(0, 160);
        if (slot.vst3ClassId.length() != 32 || !slot.vst3ClassId.containsOnly("0123456789ABCDEF"))
            return false;
        if (item->hasProperty("vst3Preset"))
        {
            const auto encoded = item->getProperty("vst3Preset").toString();
            juce::MemoryOutputStream exchange;
            if (encoded.length() > 4 * ((PluginRuntime::maxPresetBytes + 2) / 3) ||
                !juce::Base64::convertFromBase64(exchange, encoded) ||
                exchange.getDataSize() > PluginRuntime::maxPresetBytes)
                return false;
            auto restored = std::make_shared<juce::MemoryBlock>(exchange.getData(), exchange.getDataSize());
            if (PluginRuntime::presetClassId(*restored) != slot.vst3ClassId)
                return false;
            slot.vst3Preset = std::move(restored);
        }
    }
    return true;
}

juce::String decodeInserts(const juce::DynamicObject& row, Track& track, PluginStateAssets* states, bool master)
{
    const auto* plugins = row.getProperty("plugins").getArray();
    if (plugins == nullptr || plugins->size() > PluginRuntime::maxSlots)
        return "The project plug-in chain is invalid.";
    for (const auto& value : *plugins)
    {
        PluginSlot slot;
        if (!decodePlugin(value, slot, states))
            return "The project contains an invalid plug-in slot.";
        if (const auto* properties = value.getDynamicObject(); properties && !properties->hasProperty("slotId"))
        {
            // Older projects stored only chain order and the plug-in descriptor.
            const auto identity = (master ? juce::String("master") : track.id.toString()) + "/" +
                juce::String(track.plugins.size()) + "/" + slot.description;
            const auto low = static_cast<uint64_t>(identity.hashCode64());
            const auto high = static_cast<uint64_t>(("uDAW insert/" + identity).hashCode64());
            std::array<juce::uint8, 16> bytes{};
            for (size_t i = 0; i < 8; ++i)
            {
                bytes[i] = static_cast<juce::uint8>(low >> (i * 8));
                bytes[i + 8] = static_cast<juce::uint8>(high >> (i * 8));
            }
            bytes[6] = static_cast<juce::uint8>((bytes[6] & 0x0f) | 0x50);
            bytes[8] = static_cast<juce::uint8>((bytes[8] & 0x3f) | 0x80);
            slot.id = juce::Uuid(bytes.data());
        }
        while (std::any_of(track.plugins.begin(), track.plugins.end(), [&](const auto& other) { return other.id == slot.id; }))
            slot.id = juce::Uuid{};
        track.plugins.push_back(std::move(slot));
    }
    return {};
}

bool usesMidi(const Arrangement& state)
{
    return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.isMidi; });
}

bool usesSynth(const Arrangement& state)
{
    return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.synth.has_value(); });
}

bool usesDrums(const Track& track) { return track.drumKit || !track.drummerFollow || track.drummerStyle != 0; }

bool usesDrums(const Arrangement& state)
{
    return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return usesDrums(track); });
}

bool usesEffectsAutomation(const Arrangement& state)
{
    return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
        return std::any_of(track.automation.begin() + static_cast<size_t>(AutomationParameter::tone), track.automation.end(),
                           [](const Envelope& points) { return !points.empty(); });
    });
}

juce::var encodeSynth(const SynthSettings& synth)
{
    juce::Array<juce::var> controls;
    for (const auto& control : SynthSettings::controls)
        controls.add(static_cast<double>(synth.*control.value));
    auto result = object({{"oscA", synth.oscA}, {"oscB", synth.oscB}, {"octaveB", synth.octaveB},
                          {"lfoRate", synth.lfoRate}, {"arpRate", synth.arpRate}, {"values", juce::var(controls)}});
    if (synth.layers != SynthSettings{}.layers)
    {
        juce::Array<juce::var> layers;
        for (const auto& layer : synth.layers)
            layers.add(juce::Array<juce::var>{layer.shape, layer.semitones, layer.level});
        result.getDynamicObject()->setProperty("layers", layers);
    }
    if (synth.transpose != 0)
        result.getDynamicObject()->setProperty("transpose", synth.transpose);
    if (synth.frequencyModulation)
        result.getDynamicObject()->setProperty("frequencyModulation", true);
    return result;
}

bool decodeSynth(const juce::var& value, SynthSettings& synth)
{
    const auto* row = value.getDynamicObject();
    if (!row)
        return false;
    for (const auto& [key, member] : std::array<std::pair<const char*, int SynthSettings::*>, 5>{{
             {"oscA", &SynthSettings::oscA}, {"oscB", &SynthSettings::oscB}, {"octaveB", &SynthSettings::octaveB},
             {"lfoRate", &SynthSettings::lfoRate}, {"arpRate", &SynthSettings::arpRate}}})
    {
        const auto& field = row->getProperty(key);
        if (!field.isInt())
            return false;
        synth.*member = static_cast<int>(field);
    }
    const auto* values = row->getProperty("values").getArray();
    if (!values || static_cast<size_t>(values->size()) != SynthSettings::controls.size())
        return false;
    for (int i = 0; i < values->size(); ++i)
    {
        const auto& field = values->getReference(i);
        if (!field.isDouble() && !field.isInt() && !field.isInt64())
            return false;
        synth.*SynthSettings::controls[static_cast<size_t>(i)].value = static_cast<float>(static_cast<double>(field));
    }
    if (row->hasProperty("layers"))
    {
        const auto* layers = row->getProperty("layers").getArray();
        if (layers == nullptr || static_cast<size_t>(layers->size()) != synth.layers.size())
            return false;
        for (int i = 0; i < layers->size(); ++i)
        {
            const auto* layer = layers->getReference(i).getArray();
            if (layer == nullptr || layer->size() != 3 || !(*layer)[0].isInt() || !(*layer)[1].isInt() ||
                (!(*layer)[2].isDouble() && !(*layer)[2].isInt()))
                return false;
            synth.layers[static_cast<size_t>(i)] = {static_cast<int>((*layer)[0]), static_cast<int>((*layer)[1]),
                                                    static_cast<float>(static_cast<double>((*layer)[2]))};
        }
    }
    if (row->hasProperty("transpose"))
    {
        const auto transpose = row->getProperty("transpose");
        if (!transpose.isInt())
            return false;
        synth.transpose = static_cast<int>(transpose);
    }
    if (row->hasProperty("frequencyModulation"))
    {
        const auto fm = row->getProperty("frequencyModulation");
        if (!fm.isBool())
            return false;
        synth.frequencyModulation = static_cast<bool>(fm);
    }
    return synth.valid();
}
}

using namespace udaw::project;

juce::String saveFxChainPreset(const juce::File& file, const Track& track)
{
    juce::Array<juce::var> chain;
    if (const auto error = encodeInserts(track, chain); error.isNotEmpty())
        return error;
    const auto json = juce::JSON::toString(object({{"format", "uDAW FX Chain"}, {"version", 1}, {"plugins", chain}}));
    if (json.getNumBytesAsUTF8() > projectSizeLimit)
        return "The FX chain preset is too large.";
    juce::TemporaryFile temporary(file);
    if (!writeManifest(temporary.getFile(), json) || !temporary.overwriteTargetFileWithTemporary())
        return "Could not save the FX chain preset.";
    return {};
}

juce::String loadFxChainPreset(const juce::File& file, std::vector<PluginSlot>& plugins)
{
    if (!file.existsAsFile() || file.getSize() > projectSizeLimit)
        return "The FX chain preset is missing or too large.";
    const auto json = juce::JSON::parse(file);
    const auto* data = json.getDynamicObject();
    if (!data || data->getProperty("format").toString() != "uDAW FX Chain" || data->getProperty("version") != juce::var(1))
        return "This file is not a supported uDAW FX chain preset.";
    Track preset;
    if (decodeInserts(*data, preset).isNotEmpty())
        return "The FX chain preset contains an invalid plug-in chain.";
    plugins = std::move(preset.plugins);
    return {};
}

std::optional<Track> Session::trackPatchSettings(const juce::Uuid& id, TrackPatchScope scope) const
{
    const std::scoped_lock lock(mutex);
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& track) { return track.id == id; });
    if (!takes.empty() || found == state.tracks.end() || found->isGroup || found->frozen)
        return std::nullopt;
    auto sound = *found;
    sound.inputDevice.clear();
    sound.midiInput.clear();
    sound.midiInputName.clear();
    sound.inputChannel = 0;
    sound.stereoInput = sound.duplicateInput = sound.monitor = sound.followSectionTranspose = false;
    sound.mix.muted = sound.mix.solo = false;
    sound.outputGroup = juce::Uuid::null();
    sound.autoScore.reset();
    sound.sends = {};
    sound.dynamicsKey = juce::Uuid::null();
    sound.editGroup = juce::Uuid::null();
    sound.automation = {};
    sound.automationLanes = {};
    sound.automationVisibility.reset();
    sound.hiddenAutomationLanes = 0;
    const auto clearPluginRouting = [](PluginSlot& slot) {
        slot.sidechainSource = juce::Uuid::null();
        slot.automation.clear();
    };
    for (auto& slot : sound.plugins) clearPluginRouting(slot);
    if (sound.instrument) clearPluginRouting(*sound.instrument);
    if (scope == TrackPatchScope::mixAndFx)
    {
        sound.isMidi = false;
        sound.instrument.reset();
        sound.synth.reset();
        sound.sampleInstrument.reset();
        sound.drumKit = false;
    }
    studio::limitHostMacrosToPatch(sound);
    return sound;
}

juce::String Session::saveTrackPatch(const juce::Uuid& id, const juce::File& file, const juce::String& name,
                                    TrackPatchScope scope) const
{
    if (!file.hasFileExtension("udawpatch") || name.trim().isEmpty() || name.length() > 120)
        return "Enter a valid patch name.";
    auto sound = trackPatchSettings(id, scope);
    if (!sound) return "Select an unfrozen audio or instrument track.";
    sound->name = name.trim();
    Session patch;
    patch.state.tracks.push_back(std::move(*sound));
    return patch.writeProjectManifest(file, file, true, {}, nullptr, {}, ProjectSaveMode::templateProject, nullptr, {}, scope);
}

juce::String Session::readTrackPatch(const juce::File& file, Track& result, int64_t available, TrackPatchScope* scope)
{
    if (!file.hasFileExtension("udawpatch"))
        return "Choose a uDAW track patch.";
    PreparedProject patch;
    if (const auto error = prepareProject(file, patch); error.isNotEmpty()) return error;
    auto& arrangement = patch.arrangement;
    if (arrangement.tracks.size() != 1 || arrangement.tracks.front().isGroup || arrangement.tracks.front().frozen ||
        !arrangement.clips.empty() || !arrangement.midiClips.empty() || !arrangement.trackAlternatives.empty())
        return "This file does not contain a valid track patch.";
    auto& track = arrangement.tracks.front();
    if (track.sampleInstrument)
    {
        std::set<const AudioSource*> seen;
        studio::visitSamplerAudioAssets(*track.sampleInstrument, [&](const auto& source) {
            if (!seen.insert(source.get()).second) return;
            const auto& samples = source->samples;
            available -= static_cast<int64_t>(samples.getNumSamples()) * samples.getNumChannels() * static_cast<int64_t>(sizeof(float));
        });
        if (available < 0) return "There is no room for the patch samples.";
        auto& sampler = *track.sampleInstrument;
        if (!sampler.keyboard && sampler.source && sampler.slices == 0 && sampler.grainMs == 0)
        {
            // Upgrade chromatic patches at the load boundary. Slice and grain modes
            // use their original playback rules and cannot be reduced to a key range.
            sampler.keyboard = std::make_shared<const SamplerKeyboardMap>(studio::orderedSamplerMap({sampler}));
            sampler.source.reset();
        }
    }
    result = std::move(track);
    if (scope) *scope = patch.patchScope;
    return {};
}
