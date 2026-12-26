#include "TapeGesture.h"

namespace studio
{
TapeGesture::TapeGesture()
{
    gesture = options("gesture", "Gesture", {"Stop", "Forward", "Reverse", "Scratch"});
    division = options("division", "Length", {"Free", "Sixteenth note", "Eighth note", "Quarter note", "Half note"}, 3);
    trigger = options("trigger", "Trigger", {"Ready", "Fire"});
    time = amount("time", "Free time", 80, 2000, 1, 500, "ms", .55f);
    speed = amount("speed", "Shuttle speed", 25, 200, 1, 100, "%");
    fade = amount("fade", "Crossfade", 2, 80, 1, 12, "ms");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
}

void TapeGesture::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.tape-gesture", "Tape Gesture", 649);
}

bool TapeGesture::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void TapeGesture::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    transport.prepare(rate);
    reset();
}

void TapeGesture::reset()
{
    transport.discard();
    expectedSample.reset();
    expectedBeat.reset();
    gate.reset(*trigger);
    progress.store(-1.f, std::memory_order_relaxed);
}

void TapeGesture::processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    reset();
}

double TapeGesture::readClock(int samples)
{
    auto bpm = 120.;
    std::optional<int64_t> start;
    std::optional<double> beat;
    bool wrapped = false;
    if (const auto* playhead = getPlayHead())
        if (const auto position = playhead->getPosition())
        {
            if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0)
                bpm = std::clamp(*tempo, 25., 400.);
            if (position->getIsPlaying())
            {
                if (const auto at = position->getTimeInSamples()) start = *at;
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) beat = *ppq;
                if (const auto loop = position->getLoopPoints(); position->getIsLooping() && loop && expectedBeat && beat)
                    wrapped = std::abs(*expectedBeat - loop->ppqEnd) < .02 &&
                              std::abs(*beat - loop->ppqStart) < .02;
            }
        }

    const auto jump = start && expectedSample ? *start != *expectedSample
                                             : beat && expectedBeat && std::abs(*beat - *expectedBeat) > .06;
    if (jump && !wrapped) transport.discard();
    if (start) expectedSample = *start + samples;
    else expectedSample.reset();
    if (beat) expectedBeat = *beat + samples * bpm / (60 * rate);
    else expectedBeat.reset();
    displayBpm.store(static_cast<float>(bpm), std::memory_order_relaxed);
    return bpm;
}

tape::Motion TapeGesture::motion(EffectControlValues values, double bpm) const
{
    constexpr std::array beats {0., .25, .5, 1., 2.};
    const auto length = beats[static_cast<size_t>(values.get(division))];
    const auto seconds = length == 0 ? values.get(time) * .001 : std::min(2.4, length * 60 / bpm);
    return {static_cast<tape::Gesture>(values.get(gesture)), seconds, values.get(speed) * .01, values.get(fade) * .001};
}

void TapeGesture::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumSamples() == 0) return;
    const auto values = audition.playback(*this);
    const auto bpm = readClock(audio.getNumSamples());
    // Read the real trigger even during preset audition. The host may
    // temporarily apply automation only for the duration of this block.
    const auto [fire, held] = gate.read(*trigger);
    transport.process(audio, motion(values, bpm), fire, held, values.get(mix) * .01f);
    progress.store(transport.progress(), std::memory_order_relaxed);
}
}
