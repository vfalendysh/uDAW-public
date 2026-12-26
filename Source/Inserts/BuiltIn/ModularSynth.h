#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include <bitset>

namespace studio
{
class ModularSynth final : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.modular-mono";
    static constexpr auto name = "Modular Mono";
    static constexpr int stepCount = 32;
    static constexpr std::array sources {"LFO triangle", "LFO square", "Envelope", "Accent", "Sample and hold"};
    static constexpr std::array destinations {"Pitch", "Pulse width", "Filter cutoff", "VCA level"};

    struct Step
    {
        int note = 36;
        bool enabled = false, accent = false, glide = false;
        bool operator==(const Step&) const = default;
    };

    ModularSynth();
    static juce::PluginDescription description();
    void fillInPluginDescription(juce::PluginDescription&) const override;
    const juce::String getName() const override;
    bool acceptsMidi() const override { return true; }
    double getTailLengthSeconds() const override;
    void prepareToPlay(double sampleRate, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorEditor* createEditor() override;

    Step step(int index) const;
    void setStep(int index, Step);
    int connection(int destination) const;
    void connect(int destination, int source);
    bool isRunning() const { return run.load(std::memory_order_relaxed); }
    bool followsTransport() const { return synced.load(std::memory_order_relaxed); }
    void setRunning(bool active) { run.store(active, std::memory_order_relaxed); }
    void restart() { restartRequested.store(true, std::memory_order_relaxed); }
    void audition(int note) { auditionNote.store(note, std::memory_order_relaxed); }
    int playingStep() const { return currentStep.load(std::memory_order_relaxed); }
    float level() const { return signalLevel.load(std::memory_order_relaxed); }
    int length() const { return patternLength->get(); }

private:
    enum class EnvelopeStage { idle, attack, decay, sustain };
    static uint32_t pack(Step);
    static Step unpack(uint32_t);
    void receive(const juce::MidiMessage&);
    float noiseSample();
    static float edge(double phase, double increment);
    float filter(float signal, float coefficient, float feedback, bool highPass);
    float tickEnvelope(bool gate, float attackIncrement, float decayCoefficient, bool sustain);

    std::array<std::atomic<uint32_t>, stepCount> steps {};
    std::array<std::atomic<int>, destinations.size()> patch;
    std::atomic<bool> run {false}, restartRequested {false}, synced {false};
    std::atomic<int> auditionNote {-1}, currentStep {-1};
    std::atomic<float> signalLevel {0};

    juce::AudioParameterChoice *wave, *filterMode, *clock, *division;
    juce::AudioParameterInt* patternLength;
    juce::AudioParameterBool* sustain;
    juce::AudioParameterFloat *tune, *pulseWidth, *noise, *cutoff, *resonance, *envelopeAmount, *attack,
                              *decay, *glide, *lfoRate, *volume, *tempo, *gateLength, *modulationDepth;

    std::array<std::bitset<128>, 16> midiGates;
    std::array<float, 4> filterState {};
    uint32_t random = 0x571d2c7bu;
    int heldCount = 0, controlTick = 0, lastNote = -1;
    double rate = 48000, oscillatorPhase = 0, lfoPhase = 0, sequencePosition = 0;
    double pitch = 36;
    float envelope = 0, heldRandom = 0, coefficient = 0;
    float smoothedCutoff = 1000, smoothedFeedback = 0, smoothedLevel = 0;
    EnvelopeStage envelopeStage = EnvelopeStage::idle;
    bool previousGate = false, wasTransportPlaying = false;
};
}
