#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"
#include <cstdint>

namespace studio
{
class MemoryMosaic : public SpatialEffect
{
public:
    enum Control : std::size_t {
        similarity, variety, memory, length, density, spread, air, afterimage, mix, output, controlCount
    };
    using Sound = std::array<float, controlCount>;
    using Audition = EffectPresetAudition<controlCount>;
    static constexpr std::size_t tileCount = 96;

    struct Descriptor
    {
        float brightness = 0, attack = 0, weight = 0, level = 0;
    };
    struct VisualTile { Descriptor descriptor; std::uint32_t generation = 0; };
    struct VisualState
    {
        std::array<VisualTile, tileCount> tiles {};
        Descriptor target;
        std::uint32_t matchedGeneration = 0;
        std::size_t captured = 0;
        float confidence = 0, activity = 0;
    };

    MemoryMosaic();
    const juce::String getName() const override { return "Memory Mosaic"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    double getTailLengthSeconds() const override { return 1.9; }
    void prepareToPlay(double, int) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::RangedAudioParameter& control(std::size_t id) const;
    Sound normalized(Sound) const;
    Audition& presetAudition() { return audition; }
    VisualState visualState() const;

private:
    struct Features { float bass, mid, edge, power; };
    struct Accumulator
    {
        void add(Features);
        Descriptor finish() const;
        float bass = 0, mid = 0, edge = 0, power = 0, peak = 0, lift = 0, previous = 0;
        int count = 0;
    };
    struct Tile
    {
        Descriptor descriptor;
        std::int64_t capturedAt = 0;
        std::uint32_t generation = 0;
        int readers = 0;
    };
    struct Voice
    {
        int tile = -1, first = 0, frames = 0, phase = 0;
        float pan = 0, gain = 1, width = 1;
    };

    using Stereo = std::array<float, 2>;
    using Smoother = juce::SmoothedValue<float>;
    Features features(Stereo);
    void capture(Stereo, Features, bool audible);
    void choose(const Sound&);
    Stereo render(float& coverage);
    void configure(const Sound&);
    void publish(float activity);
    float random();

    Audition audition;
    std::array<Smoother, controlCount> controls;
    juce::AudioBuffer<float> corpus;
    std::array<Tile, tileCount> tiles {};
    std::array<Voice, 12> voices {};
    std::array<float, 257> window {};
    std::array<float, 2> low {}, upper {}, wetFilter {};
    Accumulator analysis, captureAnalysis;
    Descriptor target;
    std::int64_t frame = 0, lastSound = 0, lastMatchTime = 0;
    std::uint32_t seed = 0xb7462adeu, generation = 0, matchedGeneration = 0;
    int recording = -1, recordFrame = 0, nextTile = 0, nextMatch = 0, lastTile = -1, tileFrames = 0, analysisFrames = 0;
    float rate = 48000, lowPole = 0, upperPole = 0, confidence = 0;
    Smoother wetPole;
    bool fresh = true, heard = false, bypassed = false;
    std::array<std::atomic<std::uint64_t>, tileCount> visibleTiles {};
    std::atomic<std::uint64_t> visibleTarget {};
    std::atomic<float> visibleConfidence {}, visibleActivity {};
};
}
