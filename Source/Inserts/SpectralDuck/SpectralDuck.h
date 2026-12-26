#pragma once

#include "SpectralEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class SpectralDuck : public ParameterEffect
{
public:
    SpectralDuck();
    const juce::String getName() const override { return "Spectral Duck"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return 0; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double, int) override;
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

private:
    bool canAddBus(bool input) const override { return input && getBusCount(true) == 1; }
    bool canApplyBusCountChange(bool, bool, BusProperties&) override;
    void render(juce::AudioBuffer<float>&, bool);

    SpectralEngine engine;
    EffectPresetAudition<8> audition;
    juce::AudioParameterFloat *threshold, *depth, *attack, *release, *low, *high, *spread, *mix;
};
}
