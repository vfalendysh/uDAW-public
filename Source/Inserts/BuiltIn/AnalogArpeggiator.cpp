#include "AnalogSynth.h"

void AnalogSynth::scheduleArp(const SynthSettings& patch, const juce::MidiBuffer& events, int count,
                              double start, double framesPerBeat)
{
    const auto width = framesPerBeat * SynthSettings::divisionBeats[static_cast<size_t>(patch.arpRate - 1)];
    const auto release = [this](ArpPitch& pitch, size_t channel, bool immediate = false) {
        pitch.down.reset(channel);
        if ((immediate || !arpSustain[channel]) && pitch.velocity[channel] != 0)
        {
            pitch.velocity[channel] = 0;
            --heldCount;
        }
    };
    auto event = events.begin();
    for (int i = 0; i < count; ++i)
    {
        while (event != events.end() && (*event).samplePosition <= i)
        {
            const auto message = (*event).getMessage();
            ++event;
            if (message.getChannel() == 0) continue;
            const auto ch = static_cast<size_t>(message.getChannel() - 1);
            if (message.isNoteOn())
            {
                auto& pitch = held[static_cast<size_t>(message.getNoteNumber())];
                if (pitch.velocity[ch] == 0) ++heldCount;
                pitch.velocity[ch] = message.getVelocity();
                pitch.down.set(ch);
            }
            else if (message.isNoteOff())
                release(held[static_cast<size_t>(message.getNoteNumber())], ch);
            else if (message.isSustainPedalOn() || message.isSustainPedalOff() || message.isControllerOfType(121))
            {
                arpSustain[ch] = message.isSustainPedalOn();
                if (!arpSustain[ch])
                    for (auto& pitch : held)
                        if (!pitch.down.test(ch)) release(pitch, ch);
                if (message.isControllerOfType(121)) arpEvents.addEvent(message, i);
            }
            else
            {
                if (message.isAllNotesOff() || message.isAllSoundOff())
                    for (auto& pitch : held)
                        release(pitch, ch, message.isAllSoundOff());
                arpEvents.addEvent(message, i);
            }
        }
        const auto phase = (start + i) / width;
        const auto step = static_cast<int64_t>(std::floor(phase + 1.0e-9));
        if (activeKey >= 0 && (step != renderedStep || phase >= renderedStep + 0.60))
        {
            arpEvents.addEvent(juce::MidiMessage::noteOff(activeChannel, activeKey), i);
            activeKey = -1;
        }
        if (step == renderedStep) continue;
        renderedStep = step;
        if (heldCount == 0) continue;
        auto rank = static_cast<int>((step % heldCount + heldCount) % heldCount);
        for (size_t key = 0; key < held.size() && rank >= 0; ++key)
            for (size_t ch = 0; ch < held[key].velocity.size(); ++ch)
                if (const auto velocity = held[key].velocity[ch]; velocity != 0 && rank-- == 0)
                {
                    activeKey = static_cast<int>(key);
                    activeChannel = static_cast<int>(ch) + 1;
                    arpEvents.addEvent(juce::MidiMessage::noteOn(activeChannel, activeKey, velocity), i);
                    break;
                }
    }
}
