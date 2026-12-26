#include "OpticalLevel.h"
#include "../../Shared/Dsp/DynamicsDSP.h"

namespace studio
{
OpticalLevel::OpticalLevel()
{
    threshold = amount("threshold", "Threshold", -48, 0, .1f, -18, "dB");
    ratio = amount("ratio", "Ratio", 1, 8, .1f, 3, ":1");
    attack = amount("attack", "Attack", 1, 80, 1, 10, "ms", .6f);
    recovery = amount("recovery", "Recovery", 35, 400, 1, 120, "ms", .65f);
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
    output = amount("output", "Output", -18, 18, .1f, 0, "dB");
    memoryAmount = amount("memoryAmount", "Memory amount", 0, 100, 1, memoryDefaults[0], "%");
    memoryCharge = amount("memoryCharge", "Memory charge", 20, 1600, 1, memoryDefaults[1], "ms", .5f);
    recoveryMultiplier = amount("recoveryMultiplier", "Recovery multiplier", 1, 12, .1f, memoryDefaults[2], "x");
}

void OpticalLevel::getStateInformation(juce::MemoryBlock& state)
{
    juce::MemoryOutputStream stream(state, false);
    stream.writeInt(2);
    writeParameters(stream);
}

void OpticalLevel::setStateInformation(const void* data, int size)
{
    if (!data || size < 4) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    const auto version = stream.readInt();
    const auto count = version == 1 ? quickCount : controlCount;
    if ((version != 1 && version != 2) || stream.getNumBytesRemaining() != static_cast<int64_t>(count * sizeof(float))) return;
    std::array<float, controlCount> sound {};
    for (int i = 0; i < controlCount; ++i)
    {
        const auto value = i < count ? stream.readFloat() : getParameters()[i]->getDefaultValue();
        if (!std::isfinite(value)) return;
        sound[i] = std::clamp(value, 0.f, 1.f);
    }
    audition.stop();
    for (int i = 0; i < controlCount; ++i)
        getParameters()[i]->setValueNotifyingHost(sound[i]);
}

void OpticalLevel::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.optical-level", "Optical Level", 427);
}

bool OpticalLevel::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto inputs = layout.getMainInputChannelSet();
    return inputs == layout.getMainOutputChannelSet() &&
           (inputs == juce::AudioChannelSet::mono() || inputs == juce::AudioChannelSet::stereo());
}

void OpticalLevel::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    interval = std::max(1, juce::roundToInt(rate / 60));
    blend.reset(rate, .01);
    level.reset(rate, .01);
    contribution.reset(rate, .01);
    reset();
}

void OpticalLevel::reset()
{
    firstBlock = true;
    fast = slow = 0;
    remaining = 0;
    for (auto& point : trace) point.store({}, std::memory_order_relaxed);
    next.store(0, std::memory_order_relaxed);
}

void OpticalLevel::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void OpticalLevel::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void OpticalLevel::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (audio.getNumChannels() == 0 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals guard;
    const auto controls = audition.playback(*this);
    const float knee = controls.get(threshold);
    const float slope = 1.f - 1.f / controls.get(ratio);
    const float rise = DynamicsProcessorState::coefficient(controls.get(attack), rate);
    const float fall = DynamicsProcessorState::coefficient(controls.get(recovery), rate);
    const float charge = DynamicsProcessorState::coefficient(controls.get(memoryCharge), rate);
    const float discharge = DynamicsProcessorState::coefficient(controls.get(recoveryMultiplier) * controls.get(recovery), rate);
    const float weight = controls.get(memoryAmount) / 100.f;
    const float wet = bypass ? 0.f : controls.get(mix) * .01f;
    const float trim = bypass ? 1.f : juce::Decibels::decibelsToGain(controls.get(output));
    if (firstBlock || bypass)
    {
        blend.setCurrentAndTargetValue(wet);
        level.setCurrentAndTargetValue(trim);
        contribution.setCurrentAndTargetValue(weight);
        firstBlock = false;
    }
    else
    {
        blend.setTargetValue(wet);
        level.setTargetValue(trim);
        contribution.setTargetValue(weight);
    }

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const float peak = std::max(std::abs(left[i]), right ? std::abs(right[i]) : 0.f);
        const float excess = juce::Decibels::gainToDecibels(peak, -120.f) - knee;
        // An 8 dB soft knee drives a stereo-linked gain cell.
        const float over = excess <= -4.f ? 0.f : excess >= 4.f ? excess : (excess + 4.f) * (excess + 4.f) / 16.f;
        const float target = slope * over;
        fast = target + (fast - target) * (target > fast ? rise : fall);

        // Sustained reduction charges the slower cell. Short transients
        // leave it nearly empty and recover on the fast time constant.
        slow = fast + (slow - fast) * (fast > slow ? charge : discharge);
        const float memory = contribution.getNextValue() * slow;
        const float reduction = std::max(fast, memory);
        const float gain = std::lerp(1.f, juce::Decibels::decibelsToGain(-reduction), blend.getNextValue())
                           * level.getNextValue();
        if (!bypass)
        {
            left[i] *= gain;
            if (right) right[i] *= gain;
        }
        if (--remaining <= 0)
        {
            const auto pos = next.load(std::memory_order_relaxed);
            trace[pos].store(bypass ? Reading{} : Reading{reduction, memory}, std::memory_order_relaxed);
            next.store((pos + 1) % trace.size(), std::memory_order_release);
            remaining = interval;
        }
    }
}
}
