#pragma once

#include "SoundDesign.h"

namespace studio
{
SamplerMedia samplerMedia(const SampleInstrument&);
SamplerZone samplerZone(const SampleInstrument&);
bool relinkSamplerMedia(SamplerMedia&, std::shared_ptr<const AudioSource>);
inline bool relinkSamplerZone(SamplerZone& zone, std::shared_ptr<const AudioSource> source)
{
    return zone.valid() && relinkSamplerMedia(zone, std::move(source));
}
SamplerKeyboardMap orderedSamplerMap(const std::vector<SampleInstrument>&);

inline const SamplerZone* singleChromaticZone(const SampleInstrument& sampler)
{
    if (!sampler.keyboard || sampler.keyboard->zones.size() != 1) return nullptr;
    const auto& zone = sampler.keyboard->zones.front();
    return zone.source && zone.low == 0 && zone.high == 127 ? &zone : nullptr;
}

inline void visitSamplerMedia(const SampleInstrument& sampler, const auto& visit)
{
    if (sampler.keyboard)
        for (const auto& zone : sampler.keyboard->zones) visit(zone);
    if (sampler.padBank)
        for (const auto& pad : sampler.padBank->pads)
            if (pad.media) visit(*pad.media);
}

inline void visitSamplerAudioAssets(const SampleInstrument& sampler, const auto& visit)
{
    if (sampler.source) visit(sampler.source);
    visitSamplerMedia(sampler, [&](const SamplerMedia& media) { if (media.source) visit(media.source); });
}
}
