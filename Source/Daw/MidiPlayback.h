#pragma once

#include "Session.h"
#include "MidiMelody.h"

namespace studio
{
struct MidiPlaybackNote
{
    MidiProcessorNote voice;
    double on = 0, off = 0;
};

template <class Visit>
void visitMidiNotes(const Track& track, const MidiClip& clip, TempoMap timing, const MidiNote& note,
                    double on, double off, double boundary, Visit&& visit)
{
    MidiProcessorNote voice{note.channel, transposedMidiKey(clip, track, timing, on, note.key), note.velocity};
    if (!note.processed && juce::isPositiveAndBelow(voice.key, 128) && !track.midiProcessors.slots.empty())
    {
        const auto seconds = timing.midiTimeAtQuarter(on);
        const MidiProcessorTime time{seconds, on, {}, &timing};
        if (const auto* generator = melody::active(track.midiProcessors))
        {
            for (const auto& step : melody::generate(track.midiProcessors, *generator, time, voice))
            {
                const auto start = seconds + step.voice.delay;
                const auto at = timing.midiQuarterAtTime(start);
                if (at < boundary)
                    visit(MidiPlaybackNote{step.voice, at, std::min(boundary, timing.midiQuarterAtTime(start + step.lengthSeconds))});
            }
            return;
        }
        voice = processMidiNote(track.midiProcessors, time, voice);
        if (voice.delay > 0)
        {
            on = std::min(boundary, timing.midiQuarterAtTime(seconds + voice.delay));
            off = std::min(boundary, timing.midiQuarterAtTime(timing.midiTimeAtQuarter(off) + voice.delay));
        }
    }
    visit(MidiPlaybackNote{voice, on, off});
}
}
