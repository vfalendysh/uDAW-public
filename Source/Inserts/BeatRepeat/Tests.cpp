#include "../DeviceEditorChecks.h"
#include "BeatRepeat.h"
#include <iostream>
#include <stdexcept>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr int rate = 48000;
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

struct Host
{
    Clock clock;
    std::unique_ptr<juce::AudioProcessor> processor {createPluginFilter()};
    juce::MidiBuffer midi;
    int block;

    explicit Host(int size = 89, bool offline = false) : block(size)
    {
        processor->setPlayHead(&clock);
        processor->setNonRealtime(offline);
        processor->setRateAndBufferSizeDetails(rate, 512);
        processor->prepareToPlay(rate, 512);
    }

    juce::RangedAudioParameter& parameter(const char* id)
    {
        for (auto* item : processor->getParameters())
            if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(item); p && p->paramID == id)
                return *p;
        throw std::runtime_error(id);
    }

    void set(const char* id, float value)
    {
        auto& p = parameter(id);
        p.beginChangeGesture();
        p.setValueNotifyingHost(p.convertTo0to1(value));
        p.endChangeGesture();
    }

    enum class Timing { steady, tempoChange, cycle };

    void play(Audio& audio, int begin, int end, int grid, bool held, Timing timing = Timing::steady)
    {
        auto& gate = parameter("trigger");
        auto& division = parameter("division");
        auto& pos = clock.position;
        pos.setIsPlaying(true);
        pos.setIsLooping(timing == Timing::cycle);
        pos.setLoopPoints(juce::AudioPlayHead::LoopPoints{0., 2.});
        while (begin < end)
        {
            const auto frame = timing == Timing::cycle ? begin % rate : begin;
            int count = std::min(block, end - begin);
            if (timing == Timing::cycle) count = std::min(count, rate - frame);
            if (timing == Timing::tempoChange && frame < 72000) count = std::min(count, 72000 - frame);
            const auto faster = timing == Timing::tempoChange && frame >= 72000;
            pos.setTimeInSamples(frame);
            pos.setBpm(faster ? 150. : 120.);
            pos.setPpqPosition(faster ? 3. + (frame - 72000) / 19200. : frame / 24000.);

            // Apply then restore the automation values for each host block.
            const auto old = division.getValue();
            division.setValue(division.convertTo0to1(static_cast<float>(grid)));
            gate.setValue(held ? 1.f : 0.f);
            Audio part(audio.getArrayOfWritePointers(), 2, begin, count);
            processor->processBlock(part, midi);
            gate.setValue(0.f);
            division.setValue(old);
            begin += count;
        }
    }
};

Audio pulse(int frames)
{
    Audio audio(2, frames);
    audio.clear();
    audio.setSample(0, 0, 1);
    audio.setSample(1, 0, -.5f);
    return audio;
}

void checkTrain(const Audio& audio, std::array<int, 8> starts, int end)
{
    int count = 0;
    for (int i = 1; i < end; ++i)
    {
        const auto left = audio.getSample(0, i), right = audio.getSample(1, i);
        if (left == 0 && right == 0) continue;
        require(count < 8 && i == starts[static_cast<size_t>(count)], "Incorrect repeat boundary");
        require(left == 1 && right == -.5f, "Incorrect repeated sample");
        ++count;
        std::cout << ' ' << i;
    }
    require(count == 8, "Expected exactly eight hits");
    require(audio.getSample(0, end) == .75f && audio.getSample(1, end) == -.25f, "Stream did not resume");
    std::cout << ", release " << end << '\n';
}

void automation()
{
    Host live, offline(512, true);
    live.set("mode", 0);
    live.set("tighten", 0);
    live.set("fade", 0);
    live.set("decay", 0);
    juce::MemoryBlock patch;
    live.processor->getStateInformation(patch);
    offline.processor->setStateInformation(patch.getData(), static_cast<int>(patch.getSize()));
    juce::MemoryBlock restored;
    offline.processor->getStateInformation(restored);
    require(patch == restored, "Recall mismatch");

    // Host switches 120 -> 150 bpm halfway through the third hit.
    constexpr std::array starts {24000, 48000, 66000, 76800, 84000, 88800, 92400, 94800};
    constexpr int end = 96000;
    const auto render = [&](Host& host) {
        auto audio = pulse(end + 1024);
        audio.setSample(0, end, .75f);
        audio.setSample(1, end, -.25f);
        constexpr auto timing = Host::Timing::tempoChange;
        host.play(audio, 0, starts.front(), 0, false, timing);
        for (size_t i = 0; i < starts.size(); ++i)
            host.play(audio, starts[i], i == 7 ? end : starts[i + 1], static_cast<int>(i), true, timing);
        host.play(audio, end, audio.getNumSamples(), 7, false, timing);
        return audio;
    };
    const auto a = render(live), b = render(offline);
    std::cout << "Automation at 120 and 150 bpm";
    checkTrain(a, starts, end);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < a.getNumSamples(); ++i)
            require(a.getSample(ch, i) == b.getSample(ch, i), "Offline automation differs");
}

void oneShot()
{
    Host host;
    host.set("fade", 0);
    host.set("decay", 0);
    auto audio = pulse(72000);
    audio.setSample(0, 66000, .75f);
    audio.setSample(1, 66000, -.25f);
    constexpr auto cycle = Host::Timing::cycle;
    host.play(audio, 0, 9000, 2, false, cycle);
    host.play(audio, 9000, 9128, 2, true, cycle);
    host.play(audio, 9128, 72000, 2, false, cycle);
    std::cout << "Quantized one-shot across cycle";
    checkTrain(audio, {12000, 24000, 34500, 43500, 51000, 57000, 61500, 64500}, 66000);
}

void recovery()
{
    Host host(64);
    host.set("mode", 0);
    Audio audio(2, 26000);
    audio.clear();
    for (int i = 0; i < 12000; ++i) audio.setSample(0, i, 1);
    host.play(audio, 0, 12000, 2, false);
    host.play(audio, 12000, 12512, 2, true);
    host.play(audio, 12512, 13200, 2, false);
    require(audio.getSample(0, 12511) == 1 && audio.getSample(0, 12700) == 0, "Early hold release");
    for (int i = 12512; i < 12700; ++i)
        require(std::abs(audio.getSample(0, i) - audio.getSample(0, i - 1)) < .012f, "Clicked release");

    host.play(audio, 0, 12000, 2, false);
    host.play(audio, 12000, 12512, 2, true);
    audio.clear();
    host.play(audio, 0, 12000, 2, true);
    require(audio.getMagnitude(0, 12000) == 0, "Pre-seek audio leaked");
    audio.setSample(0, 0, .75f);
    host.processor->processBlockBypassed(audio, host.midi);
    require(audio.getSample(0, 0) == .75f, "Bypass changed input");
    host.set("mix", 0);
    host.play(audio, 0, 12000, 2, false);
    host.play(audio, 12000, 24000, 2, true);
    require(audio.getSample(0, 0) == .75f && audio.getMagnitude(1, 23999) == 0, "Dry mix changed input");
    std::cout << "Hold, release, seek, bypass, dry and silence passed\n";
}

juce::Button* triggerPad(juce::Component& component)
{
    if (component.getComponentID() == "repeat-trigger") return dynamic_cast<juce::Button*>(&component);
    for (auto* child : component.getChildren())
        if (auto* found = triggerPad(*child)) return found;
    return nullptr;
}

void adjacentTaps()
{
    Host host(64);
    host.set("fade", 0);
    auto audio = pulse(24512);
    audio.setSample(0, 12000, .6f);
    std::unique_ptr<juce::AudioProcessorEditor> editor(host.processor->createEditor());
    require(editor != nullptr, "Missing editor");
    auto* pad = triggerPad(*editor);
    require(pad != nullptr, "Missing trigger button");
    const auto tap = [pad] {
        pad->setState(juce::Button::buttonDown);
        pad->setState(juce::Button::buttonNormal);
    };
    host.play(audio, 0, 12000, 2, false);
    tap();
    host.play(audio, 12000, 12064, 2, false);
    tap();
    host.play(audio, 12064, audio.getNumSamples(), 2, false);
    require(audio.getSample(0, 12000) == 1.f && audio.getSample(0, 24000) == .6f,
            "Adjacent editor taps did not capture two slices");
}

void snapshot(const char* path)
{
    Host host;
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
        automation();
        oneShot();
        recovery();
        adjacentTaps();
        if (argc > 1) snapshot(argv[1]);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "PL-050 failure: " << e.what() << '\n';
        return 1;
    }
}
