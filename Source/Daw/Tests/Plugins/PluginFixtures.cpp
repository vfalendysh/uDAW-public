#include "../../../Shared/Ui/PluginValueButton.h"
#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/CopperDuo/CopperDuo.h"
#include "../../../Inserts/VinylCrackle/VinylCrackle.h"
#include "../../../Inserts/Voice/VoiceEffects.h"
#include "../../../Shared/Ui/PluginAbout.h"
#include "../../../Shared/Ui/EffectPresets.h"
#include "../../../Shared/Ui/FactoryPresetMenu.h"
#include "../../../Shared/Ui/PluginParameterDraft.h"
#include "../../../Shared/Ui/PluginPresetPanel.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

namespace plugin_tests
{
bool verifyFactoryPresetMenu(juce::AudioProcessor& effect)
{
    constexpr int frames = 512;
    effect.prepareToPlay(48000, frames);
    const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    if (!editor) return false;
    const auto find = [](const auto& recur, juce::Component& owner) -> studio::FactoryPresetMenu* {
        if (auto* menu = dynamic_cast<studio::FactoryPresetMenu*>(&owner)) return menu;
        for (auto* child : owner.getChildren())
            if (auto* menu = recur(recur, *child)) return menu;
        return nullptr;
    };
    auto* menu = find(find, *editor);
    if (!menu || !menu->isVisible() || menu->getBounds().isEmpty() || menu->numPresets() < 10) return false;

    juce::AudioBuffer<float> audio(2, frames);
    juce::MidiBuffer midi;
    std::vector<juce::MemoryBlock> presets;
    for (int index = 0; index < menu->numPresets(); ++index)
    {
        menu->selectPreset(index);
        juce::MemoryBlock state, restored;
        effect.getStateInformation(state);
        if (state.getSize() == 0 || std::find(presets.begin(), presets.end(), state) != presets.end()) return false;
        effect.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        menu->selectPreset(-1);
        menu->selectPreset(menu->numPresets());
        effect.getStateInformation(restored);
        if (restored != state) return false;
        presets.push_back(std::move(state));

        effect.reset();
        for (int block = 0; block < 8; ++block)
        {
            midi.clear();
            if (block == 0 && effect.acceptsMidi()) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.7f), 0);
            for (int frame = 0; frame < frames; ++frame)
            {
                const auto sample = effect.getTotalNumInputChannels() == 0 ? 0.f :
                    .16f * std::sin((block * frames + frame) * .031f);
                audio.setSample(0, frame, sample);
                audio.setSample(1, frame, .8f * sample);
            }
            effect.processBlock(audio, midi);
            for (int side = 0; side < audio.getNumChannels(); ++side)
            {
                const auto* samples = audio.getReadPointer(side);
                if (!std::all_of(samples, samples + frames, [](float value) { return std::isfinite(value); })) return false;
            }
        }
    }
    return true;
}

bool verifyDraftAutomation()
{
    studio::RobotVoice processor;
    using Sound = std::array<float, 5>;
    studio::PluginParameterDraft<Sound> draft(processor);
    studio::EffectPresetAudition<5> live;
    draft.onPreview = [&](const Sound&) { live.preview(draft.denormalizedEdits()); };
    auto* style = dynamic_cast<juce::AudioParameterChoice*>(processor.getParameters()[0]);
    auto* carrier = dynamic_cast<juce::AudioParameterFloat*>(processor.getParameters()[1]);
    if (!style || !carrier) return false;
    draft.parameter(*style).setValueNotifyingHost(style->convertTo0to1(1.f));
    // The host's block automation uses setValue, so it bypasses UI attachments.
    static_cast<juce::AudioProcessorParameter&>(*carrier).setValue(carrier->convertTo0to1(220.f));
    const auto playing = live.playback(processor);
    if (playing.get(style) != 1 || playing.get(carrier) != 220.f) return false;
    processor.setNonRealtime(true);
    const auto offline = live.playback(processor);
    if (offline.get(style) == 1 || offline.get(carrier) != 220.f) return false;

    // Hold the same callback lock used by PluginRuntime from the temporary
    // automation write through restoration. Apply while that value is active.
    const auto edited = carrier->convertTo0to1(330.f);
    draft.parameter(*carrier).setValueNotifyingHost(edited);
    juce::WaitableEvent automated, applying;
    std::thread callback([&] {
        const juce::ScopedLock lock(processor.getCallbackLock());
        auto& parameter = static_cast<juce::AudioProcessorParameter&>(*carrier);
        const auto base = parameter.getValue();
        parameter.setValue(edited);
        automated.signal();
        applying.wait(2000);
        juce::Thread::sleep(10);
        parameter.setValue(base);
    });
    const bool ready = automated.wait(2000);
    applying.signal();
    draft.finish(true);
    callback.join();
    if (!ready || std::abs(carrier->get() - 330.f) > .01f) return false;
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    studio::RobotVoice restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    return std::abs(restored.getParameters()[1]->getValue() - edited) < .0001f;
}

bool verifyIvoryPresetDrawer(juce::AudioProcessor& effect, const char* toggleId, const char* footerPrefix)
{
    constexpr int frames = 512;
    effect.prepareToPlay(48000, frames);
    const auto state = [&] {
        juce::MemoryBlock result;
        effect.getStateInformation(result);
        return result;
    };
    const auto initial = state();
    const auto render = [&](bool offline) {
        effect.setNonRealtime(offline);
        effect.reset();
        std::vector<float> result;
        juce::AudioBuffer<float> audio(2, frames);
        juce::MidiBuffer midi;
        constexpr int blocks = 24;
        for (int block = 0; block < blocks; ++block)
        {
            for (int frame = 0; frame < frames; ++frame)
            {
                const auto index = static_cast<float>(block * frames + frame);
                const auto input = .14f * std::sin(index * .033f) + .05f * std::sin(index * .066f);
                audio.setSample(0, frame, input);
                audio.setSample(1, frame, .75f * input);
            }
            effect.processBlock(audio, midi);
            if (block >= blocks - 4)
                result.insert(result.end(), audio.getReadPointer(0), audio.getReadPointer(0) + frames);
        }
        return result;
    };
    const auto baseline = render(true);
    const auto matches = [&baseline](const std::vector<float>& result) {
        return std::equal(result.begin(), result.end(), baseline.begin(),
            [](float left, float right) { return std::abs(left - right) <= .00005f; });
    };
    effect.setNonRealtime(false);
    const auto find = [](const auto& recurse, juce::Component& parent, const juce::String& id) -> juce::Component* {
        for (auto* child : parent.getChildren())
        {
            if (child->getComponentID() == id) return child;
            if (auto* match = recurse(recurse, *child, id)) return match;
        }
        return nullptr;
    };
    const auto snapshot = [&](juce::AudioProcessorEditor& editor, const char* suffix) {
        const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_IVORY_SCREENSHOTS", {});
        if (!juce::File::isAbsolutePath(directory)) return true;
        const auto folder = juce::File(directory);
        if (folder.createDirectory().failed()) return false;
        const auto file = folder.getChildFile(juce::File::createLegalFileName(effect.getName() + suffix) + ".png");
        auto stream = file.createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *stream);
    };
    const auto footer = juce::String(footerPrefix);
    int expandedWidth = 0;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
        if (!editor) return false;
        studio::addPluginAbout(*editor, {effect.getName(), juce::JUCEApplication::getInstance()->getApplicationVersion(),
                                         "uDAW", studio::tr("Built-in"), false});
        if (!snapshot(*editor, "")) return false;
        auto* toggle = dynamic_cast<juce::TextButton*>(find(find, *editor, toggleId));
        if (!toggle || toggle->getToggleState() || toggle->getBounds().isEmpty()) return false;
        const auto closedWidth = editor->getWidth();
        toggle->onClick();
        expandedWidth = editor->getWidth();
        if (!toggle->getToggleState() || expandedWidth != closedWidth + studio::PluginPresetPanel::width) return false;
        auto* list = dynamic_cast<juce::ListBox*>(find(find, *editor, "effect-presets-results"));
        auto* cancel = dynamic_cast<juce::TextButton*>(find(find, *editor, footer + "-cancel"));
        if (!list || !list->getListBoxModel() || list->getListBoxModel()->getNumRows() < 10 || !cancel) return false;

        juce::AudioBuffer<float> audio(2, frames);
        juce::MidiBuffer midi;
        for (int index = 0; index < list->getListBoxModel()->getNumRows(); ++index)
        {
            list->selectRow(index);
            if (state() != initial) return false;
            for (int frame = 0; frame < frames; ++frame)
            {
                const auto value = 0.16f * std::sin(static_cast<float>(frame) * 0.031f);
                audio.setSample(0, frame, value);
                audio.setSample(1, frame, 0.8f * value);
            }
            effect.processBlock(audio, midi);
            for (int side = 0; side < audio.getNumChannels(); ++side)
                if (!std::all_of(audio.getReadPointer(side), audio.getReadPointer(side) + frames,
                                 [](float x) { return std::isfinite(x); })) return false;
        }
        if (!snapshot(*editor, " - Presets")) return false;
        list->selectRow(5);
        if (matches(render(false)) || !matches(render(true))) return false;
        effect.setNonRealtime(false);
        cancel->onClick();
        if (state() != initial) return false;
    }

    std::unique_ptr<juce::AudioProcessorEditor> reopened(effect.createEditor());
    if (!reopened || reopened->getWidth() != expandedWidth) return false;
    auto* list = dynamic_cast<juce::ListBox*>(find(find, *reopened, "effect-presets-results"));
    auto* apply = dynamic_cast<juce::TextButton*>(find(find, *reopened, footer + "-use"));
    if (!list || !apply || !list->isVisible()) return false;
    list->selectRow(5);
    if (state() != initial) return false;
    apply->onClick();
    return state() != initial;
}

bool makeSource(const juce::File& destination)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = destination.createOutputStream();
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                     .withNumChannels(2).withBitsPerSample(24));
    juce::AudioBuffer<float> data(2, 4800);
    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill(data.getWritePointer(channel), 0.3f, data.getNumSamples());
    return writer && writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()) && writer->flush();
}

float level(const juce::File& source)
{
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(source.createInputStream().release(), true));
    juce::AudioBuffer<float> data(2, 32);
    if (!reader || !reader->read(&data, 0, 32, 3000, true, true))
        return -1;
    return data.getMagnitude(0, 0, 32);
}

int runCopperDuoPresetTest()
{
    studio::CopperDuo synth;
    constexpr int blockSize = 512;
    synth.prepareToPlay(48000, blockSize);
    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(synth.createEditor());
    const auto findChild = [](const auto& find, juce::Component& parent, const char* id) -> juce::Component* {
        for (auto* child : parent.getChildren())
        {
            if (child->getComponentID() == id) return child;
            if (auto* nested = find(find, *child, id)) return nested;
        }
        return nullptr;
    };
    const auto openBrowser = [&]() -> juce::Component* {
        auto* button = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "copper-browse"));
        if (!button || !button->onClick || !button->isVisible()) return nullptr;
        if (!button->getToggleState()) button->onClick();
        auto* browser = findChild(findChild, *editor, "copper-preset-browser");
        return browser && browser->isVisible() && browser->getWidth() > 0 ? browser : nullptr;
    };
    const auto& parameters = synth.getParameters();
    auto* encoder = parameters.getLast();
    encoder->setValueNotifyingHost(1.0f);
    const auto getSound = [&] {
        std::vector<float> state;
        for (const auto* parameter : parameters) state.push_back(parameter->getValue());
        return state;
    };
    const auto storedState = [&] {
        juce::MemoryBlock state;
        synth.getStateInformation(state);
        return state;
    };
    struct ParameterEdits final : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++count; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
        int count = 0;
    } edits;
    synth.addListener(&edits);
    const juce::ScopeGuard removeListener {[&] { synth.removeListener(&edits); }};

    const auto renderPass = [&](bool mappedController) {
        synth.reset();
        float peak = 0;
        std::array<double, 4> energy {};
        juce::AudioBuffer<float> output(2, blockSize);
        juce::MidiBuffer midi;
        for (int block = 0; block < 114; ++block)
        {
            midi.clear();
            if (block == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(108)), 0);
            if (block == 20)
            {
                midi.addEvent(juce::MidiMessage::noteOn(1, 55, static_cast<juce::uint8>(99)), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 82), 256);
                if (mappedController) midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 19), 350);
            }
            if (block == 110)
                midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
            synth.processBlock(output, midi);
            for (int sampleIndex = 0; sampleIndex < blockSize; ++sampleIndex)
            {
                const auto sample = output.getSample(0, sampleIndex);
                if (!std::isfinite(sample)) return std::pair{std::numeric_limits<float>::infinity(), energy};
                peak = std::max(peak, std::abs(sample));
                energy[static_cast<size_t>(block / 29)] += static_cast<double>(sample) * sample;
            }
        }
        return std::pair{peak, energy};
    };
    const auto render = [&](bool mappedController = false) {
        // Reset retains the ladder filter's last smoothing targets. Prime them for the selected sound before comparison.
        renderPass(false);
        return renderPass(mappedController);
    };
    const auto originalSound = getSound();
    const auto originalState = storedState();
    const auto originalAudio = render();

    const auto findDial = [](const auto& find, juce::Component& parent) -> juce::Slider* {
        for (auto* child : parent.getChildren())
        {
            if (auto* dial = dynamic_cast<juce::Slider*>(child); dial && dial->isRotary()) return dial;
            if (auto* nested = find(find, *child)) return nested;
        }
        return nullptr;
    };
    auto* dial = findDial(findDial, *editor);
    auto* applyEdit = dynamic_cast<juce::Button*>(findChild(findChild, *editor, "copper-preset-use"));
    auto* cancelEdit = dynamic_cast<juce::Button*>(findChild(findChild, *editor, "copper-preset-cancel"));
    if (!dial || !applyEdit || !cancelEdit || !applyEdit->isEnabled()) return 2020;
    const auto openingDial = dial->getValue();
    dial->setValue(openingDial == dial->getMinimum() ? dial->getMaximum() : dial->getMinimum(), juce::sendNotificationSync);
    if (!applyEdit->isEnabled() || storedState() != originalState || edits.count != 0) return 2021;
    cancelEdit->onClick();
    if (!applyEdit->isEnabled() || dial->getValue() != openingDial || storedState() != originalState) return 2021;

    auto* first = openBrowser();
    if (!first) return 2020;
    auto& firstView = *first;
    auto* search = dynamic_cast<juce::TextEditor*>(findChild(findChild, firstView, "copper-preset-search"));
    auto* list = dynamic_cast<juce::ListBox*>(findChild(findChild, firstView, "copper-preset-results"));
    auto* cancel = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "copper-preset-cancel"));
    if (!search || !list || !cancel || !cancel->onClick || !search->onTextChange) return 2020;
    search->setText("snow drapes", false);
    search->onTextChange();
    if (list->getListBoxModel()->getNumRows() != 1) return 2020;
    list->selectRow(0);
    const auto previewAudio = render(true);
    if (previewAudio == originalAudio || edits.count != 0 || getSound() != originalSound ||
        storedState() != originalState)
    {
        std::fprintf(stderr, "Copper Duo audition changed host state or failed to change audio (notifications %d).\n", edits.count);
        return 2021;
    }
    synth.setNonRealtime(true);
    const auto offline = render();
    synth.setNonRealtime(false);
    if (offline != originalAudio)
    {
        std::fprintf(stderr, "Copper Duo audition changed offline audio (peaks %.8f and %.8f).\n", originalAudio.first, offline.first);
        return 2021;
    }
    parameters[2]->setValueNotifyingHost(0.12f);
    const auto automatedState = storedState();
    if (automatedState == originalState || render() != previewAudio)
    {
        std::fprintf(stderr, "Copper Duo audition did not preserve an independent host edit.\n");
        return 2021;
    }
    const auto beforeCancel = edits.count;
    cancel->onClick();
    if (storedState() != automatedState || edits.count != beforeCancel ||
        render() == previewAudio)
    {
        std::fprintf(stderr, "Copper Duo cancel did not return to the committed sound.\n");
        return 2021;
    }
    synth.setStateInformation(originalState.getData(), static_cast<int>(originalState.getSize()));
    const auto beforePreviews = edits.count;

    editor.reset();
    editor.reset(synth.createEditor());
    auto* restoredPanel = findChild(findChild, *editor, "copper-preset-browser");
    if (!restoredPanel || !restoredPanel->isVisible()) return 2020;
    auto* second = openBrowser();
    if (!second) return 2020;
    auto& view = *second;
    search = dynamic_cast<juce::TextEditor*>(findChild(findChild, view, "copper-preset-search"));
    list = dynamic_cast<juce::ListBox*>(findChild(findChild, view, "copper-preset-results"));
    auto* source = dynamic_cast<studio::PluginValueButton*>(findChild(findChild, view, "copper-preset-source"));
    auto* style = dynamic_cast<studio::PluginValueButton*>(findChild(findChild, view, "copper-preset-style"));
    auto* use = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "copper-preset-use"));
    if (!search || !list || !source || !style || !use || !use->onClick || style->getNumItems() != 7) return 2020;
    if (search->getText() != "snow drapes") return 2020;
    search->setText({}, false);
    search->onTextChange();
    source->setSelectedId(2, juce::sendNotificationSync);
    style->setSelectedId(2, juce::sendNotificationSync);
    if (list->getListBoxModel()->getNumRows() != 17) return 2020;
    style->setSelectedId(1, juce::sendNotificationSync);
    if (list->getListBoxModel()->getNumRows() != 100) return 2020;

    const juce::TemporaryFile preset(".udawcopperduo");
    const auto& file = preset.getFile();
    std::vector<std::pair<float, std::array<double, 4>>> renders;
    for (int index = 0; index < list->getListBoxModel()->getNumRows(); ++index)
    {
        list->selectRow(index);
        const auto samples = render();
        if (!use->isEnabled() || edits.count != beforePreviews ||
            getSound() != originalSound || storedState() != originalState)
            return 2021;
        if (samples.first < 0.001f || samples.first >= 1.0f ||
            std::find(renders.begin(), renders.end(), samples) != renders.end())
        {
            std::fprintf(stderr, "Copper Duo preset at sorted row %d rendered peak %.6f\n", index, samples.first);
            return 2023;
        }
        renders.push_back(samples);
    }
    use->onClick();
    const auto selected = getSound();
    if (!use->isEnabled() || selected == originalSound || storedState() == originalState ||
        edits.count == beforePreviews || render() != renders.back() ||
        synth.saveSoundPreset(file).isNotEmpty()) return 2024;
    synth.setStateInformation(originalState.getData(), static_cast<int>(originalState.getSize()));
    encoder->setValueNotifyingHost(0.0f);
    auto expected = selected;
    expected.back() = 0.0f;
    if (synth.loadSoundPreset(file).isNotEmpty() || getSound() != expected) return 2025;
    if (!file.replaceWithText("invalid preset") || synth.loadSoundPreset(file).isEmpty() || getSound() != expected) return 2026;
    return 0;
}

int exerciseVinylCrackle()
{
    studio::VinylCrackle effect;
    struct PlayHead final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo position;
            position.setIsPlaying(playing);
            return position;
        }
        bool playing = true;
    } playHead;
    effect.setPlayHead(&playHead);
    constexpr float signal = .125f;
    auto set = [&effect](int index, float value) {
        auto& parameter = dynamic_cast<juce::RangedAudioParameter&>(*effect.getParameters()[index]);
        parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
    };
    const auto process = [&effect](int samples, int chunk, float dry) {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> output(2, samples);
        for (int offset = 0; offset < output.getNumSamples(); offset += chunk)
        {
            const auto length = std::min(chunk, output.getNumSamples() - offset);
            auto* left = output.getWritePointer(0, offset);
            auto* right = output.getWritePointer(1, offset);
            std::fill_n(left, length, dry);
            std::fill_n(right, length, -dry);
            float* channels[] {left, right};
            juce::AudioBuffer<float> block(channels, 2, length);
            effect.processBlock(block, midi);
        }
        return output;
    };
    const auto render = [&](int sampleRate, int chunk, float dry) {
        effect.prepareToPlay(sampleRate, chunk);
        return process(sampleRate, chunk, dry);
    };
    const auto addedNoise = [](juce::AudioBuffer<float> output) {
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < output.getNumSamples(); ++i)
                output.addSample(side, i, side == 0 ? -signal : signal);
        return output;
    };

    set(3, 0);
    for (const auto sampleRate : {44100, 48000, 96000})
    {
        const auto sparse = addedNoise(render(sampleRate, 127, signal));
        const auto repeated = addedNoise(render(sampleRate, 512, signal));
        const auto length = sparse.getNumSamples();
        for (int side = 0; side < 2; ++side)
        {
            const auto* samples = sparse.getReadPointer(side);
            if (!std::equal(samples, samples + length, repeated.getReadPointer(side)) ||
                !std::all_of(samples, samples + length, [](float sample) { return std::isfinite(sample); }) ||
                std::count_if(samples, samples + length, [](float sample) { return std::abs(sample) > 0.001f; }) >= length / 6 ||
                sparse.getMagnitude(side, 0, length) < 0.007f)
                return 2080;
        }
        if (std::equal(sparse.getReadPointer(0), sparse.getReadPointer(0) + length, sparse.getReadPointer(1)))
            return 2080;
    }

    set(0, 0);
    const auto dry = addedNoise(render(48000, 512, signal));
    const auto length = dry.getNumSamples();
    if (dry.getMagnitude(0, length) != 0.f) return 2081;

    set(3, 60);
    const auto dust = addedNoise(render(48000, 512, signal));
    if (dust.getMagnitude(0, 0, length) < 0.002f || dust.getMagnitude(0, 0, length) > 0.008f)
        return 2081;

    set(0, 24);
    if (render(48000, 512, 0).getMagnitude(0, length) != 0.f) return 2082;
    process(4800, 127, signal);
    const auto silent = process(4800, 127, 0);
    if (silent.getMagnitude(0, 480) == 0.f || silent.getMagnitude(3360, 1440) != 0.f) return 2082;
    const auto resumed = addedNoise(process(4800, 127, signal));
    if (resumed.getMagnitude(0, 4800) == 0.f) return 2082;
    playHead.playing = false;
    const auto stopped = addedNoise(process(4800, 127, signal));
    if (stopped.getMagnitude(0, 480) == 0.f || stopped.getMagnitude(600, 4200) != 0.f) return 2082;
    effect.setNonRealtime(true);
    if (addedNoise(process(4800, 127, signal)).getMagnitude(0, 4800) == 0.f) return 2082;
    effect.setNonRealtime(false);
    playHead.playing = true;

    juce::MemoryBlock state, restored;
    studio::VinylCrackle copy;
    effect.getStateInformation(state);
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    copy.getStateInformation(restored);
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_VINYL_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        const juce::File destination(screenshot);
        if (destination.getParentDirectory().createDirectory().failed()) return 2081;
        auto output = destination.createOutputStream();
        render(48000, 512, signal);
        process(48000, 512, signal);
        const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
        if (!output || !output->setPosition(0) || output->truncate().failed() || !editor ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output))
            return 2081;
    }
    return state == restored ? 0 : 2081;
}

bool renderOtherTrackStem(Session& session, const std::shared_ptr<PluginRuntime>& live)
{
    const Files files;
    if (files.folder.getFile().createDirectory().failed() || session.addTrack({}, true) != 1) return false;
    const auto instrument = session.arrangement().tracks.back().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes.push_back({0, 1, 60, 100, 1});
    if (!session.putMidiClip({juce::Uuid{}, instrument, "Stem", 0, 1, pattern})) return false;
    live->reset();
    Session::RenderQueueRequest queue;
    Session::RenderQueueItem item {"Instrument only", {0, 0.1}, false, true};
    item.tracks.push_back(instrument);
    return session.prepareRenderQueue(queue, files.folder.getFile(), {item}, 48000, 24).isEmpty() && queue.run().isEmpty();
}

PluginSlot PluginCases::dspFixture(std::unique_ptr<juce::AudioPluginInstance> processor, double rate, bool instrument) {
    const auto description = processor->getPluginDescription();
    PluginSlot slot {description.name, description.createXml()->toString()};
    slot.live.reset(new PluginRuntime(std::move(processor), false, instrument));
    slot.live->prepare(rate);
    return slot;
}
bool containsComponentState(const juce::MemoryBlock& wrapped, const juce::MemoryBlock& raw) {
    const auto xml = juce::AudioProcessor::getXmlFromBinary(wrapped.getData(), static_cast<int>(wrapped.getSize()));
    const auto* component = xml ? xml->getChildByName("IComponent") : nullptr;
    juce::MemoryBlock payload;
    return component && payload.fromBase64Encoding(component->getAllSubText()) &&
        payload.getSize() >= raw.getSize() && std::memcmp(payload.getData(), raw.getData(), raw.getSize()) == 0;
}
}
