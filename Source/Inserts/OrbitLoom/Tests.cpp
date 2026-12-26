#include "OrbitLoomPresets.h"
#include "../CreativeEditorChecks.h"
#include "../DeviceEditorChecks.h"
#include <stdexcept>
#include <cstdio>
namespace
{
void require(bool ok, const char *message)
{
    if (!ok)
        throw std::runtime_error(message);
}
void prepare(studio::OrbitLoom &p, double rate = 48000)
{
    p.setRateAndBufferSizeDetails(rate, 256);
    p.prepareToPlay(rate, 256);
}

void set(studio::OrbitLoom& effect, studio::OrbitLoom::Control id, float value)
{
    auto& parameter = effect.control(id);
    parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
}

template<class Signal>
float render(studio::OrbitLoom& effect, int frames, Signal signal)
{
    constexpr int blockSize = 256;
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer midi;
    float peak = 0.f;
    for (int first = 0; first < frames; first += blockSize)
    {
        const int count = std::min(blockSize, frames - first);
        juce::AudioBuffer<float> block(buffer.getArrayOfWritePointers(), 2, count);
        for (int i = 0; i < count; ++i)
        {
            const auto sample = signal(first + i);
            block.setSample(0, i, sample);
            block.setSample(1, i, sample);
        }
        effect.processBlock(block, midi);
        peak = std::max(peak, block.getMagnitude(0, count));
    }
    return peak;
}

constexpr auto silence = [](int) { return 0.f; };

void verifyPhaseRate()
{
    using Loom = studio::OrbitLoom;
    constexpr int rate = 96000;
    Loom effect;
    prepare(effect, rate);
    set(effect, Loom::rateControl, 4.f);
    render(effect, rate * 16 / 100, silence);
    set(effect, Loom::rateControl, .02f);
    render(effect, rate / 10, silence);
    const auto from = effect.currentPhase();
    require(from > .6f && from < .9f, "Phase fixture must start above the float precision boundary");
    render(effect, rate, silence);
    require(std::abs((effect.currentPhase() - from) - .02f) < .00002f,
            "Automated 0.02 Hz phase rate drifted at 96 kHz");
}

void verifyResonantTail()
{
    using Loom = studio::OrbitLoom;
    constexpr int rate = 8000;
    Loom effect;
    prepare(effect, rate);
    set(effect, Loom::rateControl, .02f);
    set(effect, Loom::centre, 150);
    set(effect, Loom::depth, 100);
    set(effect, Loom::feedback, 85);
    set(effect, Loom::spread, 0);
    set(effect, Loom::mix, 100);
    render(effect, 35 * rate, silence);
    render(effect, 2 * rate, [](int i) {
        constexpr auto angularStep = juce::MathConstants<double>::twoPi * 27.5 / rate;
        return static_cast<float>(.32 * std::sin(angularStep * i));
    });
    render(effect, rate, silence);
    require(render(effect, rate / 2, silence) > .0005f, "Tail fixture must ring past one second");
    const auto declared = juce::roundToInt(rate * effect.getTailLengthSeconds());
    require(declared >= 2 * rate, "Advertised tail ends during a supported decay");
    render(effect, declared - 2 * rate, silence);
    require(render(effect, rate / 2, silence) < .00001f, "Advertised tail truncates the resonant decay");
}
} // namespace
int main(int argc, char **argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        require(studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr), "Shared editor checks");
        studio::verifyCreativeEditor<studio::OrbitLoom>(studio::orbitLoom::factory);
        verifyPhaseRate();
        verifyResonantTail();
        studio::OrbitLoom a, b;
        prepare(a);
        prepare(b);
        juce::AudioBuffer<float> x(2, 4096), y(2, 4096);
        juce::MidiBuffer midi;
        for (int n = 0; n < x.getNumSamples(); ++n)
            for (int ch = 0; ch < 2; ++ch)
                x.setSample(ch, n, .2f * std::sin(n * .07f));
        for (int ch = 0; ch < 2; ++ch)
            y.copyFrom(ch, 0, x, ch, 0, x.getNumSamples());
        a.processBlock(x, midi);
        b.processBlock(y, midi);
        float difference = 0.f, stereo = 0.f;
        for (int n = 0; n < x.getNumSamples(); ++n)
        {
            require(std::isfinite(x.getSample(0, n)), "Non-finite output");
            difference = std::max(difference, std::abs(x.getSample(0, n) - y.getSample(0, n)));
            stereo = std::max(stereo, std::abs(x.getSample(0, n) - x.getSample(1, n)));
        }
        require(difference == 0.f, "Output is not deterministic");
        require(stereo > .001f, "Stereo motion absent");
        a.control(studio::OrbitLoom::depth)
            .setValueNotifyingHost(a.control(studio::OrbitLoom::depth).convertTo0to1(42));
        juce::MemoryBlock state;
        a.getStateInformation(state);
        b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        require(
            std::abs(
                b.control(studio::OrbitLoom::depth).convertFrom0to1(b.control(studio::OrbitLoom::depth).getValue()) -
                42.f) < .1f,
            "State recall failed");
        const auto first = a.normalized(studio::orbitLoom::factory.front().values);
        for (size_t i = 0; i < first.size(); ++i)
            a.control(i).setValueNotifyingHost(first[i]);
        std::unique_ptr<juce::AudioProcessorEditor> editor(a.createEditor());
        require(editor != nullptr, "Editor missing");
        editor->setVisible(true);
        const auto before = editor->createComponentSnapshot(editor->getLocalBounds());
        for (int block = 0; block < 10; ++block)
        {
            x.clear();
            a.processBlock(x, midi);
        }
        require(studio::deviceChecks::differentPixels(before,
                                                      editor->createComponentSnapshot(editor->getLocalBounds())) > 500,
                "Live display did not follow phase");
        require(x.getMagnitude(0, 4096) < .0001f, "Tail failed to decay");
        for (const auto &patch : studio::orbitLoom::factory)
        {
            auto normalized = a.normalized(patch.values);
            for (size_t i = 0; i < normalized.size(); ++i)
                a.control(i).setValueNotifyingHost(normalized[i]);
            a.reset();
            x.clear();
            x.setSample(0, 0, .5f);
            a.processBlock(x, midi);
            require(x.getMagnitude(0, 4096) > .01f && x.getMagnitude(0, 4096) < 1.f, "Invalid factory patch level");
        }
        if (argc > 1)
        {
            for (size_t i = 0; i < first.size(); ++i)
                a.control(i).setValueNotifyingHost(first[i]);
            a.reset();
            for (int k = 0; k < 7; ++k)
            {
                x.clear();
                a.processBlock(x, midi);
            }
            juce::MemoryOutputStream png;
            require(juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()),
                                                              png),
                    "PNG encoding failed");
            require(juce::File::getCurrentWorkingDirectory()
                        .getChildFile(argv[1])
                        .getSiblingFile("OrbitLoom-live.png")
                        .replaceWithData(png.getData(), png.getDataSize()),
                    "Screenshot write failed");
        }
        std::puts("Orbit Loom deterministic audio, stereo motion, state recall and editor passed.");
        return 0;
    }
    catch (const std::exception &e)
    {
        std::fprintf(stderr, "Orbit Loom: %s\n", e.what());
        return 1;
    }
}
