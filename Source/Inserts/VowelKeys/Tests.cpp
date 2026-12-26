#include "../DeviceEditorChecks.h"
#include "VowelKeys.h"
#include <cstdio>

namespace
{
using Processor = juce::AudioProcessor;
using Midi = juce::MidiMessage;
using Events = std::vector<std::pair<int, Midi>>;
using Samples = std::vector<float>;

Midi note(int key) { return Midi::noteOn(1, key, .83f); }
Midi off(int key) { return Midi::noteOff(1, key); }
Midi cc(int number, int value) { return Midi::controllerEvent(1, number, value); }

void set(Processor& plugin, const juce::String& id, float value)
{
    for (auto* parameter : plugin.getParameters())
        if (auto* target = dynamic_cast<juce::RangedAudioParameter*>(parameter); target && target->paramID == id)
        {
            target->setValueNotifyingHost(target->convertTo0to1(value));
            return;
        }
    throw std::runtime_error(id.toStdString());
}

Samples render(Processor& plugin, int frames, const Events& events = {}, bool variable = false)
{
    constexpr int sizes[] {7, 256, 81, 1, 512, 147};
    juce::AudioBuffer<float> audio(2, 512);
    Samples result;
    int block = 0;
    for (int start = 0; start < frames;)
    {
        const int length = std::min(frames - start, variable ? sizes[block++ % std::size(sizes)] : 512);
        juce::MidiBuffer midi;
        for (const auto& [offset, message] : events)
            if (offset >= start && offset < start + length) midi.addEvent(message, offset - start);
        audio.setSize(2, length, false, false, true);
        for (int i = 0; i < 2; ++i) std::fill_n(audio.getWritePointer(i), length, .25f);
        plugin.processBlock(audio, midi);
        if (!midi.isEmpty()) throw std::runtime_error("Unexpected MIDI output");
        for (int i = 0; i < length; ++i)
        {
            for (int ch = 0; ch < 2; ++ch)
                if (!std::isfinite(audio.getSample(ch, i)) || std::abs(audio.getSample(ch, i)) > 1.f)
                    throw std::runtime_error("Invalid sample");
            result.push_back(audio.getSample(0, i));
        }
        start += length;
    }
    return result;
}

float peak(const Samples& samples, int begin = 0)
{
    float maximum = 0;
    for (size_t i = static_cast<size_t>(begin); i < samples.size(); ++i)
        maximum = std::max(maximum, std::abs(samples[i]));
    return maximum;
}

float difference(const Samples& a, const Samples& b)
{
    float maximum = 0;
    for (size_t i = 0; i < a.size(); ++i) maximum = std::max(maximum, std::abs(a[i] - b[i]));
    return maximum;
}

float periodError(const Samples& samples, int start)
{
    // A4 is about 109 samples per cycle at 48 kHz.
    double delta = 0, power = 0;
    for (int i = start; i < start + 2500; ++i)
    {
        const auto residual = samples[i] - samples[i - 109];
        delta += residual * residual;
        power += samples[i] * samples[i];
    }
    return static_cast<float>(delta / std::max(1.e-10, power));
}

juce::MemoryBlock state(Processor& plugin)
{
    juce::MemoryBlock data;
    plugin.getStateInformation(data);
    return data;
}

juce::Component* findControl(juce::Component& parent, const juce::String& id)
{
    for (auto* control : parent.getChildren())
    {
        if (control->getComponentID() == id) return control;
        if (auto* result = findControl(*control, id)) return result;
    }
    return nullptr;
}

bool capture(juce::Component& editor, const juce::File& file)
{
    auto output = file.createOutputStream();
    return output && output->setPosition(0) && output->truncate().wasOk() &&
        juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *output);
}

int testAdvancedEditor(Processor& plugin, juce::AudioProcessorEditor& editor, const juce::File& preview)
{
    auto* settings = dynamic_cast<juce::TextButton*>(findControl(editor, "advanced-settings"));
    auto* presets = dynamic_cast<juce::TextButton*>(findControl(editor, "vowel-keys-factory"));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(editor, "vowel-patch-use"));
    auto* cancel = dynamic_cast<juce::TextButton*>(findControl(editor, "vowel-patch-cancel"));
    auto* advanced = findControl(editor, "vowel-advanced");
    auto* voice = findControl(editor, "vowel-quick-voice");
    auto* source = dynamic_cast<juce::Slider*>(findControl(editor, "vowel-direct-source"));
    if (!settings || !presets || !apply || !cancel || !advanced || !voice || !source ||
        settings->getWidth() != 36 || settings->getHeight() != 36 || presets->getX() - settings->getRight() != 12 ||
        !settings->getWantsKeyboardFocus() || settings->getTitle().isEmpty() || settings->getTooltip().isEmpty() ||
        advanced->isVisible() || !voice->isVisible()) return 33;
    const auto quickBounds = voice->getBounds();
    const auto quickTitle = settings->getTitle();
    const auto quickIcon = studio::deviceChecks::face(*settings);
    const auto switchPage = [&](bool show) {
        settings->setToggleState(show, juce::dontSendNotification);
        settings->onClick();
    };
   #if JUCE_WINDOWS
    if (!static_cast<juce::Component&>(*settings).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
        !studio::app::dispatchWindowMessagesUntil([&] { return advanced->isVisible(); })) return 34;
   #else
    switchPage(true);
   #endif
    if (!advanced->isVisible() || voice->isVisible() || quickTitle == settings->getTitle() ||
        studio::deviceChecks::differentPixels(quickIcon, studio::deviceChecks::face(*settings)) < 16) return 34;

    const auto inspect = [&](const juce::String& id) {
        auto* slider = dynamic_cast<juce::Slider*>(findControl(*advanced, id));
        return slider && slider->isVisible() && slider->getWantsKeyboardFocus() &&
            slider->getTitle().isNotEmpty() && slider->getTooltip().isNotEmpty() &&
            advanced->getLocalBounds().contains(advanced->getLocalArea(slider, slider->getLocalBounds()));
    };
    for (int i = 1; i <= 4; ++i)
        if (!inspect("vowel-formant-bandwidth-" + juce::String(i)) ||
            !inspect("vowel-formant-level-" + juce::String(i))) return 35;
    if (!inspect("vowel-direct-source")) return 35;
    if (preview != juce::File{} &&
        !capture(editor, preview.getSiblingFile(preview.getFileNameWithoutExtension() + "-advanced.png"))) return 36;

    const auto width = editor.getWidth();
    presets->onClick();
    const auto* drawer = findControl(editor, "vowel-patch-browser");
    if (!drawer || !drawer->isVisible() || editor.getWidth() <= width ||
        !advanced->isVisible() || advanced->getBounds().intersects(drawer->getBounds())) return 37;
    if (preview != juce::File{} &&
        !capture(editor, preview.getSiblingFile(preview.getFileNameWithoutExtension() + "-advanced-open.png"))) return 36;
    presets->onClick();
    if (editor.getWidth() != width) return 37;
    cancel->onClick();

    const auto initial = state(plugin);
    const auto play = [&](bool offline = false) {
        plugin.reset();
        plugin.setNonRealtime(offline);
        auto samples = render(plugin, 4096, {{91, note(57)}});
        plugin.setNonRealtime(false);
        return samples;
    };
    const auto original = play();
    source->setValue(83, juce::sendNotificationSync);
    const auto audition = play();
    if (state(plugin) != initial || difference(audition, original) < .001f ||
        difference(play(true), original) > .00001f) return 38;
    switchPage(false);
    if (advanced->isVisible() || !voice->isVisible() || voice->getBounds() != quickBounds) return 39;
    switchPage(true);
    if (source->getValue() != 83) return 39;
    cancel->onClick();
    if (state(plugin) != initial || difference(play(), original) > .00001f) return 40;
    source->setValue(83, juce::sendNotificationSync);
    apply->onClick();
    if (state(plugin) == initial || difference(play(true), audition) > .00001f) return 41;

    plugin.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
    switchPage(false);
    return 0;
}

int testEditor(Processor& plugin, const char* file)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor(plugin.createEditor());
    if (!editor) return 20;
    const auto preview = file ? juce::File::getCurrentWorkingDirectory().getChildFile(file) : juce::File{};
    if (file && !capture(*editor, preview)) return 21;
    if (const auto advanced = testAdvancedEditor(plugin, *editor, preview)) return advanced;
    const auto initial = state(plugin);
    int right = 0;
    for (int i = 0; i < 5; ++i)
    {
        auto* button = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-" + juce::String(i)));
        if (!button || button->getWidth() != 36 || button->getHeight() != 36 ||
            button->getTitle().isEmpty() || button->getTooltip().isEmpty() || button->getButtonText().isNotEmpty() ||
            (i && button->getX() - right != 12)) return 29;
        right = button->getRight();
        button->onClick();
        if (!button->getToggleState() || state(plugin) != initial) return 30;
    }
    auto* open = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-open-patch"));
    auto* save = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-save-patch"));
    for (auto* action : {open, save})
        if (!action || action->getWidth() != 36 || action->getHeight() != 36 || action->getTooltip().isEmpty() ||
            action->getTitle().isEmpty() || action->getButtonText().isNotEmpty()) return 31;
    if (save->getX() - open->getRight() != 12) return 32;
    auto* toggle = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-keys-factory"));
    if (!toggle || !toggle->onClick) return 22;
    const auto width = editor->getWidth();
    toggle->onClick();
    auto* list = dynamic_cast<juce::ListBox*>(findControl(*editor, "vowel-patch-results"));
    auto* cancel = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-patch-cancel"));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(*editor, "vowel-patch-use"));
    if (editor->getWidth() <= width || !list || !list->getListBoxModel() || !cancel || !apply) return 23;
    const auto count = list->getListBoxModel()->getNumRows();
    if (count < 12) return 24;
    for (int row = 0; row < count; ++row)
    {
        list->selectRow(row);
        render(plugin, 2048, {{0, note(60)}});
        if (state(plugin) != initial) return 25;
    }
    cancel->onClick();
    if (state(plugin) != initial) return 26;
    list->selectRow(0);
    list->selectRow(1);
    apply->onClick();
    const auto saved = state(plugin);
    if (saved == initial) return 27;
    std::unique_ptr<Processor> reopened(createPluginFilter());
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    if (state(*reopened) != saved) return 28;
    return 0;
}

int testAdvancedState(Processor& plugin)
{
    using namespace studio::vowel;
    constexpr std::array legacyIds {"vowel", "formant", "breath", "clarity", "unison", "detune", "spread", "glide",
                                    "attack", "decay", "sustain", "release", "vibrato", "speed", "velocity", "output"};
    static_assert(legacyIds.size() == quickCount);
    if (plugin.getParameters().size() != count) return 42;
    Patch initial {};
    juce::MemoryOutputStream legacy;
    legacy.writeInt(1);
    for (size_t i = 0; i < initial.size(); ++i)
    {
        auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(plugin.getParameters()[static_cast<int>(i)]);
        if (!parameter) return 42;
        initial[i] = parameter->getValue();
        if (i < quickCount)
        {
            if (parameter->paramID != legacyIds[i]) return 42;
            legacy.writeFloat(initial[i]);
        }
    }
    const auto saved = state(plugin);
    const auto load = [&](const juce::MemoryBlock& blob) {
        plugin.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    };
    const auto play = [&](bool offline = false) {
        plugin.reset();
        plugin.setNonRealtime(offline);
        auto samples = render(plugin, 8192, {{91, note(57)}, {6129, off(57)}}, true);
        plugin.setNonRealtime(false);
        return samples;
    };
    const auto original = play();
    for (size_t i = quickCount; i < initial.size(); ++i)
    {
        auto* parameter = static_cast<juce::RangedAudioParameter*>(plugin.getParameters()[static_cast<int>(i)]);
        parameter->setValueNotifyingHost(i == directSource ? 1.f : 0.f);
        if (difference(play(), original) < .0001f) return 43;
        load(legacy.getMemoryBlock());
        if (state(plugin) != saved) return 44;
    }
    if (difference(play(true), original) > .00001f) return 44;

    set(plugin, "formant-bandwidth-2", 123);
    set(plugin, "formant-level-4", 137);
    set(plugin, "direct-source", 74);
    const auto edited = state(plugin);
    const auto expected = play();
    plugin.setCurrentProgram(0);
    if (state(plugin) != saved || difference(play(), original) > .00001f) return 45;
    load(edited);
    if (state(plugin) != edited || difference(play(true), expected) > .00001f) return 46;
    plugin.setStateInformation(legacy.getData(), static_cast<int>(legacy.getDataSize()) - 1);
    if (state(plugin) != edited) return 46;

    const juce::TemporaryFile temporary {juce::String(extension)};
    const auto& path = temporary.getFile();
    juce::MemoryOutputStream legacyPatch;
    legacyPatch.writeInt(0x59454b56);
    legacyPatch.write(legacy.getData(), legacy.getDataSize());
    if (!path.replaceWithData(legacyPatch.getData(), legacyPatch.getDataSize()) ||
        readPatch(path) != std::optional<Patch>{initial}) return 47;
    Patch modern {};
    std::transform(plugin.getParameters().begin(), plugin.getParameters().end(), modern.begin(),
                   [](const auto* parameter) { return parameter->getValue(); });
    if (savePatch(path, modern).isNotEmpty() || readPatch(path) != std::optional<Patch>{modern}) return 48;
    load(saved);
    return 0;
}

int verify(const char* file)
{
    using namespace studio::vowel;
    std::unique_ptr<Processor> instance(createPluginFilter());
    auto& plugin = *instance;
    auto& synth = dynamic_cast<VowelKeys&>(plugin);
    if (plugin.getBusCount(true) != 0 || !plugin.acceptsMidi() || plugin.producesMidi()) return 1;
    plugin.prepareToPlay(48000, 512);
    if (peak(render(plugin, 4096)) != 0) return 2;
    const auto opening = state(plugin);
    if (const auto advanced = testAdvancedState(plugin)) return advanced;
    plugin.reset();
    const auto first = render(plugin, 24000, {{91, note(57)}, {7000, off(57)}}, true);
    if (!std::all_of(first.begin(), first.begin() + 91, [](float x) { return x == 0; }) ||
        peak(first) < .001f || peak(first, 20500) != 0) return 3;
    set(plugin, "unison", 1);
    set(plugin, "release", 20);
    set(plugin, "attack", 5);
    set(plugin, "vibrato", 0);
    set(plugin, "breath", 0);
    const auto play = [&](Events events) {
        plugin.reset();
        return render(plugin, 16000, events);
    };
    const auto plain = play({{0, note(57)}});
    for (const auto& controller : {cc(1, 127), cc(2, 127), cc(74, 127), Midi::pitchWheel(1, 15000),
                                   Midi::channelPressureChange(1, 110)})
        if (difference(plain, play({{0, note(57)}, {2000, controller}})) < .01f) return 4;
    for (int i = 1; i < 5; ++i)
    {
        set(plugin, "vowel", static_cast<float>(i));
        if (difference(plain, play({{0, note(57)}})) < .02f) return 5;
    }
    set(plugin, "vowel", 0);
    set(plugin, "glide", 450);
    plugin.reset();
    const auto glidePass = render(plugin, 40000, {{0, note(57)}, {4096, off(57)}, {8192, note(69)}});
    const auto startError = periodError(glidePass, 9400), endError = periodError(glidePass, 34000);
    std::printf("PL-010 glide A4 cycle residual %.6f to %.6f\n", startError, endError);
    if (startError < .1f || endError > .03f) return 6;
    set(plugin, "glide", 0);
    set(plugin, "unison", 10);
    Events stack {{0, cc(64, 127)}};
    for (int key = 48; key < 58; ++key)
    {
        stack.emplace_back(0, note(key));
        stack.emplace_back(2000, off(key));
    }
    plugin.reset();
    const auto held = render(plugin, 8192, stack);
    if (synth.sounding() != 10 || peak(held, 7000) < .01f) return 7;
    if (peak(render(plugin, 4096, {{123, cc(123, 0)}}), 1500) != 0 || synth.sounding() != 0) return 8;
    render(plugin, 8192, stack);
    if (peak(render(plugin, 2048, {{13, cc(120, 0)}}), 13) != 0) return 9;
    render(plugin, 8192, stack);
    if (peak(render(plugin, 2048, {{0, cc(64, 0)}}), 1500) != 0) return 10;
    for (int i = 0; i < plugin.getNumPrograms(); ++i)
    {
        plugin.setCurrentProgram(i);
        if (plugin.getCurrentProgram() != i || plugin.getProgramName(i).isEmpty()) return 11;
    }
    const auto program = play({{0, Midi::programChange(1, 3)}, {0, note(57)}});
    const auto resetControls = play({{0, Midi::programChange(1, 3)}, {0, cc(11, 0)},
                                     {0, cc(121, 0)}, {0, note(57)}});
    if (difference(program, resetControls) > .0005f) return 16;
    plugin.setCurrentProgram(3);
    if (difference(program, play({{0, note(57)}})) > .0005f) return 12;
    Patch patch {};
    for (int i = 0; i < static_cast<int>(patch.size()); ++i) patch[i] = plugin.getParameters()[i]->getValue();
    const juce::TemporaryFile temporary {juce::String(extension)};
    const auto& path = temporary.getFile();
    if (savePatch(path, patch).isNotEmpty() || readPatch(path) != std::optional<Patch>{patch}) return 13;
    if (!path.replaceWithText("invalid") || readPatch(path)) return 14;
    plugin.setStateInformation(opening.getData(), static_cast<int>(opening.getSize()));
    plugin.reset();
    plugin.setNonRealtime(true);
    if (difference(first, render(plugin, 24000, {{91, note(57)}, {7000, off(57)}})) > .00001f) return 15;
    plugin.setNonRealtime(false);
    plugin.reset();
    return testEditor(plugin, file);
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        const auto status = verify(argc > 1 ? argv[1] : nullptr);
        std::printf("PL-010 regression result %d\n", status);
        return status;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "PL-010 %s\n", e.what());
        return 99;
    }
}
