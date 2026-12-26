#include "StereoWidth.h"

namespace studio
{
StereoWidth::StereoWidth()
{
    width = amount("width", "Width", 0, 200, 1, 100, "%");
    trim = amount("trim", "Output", -18, 6, .1f, 0, "dB");
    mode = options("expansion", "Expansion", {"Off", "Space", "Drift"});
    depth = amount("depth", "Depth", 0, 100, 1, 40, "%");
}

void StereoWidth::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.stereo-width", "Stereo Width", 437);
}

bool StereoWidth::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void StereoWidth::getStateInformation(juce::MemoryBlock& result)
{
    juce::MemoryOutputStream stream(result, false);
    stream.writeInt(2);
    writeParameters(stream);
}

void StereoWidth::setStateInformation(const void* data, int size)
{
    if (data == nullptr || size < 4) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    const int version = stream.readInt();
    if (version == 2 && stream.getNumBytesRemaining() == parameterBytes())
        readParameters(stream);
    else if (version == 1 && stream.getNumBytesRemaining() == 2 * sizeof(float))
    {
        // PL-037 stored width and trim only. Reset any active expansion
        // when loading its state into an existing processor.
        for (auto* control : {width, trim})
        {
            const float value = stream.readFloat();
            if (std::isfinite(value)) control->setValueNotifyingHost(std::clamp(value, 0.f, 1.f));
        }
        for (auto* control : std::array<juce::AudioProcessorParameter*, 2>{mode, depth})
            control->setValueNotifyingHost(control->getDefaultValue());
    }
}

void StereoWidth::Expansion::prepare(double sampleRate)
{
    history.resize(static_cast<size_t>(std::ceil(sampleRate * .020)) + 2);
    samplesPerMs = static_cast<float>(sampleRate * .001);
    increment = juce::MathConstants<double>::twoPi * .32 / sampleRate;
    space.reset(sampleRate, .015);
    drift.reset(sampleRate, .015);
}

void StereoWidth::Expansion::reset()
{
    std::fill(history.begin(), history.end(), 0.f);
    cursor = 0;
    phase = 0;
}

void StereoWidth::Expansion::setMode(int selected, float amount, bool immediate)
{
    const auto set = [immediate](auto& smoother, float target) {
        if (immediate) smoother.setCurrentAndTargetValue(target);
        else smoother.setTargetValue(target);
    };
    set(space, selected == 1 ? amount : 0.f);
    set(drift, selected == 2 ? amount : 0.f);
}

float StereoWidth::Expansion::tap(float milliseconds) const
{
    const float delay = samplesPerMs * milliseconds;
    const int whole = static_cast<int>(delay);
    int i = cursor - whole;
    if (i < 0) i += static_cast<int>(history.size());
    const auto index = static_cast<size_t>(i);
    return std::lerp(history[index], history[index == 0 ? history.size() - 1 : index - 1], delay - whole);
}

float StereoWidth::Expansion::next(float mid)
{
    if (history.empty()) return 0;
    history[static_cast<size_t>(cursor)] = mid;
    const float fixed = space.getNextValue(), moving = drift.getNextValue();
    // Opposed early reflections create width without a static channel bias.
    // Counter-moving taps in Drift introduce a gentle pitch difference.
    float side = 0;
    if (fixed > 0) side += fixed * (tap(5.3f) - tap(13.7f));
    if (moving > 0)
    {
        const float sweep = 1.8f * static_cast<float>(std::sin(phase));
        side += moving * (tap(8.f + sweep) - tap(17.f - sweep));
    }
    phase += increment;
    if (phase >= juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
    if (++cursor == static_cast<int>(history.size())) cursor = 0;
    return .5f * side;
}

void StereoWidth::Correlation::clear()
{
    slices = {};
    current = 0;
    value.store(2.f, std::memory_order_relaxed);
}

void StereoWidth::Correlation::advance()
{
    current = (current + 1) % slices.size();
    slices[current] = {};
}

void StereoWidth::Correlation::add(double l, double r)
{
    auto& slice = slices[current];
    slice.ll += l * l;
    slice.rr += r * r;
    slice.lr += l * r;
}

void StereoWidth::Correlation::publish()
{
    // A short rolling window avoids block-dependent meter jitter. Re-summing
    // the slices also lets either silent channel drop out without residue.
    Energy sum;
    for (const auto& slice : slices)
    {
        sum.ll += slice.ll;
        sum.rr += slice.rr;
        sum.lr += slice.lr;
    }
    const double denominator = std::sqrt(sum.ll * sum.rr);
    const double result = denominator > 0 ? sum.lr / denominator : 2.0;
    value.store(denominator > 0 && std::isfinite(result) ? static_cast<float>(std::clamp(result, -1.0, 1.0)) : 2.f,
                std::memory_order_relaxed);
}

std::optional<float> StereoWidth::Correlation::read() const
{
    const float reading = value.load(std::memory_order_relaxed);
    if (reading > 1.f) return {};
    return reading;
}

void StereoWidth::prepareToPlay(double sampleRate, int)
{
    expansion.prepare(sampleRate);
    monitorWidth.reset(sampleRate, .010);
    spread.reset(sampleRate, .010);
    gain.reset(sampleRate, .010);
    sliceLength = std::max(1, juce::roundToInt(sampleRate * .010));
    scanInterval = std::max(1, juce::roundToInt(sampleRate / 16000.0));
    reset();
}

void StereoWidth::reset()
{
    expansion.reset();
    firstBlock = true;
    sliceCountdown = sliceLength;
    input.clear();
    output.clear();
    nextPoint = 0;
    scanCountdown = 0;
    for (auto& point : scope) point.store({}, std::memory_order_relaxed);
}

void StereoWidth::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void StereoWidth::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void StereoWidth::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    const auto values = audition.playback(*this);
    const float targetWidth = bypass ? 1.f : values.get(width) * .01f;
    const float targetGain = bypass ? 1.f : juce::Decibels::decibelsToGain(values.get(trim));
    expansion.setMode(bypass ? 0 : values.get(mode), values.get(depth) * .01f, firstBlock || bypass);
    const float listen = !bypass && !isNonRealtime() && monitor.getIndex() == 1 ? 0.f : 1.f;
    if (firstBlock || bypass || isNonRealtime()) monitorWidth.setCurrentAndTargetValue(listen);
    else monitorWidth.setTargetValue(listen);
    if (firstBlock || bypass)
    {
        spread.setCurrentAndTargetValue(targetWidth);
        gain.setCurrentAndTargetValue(targetGain);
        firstBlock = false;
    }
    else
    {
        spread.setTargetValue(targetWidth);
        gain.setTargetValue(targetGain);
    }

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        if (sliceCountdown == 0)
        {
            input.advance();
            output.advance();
            sliceCountdown = sliceLength;
        }
        --sliceCountdown;
        const float l = left[i], r = right[i];
        input.add(l, r);
        const float mid = .5f * (l + r);
        const float extraSide = expansion.next(mid);
        const float factor = spread.getNextValue() * monitorWidth.getNextValue();
        const float level = gain.getNextValue();

        // Avoid a lossy mid/side round trip at unity.
        if (factor != 1.f || extraSide != 0.f)
        {
            const float side = (.5f * (l - r) + extraSide) * factor;
            left[i] = (mid + side) * level;
            right[i] = (mid - side) * level;
        }
        else if (level != 1.f)
        {
            left[i] = l * level;
            right[i] = r * level;
        }
        output.add(left[i], right[i]);

        if (scanCountdown == 0)
        {
            // Each scope dot is one coherent stereo pair. The editor may
            // read older and newer dots together, never a torn pair.
            scope[nextPoint].store({right[i] - left[i], left[i] + right[i]}, std::memory_order_relaxed);
            nextPoint = (nextPoint + 1) % scope.size();
            scanCountdown = scanInterval;
        }
        --scanCountdown;
    }
    input.publish();
    output.publish();
}
}
