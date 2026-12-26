#pragma once

#include "AlignmentMeter.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class PhaseAlign : public ParameterEffect
{
public:
    PhaseAlign();
    const juce::String getName() const override { return "Phase Align"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return AlignmentMeter::radius / rate; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    AlignmentMeter::Result measure(int samples) const { return meter.measure(samples); }

private:
    using Stereo = std::array<float, 2>;
    struct Correction
    {
        int offset = 0, polarity = 0;
        bool operator==(const Correction&) const = default;
    };

    void process(juce::AudioBuffer<float>&, bool bypassed);
    Stereo read(Correction) const;

    juce::AudioParameterChoice *mode, *polarity;
    juce::AudioParameterFloat *offset, *range, *fade;
    EffectPresetAudition<5> audition;
    AlignmentMeter meter;
    std::array<Stereo, 2 * AlignmentMeter::radius + 1> history {};
    Correction current, previous;
    int head = 0, remaining = 0, transition = 1;
    bool fresh = true;
    double rate = 48000;
    std::optional<int64_t> nextSample;
};
}
