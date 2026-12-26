#include "GlassComet.h"

namespace studio
{
GlassComet::GlassComet()
{
    amount("time", "Time", 60, 900, 1, 314, "ms");
    amount("fracture", "Fracture", 0, 100, 1, 64, "%");
    amount("feedback", "Feedback", 0, 74, 1, 49, "%");
    amount("crossing", "Crossing", 0, 100, 1, 68, "%");
    amount("drift", "Drift", 0, 100, 1, 22, "%");
    amount("mix", "Mix", 0, 100, 1, 48, "%");
    amount("output-gain", "Output gain", -18, 12, .1f, 0, "dB");
}

void GlassComet::fillInPluginDescription(juce::PluginDescription& result) const
{
    result = describe("udaw-glass-comet", "Glass Comet", 677);
    result.numInputChannels = getTotalNumInputChannels();
    result.numOutputChannels = getTotalNumOutputChannels();
}

juce::RangedAudioParameter& GlassComet::control(size_t id) const
{
    return static_cast<juce::RangedAudioParameter&>(*getParameters()[static_cast<int>(id)]);
}

GlassComet::Sound GlassComet::normalized(Sound values) const
{
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = control(i).convertTo0to1(values[i]);
    return values;
}

float GlassComet::ratio(size_t band, float spread)
{
    constexpr std::array offsets {.55f, .13f, -.42f};
    return 1.f + offsets[band] * spread;
}

void GlassComet::prepareToPlay(double sampleRate, int)
{
    rate = static_cast<float>(std::clamp(sampleRate, 8000.0, 384000.0));
    for (auto& band : history)
        for (auto& channel : band)
            channel.resize(static_cast<size_t>(std::ceil(rate * 1.41f)) + 4);
    lowPole = pole(rate, 410.f);
    highPole = pole(rate, 2650.f);
    meterRelease = std::exp(-1.f / (.32f * rate));
    for (auto& value : smoothed) value.reset(rate, .075);
    reset();
}

void GlassComet::reset()
{
    low = high = {};
    envelope = {};
    for (auto& meter : meters) meter.store(0.f, std::memory_order_relaxed);
    cursor = historyReady = 0;
    phase = 0;
    fresh = true;
    bypassed = false;
}

float GlassComet::read(const std::vector<float>& line, float distance) const
{
    const auto whole = static_cast<size_t>(distance);
    if (whole > historyReady) return 0.f;
    const auto index = cursor >= whole ? cursor - whole : line.size() - (whole - cursor);
    const auto earlier = index > 0 ? index - 1 : line.size() - 1;
    // At the oldest valid sample the second interpolation tap still belongs to the invalidated history.
    return std::lerp(line[index], whole < historyReady ? line[earlier] : 0.f, distance - static_cast<float>(whole));
}

std::array<float, 3> GlassComet::activity() const
{
    return {meters[0].load(std::memory_order_relaxed), meters[1].load(std::memory_order_relaxed),
            meters[2].load(std::memory_order_relaxed)};
}

void GlassComet::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (!bypassed) reset();
    bypassed = true;
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() == 2)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
}

void GlassComet::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    StereoBlock samples(audio, getTotalNumInputChannels() == 2);
    const auto length = history.front().front().size();
    if (!samples.left || length == 0) return;
    bypassed = false;
    const auto preview = audition.playback(*this);
    for (size_t i = 0; i < controlCount; ++i)
    {
        auto& parameter = control(i);
        const auto draft = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        auto value = std::isfinite(draft) ? draft : parameter.convertFrom0to1(parameter.getValue());
        if (i == time) value *= rate * .001f;
        else if (i == output) value = juce::Decibels::decibelsToGain(value);
        else value *= .01f;
        if (fresh) smoothed[i].setCurrentAndTargetValue(value);
        else smoothed[i].setTargetValue(value);
    }
    fresh = false;

    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        auto dry = samples.input(i);
        std::array<std::array<float, 2>, 3> split {};
        for (size_t c = 0; c < dry.size(); ++c)
        {
            if (!std::isfinite(dry[c])) dry[c] = 0.f;
            const auto excitation = std::clamp(dry[c], -4.f, 4.f);
            low[c] += lowPole * (excitation - low[c]);
            high[c] += highPole * (excitation - high[c]);
            split[0][c] = low[c];
            split[1][c] = high[c] - low[c];
            split[2][c] = excitation - high[c];
        }

        const auto delay = smoothed[time].getNextValue();
        const auto spread = smoothed[fracture].getNextValue();
        const auto decay = smoothed[feedback].getNextValue();
        const auto cross = smoothed[crossing].getNextValue();
        const auto motion = smoothed[drift].getNextValue() * rate * .010f;
        const auto wetMix = smoothed[mix].getNextValue();
        const auto level = smoothed[output].getNextValue();
        std::array<float, 2> wet {};
        for (size_t b = 0; b < history.size(); ++b)
        {
            const auto distance = delay * ratio(b, spread);
            const auto wander = motion * static_cast<float>(std::sin(phase + 2.0943951023931953 * static_cast<double>(b)));
            auto& line = history[b];
            const auto left = read(line[0], distance + wander);
            const auto right = read(line[1], distance - wander);
            // The convex feedback matrix preserves a mono return and never increases the loop gain.
            const auto swap = cross * (b == 1 ? .48f : .94f);
            line[0][cursor] = split[b][0] + decay * std::lerp(left, right, swap);
            line[1][cursor] = split[b][1] + decay * std::lerp(right, left, swap);
            const auto bias = (static_cast<float>(b) - 1.f) * cross * .26f;
            wet[0] += left * (1.f - bias);
            wet[1] += right * (1.f + bias);
            envelope[b] = std::max({std::abs(left), std::abs(right), envelope[b] * meterRelease});
        }
        samples.output(i, std::lerp(dry[0], wet[0], wetMix) * level,
                          std::lerp(dry[1], wet[1], wetMix) * level);
        if (++cursor == length) cursor = 0;
        if (historyReady < length) ++historyReady;
        constexpr auto turn = juce::MathConstants<double>::twoPi;
        phase += turn * .31 / rate;
        if (phase >= turn) phase -= turn;
    }
    for (size_t b = 0; b < meters.size(); ++b)
        meters[b].store(envelope[b], std::memory_order_relaxed);
}
}
