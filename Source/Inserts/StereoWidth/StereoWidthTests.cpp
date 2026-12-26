#include "../DeviceEditorChecks.h"
#include "StereoWidth.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Effect = studio::StereoWidth;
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

void checkDsp(double rate)
{
    auto instance = makePlugin();
    auto& fx = *instance;
    check(fx.getParameters().size() == 4 && control(fx, 0).paramID == "width" &&
          control(fx, 1).paramID == "trim", "parameter identity");
    fx.prepareToPlay(rate, 512);
    check(fx.getLatencySamples() == 0 && fx.getTailLengthSeconds() == 0, "latency or tail");
    const auto dry = signal(1027);
    auto audio = dry;
    process(fx, audio);
    checkEqual(dry, audio, "unity null");

    for (const float sign : {1.f, -1.f})
    {
        fx.reset();
        auto input = pair(333, .5f, .5f * sign);
        process(fx, input);
        check(fx.inputCorrelation() == sign && fx.outputCorrelation() == sign, "correlated pair");
    }
    for (const float right : {0.f, .5f})
    {
        auto noPair = pair(static_cast<int>(rate * .2), 0.f, right);
        process(fx, noPair);
        check(!fx.inputCorrelation() && !fx.outputCorrelation(), "silent channel should clear correlation");
    }

    control(fx, 0) = 0.f;
    fx.reset();
    audio = dry;
    process(fx, audio);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const float mid = .5f * (dry.getSample(0, i) + dry.getSample(1, i));
        check(audio.getSample(0, i) == mid && audio.getSample(1, i) == mid, "zero width mono fold");
    }
    check(fx.outputCorrelation() == 1.f, "post-processing meter");
    const auto widen = [&](int block) {
        control(fx, 0) = 0.f;
        fx.reset();
        auto start = pair(1, .5f, -.5f);
        process(fx, start);
        control(fx, 0) = 200.f;
        auto ramp = pair(2048, .5f, -.5f);
        process(fx, ramp, block);
        check(ramp.getSample(0, 0) > 0 && ramp.getSample(0, 0) < .01f &&
              ramp.getSample(0, 2047) == 1.f, "smoothed width automation");
        return ramp;
    };
    const auto regular = widen(512);
    checkEqual(regular, widen(17), "automation depends on block size");
    audio = dry;
    process(fx, audio);
    for (int i = 0; i < audio.getNumSamples(); ++i)
        check(std::abs((audio.getSample(0, i) + audio.getSample(1, i)) -
                       (dry.getSample(0, i) + dry.getSample(1, i))) < 1.e-6f, "mono sum changed");

    control(fx, 1) = -6.f;
    audio = dry;
    process(fx, audio, 257, true);
    checkEqual(dry, audio, "bypass null");
    juce::MemoryBlock state;
    fx.getStateInformation(state);
    auto restored = makePlugin();
    restored->prepareToPlay(rate, 512);
    restored->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    restored->setNonRealtime(true);
    auto offline = pair(256, .5f, -.5f);
    process(*restored, offline);
    check(std::abs(offline.getSample(0, 0) - juce::Decibels::decibelsToGain(-6.f)) < 1.e-6f,
          "offline restoration of width and output level");
    juce::MemoryBlock saved;
    restored->getStateInformation(saved);
    check(state == saved, "state round trip");
}

juce::AudioParameterChoice& expansion(Effect& fx)
{
    return dynamic_cast<juce::AudioParameterChoice&>(*fx.getParameters()[2]);
}

void checkExpansion(double rate)
{
    auto fx = makePlugin();
    fx->prepareToPlay(rate, 512);
    check(expansion(*fx).paramID == "expansion" && control(*fx, 3).paramID == "depth", "expansion IDs");
    check(expansion(*fx).getIndex() == 0, "default expansion must be off");
    const int frames = juce::roundToInt(rate * .1);
    for (const int mode : {1, 2})
    {
        expansion(*fx) = mode;
        control(*fx, 3) = 72.f;
        check(fx->getTailLengthSeconds() >= .019 && fx->getLatencySamples() == 0, "expansion timing");
        juce::MemoryBlock saved;
        fx->getStateInformation(saved);
        auto restored = makePlugin();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        restored->prepareToPlay(rate, 512);
        restored->setNonRealtime(true);
        for (const bool mono : {true, false})
        {
            auto dry = signal(frames);
            if (mono) dry.copyFrom(1, 0, dry, 0, 0, frames);
            auto live = dry;
            auto offline = dry;
            fx->reset();
            restored->reset();
            process(*fx, live);
            process(*restored, offline, 127);
            checkEqual(live, offline, "expansion state or offline render mismatch");
            double inputEnergy = 0, residualEnergy = 0, generatedEnergy = 0;
            for (int i = 0; i < frames; ++i)
            {
                const float original = .5f * (dry.getSample(0, i) + dry.getSample(1, i));
                const float fold = .5f * (live.getSample(0, i) + live.getSample(1, i));
                const float added = live.getSample(0, i) - dry.getSample(0, i);
                inputEnergy += original * original;
                residualEnergy += (fold - original) * (fold - original);
                generatedEnergy += added * added;
            }
            const double residual = 10 * std::log10(std::max(1.e-24, residualEnergy / inputEnergy));
            std::printf("%.0f Hz %s %s fold residual %.1f dB relative to original mid\n", rate,
                        mode == 1 ? "Space" : "Drift", mono ? "mono" : "stereo", residual);
            check(generatedEnergy > .001 * inputEnergy, "expansion did not generate side signal");
            check(residualEnergy < 1.e-12 * inputEnergy, "expansion changed the mono fold");
        }

        auto silence = pair(frames, 0.f, 0.f);
        process(*fx, silence);
        check(silence.getMagnitude(frames / 4, frames / 2) == 0, "expansion silence after tail");
        const auto dry = signal(frames);
        auto bypassed = dry;
        process(*fx, bypassed, 137, true);
        checkEqual(dry, bypassed, "expansion bypass");
        control(*fx, 3) = 0.f;
        fx->reset();
        auto zeroDepth = dry;
        process(*fx, zeroDepth);
        checkEqual(dry, zeroDepth, "zero depth null");
    }

    // Exercise a mode switch with a filled delay line. The side contribution
    // must enter gradually while the mono sum stays unchanged.
    auto input = signal(frames);
    expansion(*fx) = 1;
    control(*fx, 3) = 100.f;
    const auto original = input;
    process(*fx, input);
    check(std::abs(input.getSample(0, 0) - original.getSample(0, 0)) < .002f, "abrupt expansion switch");

    // Raw v1 block emitted by the original ParameterEffect serializer.
    juce::MemoryOutputStream legacy;
    legacy.writeInt(1);
    legacy.writeFloat(.75f);
    legacy.writeFloat(.625f);
    fx->setStateInformation(legacy.getData(), static_cast<int>(legacy.getDataSize()));
    check(control(*fx, 0).get() == 150 && control(*fx, 1).get() == -3 &&
          expansion(*fx).getIndex() == 0 && control(*fx, 3).get() == 40, "legacy PL-037 state migration");
    fx->reset();
    auto old = pair(frames, .75f, -.25f);
    process(*fx, old);
    const float level = juce::Decibels::decibelsToGain(-3.f);
    for (int i = 0; i < frames; ++i)
        check(old.getSample(0, i) == level && old.getSample(1, i) == -.5f * level, "legacy sound changed");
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
    auto audio = signal(8192);
    process(*fx, audio);
    std::unique_ptr<juce::AudioProcessorEditor> editor(fx->createEditor());
    check(editor && find<juce::Button>(*editor, "plugin-about"), "stock editor");
    auto* meter = find<studio::PluginGraph>(*editor, "stereo-width-meter");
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
    juce::MemoryBlock before, after;
    fx->getStateInformation(before);
    click("monitor-1");
    auto fold = signal(2048);
    const auto reference = fold;
    process(*fx, fold);
    for (int i = 512; i < fold.getNumSamples(); ++i)
    {
        const float mid = .5f * (reference.getSample(0, i) + reference.getSample(1, i));
        check(fold.getSample(0, i) == mid && fold.getSample(1, i) == mid, "monitor mono fold");
    }
    fx->getStateInformation(after);
    check(before == after, "monitor leaked into saved state");
    fx->setNonRealtime(true);
    auto offline = reference;
    process(*fx, offline);
    checkEqual(reference, offline, "monitor leaked into export");
    fx->setNonRealtime(false);
    editor.reset();
    fx->reset();
    auto closed = reference;
    process(*fx, closed);
    checkEqual(reference, closed, "monitor remained active after closing editor");
    editor.reset(fx->createEditor());
    click("expansion-1");
    fx->reset();
    auto widened = reference;
    process(*fx, widened);
    check(expansion(*fx).getIndex() == 0 && widened.getSample(0, 1850) != reference.getSample(0, 1850),
          "expansion selector preview");
    click("effect-presets-cancel");
    fx->reset();
    click("effect-factory-presets");
    auto* search = find<juce::TextEditor>(*editor, "effect-presets-search");
    auto* list = find<juce::ListBox>(*editor, "effect-presets-results");
    check(search && list && list->getListBoxModel() && list->getListBoxModel()->getNumRows() == 11, "factory library");
    search->setText("Mono Check", false);
    search->onTextChange();
    check(list->getListBoxModel()->getNumRows() == 1, "factory preset search");
    list->selectRow(0);
    const auto sample = [&] {
        auto block = pair(512, .5f, -.5f);
        process(*fx, block);
        return block.getSample(0, 511);
    };
    check(sample() == 0 && control(*fx, 0).get() == 100, "preview must not change host state");
    fx->setNonRealtime(true);
    check(sample() == .5f, "offline render must ignore preview");
    fx->setNonRealtime(false);
    click("effect-presets-cancel");
    check(sample() == .5f && control(*fx, 0).get() == 100, "cancel preview");
    list->deselectAllRows();
    list->selectRow(0);
    click("effect-presets-use");
    check(sample() == 0 && control(*fx, 0).get() == 0, "commit preview");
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
            checkExpansion(rate);
        }
        checkEditor(argc > 1 ? argv[1] : nullptr);
        std::puts("PL-037/PL-036 Stereo Width DSP, metering, state, automation, presets and editor passed.");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-037/PL-036: %s\n", e.what());
        return 1;
    }
}
