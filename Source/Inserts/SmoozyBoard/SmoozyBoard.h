#pragma once

#include "BoardEngine.h"
#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class SmoozyBoard : public SpatialEffect
{
public:
    SmoozyBoard();
    const juce::String getName() const override { return "Smoozy Board"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return 23.; }
    juce::AudioProcessorEditor* createEditor() override;
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

private:
    class Editor;
    juce::RangedAudioParameter& control(smoozy::Control id) const;
    smoozy::Sound denormalized(smoozy::Sound values) const;
    smoozy::Sound normalized(smoozy::Sound values) const;
    EffectPresetAudition<smoozy::controlCount> audition;
    smoozy::BoardEngine engine;
    std::array<std::atomic<float>, 2> meter {};
    bool prepared = false, bypassed = false;
};
}
