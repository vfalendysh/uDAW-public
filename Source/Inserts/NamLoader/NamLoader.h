#pragma once

#include "../../Shared/Ui/EffectEditor.h"

namespace studio
{
class NamLoader : public ParameterEffect, private juce::TimeSliceClient
{
public:
    NamLoader();
    ~NamLoader() override;

    const juce::String getName() const override { return tr("NAM Loader"); }
    void fillInPluginDescription(juce::PluginDescription&) const override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    double getTailLengthSeconds() const override { return tailSeconds.load(std::memory_order_relaxed); }
    void prepareToPlay(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorEditor* createEditor() override;

    juce::String loadCapture(const juce::File&);

private:
    friend class NamLoaderEditor;
    struct Capture;
    struct Engine;
    struct RewindThread;
    struct ModelSlot
    {
        std::shared_ptr<Engine> live, spare;
        bool used = false, refill = false, waiting = false;
    };
    using GainDraft = std::array<float, 2>;
    static constexpr int modelBlock = 256;
    static constexpr int dryCapacity = 1024;
    static constexpr int maximumCaptureBytes = 20 * 1024 * 1024;
    // Leave room for the VST3 wrapper and its base64 encoding in a 4 MiB project state.
    static constexpr int maximumEmbeddedBytes = 3 * 1024 * 1024 - 4096;

    static ModelSlot build(std::shared_ptr<const Capture>, double hostRate, bool prepareSpare = true);
    static void rewind(ModelSlot&);
    int useTimeSlice() override;
    juce::String loadCapture(const juce::File&, bool preview);
    void setModel(ModelSlot, bool preview);
    void setPreviewGains(const GainDraft&);
    void finishPreview(bool keep);
    void reportLatency();
    std::pair<juce::String, double> captureInfo() const;
    Engine* activeModel() const;
    void renderModel(juce::AudioBuffer<float>&);
    void trackDry(juce::AudioBuffer<float>&, int offset, int frames, int delay, bool bypassed);

    juce::AudioParameterFloat *inputGain, *outputGain;
    juce::CriticalSection edits;
    mutable juce::SpinLock engineLock;
    ModelSlot committed, audition;
    bool auditioning = false;
    std::optional<GainDraft> auditionGains;
    std::atomic<double> hostRate {48000}, tailSeconds {0};
    std::atomic<bool> rewindRequested {false}, clearDryPending {true};
    std::atomic<int> dryLatency {0};
    std::array<GainDraft, dryCapacity> dryHistory {};
    int dryHead = 0, dryReady = 0;
    juce::AudioBuffer<float> bypassWork {2, modelBlock};
    std::atomic<float> inputPeak {0}, outputPeak {0};
    juce::SharedResourcePointer<RewindThread> rewindThread;
};
}
