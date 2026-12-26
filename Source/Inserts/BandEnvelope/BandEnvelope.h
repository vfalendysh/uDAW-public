#pragma once

#include "../BandTools/Crossover.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class BandEnvelope : public ParameterEffect
{
public:
    BandEnvelope();
    const juce::String getName() const override { return "Band Envelope"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 2.0 * Split::latency / rate; }
    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    static constexpr int count = 4;
    static constexpr size_t controls = count * 8 + count - 1;
    using Split = bandTools::Crossover;
    using Draft = PluginParameterDraft<std::array<float, controls>>;
    class Panel;

    struct Band
    {
        juce::AudioParameterFloat *attack, *sustain, *sensitivity, *threshold, *time, *recovery, *output;
        juce::AudioParameterBool* solo;
        juce::SmoothedValue<float> front, body, response, floor, trim, listen;
        float fast = 0, slow = 0, rise = 0, release = 0, peak = 0;
        std::atomic<float> meter {0};

        void prepare(double sampleRate);
        void reset();
        void configure(EffectControlValues, double sampleRate, bool audible, bool immediate);
        float gain(float input, float attackSpeed);
    };

    void render(juce::AudioBuffer<float>&, bool bypass);

    std::array<Band, count> bands;
    std::array<juce::AudioParameterFloat*, count - 1> splits;
    EffectPresetAudition<controls> audition;
    Split crossover;
    double rate = 48000;
    float quick = 0, decay = 0;
    bool starting = true;
};
}
