#pragma once

#include "TapeTransport.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/TriggerPad.h"

namespace studio
{
class TapeGesture : public ParameterEffect
{
public:
    TapeGesture();
    const juce::String getName() const override { return "Tape Gesture"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return tape::TapeTransport::tailSeconds; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    double readClock(int samples);
    tape::Motion motion(EffectControlValues, double bpm) const;

    juce::AudioParameterChoice *gesture, *division, *trigger;
    juce::AudioParameterFloat *time, *speed, *fade, *mix;
    EffectPresetAudition<7> audition;
    tape::TapeTransport transport;
    double rate = 48000;
    std::optional<int64_t> expectedSample;
    std::optional<double> expectedBeat;
    MomentaryTrigger gate;
    std::atomic<float> progress {-1}, displayBpm {120};
};
}
