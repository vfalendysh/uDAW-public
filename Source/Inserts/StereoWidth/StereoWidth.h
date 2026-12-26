#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class StereoWidth : public ParameterEffect
{
public:
    StereoWidth();

    const juce::String getName() const override { return "Stereo Width"; }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return mode->getIndex() == 0 ? 0.0 : .020; }
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    void prepareToPlay(double sampleRate, int maximumBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;

    // A silent channel has no defined correlation.
    std::optional<float> inputCorrelation() const { return input.read(); }
    std::optional<float> outputCorrelation() const { return output.read(); }

private:
    struct Correlation
    {
        struct Energy { double ll = 0, rr = 0, lr = 0; };
        std::array<Energy, 16> slices {};
        size_t current = 0;
        std::atomic<float> value {2.f};

        void clear();
        void advance();
        void add(double l, double r);
        void publish();
        std::optional<float> read() const;
    };

    struct Point { float x, y; };
    static_assert(std::atomic<Point>::is_always_lock_free);
    std::array<std::atomic<Point>, 1024> scope {};
    size_t nextPoint = 0;
    int scanInterval = 1, scanCountdown = 0;
    int sliceLength = 1, sliceCountdown = 0;
    Correlation input, output;

    void render(juce::AudioBuffer<float>&, bool bypass);
    void drawMeter(const PluginGraph::Plot&) const;

    struct Expansion
    {
        void prepare(double sampleRate);
        void reset();
        void setMode(int mode, float depth, bool immediate);
        float next(float mid);
        float tap(float milliseconds) const;

        juce::SmoothedValue<float> space, drift;
        std::vector<float> history;
        int cursor = 0;
        float samplesPerMs = 0;
        double phase = 0, increment = 0;
    } expansion;

    juce::AudioParameterFloat *width, *trim, *depth;
    juce::AudioParameterChoice* mode;
    // This local selector is intentionally absent from the host parameter
    // list and project state. A monitor check must never change an export.
    juce::AudioParameterChoice monitor {juce::ParameterID{"monitor", 1}, tr("Monitor"),
                                        {tr("Stereo"), tr("Mono")}, 0};
    juce::SmoothedValue<float> monitorWidth;
    juce::SmoothedValue<float> spread, gain;
    bool firstBlock = true;
    EffectPresetAudition<4> audition;
};
}
