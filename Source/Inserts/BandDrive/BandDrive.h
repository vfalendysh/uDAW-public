#pragma once

#include "DriveEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class BandDrive : public ParameterEffect
{
public:
    BandDrive();
    const juce::String getName() const override { return "Band Drive"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .07; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

private:
    static constexpr size_t size = 20;
    using Draft = PluginParameterDraft<std::array<float, size>>;
    class Panel;
    void render(juce::AudioBuffer<float>&, bool);

    DriveEngine engine;
    EffectPresetAudition<size> audition;
    juce::AudioParameterChoice* count;
    std::array<juce::AudioParameterFloat*, 6> drive;
    std::array<juce::AudioParameterChoice*, 6> circuit;
    std::array<juce::AudioParameterFloat*, 5> splits;
    juce::AudioParameterFloat *mix, *output;
};
}
