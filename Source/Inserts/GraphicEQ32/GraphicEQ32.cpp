#include "GraphicEQ32.h"

namespace studio
{
namespace
{
constexpr double rampSeconds = .020;
}

GraphicEQ32::GraphicEQ32()
{
    const auto gain = [this](const juce::String& id, const juce::String& title, float limit) {
        return parameter<juce::AudioParameterFloat>(id, title, juce::NormalisableRange<float>{-limit, limit, .1f}, 0.f,
            juce::AudioParameterFloatAttributes{}.withLabel("dB")
                .withStringFromValueFunction([](float db, int) { return gainText(db); }));
    };
    for (size_t i = 0; i < bandCount; ++i) gains[i] = gain(bandID(i), bandTitle(i), bandLimit);
    output = gain(outputID, "Output gain", outputLimit);
}

juce::String GraphicEQ32::bandID(size_t index)
{
    if (frequencies[index] == 31.5f) return "band-31-5";
    return "band-" + juce::String(static_cast<int>(frequencies[index]));
}

juce::String GraphicEQ32::bandTitle(size_t index)
{
    const auto hz = frequencies[index];
    return (hz == 31.5f ? juce::String(hz, 1) : juce::String(static_cast<int>(hz))) + " Hz";
}

juce::String GraphicEQ32::gainText(double value)
{
    return (value > .05 ? "+" : "") + juce::String(std::abs(value) < .05 ? 0. : value, 1) + " dB";
}

double GraphicEQ32::warpedFrequency(double hz, double rate)
{
    return std::tan(juce::MathConstants<double>::pi * hz / rate);
}

double GraphicEQ32::halfGain(double db)
{
    return std::pow(10., db / 40.);
}

void GraphicEQ32::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.graphic-eq-32", "Graphic EQ 32", 655);
    info.category = "EQ";
}

bool GraphicEQ32::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo())
        && input == layout.getMainOutputChannelSet();
}

void GraphicEQ32::prepareToPlay(double rate, int)
{
    displayRate.store(rate, std::memory_order_relaxed);
    for (size_t i = 0; i < bandCount; ++i)
    {
        auto& band = sections[i];
        band.frequency = frequencies[i] < rate * frequencyLimit ? warpedFrequency(frequencies[i], rate) : 0.;
        band.gain.reset(rate, rampSeconds);
    }
    outputGain.reset(rate, rampSeconds);
    reset();
}

void GraphicEQ32::reset()
{
    for (auto& band : sections) band.history = {};
    fresh = true;
}

void GraphicEQ32::Section::configure(double value)
{
    // The TPT state-variable bell and its inverse share the same active centre.
    const auto damping = inverseQ / value;
    a1 = 1. / (1. + frequency * (frequency + damping));
    a2 = frequency * a1;
    mix = damping * (value * value - 1.);
}

double GraphicEQ32::Section::process(double input, Integrators& state) const
{
    const auto band = a1 * state.first + a2 * (input - state.second);
    state.first = 2. * band - state.first;
    state.second += 2. * frequency * band;
    return input + mix * band;
}

void GraphicEQ32::Section::apply(juce::AudioBuffer<float>& audio, float gainDb, bool initialise)
{
    if (frequency == 0.) return;
    if (initialise || gainDb != targetDb)
    {
        targetDb = gainDb;
        const auto target = halfGain(gainDb);
        if (initialise)
        {
            gain.setCurrentAndTargetValue(target);
            configure(target);
        }
        else gain.setTargetValue(target);
    }
    if (!gain.isSmoothing() && gain.getCurrentValue() == 1.) return;

    if (gain.isSmoothing())
    {
        auto* const* channels = audio.getArrayOfWritePointers();
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
        {
            configure(gain.getNextValue());
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                channels[ch][sample] = static_cast<float>(process(channels[ch][sample], history[static_cast<size_t>(ch)]));
        }
        if (gain.getCurrentValue() == 1.) history = {};
        return;
    }

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        auto* data = audio.getWritePointer(ch);
        auto& state = history[static_cast<size_t>(ch)];
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
            data[sample] = static_cast<float>(process(data[sample], state));
    }
}

void GraphicEQ32::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumChannels() == 0 || audio.getNumChannels() > 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    const auto values = audition.playback(*this);
    for (size_t i = 0; i < bandCount; ++i) sections[i].apply(audio, values.get(gains[i]), fresh);

    const auto db = values.get(output);
    if (fresh || db != targetOutputDb)
    {
        targetOutputDb = db;
        const auto target = juce::Decibels::decibelsToGain(db);
        if (fresh) outputGain.setCurrentAndTargetValue(target);
        else outputGain.setTargetValue(target);
    }
    fresh = false;
    outputGain.applyGain(audio, audio.getNumSamples());
}
}
