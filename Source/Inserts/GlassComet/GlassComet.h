#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class GlassComet : public SpatialEffect
{
public:
    enum Control : size_t { time, fracture, feedback, crossing, drift, mix, output, controlCount };
    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;

    GlassComet();
    const juce::String getName() const override { return "Glass Comet"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    // Twenty-four feedback passes at 74% take at most 35.125 s, including the first echo.
    double getTailLengthSeconds() const override { return 36.0; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    juce::RangedAudioParameter& control(size_t id) const;
    Sound normalized(Sound values) const;
    Audition& presetAudition() { return audition; }
    std::array<float, 3> activity() const;
    static float ratio(size_t band, float spread);

private:
    float read(const std::vector<float>&, float distance) const;

    Audition audition;
    std::array<juce::SmoothedValue<float>, controlCount> smoothed;
    std::array<std::array<std::vector<float>, 2>, 3> history;
    std::array<float, 2> low {}, high {};
    std::array<float, 3> envelope {};
    std::array<std::atomic<float>, 3> meters {};
    size_t cursor = 0, historyReady = 0;
    float rate = 48000.f, lowPole = 0.f, highPole = 0.f, meterRelease = 0.f;
    double phase = 0.0;
    bool fresh = true, bypassed = false;
};
}
