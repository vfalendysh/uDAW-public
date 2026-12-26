#include "OrbitLoom.h"
namespace studio
{
OrbitLoom::OrbitLoom()
{
    amount("rate", "Orbit rate", .02f, 4.f, .01f, .27f, "Hz", .5f);
    amount("depth", "Depth", 0, 100, 1, 75, "%");
    amount("centre", "Centre", 150, 4000, 1, 850, "Hz", .4f);
    amount("feedback", "Feedback", 0, 85, 1, 30, "%");
    amount("spread", "Stereo spread", 0, 100, 1, 70, "%");
    amount("mix", "Mix", 0, 100, 1, 50, "%");
    amount("output-gain", "Output gain", -18, 12, .1f, 0, "dB");
}
void OrbitLoom::fillInPluginDescription(juce::PluginDescription &info) const
{
    info = describe("udaw.orbit-loom", "Orbit Loom", 676);
    info.category = "Modulation";
}
void OrbitLoom::prepareToPlay(double rate, int)
{
    sampleRate = static_cast<float>(std::clamp(rate, 8000., 384000.));
    reset();
}
void OrbitLoom::reset()
{
    memory = {};
    previous = {};
    phase = 0;
    visualPhase.store(0.f, std::memory_order_relaxed);
    fresh = true;
    for (auto &s : values)
        s.reset(sampleRate, .03);
}
void OrbitLoom::processBlock(juce::AudioBuffer<float> &audio, juce::MidiBuffer &)
{
    juce::ScopedNoDenormals noDenormals;
    if (audio.getNumChannels() == 0)
        return;
    const auto preview = audition.playback(*this);
    for (int i = 0; i < controlCount; ++i)
    {
        auto &p = control(i);
        float draft = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        float v = std::isfinite(draft) ? draft : p.convertFrom0to1(p.getValue());
        if (!std::isfinite(v))
            v = 0;
        if (fresh)
            values[i].setCurrentAndTargetValue(v);
        else
            values[i].setTargetValue(v);
    }
    fresh = false;
    StereoBlock block(audio, getTotalNumInputChannels() > 1);
    constexpr double tau = juce::MathConstants<double>::twoPi;
    for (int n = 0; n < audio.getNumSamples(); ++n)
    {
        std::array<float, controlCount> v;
        for (int i = 0; i < controlCount; ++i)
            v[i] = values[i].getNextValue();
        auto in = block.input(n);
        std::array<float, 2> out{};
        for (int ch = 0; ch < 2; ++ch)
        {
            float dry = std::isfinite(in[ch]) ? in[ch] : 0.f;
            const auto motion = static_cast<float>(std::sin(tau * (phase + ch * .005 * v[spread])));
            float freq = std::clamp(v[centre] * std::exp2(motion * v[depth] * .025f), 20.f, sampleRate * .4f);
            float t = std::tan(juce::MathConstants<float>::pi * freq / sampleRate);
            float a = (t - 1.f) / (t + 1.f);
            float x = std::clamp(dry + previous[ch] * v[feedback] * .01f, -16.f, 16.f);
            for (auto &state : memory[ch])
            {
                float y = a * x + state;
                state = x - a * y;
                x = y;
            }
            previous[ch] = std::clamp(x, -16.f, 16.f);
            const float wet = .5f * (dry + previous[ch]);
            const float bounded =
                std::abs(wet) < 1.f ? wet : std::copysign(1.f + .5f * std::tanh(2.f * (std::abs(wet) - 1.f)), wet);
            out[ch] = std::lerp(dry, bounded, v[mix] * .01f) * juce::Decibels::decibelsToGain(v[output]);
        }
        block.output(n, out[0], out[1]);
        phase += static_cast<double>(v[rateControl]) / sampleRate;
        if (phase >= 1.0)
            phase -= 1.0;
    }
    visualPhase.store(static_cast<float>(phase), std::memory_order_relaxed);
}
void OrbitLoom::processBlockBypassed(juce::AudioBuffer<float> &audio, juce::MidiBuffer &)
{
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    reset();
}
} // namespace studio
