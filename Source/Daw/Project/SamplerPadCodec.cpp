#include "ProjectInternal.h"

namespace udaw::project
{
juce::var encodeSamplerPads(const SamplerPadBank& bank, const AssetPathResolver& assetPath)
{
    juce::Array<juce::var> pads;
    for (size_t i = 0; i < bank.pads.size(); ++i)
    {
        const auto& pad = bank.pads[i];
        if (!pad.media) continue;
        auto data = encodeSamplerMedia(*pad.media, assetPath);
        auto& row = *data.getDynamicObject();
        row.setProperty("slot", static_cast<int>(i));
        row.setProperty("gainDb", static_cast<double>(pad.gainDb));
        row.setProperty("pan", static_cast<double>(pad.pan));
        row.setProperty("tune", static_cast<double>(pad.tune));
        row.setProperty("velocity", static_cast<double>(pad.velocity));
        row.setProperty("choke", pad.choke);
        row.setProperty("reverse", pad.reverse);
        pads.add(std::move(data));
    }
    return object({{"padVersion", SamplerPadBank::version}, {"pads", pads}});
}

juce::String decodeSamplerPads(const juce::DynamicObject& row, const AudioAssetLoader& loadAsset, SampleInstrument& sample)
{
    const auto& version = row.getProperty("padVersion");
    const auto* pads = row.getProperty("pads").getArray();
    if (!version.isInt() || static_cast<int>(version) != SamplerPadBank::version || !pads || pads->size() > SamplerPadBank::size)
        return "The project contains an unsupported sampler pad bank.";
    auto bank = std::make_shared<SamplerPadBank>();
    for (const auto& entry : *pads)
    {
        const auto* data = entry.getDynamicObject();
        if (!data || !data->getProperty("slot").isInt() || !data->getProperty("choke").isInt() ||
            !data->getProperty("reverse").isBool())
            return "The project contains an invalid sampler pad.";
        const auto slot = static_cast<int>(data->getProperty("slot"));
        if (!juce::isPositiveAndBelow(slot, SamplerPadBank::size))
            return "The project contains an invalid sampler pad index.";
        auto& pad = bank->pads[static_cast<size_t>(slot)];
        double gain = 0, pan = 0, tune = 0, velocity = 0;
        if (pad.media || !readNumber(*data, "gainDb", gain) || !readNumber(*data, "pan", pan) ||
            !readNumber(*data, "tune", tune) || !readNumber(*data, "velocity", velocity) ||
            gain < -60 || gain > 12 || pan < -1 || pan > 1 || tune < -24 || tune > 24 || velocity < 0 || velocity > 1)
            return "The project contains duplicate or invalid pad settings.";
        pad.gainDb = static_cast<float>(gain);
        pad.pan = static_cast<float>(pan);
        pad.tune = static_cast<float>(tune);
        pad.velocity = static_cast<float>(velocity);
        pad.choke = static_cast<int>(data->getProperty("choke"));
        pad.reverse = static_cast<bool>(data->getProperty("reverse"));
        if (const auto error = decodeSamplerMedia(*data, loadAsset, pad.media.emplace()); error.isNotEmpty()) return error;
        if (!pad.valid()) return "The project contains an invalid sampler pad.";
    }
    sample.padBank = std::move(bank);
    return {};
}
}
