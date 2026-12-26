#pragma once

#include "CarrierEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class CarrierVoice : public ParameterEffect
{
public:
    CarrierVoice();
    const juce::String getName() const override { return "Carrier Voice"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .035; }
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

    CarrierEngine engine;
    EffectPresetAudition<9> audition;
    juce::AudioParameterFloat *pitch, *drive, *attack, *release, *shift, *tilt, *mix, *output;
    juce::AudioParameterChoice *source;
};
}
