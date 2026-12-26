#include "../DeviceEditorChecks.h"
#include "OpticalLevel.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Effect = studio::OpticalLevel;
using Audio = juce::AudioBuffer<float>;

void check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

std::unique_ptr<Effect> makePlugin()
{
    std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    auto* effect = dynamic_cast<Effect*>(plugin.get());
    check(effect != nullptr, "VST3 entry point");
    plugin.release();
    return std::unique_ptr<Effect>(effect);
}

juce::AudioParameterFloat& control(Effect& fx, int index)
{
    return dynamic_cast<juce::AudioParameterFloat&>(*fx.getParameters()[index]);
}

Audio pair(int frames, float l, float r)
{
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        audio.setSample(0, i, l);
        audio.setSample(1, i, r);
    }
    return audio;
}

Audio signal(int frames)
{
    Audio audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const float mid = .4f * std::sin(.054f * i) + .2f * std::cos(.073f * i);
        const float side = .16f * std::cos(.094f * i);
        audio.setSample(0, i, mid + side);
        audio.setSample(1, i, mid - side);
    }
    return audio;
}

void process(Effect& fx, Audio& audio, int block = 512, bool bypass = false)
{
    juce::MidiBuffer midi;
    for (int offset = 0; offset < audio.getNumSamples(); offset += block)
    {
        Audio chunk(audio.getArrayOfWritePointers(), 2, offset, std::min(block, audio.getNumSamples() - offset));
        if (bypass) fx.processBlockBypassed(chunk, midi);
        else fx.processBlock(chunk, midi);
    }
}

void checkEqual(const Audio& a, const Audio& b, const char* message)
{
    for (int channel = 0; channel < 2; ++channel)
        check(std::equal(a.getReadPointer(channel), a.getReadPointer(channel) + a.getNumSamples(),
                         b.getReadPointer(channel)), message);
}

struct Recovery
{
    float initial, tail;
    double halfMs;
};

Recovery pulseResponse(Effect& fx, double rate, int lengthMs)
{
    fx.reset();
    const int duration = juce::roundToInt(rate * .001 * lengthMs);
    auto pulse = pair(duration, .8f, .04f);
    process(fx, pulse, 127);
    for (int i = 0; i < duration; ++i)
        check(std::abs(pulse.getSample(0, i) / .8f - pulse.getSample(1, i) / .04f) < 1.e-6f,
              "unequal gain across stereo image");
    const float initial = -juce::Decibels::gainToDecibels(pulse.getSample(1, duration - 1) / .04f);
    auto pilot = pair(static_cast<int>(rate), .04f, .04f);
    process(fx, pilot);
    const auto reduction = [&](int i) {
        return -juce::Decibels::gainToDecibels(pilot.getSample(0, i) / .04f);
    };
    int half = 0;
    while (half < pilot.getNumSamples() && reduction(half) > .5f * initial) ++half;
    const auto tail = reduction(juce::roundToInt(rate * .25));
    const auto halfMs = half * 1000.0 / rate;
    std::printf("%.0f Hz, %d ms pulse: %.2f dB initial, %.1f ms half recovery, %.2f dB after 250 ms\n",
                rate, lengthMs, initial, halfMs, tail);
    return {initial, tail, halfMs};
}

void checkMemory(Effect& fx, double rate, Recovery brief, Recovery held)
{
    juce::MemoryBlock legacy;
    {
        juce::MemoryOutputStream stream(legacy, false);
        stream.writeInt(1);
        for (int i = 0; i < 6; ++i) stream.writeFloat(fx.getParameters()[i]->getValue());
    }
    control(fx, 6) = 0.f;
    check(pulseResponse(fx, rate, 1200).tail < held.tail - 2, "zero memory must remove sustained hold");
    control(fx, 6) = 65.f;
    control(fx, 7) = 20.f;
    check(pulseResponse(fx, rate, 100).tail > brief.tail + 1, "faster charge must respond to short pulses");
    control(fx, 7) = 320.f;
    control(fx, 8) = 1.f;
    check(pulseResponse(fx, rate, 1200).tail < held.tail - 1, "shorter memory recovery");

    control(fx, 6) = 83.f;
    control(fx, 7) = 80.f;
    control(fx, 8) = 9.f;
    juce::MemoryBlock state;
    fx.getStateInformation(state);
    auto copy = makePlugin();
    copy->prepareToPlay(rate, 512);
    copy->setNonRealtime(true);
    copy->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto live = pulseResponse(fx, rate, 500);
    const auto offline = pulseResponse(*copy, rate, 500);
    check(live.tail == offline.tail && live.halfMs == offline.halfMs && control(*copy, 6).get() == 83 &&
          control(*copy, 7).get() == 80 && control(*copy, 8).get() == 9, "advanced state or offline mismatch");
    fx.setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
    const auto original = pulseResponse(fx, rate, 1200);
    check(control(fx, 6).get() == 65 && control(fx, 7).get() == 320 && control(fx, 8).get() == 6 &&
          original.tail == held.tail && original.halfMs == held.halfMs, "legacy memory defaults");
}

void checkDsp(double rate)
{
    auto fx = makePlugin();
    fx->prepareToPlay(rate, 512);
    constexpr std::array ids {"threshold", "ratio", "attack", "recovery", "mix", "output",
                              "memoryAmount", "memoryCharge", "recoveryMultiplier"};
    check(fx->getParameters().size() == static_cast<int>(ids.size()) && fx->getLatencySamples() == 0, "control count or delay");
    for (int i = 0; i < static_cast<int>(ids.size()); ++i)
        check(control(*fx, i).paramID == ids[static_cast<size_t>(i)] && fx->getParameters()[i]->isAutomatable(),
              "automatable parameter ID");
    const auto brief = pulseResponse(*fx, rate, 100);
    const auto held = pulseResponse(*fx, rate, 1200);
    check(brief.initial > 9 && std::abs(held.initial - brief.initial) < .05f, "unequal initial reduction");
    check(brief.halfMs > 75 && brief.halfMs < 95 && held.halfMs > 2 * brief.halfMs &&
          held.halfMs < 400 && held.tail > brief.tail + 2, "duration-sensitive recovery");
    checkMemory(*fx, rate, brief, held);
    control(*fx, 3) = 60.f;
    check(pulseResponse(*fx, rate, 100).halfMs < .65 * brief.halfMs, "recovery control");

    const auto dry = signal(6113);
    auto bypass = dry;
    process(*fx, bypass, 37, true);
    checkEqual(dry, bypass, "bypass null");
    auto quiet = pair(1024, 0, 0);
    process(*fx, quiet);
    check(quiet.getMagnitude(0, 1024) == 0, "silence");
    control(*fx, 4) = 0.f;
    fx->reset();
    auto unmixed = dry;
    process(*fx, unmixed);
    checkEqual(dry, unmixed, "dry null");
    control(*fx, 0) = -22.f;
    control(*fx, 4) = 75.f;
    control(*fx, 5) = 2.f;
    juce::MemoryBlock state;
    fx->getStateInformation(state);
    auto clone = makePlugin();
    clone->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    clone->setNonRealtime(true);
    clone->prepareToPlay(rate, 512);
    fx->reset();
    auto live = dry;
    auto offline = dry;
    process(*fx, live);
    process(*clone, offline, 109);
    checkEqual(live, offline, "state, offline or block size mismatch");

    fx->reset();
    auto steady = pair(512, .03f, .03f);
    process(*fx, steady);
    const float last = steady.getSample(0, 511);
    control(*fx, 5) = -6.f;
    auto automated = pair(2048, .03f, .03f);
    process(*fx, automated);
    check(std::abs(automated.getSample(0, 0) - last) < .001f &&
          std::abs(automated.getSample(0, 2047) - .03f * juce::Decibels::decibelsToGain(-6.f)) < 1.e-6f,
          "output automation");
}

template<class T>
T* find(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id) return dynamic_cast<T*>(child);
        if (auto* match = find<T>(*child, id)) return match;
    }
    return nullptr;
}

void checkEditor(const char* png)
{
    auto fx = makePlugin();
    fx->prepareToPlay(48000, 512);
    for (const int duration : {70, 360, 120, 760, 80, 940})
    {
        auto pulse = pair(duration * 48, .7f, .05f);
        process(*fx, pulse);
        auto quiet = pair(220 * 48, .05f, .05f);
        process(*fx, quiet);
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    check(editor && find<juce::Button>(*editor, "plugin-about"), "stock editor");
    auto* meter = find<studio::PluginGraph>(*editor, "optical-response");
    check(meter && meter->getWidth() >= 480 && meter->getHeight() >= 164, "meter bounds");
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
    check(image.isValid(), "editor snapshot");
    if (png)
    {
        auto stream = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(png)).createOutputStream();
        check(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
              juce::PNGImageFormat().writeImageToStream(image, *stream), "writing editor preview");
    }
    const auto click = [&](const char* id) {
        auto* button = find<juce::Button>(*editor, id);
        check(button && button->isVisible() && button->onClick, id);
        button->onClick();
    };
    editor->setVisible(true);
    auto* settings = find<juce::Button>(*editor, "advanced-settings");
    check(settings && settings->getWantsKeyboardFocus() && settings->onClick, "advanced page switch");
    const auto show = [&](bool advanced) {
        const auto bounds = editor->getLocalBounds();
        settings->setToggleState(advanced, juce::sendNotificationSync);
        check(meter->isVisible() != advanced && editor->getLocalBounds() == bounds, "in-place page switch");
    };
    const auto capture = [&](const char* suffix) {
        int count = 0;
        juce::TextButton* drawer = nullptr;
        check(studio::deviceChecks::inspect(*editor, drawer, count) && drawer, "advanced header and controls");
        if (!png) return;
        auto file = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(png));
        auto stream = file.getSiblingFile(file.getFileNameWithoutExtension() + suffix).createOutputStream();
        check(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
              juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream),
              "writing advanced snapshot");
    };
    show(true);
    capture("-advanced.png");
    auto* amount = find<juce::Slider>(*editor, "memoryAmount-dial");
    auto* charge = find<juce::Slider>(*editor, "memoryCharge-dial");
    auto* recovery = find<juce::Slider>(*editor, "recoveryMultiplier-dial");
    check(amount && charge && recovery, "memory controls");
    for (auto* knob : {amount, charge, recovery})
    {
        const auto bounds = editor->getLocalArea(knob, knob->getLocalBounds());
        auto* hit = editor->getComponentAt(bounds.getCentre());
        check(knob->getWantsKeyboardFocus() && hit && (hit == knob || knob->isParentOf(hit)), "memory dial access");
    }
    amount->setValue(90, juce::sendNotificationSync);
    charge->setValue(60, juce::sendNotificationSync);
    recovery->setValue(10, juce::sendNotificationSync);
    click("effect-factory-presets");
    capture("-advanced-open.png");
    show(false);
    check(editor->getWidth() == 1000 && control(*fx, 6).get() == 65, "page switch committed changes");
    show(true);
    check(amount->getValue() == 90 && charge->getValue() == 60 && std::abs(recovery->getValue() - 10) < .001, "draft lost");
    click("effect-presets-cancel");
    check(amount->getValue() == 65 && charge->getValue() == 320 && std::abs(recovery->getValue() - 6) < .001, "cancel memory edits");
    amount->setValue(88, juce::sendNotificationSync);
    show(false);
    click("effect-presets-use");
    check(control(*fx, 6).get() == 88, "apply advanced changes from quick controls");
    auto* search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto* list = find<juce::ListBox>(*editor, "effect-presets-results");
    check(search && list && list->getListBoxModel() && list->getListBoxModel()->getNumRows() == 10, "factory library");
    search->setText("Light Touch", false);
    search->onTextChange();
    check(list->getListBoxModel()->getNumRows() == 1, "factory preset search");
    list->selectRow(0);
    const auto compressed = [&] {
        fx->reset();
        auto block = pair(12000, .8f, -.8f);
        process(*fx, block);
        return block.getSample(0, 11999);
    };
    const float preview = compressed();
    check(preview > .5f && control(*fx, 0).get() == -18, "preview must not change host state");
    fx->setNonRealtime(true);
    check(compressed() < .3f, "offline render must ignore preview");
    fx->setNonRealtime(false);
    click("effect-presets-cancel");
    check(compressed() < .3f && control(*fx, 0).get() == -18, "cancel preview");
    list->deselectAllRows();
    list->selectRow(0);
    click("effect-presets-use");
    check(compressed() == preview && control(*fx, 0).get() == -12 && control(*fx, 6).get() == 65,
          "commit preview with original memory defaults");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        for (const double rate : {44100., 48000., 96000., 192000.})
        {
            checkDsp(rate);
        }
        checkEditor(argc > 1 ? argv[1] : nullptr);
        std::puts("PL-027 Optical Level recovery, linking, state, automation, presets and editor passed.");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-027: %s\n", e.what());
        return 1;
    }
}
