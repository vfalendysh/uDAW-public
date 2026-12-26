#pragma once

#include "TempoMap.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
// A VST3 playhead reports one PPQ and BPM per process call. Re-anchor it
// at note onsets inside a tempo ramp so the sequencer sees the same grid
// cell as the project, independently of the device block size.
inline void processTempoSyncedNotes(juce::AudioProcessor& instrument, juce::AudioBuffer<float>& audio,
                                   juce::MidiBuffer& input, juce::MidiBuffer& scratch,
                                   juce::AudioPlayHead::PositionInfo& position, const TempoMap& timing,
                                   int64_t sample, double rate)
{
    const auto initial = position;
    const juce::ScopeGuard restore {[&] { position = initial; }};
    const auto frames = audio.getNumSamples();
    int start = 0;
    auto next = input.begin();
    const auto renderTo = [&](int end) {
        scratch.clear();
        while (next != input.end() && (*next).samplePosition < end)
        {
            const auto event = *next++;
            if (event.samplePosition >= start)
                scratch.addEvent(event.data, event.numBytes, event.samplePosition - start);
        }
        if (start > 0)
        {
            const auto time = (sample + start) / rate;
            position.setTimeInSamples(sample + start);
            position.setTimeInSeconds(time);
            const auto bpm = timing.bpmAtTime(time);
            position.setBpm(bpm);
            // The session schedules events in half-sample bins. Project the
            // precise centre back to the slice start using its local BPM.
            position.setPpqPosition(timing.quarterAtTime((sample + start + .5) / rate) - .5 * bpm / (60. * rate));
        }
        juce::AudioBuffer<float> part(audio.getArrayOfWritePointers(), audio.getNumChannels(), start, end - start);
        instrument.processBlock(part, scratch);
        start = end;
    };
    for (const auto event : input)
    {
        const auto offset = event.samplePosition;
        if (offset <= start || offset >= frames || event.numBytes != 3 ||
            (event.data[0] & 0xf0) != 0x90 || event.data[2] == 0) continue;
        renderTo(offset);
    }
    if (start == 0)
        return instrument.processBlock(audio, input);
    renderTo(frames);
    input.clear();
}
}
