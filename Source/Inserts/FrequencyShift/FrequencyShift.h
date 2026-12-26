#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class FrequencyShift : public ParameterEffect
{
public:
    FrequencyShift();
    const juce::String getName() const override { return "Frequency Shift"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 2.0 * getLatencySamples() / rate; }

    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    float offset(const EffectControlValues&) const;
    void render(juce::AudioBuffer<float>&, bool bypass);

    juce::AudioParameterFloat *shift, *fine, *mix;
    EffectPresetAudition<3> audition;
    juce::SmoothedValue<float> frequency, blend;
    bool firstBlock = true;

    double rate = 48000, phase = 0;
    int delay = 0, cursor = 0;
    std::vector<float> coefficients;
    std::array<std::vector<float>, 2> history;
};
}
