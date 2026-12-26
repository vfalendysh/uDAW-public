#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class OpticalLevel : public ParameterEffect
{
public:
    OpticalLevel();
    const juce::String getName() const override { return "Optical Level"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 0; }
    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

private:
    void render(juce::AudioBuffer<float>&, bool bypass);
    void drawMeter(const PluginGraph::Plot&) const;

    juce::AudioParameterFloat *threshold, *ratio, *attack, *recovery, *mix, *output;
    // Append memory controls after the original six host parameter IDs.
    static constexpr int quickCount = 6, controlCount = 9;
    static constexpr std::array memoryDefaults {65.f, 320.f, 6.f};
    juce::AudioParameterFloat *memoryAmount, *memoryCharge, *recoveryMultiplier;
    class MemoryPanel;
    EffectPresetAudition<controlCount> audition;
    juce::SmoothedValue<float> blend, level, contribution;
    double rate = 48000;
    float fast = 0, slow = 0;
    bool firstBlock = true;

    struct Reading { float reduction, memory; };
    static_assert(std::atomic<Reading>::is_always_lock_free);
    std::array<std::atomic<Reading>, 240> trace {};
    std::atomic<size_t> next {0};
    int interval = 800, remaining = 0;
};
}
