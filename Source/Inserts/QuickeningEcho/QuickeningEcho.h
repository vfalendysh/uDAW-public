#pragma once

#include "EchoEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class QuickeningEcho : public ParameterEffect
{
public:
    QuickeningEcho();
    const juce::String getName() const override { return "Quickening Echo"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return quickening::EchoEngine::tailSeconds; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    quickening::Pattern pattern(EffectControlValues, double bpm) const;
    double hostTempo(int samples);

    juce::AudioParameterChoice* division;
    juce::AudioParameterFloat *time, *ratio, *step, *feedback, *mix;
    EffectPresetAudition<6> audition;
    quickening::EchoEngine engine;
    std::optional<int64_t> expectedSample;
    std::atomic<float> displayBpm {120};
};
}
