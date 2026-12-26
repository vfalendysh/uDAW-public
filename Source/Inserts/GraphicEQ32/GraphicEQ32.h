#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class GraphicEQ32 : public ParameterEffect
{
public:
    static constexpr std::array frequencies {16.f, 20.f, 25.f, 31.5f, 40.f, 50.f, 63.f, 80.f,
        100.f, 125.f, 160.f, 200.f, 250.f, 315.f, 400.f, 500.f, 630.f, 800.f, 1000.f, 1250.f,
        1600.f, 2000.f, 2500.f, 3150.f, 4000.f, 5000.f, 6300.f, 8000.f, 10000.f, 12500.f, 16000.f, 20000.f};
    static constexpr size_t bandCount = frequencies.size(), controlCount = bandCount + 1;
    static constexpr float bandLimit = 12.f, outputLimit = 24.f;
    static constexpr double inverseQ = .231563330169256; // One-third octave at the analog prototype.
    static constexpr double frequencyLimit = .499; // Keep the transform finite at Nyquist.
    static constexpr auto outputID = "output-gain";
    using Audition = EffectPresetAudition<controlCount>;

    GraphicEQ32();
    const juce::String getName() const override { return "Graphic EQ 32"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 2.; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    static juce::String bandID(size_t);
    static juce::String bandTitle(size_t);
    static juce::String gainText(double);
    static double warpedFrequency(double hz, double rate);
    static double halfGain(double db);
    double processingRate() const { return displayRate.load(std::memory_order_relaxed); }

private:
    struct Section
    {
        struct Integrators { double first = 0, second = 0; };
        double process(double input, Integrators&) const;
        void configure(double halfGain);
        void apply(juce::AudioBuffer<float>&, float gainDb, bool fresh);

        juce::SmoothedValue<double> gain;
        std::array<Integrators, 2> history {};
        double frequency = 0, a1 = 0, a2 = 0, mix = 0;
        float targetDb = 0;
    };

    std::array<juce::AudioParameterFloat*, bandCount> gains {};
    juce::AudioParameterFloat* output = nullptr;
    Audition audition;
    std::array<Section, bandCount> sections;
    juce::SmoothedValue<float> outputGain;
    std::atomic<double> displayRate {48000.};
    float targetOutputDb = 0;
    bool fresh = true;
};
}
