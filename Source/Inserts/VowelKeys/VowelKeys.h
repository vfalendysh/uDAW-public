#pragma once

#include "VowelEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio::vowel
{
class VowelKeys : public ParameterEffect
{
public:
    VowelKeys();
    const juce::String getName() const override { return "Vowel Keys"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 4.; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    int getNumPrograms() override { return static_cast<int>(catalog.size()); }
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    juce::AudioProcessorEditor* createEditor() override;
    int sounding() const { return engine.sounding(); }

private:
    class Editor;
    Patch normalized(size_t index) const;
    std::array<juce::AudioParameterFloat*, count> knobs {};
    Engine engine;
    juce::MidiKeyboardState keyboard;
    EffectPresetAudition<count> audition;
    PresetLibraryScanner scanner;
    juce::File lastPatch;
};
}
