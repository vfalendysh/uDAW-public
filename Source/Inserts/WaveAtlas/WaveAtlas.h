#pragma once

#include "AtlasEngine.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class WaveAtlas : public ParameterEffect
{
public:
    using Patch = atlas::Patch;
    static constexpr auto extension = ".udawwaveatlas";
    static constexpr auto library = "Presets/Wave Atlas";

    WaveAtlas();
    const juce::String getName() const override { return "Wave Atlas"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override;
    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    Patch factoryPatch(size_t index) const;
    static std::optional<Patch> readPatch(const juce::File&);
    static juce::String savePatch(const juce::File&, const Patch&);
    int currentStep() const { return engine.currentStep(); }

private:
    class Editor;
    juce::RangedAudioParameter& control(size_t i) const;

    atlas::Engine engine;
    EffectPresetAudition<atlas::total> audition;
    PresetLibraryScanner scanner;
    juce::File lastPatch;
    std::array<std::atomic<bool>, 128> keyboard {};
    std::array<bool, 128> previous {};
    bool bypassed = false;
};
}
