#include "ProjectInternal.h"
#include "../AudioFileFormats.h"

namespace udaw::project
{
namespace
{
void writeReference(juce::DynamicObject& row, const juce::String& asset, const juce::File& external)
{
    if (external != juce::File{})
        row.setProperty("externalAudio", external.getFullPathName());
    else
        row.setProperty("asset", asset);
}

bool readReference(const juce::DynamicObject& row, MissingSampleMedia& reference)
{
    const auto& source = row.getProperty("source");
    const auto idText = source.toString();
    reference.id = juce::Uuid(idText);
    const auto& name = row.getProperty("name");
    const auto& asset = row.getProperty("asset");
    const auto& external = row.getProperty("externalAudio");
    if (!source.isString() || reference.id.isNull() || reference.id.toString() != idText || !name.isString())
        return false;
    reference.name = name.toString();
    if (external.isString() && asset.isVoid() && juce::File::isAbsolutePath(external.toString()))
    {
        reference.external = juce::File(external.toString());
        return AudioFileFormats::canImport(reference.external);
    }
    reference.asset = asset.toString();
    return external.isVoid() && asset.isString() && validAssetName(reference.asset);
}

bool readRegion(const juce::DynamicObject& row, double& in, double& out, int& root)
{
    const auto& note = row.getProperty("root");
    root = static_cast<int>(note);
    return note.isInt() && readNumber(row, "in", in) && readNumber(row, "out", out);
}

juce::String decodeKeyboard(const juce::DynamicObject& row, const AudioAssetLoader& loadAsset, SampleInstrument& sample)
{
    const auto& version = row.getProperty("zoneVersion");
    const auto* entries = row.getProperty("zones").getArray();
    if (!version.isInt() || static_cast<int>(version) != SamplerKeyboardMap::version ||
        !entries || entries->isEmpty() || entries->size() > SamplerKeyboardMap::maxZones)
        return "The project contains an unsupported sampler keyboard map.";
    auto keyboard = std::make_shared<SamplerKeyboardMap>();
    if (row.hasProperty("envelope"))
    {
        const auto* data = row.getProperty("envelope").getDynamicObject();
        const auto read = [data](const juce::Identifier& key, int& value) {
            if (!data || !data->getProperty(key).isInt()) return false;
            value = static_cast<int>(data->getProperty(key));
            return true;
        };
        auto& env = keyboard->envelope;
        if (!read("attackMs", env.attackMs) || !read("releaseMs", env.releaseMs) ||
            !read("filterStartHz", env.filterStartHz) || !read("filterEndHz", env.filterEndHz) ||
            !read("filterDecayMs", env.filterDecayMs) || !env.valid())
            return "The project contains an invalid sampler envelope.";
    }
    keyboard->zones.reserve(static_cast<size_t>(entries->size()));
    for (const auto& entry : *entries)
    {
        const auto* data = entry.getDynamicObject();
        SamplerZone zone;
        if (!data || !data->getProperty("root").isInt() ||
            !data->getProperty("low").isInt() || !data->getProperty("high").isInt())
            return "The project contains an invalid sampler zone.";
        zone.low = static_cast<int>(data->getProperty("low"));
        zone.high = static_cast<int>(data->getProperty("high"));
        zone.root = static_cast<int>(data->getProperty("root"));
        if (const auto error = decodeSamplerMedia(*data, loadAsset, zone); error.isNotEmpty()) return error;
        if (!zone.valid()) return "The project contains an invalid sampler zone.";
        keyboard->zones.push_back(std::move(zone));
    }
    sample.keyboard = std::move(keyboard);
    return {};
}
}

juce::var encodeSamplerMedia(const SamplerMedia& media, const AssetPathResolver& assetPath)
{
    const auto id = media.source ? media.source->id : media.missing->id;
    auto data = object({{"source", id.toString()}, {"name", media.name()}, {"duration", media.duration()},
                        {"in", media.in}, {"out", media.out}});
    auto& row = *data.getDynamicObject();
    if (media.source)
    {
        const auto& path = assetPath(*media.source);
        writeReference(row, path.name, path.external);
    }
    else
        writeReference(row, media.missing->asset, media.missing->external);
    return data;
}

juce::String decodeSamplerMedia(const juce::DynamicObject& row, const AudioAssetLoader& loadAsset, SamplerMedia& media)
{
    auto& reference = media.missing.emplace();
    if (!readReference(row, reference) || !readNumber(row, "duration", reference.duration) ||
        !readNumber(row, "in", media.in) || !readNumber(row, "out", media.out) || !media.valid())
        return "The project contains an invalid sampler source.";
    if (const auto error = loadAsset(reference.id, reference.name, reference.external, reference.asset,
                                    media.source, false, true); error.isNotEmpty())
        return error;
    if (media.source) media.missing.reset();
    return media.valid() ? juce::String{} : "The project contains an invalid sampler trim.";
}

juce::var encodeSampler(const SampleInstrument& sample, const AssetPathResolver& assetPath)
{
    if (sample.padBank) return encodeSamplerPads(*sample.padBank, assetPath);
    if (sample.keyboard)
    {
        juce::Array<juce::var> zones;
        for (const auto& zone : sample.keyboard->zones)
        {
            auto data = encodeSamplerMedia(zone, assetPath);
            data.getDynamicObject()->setProperty("root", zone.root);
            data.getDynamicObject()->setProperty("low", zone.low);
            data.getDynamicObject()->setProperty("high", zone.high);
            zones.add(std::move(data));
        }
        auto result = object({{"zoneVersion", SamplerKeyboardMap::version}, {"zones", zones}});
        const auto& env = sample.keyboard->envelope;
        if (env != SamplerEnvelope{})
            result.getDynamicObject()->setProperty("envelope", object({
                {"attackMs", env.attackMs}, {"releaseMs", env.releaseMs}, {"filterStartHz", env.filterStartHz},
                {"filterEndHz", env.filterEndHz}, {"filterDecayMs", env.filterDecayMs}}));
        return result;
    }

    const auto& source = *sample.source;
    auto data = object({{"source", source.id.toString()}, {"name", source.name}, {"in", sample.in},
                        {"out", sample.out}, {"root", sample.root}, {"slices", sample.slices}});
    auto& row = *data.getDynamicObject();
    if (sample.grainMs > 0)
    {
        row.setProperty("grainMs", sample.grainMs);
        row.setProperty("grainSpeed", sample.grainSpeed);
        row.setProperty("grainPosition", sample.grainPosition);
    }
    const auto& path = assetPath(source);
    writeReference(row, path.name, path.external);
    return data;
}

juce::String decodeSampler(const juce::DynamicObject& row, const AudioAssetLoader& loadAsset, SampleInstrument& sample)
{
    const auto keyboard = row.hasProperty("zoneVersion") || row.hasProperty("zones");
    const auto pads = row.hasProperty("padVersion") || row.hasProperty("pads");
    if (keyboard && pads) return "The project contains multiple sampler modes.";
    if (keyboard) return decodeKeyboard(row, loadAsset, sample);
    if (pads) return decodeSamplerPads(row, loadAsset, sample);

    MissingSampleMedia reference;
    const auto& slices = row.getProperty("slices");
    if (!readReference(row, reference) || !readRegion(row, sample.in, sample.out, sample.root) || !slices.isInt())
        return "The project contains an invalid sampler.";
    if (const auto error = loadAsset(reference.id, reference.name, reference.external, reference.asset,
                                    sample.source, false, false); error.isNotEmpty())
        return error;
    sample.slices = static_cast<int>(slices);
    if (row.hasProperty("grainMs"))
    {
        if (!row.getProperty("grainMs").isInt() || !row.getProperty("grainSpeed").isInt() ||
            !row.getProperty("grainPosition").isInt())
            return "The project contains invalid grain settings.";
        sample.grainMs = static_cast<int>(row.getProperty("grainMs"));
        sample.grainSpeed = static_cast<int>(row.getProperty("grainSpeed"));
        sample.grainPosition = static_cast<int>(row.getProperty("grainPosition"));
    }
    return sample.valid() ? juce::String{} : "The project contains an invalid sampler.";
}
}
