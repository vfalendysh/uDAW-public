#pragma once

#include "Engine.h"
#include "Identity.h"
#include <atomic>
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class Helix13 : public ParameterEffect
{
public:
    static constexpr auto identifier = helix13::instrumentId;
    static constexpr auto name = helix13::productName;

    Helix13();
    static juce::PluginDescription description();
    const juce::String getName() const override { return tr(name); }
    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 10.0; }
    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorEditor* createEditor() override;

    static juce::String parameterName(int index);
    static juce::String parameterText(int index, float normalized);
    float value(int index) const;
    // Capture all visible parameter values with a single audition lock.
    helix13::Params displayParameters() const;
    int displayStep() const { return display.load(std::memory_order_relaxed); }

    void setValue(int index, float normalized);
    void resetToDefaults();

private:
    helix13::Engine engine;
    std::array<juce::AudioParameterFloat*, helix13::Count> controls {};
    EffectPresetAudition<helix13::Count> audition;
    std::atomic<int> display {0};
    bool prepared = false;
    bool playing = false;
};
}
