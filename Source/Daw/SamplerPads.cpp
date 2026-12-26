#include "SoundDesign.h"

bool SamplerPad::valid() const
{
    const auto inRange = [](float value, float minimum, float maximum) {
        return std::isfinite(value) && value >= minimum && value <= maximum;
    };
    return media ? media->valid() && inRange(gainDb, -60, 12) && inRange(pan, -1, 1) &&
                   inRange(tune, -24, 24) && inRange(velocity, 0, 1) && choke >= 0 && choke <= chokeGroups
                 : *this == SamplerPad{};
}

const SamplerPad* SamplerPadBank::forNote(int note) const
{
    if (note < firstNote || note >= firstNote + size) return nullptr;
    const auto& pad = pads[static_cast<size_t>(note - firstNote)];
    return pad.media ? &pad : nullptr;
}

double SamplerPadBank::longestVoiceSeconds() const
{
    double longest = 0;
    for (const auto& pad : pads)
        if (pad.media && pad.media->source)
            longest = std::max(longest, (pad.media->out - pad.media->in) * std::exp2(-pad.tune / 12.0));
    return longest;
}

bool SamplerPadBank::valid() const
{
    return std::all_of(pads.begin(), pads.end(), [](const auto& pad) { return pad.valid(); });
}
