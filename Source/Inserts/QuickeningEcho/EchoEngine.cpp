#include "EchoEngine.h"

namespace studio::quickening
{
void EchoEngine::prepare(double sampleRate)
{
    rate = sampleRate;
    window = rate * .040;
    fadeSamples = std::max(1, juce::roundToInt(rate * .012));
    release = static_cast<float>(std::exp(-1.0 / (.050 * rate)));
    attackSamples = std::max(1, juce::roundToInt(rate * .002));
    amount.reset(rate, .012);
    blend.reset(rate, .012);
    history.resize(static_cast<size_t>(std::ceil(rate * tailSeconds)) + 2);
    reset();
}

void EchoEngine::reset()
{
    // Discard all readable history on seek, even on the audio thread.
    head = valid = remaining = 0;
    attackAge = 3 * attackSamples;
    envelope = 0;
    current = {};
    previous = {};
}

void EchoEngine::setPattern(Pattern pattern)
{
    if (valid > 0 && (remaining > 0 || current.pattern == pattern)) return;
    previous = current;
    remaining = valid > 0 ? fadeSamples : 0;
    current.pattern = pattern;
    const auto delays = pattern.delays();
    for (size_t i = 0; i < current.taps.size(); ++i)
    {
        auto& tap = current.taps[i];
        tap.delay = juce::roundToInt(delays[i] * rate);
        const double speed = std::exp2(pattern.semitones * static_cast<double>(i + 1) / 12);
        tap.delta = (1 - speed) / window;
    }
}

void EchoEngine::capture(Stereo input)
{
    // A short, stereo-linked attack travels at exactly the tap time. Keep it
    // out of the overlapping pitch windows so it cannot trigger a second hit.
    const auto peak = std::max(std::abs(input.left), std::abs(input.right));
    if (peak > 2.f * envelope + 1.e-6f) attackAge = 0;
    envelope = std::max(peak, envelope * release);
    const auto attack = std::clamp((3 * attackSamples - attackAge) / (2.f * attackSamples), 0.f, 1.f);
    if (attackAge < 3 * attackSamples) ++attackAge;
    history[static_cast<size_t>(head)] = {input, attack};
    if (++head == static_cast<int>(history.size())) head = 0;
    if (valid < static_cast<int>(history.size())) ++valid;
}

const EchoEngine::Frame& EchoEngine::read(int delay) const
{
    if (delay >= valid) return silence;
    auto index = head - 1 - delay;
    if (index < 0) index += static_cast<int>(history.size());
    return history[static_cast<size_t>(index)];
}

EchoEngine::Stereo EchoEngine::grain(int delay, double phase) const
{
    const double offset = phase * window;
    const auto whole = static_cast<int>(offset);
    const float part = static_cast<float>(offset - whole);
    const auto& a = read(delay + whole);
    const auto& b = read(delay + whole + 1);
    const float first = (1 - part) * (1 - a.attack), second = part * (1 - b.attack);
    return {a.audio.left * first + b.audio.left * second,
            a.audio.right * first + b.audio.right * second};
}

EchoEngine::Stereo EchoEngine::echo(Tap& tap) const
{
    const auto& direct = read(tap.delay);
    if (tap.delta == 0) return direct.audio;
    const double phase = tap.phase;
    tap.phase += tap.delta;
    tap.phase -= std::floor(tap.phase);
    if (tap.delay >= valid || direct.attack == 1) return direct.audio;

    // Two half-cycle offset read heads move at the transposed speed. At
    // wraparound the corresponding head has zero weight and zero slope.
    const auto a = grain(tap.delay, phase);
    const auto b = grain(tap.delay, phase < .5 ? phase + .5 : phase - .5);
    const auto ramp = static_cast<float>(1 - std::abs(2 * phase - 1));
    const auto weight = ramp * ramp * (3 - 2 * ramp);
    return {std::lerp(std::lerp(b.left, a.left, weight), direct.audio.left, direct.attack),
            std::lerp(std::lerp(b.right, a.right, weight), direct.audio.right, direct.attack)};
}

EchoEngine::Stereo EchoEngine::render(Bank& bank, float feedback) const
{
    // Unroll four feedback passes. Their normalized geometric gains stay
    // bounded for sustained input and the final repeat always drains fully.
    Stereo sum;
    float gain = 1, total = 0;
    for (auto& tap : bank.taps)
    {
        const auto value = echo(tap);
        sum.left += gain * value.left;
        sum.right += gain * value.right;
        total += gain;
        gain *= feedback;
    }
    return {sum.left / total, sum.right / total};
}

void EchoEngine::process(juce::AudioBuffer<float>& audio, Pattern pattern, float feedback, float mix)
{
    if (history.empty() || audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    if (valid == 0)
    {
        amount.setCurrentAndTargetValue(feedback);
        blend.setCurrentAndTargetValue(mix);
    }
    amount.setTargetValue(feedback);
    blend.setTargetValue(mix);
    setPattern(pattern);
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        capture({left[i], right[i]});
        const auto gain = amount.getNextValue();
        auto wet = render(current, gain);
        if (remaining > 0)
        {
            const auto old = render(previous, gain);
            const auto weight = static_cast<float>(remaining) / fadeSamples;
            wet.left = std::lerp(wet.left, old.left, weight);
            wet.right = std::lerp(wet.right, old.right, weight);
            if (--remaining == 0 && current.pattern != pattern) setPattern(pattern);
        }
        const auto fraction = blend.getNextValue();
        left[i] = std::lerp(left[i], wet.left, fraction);
        right[i] = std::lerp(right[i], wet.right, fraction);
    }
}
}
