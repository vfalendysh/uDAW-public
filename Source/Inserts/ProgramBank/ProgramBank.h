#pragma once

#include "BankVoices.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class ProgramBank final : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.program-bank";
    static constexpr auto name = "Program Bank";
    static juce::PluginDescription description();
    ProgramBank();
    const juce::String getName() const override { return tr(name); }
    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
    bool acceptsMidi() const override { return true; }
    int getNumPrograms() override { return static_cast<int>(programBank::programs.size()); }
    int getCurrentProgram() override;
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    double getTailLengthSeconds() const override { return 3.0; }
    void prepareToPlay(double sampleRate, int) override { engine.prepare(sampleRate); }
    void reset() override { engine.reset(); }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    programBank::Voices engine;
    juce::AudioParameterFloat *program, *brightness, *attack, *release, *width, *output;
    EffectPresetAudition<6> audition;
};
}
