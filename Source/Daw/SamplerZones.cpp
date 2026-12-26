#include "SamplerZones.h"
#include "Session.h"

namespace
{
bool validTrim(double in, double out, double duration)
{
    return std::isfinite(duration) && std::isfinite(in) && std::isfinite(out) &&
           in >= 0 && out > in && out <= duration + 1e-9;
}

bool playableSample(const AudioSource& source)
{
    return !source.disk && std::isfinite(source.rate) && source.rate > 0 &&
           source.samples.getNumChannels() > 0 && source.samples.getNumSamples() > 0;
}
}

double SamplerMedia::duration() const
{
    return source ? source->duration() : missing ? missing->duration : 0;
}

juce::String SamplerMedia::name() const
{
    return source ? source->name : missing ? missing->name : juce::String{};
}

bool SamplerMedia::valid() const
{
    return (source ? !missing && playableSample(*source) :
            missing && !missing->id.isNull() &&
            (missing->asset.isNotEmpty() != (missing->external != juce::File{}))) &&
           validTrim(in, out, duration());
}

bool SamplerZone::valid() const
{
    return SamplerMedia::valid() && juce::isPositiveAndBelow(root, 128) && low >= 0 && high >= low && high < 128;
}

const SamplerZone* SamplerKeyboardMap::zoneForNote(int note) const
{
    for (const auto& zone : zones)
        if (note >= zone.low && note <= zone.high) return &zone;
    return nullptr;
}

bool SamplerEnvelope::valid() const
{
    return attackMs >= 1 && attackMs <= 1000 && releaseMs >= 1 && releaseMs <= 2000 &&
           filterStartHz >= 40 && filterStartHz <= 20000 && filterEndHz >= 40 && filterEndHz <= 20000 &&
           filterDecayMs >= 0 && filterDecayMs <= 4000;
}

bool SamplerKeyboardMap::valid() const
{
    return envelope.valid() && !zones.empty() && zones.size() <= maxZones &&
           std::all_of(zones.begin(), zones.end(), [](const auto& zone) { return zone.valid(); });
}

bool SampleInstrument::valid() const
{
    if (padBank)
        return !keyboard && !source && slices == 0 && grainMs == 0 && padBank->valid();
    if (keyboard)
        return !source && slices == 0 && grainMs == 0 && keyboard->valid();
    return source && playableSample(*source) && validTrim(in, out, source->duration()) &&
           juce::isPositiveAndBelow(root, 128) && (slices == 0 || (slices >= 2 && slices <= 16)) &&
           (grainMs == 0 || (slices == 0 && grainMs >= 10 && grainMs <= 240)) &&
           grainSpeed >= 0 && grainSpeed <= 200 && grainPosition >= 0 && grainPosition <= 100;
}

namespace studio
{
SamplerMedia samplerMedia(const SampleInstrument& sample)
{
    return {sample.source, sample.in, sample.out};
}

SamplerZone samplerZone(const SampleInstrument& sample)
{
    return {samplerMedia(sample), sample.root};
}

bool relinkSamplerMedia(SamplerMedia& media, std::shared_ptr<const AudioSource> source)
{
    auto next = media;
    next.source = std::move(source);
    next.missing.reset();
    if (!next.valid()) return false;
    media = std::move(next);
    return true;
}

SamplerKeyboardMap orderedSamplerMap(const std::vector<SampleInstrument>& samples)
{
    SamplerKeyboardMap result;
    if (samples.empty() || samples.size() > SamplerKeyboardMap::maxZones) return result;
    const auto count = static_cast<int>(samples.size());
    result.zones.reserve(samples.size());
    for (int i = 0; i < count; ++i)
    {
        auto zone = samplerZone(samples[static_cast<size_t>(i)]);
        zone.low = i * 128 / count;
        zone.high = (i + 1) * 128 / count - 1;
        result.zones.push_back(std::move(zone));
    }
    return result;
}
}
