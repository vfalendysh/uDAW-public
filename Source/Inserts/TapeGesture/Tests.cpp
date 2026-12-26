#include "../DeviceEditorChecks.h"
#include "TapeGesture.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using Audio = juce::AudioBuffer<float>;
using Gesture = studio::tape::Gesture;
constexpr double turn = juce::MathConstants<double>::twoPi;

void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

struct Clock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    PositionInfo position;
};

struct Deck
{
    Clock clock;
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    juce::MidiBuffer midi;
    int rate;
    double bpm = 120;

    explicit Deck(int sampleRate, bool offline = false) : rate(sampleRate)
    {
        processor->setPlayHead(&clock);
        processor->setNonRealtime(offline);
        processor->setRateAndBufferSizeDetails(rate, 512);
        processor->prepareToPlay(rate, 512);
    }

    juce::RangedAudioParameter& param(const char* id)
    {
        for (auto* item : processor->getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(item); p && p->paramID == id)
                return *p;
        throw std::runtime_error(id);
    }

    void set(const char* id, float value)
    {
        auto& p = param(id);
        p.beginChangeGesture();
        p.setValueNotifyingHost(p.convertTo0to1(value));
        p.endChangeGesture();
    }

    void run(Audio& audio, int start, int end, int block, bool gate = false, bool loop = false)
    {
        auto& trigger = param("trigger");
        clock.position.setIsPlaying(true);
        clock.position.setBpm(bpm);
        clock.position.setIsLooping(loop);
        clock.position.setLoopPoints(juce::AudioPlayHead::LoopPoints{0, 2});
        while (start < end)
        {
            const auto at = loop ? start % rate : start;
            auto frames = std::min(block, end - start);
            if (loop) frames = std::min(frames, rate - at);
            clock.position.setTimeInSamples(at);
            clock.position.setPpqPosition(at * bpm / (60. * rate));
            Audio slice(audio.getArrayOfWritePointers(), 2, start, frames);
            // Exercise uDAW's temporary block automation and restoration.
            trigger.setValue(gate ? 1.f : 0.f);
            processor->processBlock(slice, midi);
            trigger.setValue(0.f);
            start += frames;
        }
    }
};

void slowdown(int rate)
{
    Deck deck(rate);
    Audio audio(2, 2 * rate);
    const auto tone = [=](int i) { return static_cast<float>(.8 * std::sin(turn * 440 * i / rate)); };
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        audio.setSample(0, i, tone(i));
        audio.setSample(1, i, -tone(i));
    }
    const int launch = rate / 4, duration = rate / 2;
    deck.run(audio, 0, launch, 123);
    deck.run(audio, launch, rate, 123, true);
    deck.run(audio, rate, 2 * rate, 123);
    std::cout << "Brake " << rate << " Hz. Measured";
    for (const auto fraction : {.2, .5, .7})
    {
        const auto centre = launch + juce::roundToInt(fraction * duration);
        int count = 0;
        double first = 0, last = 0;
        for (int i = centre - rate / 40; i < centre + rate / 40; ++i)
        {
            const auto a = audio.getSample(0, i - 1), b = audio.getSample(0, i);
            if (a <= 0 && b > 0)
            {
                last = i - static_cast<double>(b) / (b - a);
                if (++count == 1) first = last;
            }
        }
        require(count >= 3, "Missing tape tone");
        const auto measured = (count - 1) * rate / (last - first);
        const auto expected = 440 * (1 - ((last + first) * .5 - launch) / (.85 * duration));
        require(std::abs(measured - expected) < 1, "Pitch did not follow playback speed");
        std::cout << ' ' << measured;
    }
    const int silent = launch + duration * 9 / 10;
    require(audio.getMagnitude(silent, rate - silent) == 0, "Stop did not mute while held");
    for (int i = 1; i < 2 * rate; ++i)
    {
        const auto value = audio.getSample(0, i);
        require(std::abs(value - audio.getSample(0, i - 1)) < .06f, "Discontinuous brake or release");
        require(audio.getSample(1, i) == -value, "Unlinked channels");
        if (i < launch || i > rate + rate / 40) require(value == tone(i), "Live stream did not resume");
    }
    std::cout << " Hz, silence and release verified\n";
}

void loopAndRecall(Gesture gesture)
{
    constexpr int rate = 48000, launch = rate * 3 / 4, duration = rate / 2;
    Deck live(rate), bounce(rate, true);
    live.set("gesture", static_cast<float>(gesture));
    live.set("fade", 9);
    juce::MemoryBlock state;
    live.processor->getStateInformation(state);
    bounce.processor->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    juce::MemoryBlock restored;
    bounce.processor->getStateInformation(restored);
    require(state == restored, "Gesture state changed on recall");

    const auto source = [](double t) { return static_cast<float>(.1 + .4 * t / rate); };
    const auto render = [&](Deck& deck, int block) {
        Audio audio(2, rate * 2);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample(0, i, source(i));
            audio.setSample(1, i, 0);
        }
        deck.run(audio, 0, launch, block, false, true);
        deck.run(audio, launch, launch + 128, block, true, true);
        deck.run(audio, launch + 128, rate * 2, block, false, true);
        return audio;
    };
    const auto a = render(live, 79), b = render(bounce, 512);
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        require(a.getSample(0, i) == b.getSample(0, i), "Export mismatch");
        require(a.getSample(1, i) == 0 && b.getSample(1, i) == 0, "Crosstalk");
        if (i > launch + duration + 480) require(a.getSample(0, i) == source(i), "One-shot did not return");
    }
    for (const auto part : {.4, .6})
    {
        const auto age = juce::roundToInt(duration * part);
        double expected = launch;
        switch (gesture)
        {
            case Gesture::stop: expected += age * (1 - part / 1.7); break;
            case Gesture::forward: expected += age - duration; break;
            case Gesture::reverse: expected -= age; break;
            case Gesture::scratch: expected += duration * (std::cos(turn * part) - 1) / turn; break;
        }
        require(std::abs(a.getSample(0, launch + age) - source(expected)) < .00001f, "Wrong position across loop");
    }
    std::cout << "Gesture " << static_cast<int>(gesture) << " matches across loop, state and export\n";
}

void transport()
{
    constexpr int rate = 44100;
    Deck deck(rate);
    deck.bpm = 60;
    deck.set("division", 2);
    deck.set("gesture", 2);
    Audio audio(2, 2 * rate);
    audio.clear();
    for (int i = 0; i < rate; ++i) audio.setSample(0, i, 1.f);
    deck.run(audio, 0, rate, 512);
    deck.run(audio, rate, 2 * rate, 256, true);
    require(audio.getSample(0, rate + rate / 3) == 1, "Tempo division ignored");
    require(audio.getSample(0, rate + rate / 2 + 2) == 0, "Held trigger retriggered");
    deck.run(audio, 0, rate / 2, 256);
    deck.run(audio, rate / 2, rate / 2 + 1024, 256, true);
    audio.clear();
    deck.run(audio, 0, rate / 2, 128);
    require(audio.getMagnitude(0, rate / 2) == 0, "Stale pre-seek material");

    audio.setSample(0, 0, .75f);
    deck.processor->processBlockBypassed(audio, deck.midi);
    require(audio.getSample(0, 0) == .75f, "Bypass modified input");
    deck.set("mix", 0);
    deck.run(audio, 0, rate / 2, 128);
    deck.run(audio, rate / 2, rate, 128, true);
    require(audio.getSample(0, 0) == .75f && audio.getMagnitude(1, rate - 1) == 0, "Dry output changed");
    std::cout << "Tempo, held trigger, seek, bypass and dry checks passed\n";
}

void bounds()
{
    constexpr int rate = 48000;
    Deck deck(rate);
    deck.set("division", 4);
    deck.set("gesture", 2);
    deck.set("speed", 200);
    deck.bpm = 50;
    Audio audio(2, 13 * rate);
    audio.clear();
    for (int i = 0; i < 8 * rate; ++i) audio.setSample(0, i, i % 7 == 0 ? -1.f : 1.f);
    deck.run(audio, 0, rate * 8, 512);
    deck.run(audio, rate * 8, rate * 13, 127, true);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        require(std::abs(audio.getSample(0, i)) <= 1.00001f, "Unbounded sample");
    require(audio.getMagnitude(11 * rate, rate) == 0, "Unbounded gesture tail");
    std::cout << "Maximum travel and ring wrap verified\n";
}

void snapshot(const char* path)
{
    Deck deck(48000);
    std::unique_ptr<juce::AudioProcessorEditor> editor(deck.processor->createEditor());
    require(editor != nullptr && !editor->getLocalBounds().isEmpty(), "Missing editor");
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
    juce::MemoryOutputStream stream;
    require(juce::PNGImageFormat().writeImageToStream(image, stream), "PNG encoding failed");
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(path));
    require(file.replaceWithData(stream.getData(), stream.getDataSize()), "PNG write failed");
    std::cout << "Editor " << image.getWidth() << " x " << image.getHeight() << '\n';
}

juce::Button* findTrigger(juce::Component& component)
{
    if (component.getComponentID() == "tape-trigger") return dynamic_cast<juce::Button*>(&component);
    for (auto* child : component.getChildren())
        if (auto* found = findTrigger(*child)) return found;
    return nullptr;
}

void triggerButton()
{
    Deck deck(48000);
    std::unique_ptr<juce::AudioProcessorEditor> editor(deck.processor->createEditor());
    auto* pad = findTrigger(*editor);
    require(pad != nullptr, "Missing trigger button");
    const auto tap = [&] {
        pad->setState(juce::Button::buttonDown);
        require(deck.param("trigger").getValue() == 1, "Pad press did not reach host");
        pad->setState(juce::Button::buttonNormal);
        require(deck.param("trigger").getValue() == 0, "Pad release did not rearm");
    };
    deck.set("division", 0);
    deck.set("time", 80);
    deck.set("fade", 2);
    Audio audio(2, 17000);
    for (int ch = 0; ch < 2; ++ch)
        std::fill_n(audio.getWritePointer(ch), audio.getNumSamples(), .5f);
    constexpr int first = 12000, second = first + 256, firstRelease = first + 3840 + 96;
    deck.run(audio, 0, first, 127);
    tap();
    deck.run(audio, first, second, second - first);
    tap();
    deck.run(audio, second, audio.getNumSamples(), 89);
    require(audio.getSample(0, firstRelease) == 0.f && audio.getSample(0, 16800) == .5f,
            "Adjacent quick editor taps did not launch two stops");
    std::cout << "Adjacent trigger taps reached host and relaunched playback\n";
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        slowdown(44100);
        slowdown(48000);
        for (const auto gesture : {Gesture::forward, Gesture::stop, Gesture::reverse, Gesture::scratch})
            loopAndRecall(gesture);
        transport();
        bounds();
        triggerButton();
        if (argc > 1) snapshot(argv[1]);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "PL-049/051 failure: " << e.what() << '\n';
        return 1;
    }
}
