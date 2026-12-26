#include "WorkflowCases.h"
#include "../../ReverseReverb.h"

namespace workflow_tests
{
int exerciseReverseReverbOptions()
{
    namespace swell = studio::ReverseReverb;
    const TempoMap timing {120, {}, {}};
    auto source = std::make_shared<AudioSource>();
    source->name = "Sync point stereo hit";
    source->rate = rate;
    source->samples.setSize(2, 24000);
    source->samples.clear();
    constexpr int trim = 1200, sync = 7200, last = 19200;
    for (int channel = 0; channel < 2; ++channel)
    {
        auto* samples = source->samples.getWritePointer(channel);
        for (int i = sync; i < last; ++i)
            samples[i] = (channel == 0 ? 0.25f : 0.5f) * std::exp(-(i - sync) / 4000.f);
    }
    Clip clip {source, 3, trim / rate, last / rate};
    clip.syncPoint = sync / rate;
    swell::Settings settings;
    settings.anchor = swell::Anchor::syncPoint;
    settings.mirror = true;
    const auto bounds = swell::placement(clip, timing, rate, settings);
    if (!bounds || bounds->anchor != 150000 || bounds->start != 54000 || bounds->end != 246000) return 2852;
    const std::atomic<bool> cancelled {false};
    Clip mirrored;
    if (swell::render(clip, timing, rate, Session::memoryLimit, settings, cancelled, mirrored).isNotEmpty() ||
        !mirrored.source || mirrored.source->frameCount() != bounds->end - bounds->start)
        return 2853;
    const auto& stereo = mirrored.source->samples;
    const auto center = static_cast<int>(bounds->anchor - bounds->start);
    float difference = 0;
    for (int i = 0; i < center; ++i)
    {
        for (int channel = 0; channel < 2; ++channel)
            if (stereo.getSample(channel, i) != stereo.getSample(channel, 2 * center - 1 - i))
                return 2854;
        difference = std::max(difference, std::abs(stereo.getSample(0, i) - stereo.getSample(1, i)));
    }
    if (difference < 0.00001f) return 2855;

    auto alteredSource = std::make_shared<AudioSource>(*source);
    for (int channel = 0; channel < 2; ++channel)
    {
        juce::FloatVectorOperations::fill(alteredSource->samples.getWritePointer(channel), 0.9f, trim);
        juce::FloatVectorOperations::fill(alteredSource->samples.getWritePointer(channel, last), 0.9f, 24000 - last);
    }
    auto altered = clip;
    altered.source = alteredSource;
    Clip trimmed;
    if (swell::render(altered, timing, rate, Session::memoryLimit, settings, cancelled, trimmed).isNotEmpty() ||
        !trimmed.source || trimmed.source->frameCount() != stereo.getNumSamples())
        return 2856;
    for (int channel = 0; channel < 2; ++channel)
        if (!std::equal(stereo.getReadPointer(channel), stereo.getReadPointer(channel) + stereo.getNumSamples(),
                        trimmed.source->samples.getReadPointer(channel)))
            return 2857;

    settings.anchor = swell::Anchor::clipStart;
    settings.mirror = false;
    clip.start = 0;
    if (swell::placement(clip, timing, rate, settings)) return 2858;
    clip.start = 0.125;
    const auto cropped = swell::placement(clip, timing, rate, settings);
    if (!cropped || cropped->start != 0 || cropped->end != 6000) return 2859;
    settings.mirror = true;
    clip.start = 0;
    const auto mirrorAtStart = swell::placement(clip, timing, rate, settings);
    if (!mirrorAtStart || mirrorAtStart->start != 0 || mirrorAtStart->anchor != 0 || mirrorAtStart->end != 96000) return 2860;

    for (const auto bars : {1, 2, 4, 8})
    {
        settings.bars = bars;
        const auto span = swell::placement(clip, timing, rate, settings);
        if (!span || span->end != bars * 96000) return 2861;
    }
    Clip stopped;
    const std::atomic<bool> stop {true};
    if (swell::render(clip, timing, rate, Session::memoryLimit, settings, stop, stopped).isNotEmpty() || stopped.source)
        return 2862;
    return 0;
}
}
