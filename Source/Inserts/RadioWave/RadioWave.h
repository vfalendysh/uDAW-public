#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"
#include <cstdint>

namespace studio
{
class RadioWave : public SpatialEffect
{
public:
    enum Control : std::size_t {
        band, tuning, bandwidth, drive, noise, interference, drift, sweep, sweepRate, mix, output, controlCount
    };
    enum Band { am, fm, shortwave };
    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;

    struct Station { const char* name; float tuning; };
    struct ReceiverState { float tuning, strength, interference; int band; };
    static const std::array<Station, 5>& stations(int band);
    static juce::String frequencyText(int band, float tuning);
    ReceiverState receiver() const;
    static float stationStrength(int index, float position, float width)
    {
        return signalAt(index, position, width).strength;
    }

    RadioWave();
    const juce::String getName() const override { return "Radio Wave"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .3; }
    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::RangedAudioParameter& control(std::size_t id) const;
    Sound normalized(Sound) const;
    Audition& presetAudition() { return audition; }

private:
    class Editor;
    using Smoother = juce::SmoothedValue<float>;

    struct Section
    {
        float low = 0, first = 0, second = 0, hissLow = 0, staticLow = 0, previous = 0, crackle = 0;
    };
    struct Reception
    {
        float strength = 0.f, colour = 0.f, detune = 0.f;
    };
    struct ChannelSound
    {
        float highpass, lowpass, drive, stereo, signal, hiss, staticLevel, whistle;
    };

    void configure(const Sound&);
    ChannelSound receive(const Sound&, const std::array<float, 3>&, float frequency);
    static Reception signalAt(int band, float tuning, float width);
    float random();
    float randomBipolar();

    Audition audition;
    std::array<Smoother, controlCount> controls;
    std::array<Smoother, 3> bandMix;
    std::array<Section, 2> sections;
    std::atomic<float> tuned {50.f}, reception {0.f}, interferenceMeter {0.f};
    std::atomic<int> displayedBand {fm};
    std::uint32_t seed = 0x60ac3a11u;
    float rate = 48000, hissPole = 0, staticPole = 0, crackleDecay = 0;
    float sweepPhase = 0, slowPhase = 0, flutterPhase = 0, whistlePhase = 0;
    float latestStrength = 0.f;
    bool fresh = true, bypassed = false;
};
}
