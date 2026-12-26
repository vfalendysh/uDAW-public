#pragma once

#include "DynamicsEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class BandDynamics : public ParameterEffect
{
public:
    BandDynamics();
    const juce::String getName() const override { return "Band Dynamics"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .07; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

private:
    static constexpr size_t size = 21;
    static constexpr std::array names {"Low", "Mid", "High"};
    using Draft = PluginParameterDraft<std::array<float, size>>;
    class Panel;
    void render(juce::AudioBuffer<float>&, bool);

    DynamicsEngine engine;
    EffectPresetAudition<size> audition;
    juce::AudioParameterFloat *low, *high, *floor, *limit, *mix, *output;
    std::array<std::array<juce::AudioParameterFloat*, 5>, 3> controls;
};
}
