#include "BandEnvelope.h"
#include "../../Shared/Dsp/DynamicsDSP.h"

namespace studio
{
BandEnvelope::BandEnvelope()
{
    // Keep the eight rotary controls first, paired by frequency band.
    for (int i = 0; i < count; ++i)
    {
        const auto n = juce::String(i + 1);
        auto& band = bands[i];
        band.attack = amount("attack-" + n, "Attack " + n, -18, 18, .1f, 0, "dB");
        band.sustain = amount("sustain-" + n, "Sustain " + n, -18, 18, .1f, 0, "dB");
    }
    for (int i = 0; i < count; ++i)
    {
        const auto n = juce::String(i + 1);
        auto& band = bands[i];
        band.sensitivity = amount("sensitivity-" + n, "Sensitivity " + n, 0, 100, 1, 50, "%");
        band.threshold = amount("threshold-" + n, "Threshold " + n, -84, 0, 1, -48, "dB");
        band.time = amount("time-" + n, "Attack time " + n, 3, 100, 1, 24, "ms", .6f);
        band.recovery = amount("recovery-" + n, "Recovery " + n, 15, 600, 1, 110, "ms", .6f);
        band.output = amount("output-" + n, "Output " + n, -24, 12, .1f, 0, "dB");
        band.solo = parameter<juce::AudioParameterBool>("solo-" + n, "Solo " + n, false);
    }
    splits[0] = amount("split-1", "Low crossover", 80, 400, 1, 180, "Hz", .7f);
    splits[1] = amount("split-2", "Mid crossover", 500, 2500, 1, 1200, "Hz", .7f);
    splits[2] = amount("split-3", "High crossover", 3000, 12000, 1, 4500, "Hz", .7f);
    setLatencySamples(Split::latency);
}

void BandEnvelope::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.band-envelope", "Band Envelope", 0x426e456e);
}

bool BandEnvelope::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return input == layout.getMainOutputChannelSet() &&
           (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void BandEnvelope::Band::prepare(double sampleRate)
{
    for (auto* smoother : {&front, &body, &response, &floor, &trim, &listen}) smoother->reset(sampleRate, .008);
}

void BandEnvelope::Band::reset()
{
    fast = slow = peak = 0;
    meter.store(0.f, std::memory_order_relaxed);
}

void BandEnvelope::Band::configure(EffectControlValues v, double sampleRate, bool audible, bool immediate)
{
    const auto set = [immediate](auto& smoother, float target) {
        if (immediate) smoother.setCurrentAndTargetValue(target);
        else smoother.setTargetValue(target);
    };
    set(front, v.get(attack));
    set(body, v.get(sustain));
    set(response, v.get(sensitivity) * .02f);
    set(floor, juce::Decibels::decibelsToGain(v.get(threshold)));
    set(trim, v.get(output));
    set(listen, audible ? 1.f : 0.f);
    rise = DynamicsProcessorState::coefficient(v.get(time), sampleRate);
    release = DynamicsProcessorState::coefficient(v.get(recovery), sampleRate);
}

float BandEnvelope::Band::gain(float input, float attackSpeed)
{
    // Stereo-linked fast and slow envelopes follow the Transient Designer
    // model. A soft threshold transition avoids gating the actual signal.
    fast = input + (fast - input) * (input > fast ? attackSpeed : release);
    slow = input + (slow - input) * (input > slow ? rise : release);
    const float low = floor.getNextValue();
    const float active = std::clamp((fast - low) / low, 0.f, 1.f);
    const float onset = std::clamp(response.getNextValue() * (fast - slow) / std::max(fast, low), 0.f, 1.f);
    const float db = trim.getNextValue() + active * std::lerp(body.getNextValue(), front.getNextValue(), onset);
    return listen.getNextValue() * juce::Decibels::decibelsToGain(db);
}

void BandEnvelope::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    crossover.prepare(rate);
    quick = DynamicsProcessorState::coefficient(.6f, rate);
    decay = DynamicsProcessorState::coefficient(250, rate);
    for (auto& band : bands) band.prepare(rate);
    reset();
}

void BandEnvelope::reset()
{
    starting = true;
    crossover.reset();
    for (auto& band : bands) band.reset();
}

void BandEnvelope::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void BandEnvelope::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void BandEnvelope::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals guard;
    const auto values = audition.playback(*this);
    crossover.configure(count, {values.get(splits[0]), values.get(splits[1]), values.get(splits[2])});
    std::array<bool, count> solo {};
    for (int i = 0; i < count; ++i) solo[i] = values.get(bands[i].solo);
    const bool all = std::none_of(solo.begin(), solo.end(), [](bool selected) { return selected; });
    for (int i = 0; i < count; ++i) bands[i].configure(values, rate, all || solo[i], starting);
    starting = false;

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        const auto split = crossover.process(left[frame], right ? right[frame] : 0.f);
        Split::Stereo sum {};
        bool unity = true;
        for (int i = 0; i < count; ++i)
        {
            auto& band = bands[i];
            const auto& pair = split[i];
            const float input = std::max(std::abs(pair[0]), std::abs(pair[1]));
            const float gain = band.gain(input, quick);
            band.peak = std::max(input * gain, band.peak * decay);
            unity = unity && gain == 1.f;
            sum[0] += pair[0] * gain;
            sum[1] += pair[1] * gain;
        }
        // Keep the detector and FFT warm through bypass. Neutral and
        // bypassed output are the exact latency-compensated input.
        if (bypass || unity) sum = crossover.dry();
        left[frame] = sum[0];
        if (right) right[frame] = sum[1];
    }
    for (auto& band : bands) band.meter.store(band.peak, std::memory_order_relaxed);
}
}
