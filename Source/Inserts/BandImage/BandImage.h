#pragma once

#include "../BandTools/Crossover.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class BandImage : public ParameterEffect
{
public:
    struct Level { float stereo = 0, side = 0; };

    BandImage();
    const juce::String getName() const override { return "Band Image"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return bandTools::Crossover::latency / rate; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    Level level(size_t band) const;

private:
    using Stereo = bandTools::Crossover::Stereo;
    struct Meter
    {
        double stereo = 0, side = 0;
        std::atomic<float> stereoRms {0}, sideRms {0};
        void push(Stereo);
        void publish(int frames);
    };

    void process(juce::AudioBuffer<float>&, bool bypassed);
    bandTools::Crossover::Cutoffs splits(EffectControlValues) const;

    std::array<juce::AudioParameterFloat*, 4> width;
    std::array<juce::AudioParameterFloat*, 3> cutoff;
    juce::AudioParameterChoice* listen;
    EffectPresetAudition<8> audition;
    bandTools::Crossover crossover;
    std::array<juce::SmoothedValue<float>, 4> sideGain;
    std::array<juce::SmoothedValue<float>, 5> routing;
    std::array<Meter, 4> meters;
    std::optional<int64_t> expected;
    double rate = 48000;
    int window = 4800, position = 0;
    bool fresh = true;
};
}
