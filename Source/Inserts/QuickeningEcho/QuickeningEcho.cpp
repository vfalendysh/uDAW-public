#include "QuickeningEcho.h"

namespace studio
{
QuickeningEcho::QuickeningEcho()
{
    division = options("division", "First interval",
        {"Free", "Sixteenth note", "Eighth note", "Dotted eighth", "Quarter note"}, 2);
    time = amount("time", "Free time", 50, 1000, 1, 250, "ms", .55f);
    ratio = amount("ratio", "Time ratio", 50, 95, 1, 75, "%");
    step = amount("step", "Pitch step", -6, 6, 1, 2, "st");
    feedback = amount("feedback", "Feedback", 0, 90, 1, 65, "%");
    mix = amount("mix", "Mix", 0, 100, 1, 42, "%");
}

void QuickeningEcho::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.quickening-echo", "Quickening Echo", 640);
}

bool QuickeningEcho::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return input == juce::AudioChannelSet::stereo() && input == layout.getMainOutputChannelSet();
}

void QuickeningEcho::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    expectedSample.reset();
}

void QuickeningEcho::reset()
{
    engine.reset();
    expectedSample.reset();
}

void QuickeningEcho::processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    reset();
}

double QuickeningEcho::hostTempo(int samples)
{
    auto bpm = 120.0;
    std::optional<int64_t> start;
    if (const auto* playhead = getPlayHead())
        if (const auto position = playhead->getPosition())
        {
            if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0)
                bpm = std::clamp(*tempo, 25.0, 400.0);
            if (position->getIsPlaying())
                if (const auto sample = position->getTimeInSamples()) start = *sample;
        }

    if (start && expectedSample && *start != *expectedSample) engine.reset();
    if (start) expectedSample = *start + samples;
    else expectedSample.reset();
    displayBpm.store(static_cast<float>(bpm), std::memory_order_relaxed);
    return bpm;
}

quickening::Pattern QuickeningEcho::pattern(EffectControlValues values, double bpm) const
{
    constexpr std::array beats {0., .25, .5, .75, 1.};
    const auto length = beats[static_cast<size_t>(values.get(division))];
    const auto seconds = length == 0 ? values.get(time) * .001 : length * 60 / bpm;
    return {seconds, values.get(ratio) * .01f, values.get(step)};
}

void QuickeningEcho::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const auto values = audition.playback(*this);
    engine.process(audio, pattern(values, hostTempo(audio.getNumSamples())),
                   values.get(feedback) * .01f, values.get(mix) * .01f);
}
}
