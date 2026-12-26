#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class PrismChoir : public SpatialEffect
{
public:
    enum Control : size_t { vowel, focus, drift, width, breath, bloom, sustain, gravity, mix, output, controlCount };
    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;
    static constexpr size_t voiceCount = 6;
    static constexpr Sound defaults {51, 52, 24, 70, 18, 40, 42, 42, 100, 0};

    struct VoiceLight { float frequency = 0, level = 0; };
    struct Scene
    {
        std::array<VoiceLight, voiceCount> voices;
        std::array<float, 12> chroma {};
        float presence = 0;
    };

    PrismChoir();
    const juce::String getName() const override { return "Prism Choir"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return 2.8; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::RangedAudioParameter& control(size_t id) const { return *parameters[id]; }
    Sound normalized(Sound) const;
    Audition& presetAudition() { return audition; }
    Scene scene() const;

private:
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, windowSize = 1536, hopSize = 256;
    static constexpr size_t harmonicCount = 11, tableSize = 2048, maxPeaks = 40;
    struct Voice
    {
        float frequency = 0, targetFrequency = 0, level = 0, targetLevel = 0, motion = 0;
        int note = -1;
        bool matched = false;
        std::array<float, 3> phase {};
        std::array<float, harmonicCount> harmonics {};
    };
    struct Detector
    {
        std::array<float, windowSize> samples {};
        float low = 0, filtered = 0;
    };
    struct Peak { float hz = 0, amplitude = 0; };
    struct Pitch { float hz = 0, amplitude = 0, score = 0; int note = -1; };
    struct Breath { float high = 0, low = 0; };

    void analyse(float focus, float gravity);
    void collectSpectrum(const Detector&, int maxBin, bool add);
    size_t peaks(std::array<Peak, maxPeaks>&, int maxBin, float binHz, float focus) const;
    size_t pitches(const std::array<Peak, maxPeaks>&, size_t peakCount,
                   std::array<Pitch, voiceCount>&, float focus) const;
    void track(const std::array<Pitch, voiceCount>&, size_t count, float gravity);
    void updateColor(float position, float attack, float release);
    std::array<float, 2> sing(float width, float drift, float breath);
    void writeScene();
    float sine(float phase) const;
    float noise(Breath&);

    std::array<juce::AudioParameterFloat*, controlCount> parameters {};
    Audition audition;
    std::array<juce::SmoothedValue<float>, controlCount> smooth;
    juce::dsp::FFT fft {fftOrder};
    std::array<juce::dsp::Complex<float>, fftSize> fftInput {}, fftOutput {};
    std::array<float, windowSize> window {};
    std::array<float, fftSize / 2> spectrum {};
    std::array<Detector, 2> detectors;
    std::array<Voice, voiceCount> voices;
    std::array<float, tableSize + 1> wavetable {};
    std::array<float, 12> chroma {};
    std::array<Breath, 2> air;
    std::array<std::atomic<float>, voiceCount> visualFrequency {}, visualLevel {};
    std::array<std::atomic<float>, 12> visualChroma {};
    std::atomic<float> visualPresence {0};
    float rate = 48000, analysisRate = 12000, inputPole = 0, amplitudeScale = 0;
    float attackPole = 0, releasePole = 0, pitchPole = 0, breathHigh = 0, breathLow = 0;
    float peakFast = 0, peakSlow = 0, onsetFast = 0, onsetSlow = 0;
    int decimation = 4, decimationPhase = 0, write = 0, filled = 0, hop = 0, colorClock = 0;
    std::uint32_t randomState = 0x9a2514b3u;
    bool fresh = true, bypassed = false;
};
}
