#pragma once

#include "RepeatEngine.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/TriggerPad.h"

namespace studio
{
class BeatRepeat : public ParameterEffect
{
public:
    BeatRepeat();
    const juce::String getName() const override { return "Beat Repeat"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return repeat::RepeatEngine::tailSeconds; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    repeat::Settings settings(EffectControlValues) const;
    double syncClock(int samples);

    juce::AudioParameterChoice *mode, *division, *trigger;
    juce::AudioParameterFloat *tighten, *decay, *fade, *mix;
    EffectPresetAudition<7> audition;
    repeat::RepeatEngine engine;
    double rate = 48000, beat = 0;
    std::optional<int64_t> expectedSample;
    MomentaryTrigger gate;
    std::atomic<int> active {-1};
};
}
