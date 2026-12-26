#pragma once

#include "../../PluginHost.h"
#include "../../Session.h"

namespace plugin_tests
{
class SampleDelayPlugin : public juce::AudioPluginInstance
{
public:
    explicit SampleDelayPlugin(int delay, double tail = 0) : tailSeconds(tail) { setLatencySamples(delay); }
    void fillInPluginDescription(juce::PluginDescription& description) const override { description.name = getName(); }
    const juce::String getName() const override { return "Test sample delay"; }
    void prepareToPlay(double, int) override { reset(); }
    void releaseResources() override {}
    void reset() override { blocks = {}; cursor = 0; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        noteOns = 0;
        for (const auto event : midi)
        {
            const auto message = event.getMessage();
            if (message.isNoteOn()) noteOns |= 1u << (message.getNoteNumber() % 32);
            if (message.getChannel() == 1 && message.isControllerOfType(1)) modulation = message.getControllerValue();
            if (message.getChannel() == 1 && message.isControllerOfType(96)) ++increments;
        }
        if (const auto* head = getPlayHead())
            if (const auto position = head->getPosition())
                playing = position->getIsPlaying();
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                audio.setSample(channel, frame, std::exchange(blocks[static_cast<size_t>(channel)][static_cast<size_t>(cursor)],
                                                             audio.getSample(channel, frame)));
            if (++cursor == getLatencySamples()) cursor = 0;
        }
    }
    double getTailLengthSeconds() const override { return tailSeconds; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    bool playing = false;
    uint32_t noteOns = 0;
    int modulation = 0;
    int increments = 0;

private:
    std::array<std::array<float, 64>, 2> blocks {};
    int cursor = 0;
    double tailSeconds = 0;
};

class SidechainFixture : public juce::AudioPluginInstance
{
public:
    SidechainFixture()
        : SidechainFixture(BusesProperties{}.withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withInput("Sidechain", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {}

protected:
    explicit SidechainFixture(const BusesProperties& buses) : AudioPluginInstance(buses) {}

public:
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = getName();
        d.pluginFormatName = "VST3";
        d.fileOrIdentifier = "Unavailable Sidechain Fixture.vst3";
        d.numInputChannels = 4;
        d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "Sidechain fixture"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        auto input = getBusBuffer(audio, true, 1);
        auto output = getBusBuffer(audio, false, 0);
        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::multiply(output.getWritePointer(channel), input.getReadPointer(channel), output.getNumSamples());
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

struct Files
{
    const juce::TemporaryFile folder {".mydaw-test"};
    const juce::TemporaryFile original {".wav"}, wet {".wav"}, dry {".wav"}, reopenedMix {".wav"};
    const juce::File project = folder.getFile().getChildFile("Project.mydaw");

    ~Files()
    {
        const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
        if (folder.getFile().isAChildOf(temp))
            folder.getFile().deleteRecursively();
    }
};

bool verifyFactoryPresetMenu(juce::AudioProcessor& effect);
bool verifyDraftAutomation();
bool verifyIvoryPresetDrawer(juce::AudioProcessor& effect, const char* toggleId, const char* footerPrefix);
bool makeSource(const juce::File& destination);
float level(const juce::File& source);
int runCopperDuoPresetTest();
int exerciseVinylCrackle();
bool renderOtherTrackStem(Session& session, const std::shared_ptr<PluginRuntime>& live);
bool containsComponentState(const juce::MemoryBlock& wrapped, const juce::MemoryBlock& raw);
}
