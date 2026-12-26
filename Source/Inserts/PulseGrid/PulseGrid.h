#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include <bitset>
#include <optional>

namespace studio
{
class PulseGrid : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.pulse-grid";
    static constexpr auto name = "Pulse Grid";
    static constexpr int steps = 16, gateNote = 0;
    static constexpr std::array voices {"Kick", "Snare", "Clap", "Rim", "Low tom", "Mid tom", "High tom",
                                       "Cowbell", "Closed hat", "Open hat", "Cymbal"};
    static constexpr std::array notes {36, 38, 39, 37, 45, 47, 50, 56, 42, 46, 49};
    static constexpr size_t accentLane = voices.size(), lanes = voices.size() + 1;

    struct VoiceControls { juce::AudioParameterFloat *level, *tone, *decay; };

    PulseGrid();
    static juce::PluginDescription description();
    void fillInPluginDescription(juce::PluginDescription&) const override;
    const juce::String getName() const override;
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return 2.5; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorEditor* createEditor() override;

    bool step(int bank, size_t lane, int index) const;
    void setStep(int bank, size_t lane, int index, bool active);
    void clearPattern(int bank);
    void loadFactoryPattern(size_t index);
    void audition(size_t voice) { auditioned.fetch_or(1u << voice, std::memory_order_relaxed); }
    void setRunning(bool value) { running.store(value, std::memory_order_relaxed); }
    bool isRunning() const { return running.load(std::memory_order_relaxed); }
    int playingStep() const { return position.load(std::memory_order_relaxed); }
    const VoiceControls& controls(size_t index) const { return controlsByVoice[index]; }
    juce::AudioParameterFloat *tempo, *swing, *trim;
    juce::AudioParameterChoice* patternOrder;

private:
    using Channels = std::bitset<16>;
    struct Voice
    {
        float envelope = 0, damping = 0, fade = 0, velocity = 0, low = 0, phase = 0, second = 0;
        float frequency = 0, length = 0, tone = 0, elapsed = 0;
        Channels owners;
        bool choking = false;
    };

    void noteOn(int, float, int channel);
    void trigger(size_t, float, Channels);
    float renderVoice(size_t, float);
    float noise();
    void patternChanged() { updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true)); }

    std::array<std::array<std::atomic<uint16_t>, lanes>, 2> pattern {};
    std::array<VoiceControls, voices.size()> controlsByVoice;
    std::array<Voice, voices.size()> active {};
    std::atomic<unsigned> auditioned {0};
    std::atomic<bool> running {false};
    std::atomic<int> position {-1};
    std::array<unsigned, 16> gatesByChannel {};
    unsigned heldGates = 0;
    uint32_t random = 0x1ab834f3;
    std::optional<int64_t> lastStep;
    bool wasTransportPlaying = false, wasAuditioning = false;
    double rate = 48000, previewQuarter = 0;
    float outputLevel = 0;
};
}
