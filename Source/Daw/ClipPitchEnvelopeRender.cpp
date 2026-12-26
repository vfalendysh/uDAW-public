#include "AudioFileFormats.h"
#include "ClipPitchEnvelope.h"
#include "Session.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace studio
{
namespace
{
constexpr int64_t renderLimit = (1LL << 30) - 4096;

juce::String renderRegion(AudioSource& target, const AudioSource& dry, const ClipProcessStep& step)
{
    const auto rate = dry.rate;
    const auto channels = dry.channels();
    const auto first = std::clamp(juce::roundToInt(step.first * rate), 0, dry.frameCount());
    const auto last = std::clamp(juce::roundToInt(step.last * rate), first, dry.frameCount());
    const auto length = last - first;
    if (length == 0)
        return changesClipPitch(step.pitchEnvelope) ? juce::String("The transposition envelope needs at least 128 audio samples.") : juce::String{};
    const auto taper = std::min(length / 2, std::max(1, juce::roundToInt(rate * 0.005)));
    juce::AudioBuffer<float> borders(channels, taper * 2);
    for (int channel = 0; channel < channels; ++channel)
    {
        borders.copyFrom(channel, 0, target.samples, channel, first, taper);
        borders.copyFrom(channel, taper, target.samples, channel, last - taper, taper);
    }
    if (!changesClipPitch(step.pitchEnvelope))
    {
        for (int channel = 0; channel < channels; ++channel)
            target.samples.copyFrom(channel, first, dry.samples, channel, first, length);
    }
    else
    {
        const auto window = std::max(64, std::min(juce::roundToInt(rate * 0.04), length / 2));
        signalsmith::stretch::SignalsmithStretch<float> stretch(0);
        stretch.configure(channels, window, std::max(1, window / 4));
        const auto seek = stretch.outputSeekLength(1.0f);
        if (length <= seek || length < 128) return "The transposition envelope needs at least 128 audio samples.";
        const auto preroll = std::max(0, first - seek);
        const auto hop = std::max(1, std::min(window / 4, juce::roundToInt(rate * 0.006)));
        juce::AudioBuffer<float> skipped(channels, hop);
        const auto inputAt = [&](int sample) {
            std::array<const float*, 2> input {};
            for (int channel = 0; channel < channels; ++channel) input[channel] = dry.samples.getReadPointer(channel, sample);
            return input;
        };
        const auto shiftAt = [&](int sample) { return clipPitchAt(step.pitchEnvelope, static_cast<double>(sample - first) / length); };
        stretch.setTransposeSemitones(shiftAt(first));
        stretch.outputSeek(inputAt(preroll), seek);
        for (int at = preroll; at < last;)
        {
            const auto writing = at >= first;
            const auto count = std::min({hop, (writing ? last : first) - at, dry.frameCount() - (at + seek)});
            std::array<float*, 2> out {};
            for (int channel = 0; channel < channels; ++channel)
                out[channel] = writing ? target.samples.getWritePointer(channel, at) : skipped.getWritePointer(channel);
            if (count <= 0)
            {
                stretch.setTransposeSemitones(shiftAt(at + (last - at) / 2));
                stretch.flush(out, last - at, 1.0);
                break;
            }
            stretch.setTransposeSemitones(shiftAt(at + count / 2));
            stretch.process(inputAt(at + seek), count, out, count);
            at += count;
        }
    }
    for (int channel = 0; channel < channels; ++channel)
        for (int i = 0; i < taper; ++i)
        {
            const auto wet = static_cast<float>(i) / static_cast<float>(taper);
            if (first > 0) target.samples.setSample(channel, first + i,
                std::lerp(borders.getSample(channel, i), target.samples.getSample(channel, first + i), wet));
            if (last < dry.frameCount()) target.samples.setSample(channel, last - i - 1,
                std::lerp(borders.getSample(channel, 2 * taper - i - 1), target.samples.getSample(channel, last - i - 1), wet));
        }
    return {};
}
}

juce::String renderClipPitchGroup(Clip& clip, std::span<const ClipProcessStep> steps, int64_t budget) try
{
    const auto& input = *clip.source;
    if (input.disk) return "Bounce a shorter range before applying a transposition envelope.";
    if (std::none_of(steps.begin(), steps.end(), [](const auto& step) {
            return step.enabled && changesClipPitch(step.pitchEnvelope);
        })) return {};
    const auto frames = input.frameCount();
    const auto bytes = static_cast<int64_t>(frames) * input.channels() * static_cast<int64_t>(sizeof(float));
    if (bytes > renderLimit) return "The transposition envelope would exceed the 1 GiB audio file limit.";
    if (const auto error = AudioFileFormats::validateLength(frames, input.rate, input.channels(), budget); error.isNotEmpty()) return error;
    auto source = std::make_shared<AudioSource>();
    source->name = input.name.substring(0, 160) + " (Transposition envelope)";
    source->rate = input.rate;
    source->format = "Rendered WAV";
    source->bitDepth = 32;
    source->floatingPoint = true;
    source->samples.makeCopyOf(input.samples);
    for (const auto& step : steps)
        if (step.enabled)
            if (const auto error = renderRegion(*source, input, step); error.isNotEmpty()) return error;
    Session::buildPeaks(*source);
    clip.source = std::move(source);
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for the transposition envelope."; }
}
