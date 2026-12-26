#include "../DeviceEditorChecks.h"
#include "PhaseAlign.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using Audio = juce::AudioBuffer<float>;
constexpr int latency = 256;

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    juce::MidiBuffer midi;

    explicit Host(int rate = 48000, bool offline = false)
    {
        processor->setNonRealtime(offline);
        processor->setRateAndBufferSizeDetails(rate, 512);
        processor->prepareToPlay(rate, 512);
        require(processor->getLatencySamples() == latency, "Reported latency");
    }

    void set(const char* id, float value)
    {
        for (auto* item : processor->getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(item); p && p->paramID == id)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost(p->convertTo0to1(value));
                p->endChangeGesture();
                return;
            }
        throw std::runtime_error(id);
    }

    void run(Audio& audio, int block = 89, bool bypass = false)
    {
        for (int i = 0; i < audio.getNumSamples(); i += block)
        {
            Audio part(audio.getArrayOfWritePointers(), 2, i, std::min(block, audio.getNumSamples() - i));
            if (bypass) processor->processBlockBypassed(part, midi);
            else processor->processBlock(part, midi);
        }
    }

    studio::AlignmentMeter::Result measure(int range = latency) const
    {
        return dynamic_cast<const studio::PhaseAlign&>(*processor).measure(range);
    }

    juce::MemoryBlock state()
    {
        juce::MemoryBlock block;
        processor->getStateInformation(block);
        return block;
    }
};

Audio source(int lag, bool invert)
{
    constexpr int frames = 3 * 2048;
    std::array<float, frames + 2 * latency> signal {};
    float filtered = 0;
    juce::Random random(4567);
    for (auto& sample : signal)
    {
        filtered = .88f * filtered + .12f * (2 * random.nextFloat() - 1);
        sample = filtered;
    }
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        audio.setSample(0, i, signal[static_cast<size_t>(i + latency)]);
        audio.setSample(1, i, (invert ? -1.f : 1.f) * signal[static_cast<size_t>(i + latency - lag)]);
    }
    return audio;
}

void checkNull(const Audio& input, const Audio& output)
{
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < output.getNumSamples(); ++i)
        {
            const auto reference = i < latency ? 0.f : input.getSample(ch, i - latency);
            require(output.getSample(ch, i) == reference, "Latency-compensated null failed");
        }
}

void pair(int rate, int lag, bool inverted)
{
    Host host(rate);
    const auto input = source(lag, inverted);
    Audio measured;
    measured.makeCopyOf(input);
    host.set("offset", 127);
    host.set("polarity", 3);
    const auto initial = host.state();
    host.run(measured);
    const auto result = host.measure();
    require(result.signal && !result.ambiguous && result.delay == lag, "Incorrect measured delay");
    require(std::abs(result.peak - (inverted ? -1.f : 1.f)) < 1.e-5f, "Polarity mismatch");
    require(initial == host.state(), "Measurement changed the patch");
    checkNull(input, measured);

    host.set("offset", static_cast<float>(result.delay));
    host.set("polarity", inverted ? 2.f : 0.f);
    host.set("mode", 1);
    const auto patch = host.state();
    Host offline(rate, true);
    offline.processor->setStateInformation(patch.getData(), static_cast<int>(patch.getSize()));
    require(patch == offline.state(), "Patch recall failed");
    host.processor->reset();
    Audio corrected, bounce;
    corrected.makeCopyOf(input);
    bounce.makeCopyOf(input);
    host.run(corrected);
    offline.run(bounce, 512);
    for (int i = 0; i < corrected.getNumSamples(); ++i)
    {
        if (i >= 2 * latency)
            require(corrected.getSample(0, i) == corrected.getSample(1, i), "Corrected channels did not null");
        for (int ch = 0; ch < 2; ++ch)
            require(corrected.getSample(ch, i) == bounce.getSample(ch, i), "Offline rendering differs");
    }
    require(host.measure().delay == lag, "Meter incorrectly followed corrected output");
    require(host.processor->getLatencySamples() == latency, "Changed host latency");
    host.processor->reset();
    Audio bypass;
    bypass.makeCopyOf(input);
    host.run(bypass, 63, true);
    checkNull(input, bypass);
    std::cout << rate << " Hz, lag " << result.delay << ", correlation " << result.peak
              << ", measure, correction and bypass null\n";
}

void impulse()
{
    for (const auto offset : {-256, 0, 256})
        for (int polarity = 0; polarity < 4; ++polarity)
        {
            Host host;
            host.set("mode", 1);
            host.set("offset", static_cast<float>(offset));
            host.set("polarity", static_cast<float>(polarity));
            Audio audio(2, 1100);
            audio.clear();
            audio.setSample(0, 513, 1);
            audio.setSample(1, 513, 1);
            host.run(audio);
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const float left = i == 513 + latency + offset ? ((polarity & 1) ? -1.f : 1.f) : 0.f;
                const float right = i == 513 + latency ? ((polarity & 2) ? -1.f : 1.f) : 0.f;
                require(audio.getSample(0, i) == left && audio.getSample(1, i) == right, "Impulse timing");
            }
        }
    std::cout << "Impulse extremes and four polarity settings passed\n";
}

void meterChecks()
{
    Host host;
    Audio audio(2, 2048);
    audio.clear();
    host.run(audio);
    require(!host.measure().signal, "Silence reported a match");
    for (int i = 0; i < 2048; ++i)
    {
        const auto value = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * i / 64));
        audio.setSample(0, i, value);
        audio.setSample(1, i, value);
    }
    host.run(audio);
    require(host.measure().ambiguous && !host.measure(8).ambiguous, "Ambiguous periodic input");
    host.processor->reset();
    require(!host.measure().signal, "Stale measurement after reset");
    std::cout << "Silence, range, periodic ambiguity and reset passed\n";
}

void liveBypass()
{
    Host host;
    host.set("mode", 1);
    host.set("polarity", 3);
    host.set("offset", -97);
    auto input = source(97, false);
    Audio first(input.getArrayOfWritePointers(), 2, 0, 1024);
    std::array<float, latency> expected {};
    std::copy_n(input.getReadPointer(0, 1024 - latency), latency, expected.begin());
    host.run(first);
    Audio second(input.getArrayOfWritePointers(), 2, 1024, latency);
    host.run(second, 67, true);
    for (int i = 0; i < latency; ++i)
        require(second.getSample(0, i) == expected[static_cast<size_t>(i)], "Bypass lost delay history");
    std::cout << "Bypass retained the timeline across a live switch\n";
}

void snapshot(const char* path)
{
    Host host;
    auto audio = source(37, true);
    host.run(audio);
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.processor->createEditor());
    require(editor != nullptr && !editor->getLocalBounds().isEmpty(), "Missing editor");
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream stream;
    require(juce::PNGImageFormat().writeImageToStream(image, stream), "PNG encoding failed");
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(path));
    require(file.replaceWithData(stream.getData(), stream.getDataSize()), "PNG write failed");
    std::cout << "Editor " << image.getWidth() << " x " << image.getHeight() << '\n';
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        pair(44100, -256, false);
        pair(48000, 37, true);
        pair(96000, 256, true);
        pair(48000, 0, false);
        impulse();
        meterChecks();
        liveBypass();
        if (argc > 1) snapshot(argv[1]);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "PL-064 failure: " << e.what() << '\n';
        return 1;
    }
}
