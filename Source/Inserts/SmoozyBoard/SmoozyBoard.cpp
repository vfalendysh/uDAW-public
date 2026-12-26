#include "SmoozyBoard.h"

namespace studio
{
using namespace smoozy;

SmoozyBoard::SmoozyBoard()
{
    for (const auto& pedal : pedals)
    {
        const auto name = tr(pedal.name) + " ";
        for (auto i = static_cast<std::size_t>(pedal.bypass); i < pedal.end; ++i)
        {
            const auto& spec = controls[i];
            const auto choice = [this, &name, &spec](const auto& names) {
                juce::StringArray items;
                for (const auto* text : names) items.add(tr(text));
                parameter<juce::AudioParameterChoice>(spec.id, name + tr(spec.caption), items, static_cast<int>(spec.initial));
            };
            if (i == pedal.bypass)
                parameter<juce::AudioParameterBool>(spec.id, name + tr("Enabled"), spec.initial > .5f);
            else if (i == echoTrails)
                parameter<juce::AudioParameterBool>(spec.id, name + tr(spec.caption), spec.initial > .5f);
            else if (i == compPickup) choice(pickupNames);
            else if (i == cutClip) choice(clipNames);
            else if (i == echoMode) choice(echoNames);
            else if (i == roomMode) choice(roomNames);
            else amount(spec.id, name + tr(spec.caption), spec.low, spec.high, spec.interval, spec.initial, spec.units, spec.skew);
        }
    }
}

juce::RangedAudioParameter& SmoozyBoard::control(Control id) const
{
    return static_cast<juce::RangedAudioParameter&>(*getParameters()[static_cast<int>(id)]);
}

Sound SmoozyBoard::normalized(Sound values) const
{
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = control(static_cast<Control>(i)).convertTo0to1(values[i]);
    return values;
}

Sound SmoozyBoard::denormalized(Sound values) const
{
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = control(static_cast<Control>(i)).convertFrom0to1(values[i]);
    return values;
}

void SmoozyBoard::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.smoozy-board", "Smoozy Board", 671);
    info.category = "Distortion";
}

void SmoozyBoard::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    prepared = true;
    bypassed = false;
}

void SmoozyBoard::reset()
{
    if (prepared) engine.reset();
    for (auto& reading : meter) reading.store(0.f, std::memory_order_relaxed);
}

void SmoozyBoard::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    StereoBlock block(audio, getTotalNumInputChannels() > 1);
    if (!prepared || !block.left || audio.getNumSamples() == 0) return;
    if (std::exchange(bypassed, false)) reset();
    const auto preview = audition.playback(*this);
    Sound values;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        auto& param = control(static_cast<Control>(i));
        const float draft = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        values[i] = std::isfinite(draft) ? draft : param.convertFrom0to1(param.getValue());
    }
    engine.configure(values);
    std::array<float, 2> peaks {};
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        auto input = block.input(frame);
        for (auto& channel : input) if (!std::isfinite(channel)) channel = 0.f;
        const auto output = engine.process(input);
        peaks[0] = std::max({peaks[0], std::abs(input[0]), std::abs(input[1])});
        peaks[1] = std::max({peaks[1], std::abs(output[0]), std::abs(output[1])});
        block.output(frame, output[0], output[1]);
    }
    for (std::size_t i = 0; i < meter.size(); ++i)
        meter[i].store(peaks[i], std::memory_order_relaxed);
}

void SmoozyBoard::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    // Host bypass must still route a mono input to both outputs.
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    bypassed = true;
}
}
