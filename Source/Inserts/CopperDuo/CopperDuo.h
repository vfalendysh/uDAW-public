#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include <juce_dsp/juce_dsp.h>
#include <mutex>
#include <optional>

namespace studio
{
class CopperDuo : public ParameterEffect
{
public:
    enum Control
    {
        waveA, octaveA, waveB, octaveB, detune, sync, glide,
        levelA, levelB, sub, noise, cutoff, resonance, drive, keyTrack,
        ampAttack, ampDecay, ampSustain, ampRelease, filterAttack, filterDecay, filterSustain, filterRelease,
        filterEnvelope, lfoRate, vibrato, filterMod, velocity, output, controlCount
    };

    CopperDuo();
    static constexpr auto name = "Copper Duo";
    const juce::String getName() const override { return name; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double sampleRate, int blockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override;
    void setStateInformation(const void*, int) override;
    juce::String saveSoundPreset(const juce::File&) const;
    juce::String loadSoundPreset(const juce::File&);
    juce::AudioProcessorEditor* createEditor() override;

private:
    class Editor;
    bool presetPanelOpen = false;
    SoundPresetBrowser::ViewState browserState;
    struct Ladder final : juce::dsp::LadderFilter<float>
    {
        float tick(float sample) { updateSmoothers(); return processSample(sample, 0); }
    };
    struct Note
    {
        int key = -1, channel = 0;
        uint64_t order = 0;
        float velocity = 0;
        bool down = false;
    };
    struct Channel
    {
        std::array<Note, 128> notes {};
        float bend = 0, modulation = 0;
        bool sustain = false;
    };

    void applyMidi(const juce::MidiMessage&, bool duo);
    bool applyMappedController(int cc, int value);
    void selectNotes(bool duo);
    void render(float* left, float* right, int begin, int end, const std::array<float, controlCount>& values);
    // The stored sound follows the project parameter order and excludes the controller preference.
    using Sound = std::array<float, controlCount + 2>;
    Sound captureSound() const;
    static juce::String writeSoundPreset(const juce::File&, const Sound&);
    void applySound(const Sound&);
    Sound factorySound(size_t index) const;
    void auditionSound(const Sound&);
    void finishAudition(bool use);
    static std::optional<Sound> readSoundPreset(const juce::File&);
    std::mutex auditionMutex;
    std::optional<Sound> audition;
    std::optional<Sound> renderAudition; // Audio-thread snapshot.

    std::array<juce::AudioParameterFloat*, controlCount> controls {};
    juce::AudioParameterChoice *mode, *slope, *encoderMode;
    std::array<Channel, 16> channels {};
    Note primary, secondary;
    uint64_t noteOrder = 0;
    juce::ADSR ampEnvelope, toneEnvelope;
    Ladder ladder;
    double rate = 48000, phaseA = 0, phaseB = 0, phaseSub = 0, phaseLfo = 0, pitchA = 0, pitchB = 0;
    juce::SmoothedValue<float> noteVelocity;
    float syncCorrection = 0;
    bool resetOscillatorB = false;
    bool gate = false, wasDuo = false;
    int filterTick = 0;
    uint32_t rng = 0xc012af17u;
    static constexpr size_t scopeSize = 128;
    std::array<std::atomic<float>, scopeSize> scope {};
    std::atomic<unsigned> scopeCursor {0};
    std::atomic<int> displayedNotes {-1};
    unsigned scopeDecimation = 0;
};
}
