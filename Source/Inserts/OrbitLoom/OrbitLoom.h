#pragma once
#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"
namespace studio
{
class OrbitLoom : public SpatialEffect
{
  public:
    enum Control
    {
        rateControl,
        depth,
        centre,
        feedback,
        spread,
        mix,
        output,
        controlCount
    };
    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;
    OrbitLoom();
    Sound normalized(Sound v) const
    {
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = control(static_cast<int>(i)).convertTo0to1(v[i]);
        return v;
    }
    Audition &presetAudition() { return audition; }
    const juce::String getName() const override { return "Orbit Loom"; }
    void fillInPluginDescription(juce::PluginDescription &) const override;
    // At the sweep minimum and maximum feedback, the slow loop pole needs about 4.1 s to decay by 80 dB.
    double getTailLengthSeconds() const override { return 5.0; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    void processBlockBypassed(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    juce::AudioProcessorEditor *createEditor() override;
    juce::RangedAudioParameter &control(int i) const
    {
        return static_cast<juce::RangedAudioParameter &>(*getParameters()[i]);
    }
    float currentPhase() const { return visualPhase.load(std::memory_order_relaxed); }

  private:
    std::atomic<float> visualPhase{0.f};
    Audition audition;
    std::array<std::array<float, 6>, 2> memory{};
    std::array<float, 2> previous{};
    std::array<juce::SmoothedValue<float>, controlCount> values;
    float sampleRate = 48000.f;
    double phase = 0.0;
    bool fresh = true;
};
} // namespace studio
