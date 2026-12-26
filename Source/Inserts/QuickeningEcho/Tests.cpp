#include "../DeviceEditorChecks.h"
#include "QuickeningEcho.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using Audio = juce::AudioBuffer<float>;

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Clock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    PositionInfo position;
};

struct Fixture
{
    Clock clock;
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    juce::MidiBuffer midi;

    Fixture(double rate, double bpm, bool offline = false)
    {
        clock.position.setIsPlaying(true);
        clock.position.setBpm(bpm);
        processor->setPlayHead(&clock);
        processor->setNonRealtime(offline);
        processor->setRateAndBufferSizeDetails(rate, 512);
        processor->prepareToPlay(rate, 512);
    }

    void set(const char* id, float value)
    {
        for (auto* item : processor->getParameters())
            if (auto* param = dynamic_cast<juce::RangedAudioParameter*>(item); param && param->paramID == id)
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost(param->convertTo0to1(value));
                param->endChangeGesture();
                return;
            }
        throw std::runtime_error(id);
    }

    void render(Audio& audio, int block, int start = 0)
    {
        for (int i = 0; i < audio.getNumSamples(); i += block)
        {
            clock.position.setTimeInSamples(start + i);
            Audio slice(audio.getArrayOfWritePointers(), 2, i, std::min(block, audio.getNumSamples() - i));
            processor->processBlock(slice, midi);
        }
    }
};

Audio impulse(int frames)
{
    Audio audio(2, frames);
    audio.clear();
    audio.setSample(0, 0, 1);
    audio.setSample(1, 0, -.5f);
    return audio;
}

void impulseTrain(int rate, double bpm, int ratio)
{
    Fixture fixture(rate, bpm);
    fixture.set("division", 4);
    fixture.set("ratio", static_cast<float>(ratio));
    fixture.set("step", 6);
    fixture.set("feedback", 90);
    fixture.set("mix", 100);
    const int tail = juce::roundToInt(fixture.processor->getTailLengthSeconds() * rate);
    auto audio = impulse(tail + rate / 2);
    fixture.render(audio, 127);
    std::cout << "Impulse " << rate << " Hz, " << bpm << " bpm. Repeat samples";
    int hits = 0;
    double time = 0, interval = 60 / bpm;
    float gain = 1.f / (1 + .9f + .81f + .729f);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const float left = audio.getSample(0, i), right = audio.getSample(1, i);
        if (left == 0 && right == 0) continue;
        time += interval;
        interval *= ratio * .01;
        require(i < tail && std::abs(i - juce::roundToInt(time * rate)) <= 1, "Incorrect echo timing or tail");
        require(std::abs(left - gain) < 1.e-5f && std::abs(right + .5f * gain) < 1.e-5f, "Feedback gain or stereo link");
        gain *= .9f;
        std::cout << ' ' << i;
        ++hits;
    }
    require(hits == 4, "Expected exactly four repeats");
    std::cout << ", silent after tail\n";
}

double frequency(const Audio& audio, int offset, int rate)
{
    int count = 0;
    double first = 0, last = 0;
    for (int i = offset + rate / 20; i < offset + rate * 14 / 100; ++i)
    {
        const auto a = audio.getSample(0, i - 1), b = audio.getSample(0, i);
        if (a <= 0 && b > 0)
        {
            last = i - static_cast<double>(b) / (b - a);
            if (++count == 1) first = last;
        }
    }
    require(count >= 8, "Insufficient pitched cycles");
    return (count - 1) * rate / (last - first);
}

void pitchAndRecall(int rate, int step)
{
    Fixture live(rate, 90), restored(rate, 90, true);
    live.set("division", 0);
    live.set("time", 500);
    live.set("ratio", 80);
    live.set("step", static_cast<float>(step));
    live.set("feedback", 80);
    live.set("mix", 100);

    juce::MemoryBlock state;
    live.processor->getStateInformation(state);
    restored.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MemoryBlock recalled;
    restored.processor->getStateInformation(recalled);
    require(state == recalled, "Patch did not round-trip");

    Audio audio(2, rate * 2);
    audio.clear();
    for (int i = 0; i < rate * 15 / 100; ++i)
        audio.setSample(0, i, static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 400 * i / rate)));
    Audio bounce;
    bounce.makeCopyOf(audio);
    live.render(audio, 73);
    restored.render(bounce, 512);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        require(audio.getSample(0, i) == bounce.getSample(0, i), "Live and offline output differ");
        require(audio.getSample(1, i) == 0 && bounce.getSample(1, i) == 0, "Stereo crosstalk");
    }
    double time = 0, interval = .5;
    std::cout << "Pitch step " << step << " st at " << rate << " Hz. Repeat frequencies";
    for (int i = 1; i <= 4; ++i)
    {
        time += interval;
        interval *= .8;
        const auto actual = frequency(audio, juce::roundToInt(time * rate), rate);
        const auto expected = 400 * std::exp2(step * i / 12.);
        require(std::abs(actual / expected - 1.) < .01, "Pitch increment outside tolerance");
        std::cout << ' ' << actual;
    }
    std::cout << ", offline recall matches\n";
}

void transitions()
{
    Fixture fixture(48000, 120);
    fixture.set("mix", 0);
    auto audio = impulse(256);
    fixture.render(audio, 64);
    require(audio.getSample(0, 0) == 1 && audio.getSample(1, 0) == -.5f, "Dry mix");

    fixture.set("mix", 100);
    fixture.processor->processBlockBypassed(audio, fixture.midi);
    require(audio.getSample(0, 0) == 1 && audio.getSample(1, 0) == -.5f, "Bypass");
    Audio gap(2, 48000);
    gap.clear();
    fixture.render(gap, 256, 256);
    require(gap.getMagnitude(0, 48000) == 0, "Bypassed history leaked");
    fixture.render(audio, 128, 48256);
    fixture.render(gap, 256, 0);
    require(gap.getMagnitude(0, 48000) == 0, "Pre-seek echo leaked");

    fixture.set("feedback", 90);
    for (int block = 0; block < 400; ++block)
    {
        if (block == 200) fixture.clock.position.setBpm(170.);
        fixture.set("step", static_cast<float>(block % 13 - 6));
        fixture.set("ratio", static_cast<float>(50 + block % 46));
        for (int i = 0; i < 256; ++i)
        {
            audio.setSample(0, i, i % 2 == 0 ? 1.f : -1.f);
            audio.setSample(1, i, .9f);
        }
        fixture.render(audio, 256, 48000 + block * 256);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 256; ++i)
                require(std::abs(audio.getSample(ch, i)) <= 1.00001f, "Unbounded feedback");
    }
    std::cout << "Dry, bypass, seek, tempo and automated level checks passed\n";
}

void snapshot(const char* path)
{
    Fixture fixture(48000, 120);
    std::unique_ptr<juce::AudioProcessorEditor> editor(fixture.processor->createEditor());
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
        impulseTrain(44100, 120, 75);
        impulseTrain(48000, 25, 95);
        pitchAndRecall(44100, -3);
        pitchAndRecall(48000, 3);
        transitions();
        if (argc > 1) snapshot(argv[1]);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "PL-040 failure: " << e.what() << '\n';
        return 1;
    }
}
