#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class OrbitTheatre : public SpatialEffect
{
public:
    enum Control : size_t {
        speed, radius, tilt, spread, distance, response, reflections, focus, mix, output, controlCount
    };

    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;
    static constexpr size_t sourceCount = 2;

    struct Point { float x = 0, y = 0, z = 0; };

    struct Motion
    {
        std::array<Point, sourceCount> sources {};
        float radius = .64f, tilt = 21.f, spread = .70f, distance = .20f;
        float energy = 0, brightness = 0, response = .55f;
    };

    OrbitTheatre();
    const juce::String getName() const override { return "Orbit Theatre"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return .045; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::RangedAudioParameter& control(size_t) const;
    Sound normalized(Sound) const;
    Audition& presetAudition() { return audition; }

    Motion motion() const noexcept;
    static Point positionAt(size_t source, float turn, const Motion&) noexcept;

private:
    class Editor;
    struct Source
    {
        std::vector<float> history;
        std::array<float, 2> shadow {};
        float low = 0, brightnessLow = 0, roomLow = 0;
    };

    static constexpr float ringSeconds = .040f;
    static constexpr size_t motionFields = 3 * sourceCount + 7;

    Audition audition;
    std::array<juce::SmoothedValue<float>, controlCount> smooth;
    std::array<Source, sourceCount> sources;
    std::array<std::atomic<float>, motionFields> display {};
    size_t cursor = 0, lineSize = 0;
    float sampleRate = 48000, lowPole = 0, brightnessPole = 0, shadePole = 0, roomPole = 0;
    float attack = 0, release = 0, envelope = 0, highs = 0;
    double turn = .10;
    bool fresh = true, bypassed = false;

    Sound effectiveSound();
    static Sound asPlaybackValues(Sound);
    void resetHistory();
    void publish(const Motion&) noexcept;
};
}
