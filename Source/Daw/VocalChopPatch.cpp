#include "VocalChopPatch.h"
#include "Session.h"
#include "../Inserts/VowelKeys/VowelEngine.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace studio
{
namespace
{
constexpr int rate = 48000, root = 45; // A2
constexpr std::array intervals {0, 3, 7, 12};

struct Chop
{
    const char* name;
    int vowel, holdMs, attackMs, releaseMs;
    float breath, pan;
};

constexpr std::array<Chop, 3> chops {{
    {"Ah", 0, 270,  8,  85, 4, -.55f},
    {"Eh", 1, 235,  5,  70, 7,  0.f},
    {"Oo", 4, 300, 19, 100, 6,  .55f}
}};

juce::AudioBuffer<float> sing(const Chop& chop, int note)
{
    const auto sound = vowel::withDefaultFormantControls({
        static_cast<float>(chop.vowel), 0, chop.breath, 65, 1, 0, 0, 0,
        static_cast<float>(chop.attackMs), 85, 86, static_cast<float>(chop.releaseMs),
        0, 5, 70, -3
    });
    vowel::Engine engine;
    engine.prepare(rate);
    juce::MidiBuffer notes;
    notes.addEvent(juce::MidiMessage::noteOn(1, note, .9f), 0);
    notes.addEvent(juce::MidiMessage::noteOff(1, note), chop.holdMs * rate / 1000);
    juce::AudioBuffer<float> recording(1, (chop.holdMs + chop.releaseMs + 5) * rate / 1000);
    engine.render(recording, notes, sound);
    return recording;
}

std::shared_ptr<const AudioSource> pitched(const Chop& chop, const juce::AudioBuffer<float>& original, int shift)
{
    auto source = std::make_shared<AudioSource>();
    source->name = "Vowel Steps " + juce::String(chop.name) + " " +
                   juce::MidiMessage::getMidiNoteName(root + shift, true, true, 4);
    source->rate = rate;
    const auto frames = original.getNumSamples();
    source->samples.setSize(1, frames);
    if (shift == 0) source->samples.copyFrom(0, 0, original, 0, 0, frames);
    else
    {
        // Same compensated formant mapping as Voice Changer. Bake the variants
        // at load time so the regular pad player runs at unity speed.
        signalsmith::stretch::SignalsmithStretch<float> stretch(0);
        constexpr int window = 3072;
        stretch.configure(1, window, window / 4);
        stretch.setTransposeSemitones(static_cast<float>(shift));
        stretch.setFormantSemitones(0.f, true);
        stretch.setFormantBase(static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(root + shift) / rate));
        if (!stretch.exact(original.getArrayOfReadPointers(), frames, source->samples.getArrayOfWritePointers(), frames))
            source->samples = sing(chop, root + shift);
    }
    constexpr int edge = rate / 500;
    source->samples.applyGainRamp(0, 0, edge, 0.f, 1.f);
    source->samples.applyGainRamp(0, frames - edge, edge, 1.f, 0.f);
    const auto peak = source->samples.getMagnitude(0, 0, frames);
    if (peak > .00001f) source->samples.applyGain(.42f / peak);
    Session::buildPeaks(*source);
    return source;
}

std::shared_ptr<const SamplerPadBank> buildBank()
{
    auto bank = std::make_shared<SamplerPadBank>();
    for (size_t row = 0; row < chops.size(); ++row)
    {
        const auto& chop = chops[row];
        const auto original = sing(chop, root);
        for (size_t col = 0; col < intervals.size(); ++col)
        {
            auto& pad = bank->pads[row * intervals.size() + col];
            const auto sample = pitched(chop, original, intervals[col]);
            pad.media = SamplerMedia{sample, 0, sample->duration()};
            pad.pan = chop.pan;
            pad.choke = static_cast<int>(row + 1);
        }
    }
    return bank;
}
}

Track buildVocalChopPatch()
{
    // Only the immutable pad bank is shared. Each patch gets a fresh track identity.
    static const auto bank = buildBank();
    Track result;
    result.isMidi = true;
    result.name = "Vowel Steps";
    result.badge = TrackBadge::sample;
    result.sampleInstrument.emplace().padBank = bank;
    return result;
}
}
