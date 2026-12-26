#pragma once

#include "MotionEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class MotionFilter : public ParameterEffect
{
public:
    MotionFilter();
    const juce::String getName() const override { return "Motion Filter"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .5; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

private:
    bool canAddBus(bool input) const override { return input && getBusCount(true) == 1; }
    bool canApplyBusCountChange(bool, bool, BusProperties&) override;
    void render(juce::AudioBuffer<float>&, bool);

    MotionEngine engine;
    EffectPresetAudition<10> audition;
    juce::AudioParameterFloat *sweep, *depth, *resonance, *sensitivity, *attack, *release, *tempo, *mix;
    juce::AudioParameterChoice *source, *cycle;
};
}
