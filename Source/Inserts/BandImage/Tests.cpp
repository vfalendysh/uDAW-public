#include "../DeviceEditorChecks.h"
#include "BandImage.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using Audio = juce::AudioBuffer<float>;
constexpr int frames = 24000, latency = studio::bandTools::Crossover::latency;
constexpr std::array bins {2, 16, 48, 160};
constexpr std::array gains {0.f, .5f, 1.5f, 2.f};

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Host
{
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    juce::MidiBuffer midi;

    explicit Host(int sampleRate = 48000, bool offline = false)
    {
        processor->setNonRealtime(offline);
        processor->setRateAndBufferSizeDetails(sampleRate, 512);
        processor->prepareToPlay(sampleRate, 512);
        require(processor->getLatencySamples() == latency, "Crossover latency not reported");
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

    void spread()
    {
        constexpr std::array ids {"low", "body", "presence", "air"};
        for (size_t i = 0; i < ids.size(); ++i) set(ids[i], 100 * gains[i]);
        set("split-low", 300);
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

    studio::BandImage::Level level(size_t band) const
    {
        return dynamic_cast<const studio::BandImage&>(*processor).level(band);
    }
};

float tone(size_t band, int i)
{
    return static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * bins[band] * i / latency));
}

Audio source()
{
    Audio audio(2, frames);
    constexpr std::array left {.31f, .19f, .12f, .08f};
    constexpr std::array right {.16f, -.07f, .04f, -.05f};
    for (int i = 0; i < frames; ++i)
    {
        float l = 0, r = 0;
        for (size_t b = 0; b < bins.size(); ++b)
        {
            const auto sample = tone(b, i);
            l += sample * left[b];
            r += sample * right[b];
        }
        audio.setSample(0, i, l);
        audio.setSample(1, i, r);
    }
    return audio;
}

void nullAndMono(int sampleRate)
{
    Host host(sampleRate);
    const auto input = source();
    for (const bool bypass : {false, true})
    {
        if (bypass)
        {
            host.spread();
            host.set("listen", 4);
            host.processor->reset();
        }
        Audio output;
        output.makeCopyOf(input);
        host.run(output, 111, bypass);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < frames; ++i)
            {
                const float reference = i < latency ? 0 : input.getSample(ch, i - latency);
                require(output.getSample(ch, i) == reference, "Unity or bypass did not null");
            }
    }
    host.processor->reset();
    host.set("listen", 0);
    auto mono = source();
    mono.copyFrom(1, 0, mono, 0, 0, frames);
    host.run(mono);
    for (int i = 0; i < frames; ++i)
    {
        const auto reference = i < latency ? 0 : input.getSample(0, i - latency);
        require(mono.getSample(0, i) == reference && mono.getSample(1, i) == reference, "Mono changed");
    }
    for (size_t b = 0; b < 4; ++b) require(host.level(b).side == 0, "Mono created side energy");
    std::cout << sampleRate << " Hz unity, bypass, mono and " << latency << "-sample compensation passed\n";
}

void independentGains()
{
    Host host;
    host.spread();
    for (size_t b = 0; b < bins.size(); ++b)
    {
        host.processor->reset();
        Audio audio(2, 8192);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample(0, i, .25f * tone(b, i));
            audio.setSample(1, i, -.25f * tone(b, i));
        }
        host.run(audio);
        float error = 0;
        for (int i = 4096; i < audio.getNumSamples(); ++i)
        {
            const auto target = .25f * gains[b] * tone(b, i - latency);
            error = std::max(error, std::abs(audio.getSample(0, i) - target));
            error = std::max(error, std::abs(audio.getSample(1, i) + target));
        }
        require(error < 2.e-5f, "Wrong side gain or phase");
        std::cout << "Band " << b + 1 << " side gain " << gains[b] << ", peak error " << error << '\n';
    }
}

void metersAndRecall()
{
    Host host, offline(48000, true);
    host.spread();
    juce::MemoryBlock patch;
    host.processor->getStateInformation(patch);
    offline.processor->setStateInformation(patch.getData(), static_cast<int>(patch.getSize()));
    juce::MemoryBlock recalled;
    offline.processor->getStateInformation(recalled);
    require(recalled == patch, "Patch did not round-trip");

    const auto input = source();
    auto full = source(), bounce = source();
    host.run(full);
    offline.run(bounce, 512);
    Audio sum(2, frames);
    sum.clear();
    for (size_t b = 0; b < bins.size(); ++b)
    {
        Host solo;
        solo.spread();
        solo.set("listen", static_cast<float>(b + 1));
        auto output = source();
        solo.run(output);
        for (int ch = 0; ch < 2; ++ch) sum.addFrom(ch, 0, output, ch, 0, frames);
        double stereo = 0, side = 0;
        constexpr int window = 4800;
        for (int i = frames - window; i < frames; ++i)
        {
            const double l = output.getSample(0, i), r = output.getSample(1, i);
            stereo += .5 * (l * l + r * r);
            side += .25 * (l - r) * (l - r);
        }
        const auto level = host.level(b);
        require(std::abs(std::sqrt(stereo / window) - level.stereo) < 1.e-6, "Stereo meter disagrees with solo");
        require(std::abs(std::sqrt(side / window) - level.side) < 1.e-6, "Side meter disagrees with solo");
        std::cout << "Band " << b + 1 << " stereo " << level.stereo << ", side " << level.side << " match solo\n";
    }

    for (int i = 0; i < frames; ++i)
    {
        const auto reference = i < latency ? 0 : input.getSample(0, i - latency) + input.getSample(1, i - latency);
        require(std::abs(full.getSample(0, i) + full.getSample(1, i) - reference) < 1.e-6f, "Mono fold-down changed");
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto expected = full.getSample(ch, i);
            require(expected == bounce.getSample(ch, i), "Live and offline output differ");
            require(std::abs(expected - sum.getSample(ch, i)) < 1.e-6f, "Solo sum does not reconstruct");
        }
    }
    host.processor->reset();
    full.clear();
    host.run(full);
    require(full.getMagnitude(0, frames) == 0, "Stale audio after reset");
    std::cout << "Mono fold, solo reconstruction, recall, offline and reset passed\n";
}

void snapshot(const char* path)
{
    Host host;
    auto audio = source();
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
        nullAndMono(44100);
        nullAndMono(48000);
        nullAndMono(96000);
        independentGains();
        metersAndRecall();
        if (argc > 1) snapshot(argv[1]);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "PL-035 failure: " << e.what() << '\n';
        return 1;
    }
}
