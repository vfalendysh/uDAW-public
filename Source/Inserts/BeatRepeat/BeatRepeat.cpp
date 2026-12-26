#include "BeatRepeat.h"

namespace studio
{
BeatRepeat::BeatRepeat()
{
    mode = options("mode", "Trigger mode", {"Hold", "Once"}, 1);
    division = options("division", "Grid",
        {"Quarter note", "Dotted eighth", "Eighth note", "Dotted sixteenth", "Sixteenth note",
         "Dotted thirty-second", "Thirty-second note", "Sixty-fourth note"}, 2);
    trigger = options("trigger", "Trigger", {"Ready", "Fire"});
    tighten = amount("tighten", "Tighten", 0, 100, 1, 100, "%");
    decay = amount("decay", "Decay", 0, 100, 1, 12, "%");
    fade = amount("fade", "Crossfade", 0, 40, 1, 3, "ms");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
}

void BeatRepeat::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.beat-repeat", "Beat Repeat", 650);
}

bool BeatRepeat::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
           layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BeatRepeat::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    engine.prepare(rate);
    reset();
}

void BeatRepeat::reset()
{
    engine.discard();
    expectedSample.reset();
    beat = 0;
    gate.reset(*trigger);
    active.store(-1, std::memory_order_relaxed);
}

void BeatRepeat::processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    reset();
}

double BeatRepeat::syncClock(int samples)
{
    double bpm = 120;
    std::optional<int64_t> start;
    std::optional<double> anchor;
    bool wrapped = false;
    if (const auto* playhead = getPlayHead())
        if (const auto position = playhead->getPosition())
        {
            if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0)
                bpm = std::clamp(*tempo, 25., 400.);
            if (position->getIsPlaying())
            {
                if (const auto at = position->getTimeInSamples()) start = *at;
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) anchor = *ppq;
                if (const auto loop = position->getLoopPoints(); position->getIsLooping() && loop && anchor)
                    wrapped = std::abs(beat - loop->ppqEnd) < .02 && std::abs(*anchor - loop->ppqStart) < .02;
            }
        }

    const auto advance = bpm / (60. * rate);
    if (!anchor && start && !expectedSample) anchor = *start * advance;
    const bool jump = (start && expectedSample && *start != *expectedSample) ||
                      (anchor && std::abs(*anchor - beat) > .06);
    if (jump)
    {
        if (wrapped) engine.rebase(*anchor - beat);
        else
        {
            engine.discard();
            if (!anchor && start) anchor = *start * advance;
        }
    }
    if (anchor) beat = *anchor;
    if (start) expectedSample = *start + samples;
    else expectedSample.reset();
    return advance;
}

repeat::Settings BeatRepeat::settings(EffectControlValues values) const
{
    constexpr std::array lengths {1., .75, .5, .375, .25, .1875, .125, .0625};
    return {values.get(mode) == 1, lengths[static_cast<size_t>(values.get(division))],
            values.get(tighten) * .01, values.get(fade) * .001,
            values.get(decay) * .01f, values.get(mix) * .01f};
}

void BeatRepeat::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (audio.getNumSamples() == 0) return;
    const auto advance = syncClock(audio.getNumSamples());
    const auto [fire, held] = gate.read(*trigger);
    engine.process(audio, settings(audition.playback(*this)), beat, advance, fire, held);
    beat += advance * audio.getNumSamples();
    active.store(engine.activeHit(), std::memory_order_relaxed);
}
}
