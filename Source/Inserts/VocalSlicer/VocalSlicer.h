#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>

namespace studio::vocalSlicer
{
class Processor : public juce::AudioProcessor, private juce::AudioProcessorParameter::Listener
{
public:
    static constexpr int sliceCount = 8;
    static constexpr int firstSliceNote = 36;

    struct Sample
    {
        explicit Sample(std::shared_ptr<const juce::AudioBuffer<float>> source)
            : storage(std::move(source)), audio(*storage) {}

        const std::shared_ptr<const juce::AudioBuffer<float>> storage;
        const juce::AudioBuffer<float>& audio;
        double sampleRate = 48000.0;
        juce::String name;
        std::array<int, sliceCount + 1> boundaries {};
        std::array<double, sliceCount> periods {};
        int factory = -1;
    };

    struct FactoryPreview
    {
        std::shared_ptr<const Sample> original;
        std::array<float, 4> parameters {};
        std::array<uint64_t, 4> parameterRevisions {};
        uint64_t revision = 0;
    };

    void previewFactory(FactoryPreview&, int index);
    void cancelFactoryPreview(FactoryPreview&);

    Processor();
    ~Processor() override;
    const juce::String getName() const override { return "uDAW Vocal Slicer"; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.016; }
    void prepareToPlay(double sampleRate, int) override;
    void reset() override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 2; }
    int getCurrentProgram() override;
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    std::shared_ptr<const Sample> getSample() const;
    static std::shared_ptr<const Sample> readSample(const juce::File&, const std::atomic<bool>& cancelled);
    bool installSample(std::shared_ptr<const Sample>, const Sample* expected);
    void loadFactorySample(int index = 0);
    void setBoundary(int index, int sampleFrame);
    void auditionSlice(int index);
    void stopAudition();
    bool writeMidiPattern(const juce::File&) const;

    juce::AudioProcessorValueTreeState parameters;

private:
    struct Voice
    {
        double position = 0;
        int slice = 0, note = 0, channel = 0;
        uint64_t age = 0;
        int release = -1;
        float velocity = 0;
    };

    bool publish(std::shared_ptr<const Sample>, const Sample* expected = nullptr);
    void trigger(int slice, int note, int channel, float velocity);
    void render(juce::AudioBuffer<float>&, int start, int end, float root, float pitch,
                double formant, float level);

    void parameterValueChanged(int index, float) override;
    void parameterGestureChanged(int, bool) override {}

    std::array<juce::RangedAudioParameter*, 4> hostParameters {};
    std::array<std::atomic<uint64_t>, 4> parameterRevisions {};
    std::array<const std::atomic<float>*, 4> liveParameters {};
    juce::CriticalSection stateEditLock;
    uint64_t stateRevision = 0;
    mutable juce::SpinLock sampleLock;
    std::shared_ptr<const Sample> editorSample, audioSample, pendingSample;
    bool pendingChange = false;
    static constexpr int noAuditionCommand = -1;
    static constexpr int stopAuditionCommand = -2;
    static constexpr size_t midiVoiceCount = 16;
    std::atomic<int> audition {noAuditionCommand};
    int nextAudition = noAuditionCommand;
    // Reserve the last voice for the editor. MIDI allocation cannot steal it.
    std::array<Voice, midiVoiceCount + 1> voices {};
    double playbackRate = 48000.0;
};
}
