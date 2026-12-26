#include "Patch.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
using namespace studio::glassCurrent;
using Samples = std::vector<float>;
constexpr std::array routeIds {"cutoff-wheel", "cutoff-pressure", "phase-wheel", "phase-pressure"};

void require(bool ok, const char* check)
{
    if (!ok) throw std::runtime_error(check);
}

juce::RangedAudioParameter& parameter(juce::AudioProcessor& plugIn, const char* id)
{
    for (auto* parameter : plugIn.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged && ranged->paramID == id)
            return *ranged;
    throw std::runtime_error(id);
}

void set(juce::AudioProcessor& plugIn, const char* id, float value)
{
    auto& control = parameter(plugIn, id);
    control.setValueNotifyingHost(control.convertTo0to1(value));
}

Patch parameters(const juce::AudioProcessor& plugIn)
{
    Patch values {};
    require(plugIn.getParameters().size() == static_cast<int>(values.size()), "Unexpected parameter count");
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = plugIn.getParameters()[static_cast<int>(i)]->getValue();
    return values;
}

void load(juce::AudioProcessor& plugIn, const juce::MemoryBlock& state)
{
    plugIn.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}

enum class Expression { wheel, channelPressure, polyPressure, both };

Samples render(juce::AudioProcessor& plugIn, bool offline = false, Expression expression = Expression::wheel)
{
    constexpr int blockSize = 256, blocks = 128;
    plugIn.reset();
    plugIn.setNonRealtime(offline);
    juce::AudioBuffer<float> block(2, blockSize);
    Samples samples(static_cast<size_t>(blockSize * blocks));
    for (int i = 0; i < blocks; ++i)
    {
        juce::MidiBuffer midi;
        if (i == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 55, .83f), 29);
        if (i == 4)
        {
            if (expression == Expression::wheel || expression == Expression::both)
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 104), 11);
            if (expression == Expression::channelPressure || expression == Expression::both)
                midi.addEvent(juce::MidiMessage::channelPressureChange(1, 91), 11);
            if (expression == Expression::polyPressure)
                midi.addEvent(juce::MidiMessage::aftertouchChange(1, 55, 91), 11);
        }
        if (i == 64) midi.addEvent(juce::MidiMessage::noteOff(1, 55), 33);
        plugIn.processBlock(block, midi);
        for (int channel = 0; channel < block.getNumChannels(); ++channel)
            for (int frame = 0; frame < blockSize; ++frame)
                require(std::isfinite(block.getSample(channel, frame)), "Nonfinite synth output");
        std::copy_n(block.getReadPointer(0), blockSize, samples.begin() + i * blockSize);
    }
    plugIn.setNonRealtime(false);
    return samples;
}

float difference(const Samples& a, const Samples& b)
{
    float peak = 0.f;
    for (size_t i = 0; i < a.size(); ++i)
        peak = std::max(peak, std::abs(a[i] - b[i]));
    return peak;
}

juce::Component* find(juce::Component& component, const juce::String& id)
{
    if (component.getComponentID() == id) return &component;
    for (auto* child : component.getChildren())
        if (auto* match = find(*child, id)) return match;
    return nullptr;
}

void capture(juce::Component& editor, const juce::File& file)
{
    if (file == juce::File{}) return;
    auto stream = file.createOutputStream();
    require(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *stream),
            "Could not write editor snapshot");
}

void checkEditor(juce::AudioProcessor& plugIn, const Samples& baseline, const juce::File& file)
{
    std::unique_ptr<juce::AudioProcessorEditor> editor(plugIn.createEditorIfNeeded());
    require(editor != nullptr, "Missing editor");
    auto* advanced = dynamic_cast<juce::Button*>(find(*editor, "advanced-settings"));
    auto* presets = dynamic_cast<juce::Button*>(find(*editor, "glass-current-factory"));
    auto* apply = dynamic_cast<juce::Button*>(find(*editor, "glass-patch-use"));
    auto* cancel = dynamic_cast<juce::Button*>(find(*editor, "glass-patch-cancel"));
    auto* quickPage = find(*editor, "glass-oscillators");
    auto* advancedPage = find(*editor, "glass-advanced");
    auto* sustainDial = dynamic_cast<juce::Slider*>(find(*editor, "glass-tone-sustain"));
    require(advanced && presets && apply && cancel && quickPage && advancedPage && sustainDial, "Missing editor controls");
    require(advanced->getWidth() == 36 && advanced->getHeight() == 36 && advanced->getWantsKeyboardFocus() &&
                advanced->getTitle().isNotEmpty() && advanced->getTooltip().isNotEmpty() &&
                presets->getX() - advanced->getRight() == 12, "Invalid Advanced header control");
    require(quickPage->isVisible() && !advancedPage->isVisible(), "Quick page must open first");
    const auto baseBounds = quickPage->getBounds();
    const auto editorWidth = editor->getWidth();
    capture(*editor, file);

    const auto showAdvanced = [&](bool show) {
        advanced->setToggleState(show, juce::dontSendNotification);
        advanced->onClick();
        require(advancedPage->isVisible() == show && quickPage->isVisible() != show, "Incorrect page visibility");
    };
    const auto quickTitle = advanced->getTitle();
    showAdvanced(true);
    require(advanced->getTitle() != quickTitle && sustainDial->getWantsKeyboardFocus() &&
                sustainDial->getTitle().isNotEmpty() && sustainDial->getTooltip().isNotEmpty() &&
                advancedPage->getLocalBounds().contains(advancedPage->getLocalArea(sustainDial, sustainDial->getLocalBounds())),
            "Invalid Advanced page controls");
    for (const auto* id : routeIds)
    {
        auto* dial = dynamic_cast<juce::Slider*>(find(*editor, juce::String("glass-") + id));
        require(dial && dial->isVisible() && dial->getWantsKeyboardFocus() &&
                    dial->getTitle().isNotEmpty() && dial->getTooltip().isNotEmpty() &&
                    advancedPage->getLocalBounds().contains(advancedPage->getLocalArea(dial, dial->getLocalBounds())),
                "Invalid expression control");
    }
    if (file != juce::File{})
        capture(*editor, file.getSiblingFile(file.getFileNameWithoutExtension() + "-advanced.png"));

    presets->onClick();
    auto* browser = find(*editor, "glass-patch-browser");
    require(editor->getWidth() > editorWidth && browser && browser->isVisible() && advancedPage->isVisible() &&
                !advancedPage->getBounds().intersects(browser->getBounds()), "Drawer obstructs the Advanced page");
    if (file != juce::File{})
        capture(*editor, file.getSiblingFile(file.getFileNameWithoutExtension() + "-advanced-open.png"));
    presets->onClick();
    require(editor->getWidth() == editorWidth, "Drawer did not restore size");

    const auto initial = parameters(plugIn);
    auto* cutoffWheelDial = static_cast<juce::Slider*>(find(*editor, "glass-cutoff-wheel"));
    cutoffWheelDial->setValue(0, juce::sendNotificationSync);
    sustainDial->setValue(82, juce::sendNotificationSync);
    const auto draft = render(plugIn);
    require(parameters(plugIn) == initial && difference(baseline, draft) > .0001f, "Draft should audition before Apply");
    require(difference(baseline, render(plugIn, true)) == 0, "Offline render must ignore the editor draft");
    showAdvanced(false);
    require(quickPage->getBounds() == baseBounds, "Quick controls moved");
    showAdvanced(true);
    require(sustainDial->getValue() == 82 && cutoffWheelDial->getValue() == 0, "Switching pages lost the draft");
    cancel->onClick();
    require(parameters(plugIn) == initial && difference(baseline, render(plugIn)) == 0, "Cancel published an edit");

    cutoffWheelDial->setValue(0, juce::sendNotificationSync);
    sustainDial->setValue(82, juce::sendNotificationSync);
    apply->onClick();
    require(parameters(plugIn) != initial && difference(draft, render(plugIn, true)) == 0, "Apply failed to publish the Advanced edit");
}

void check(juce::AudioProcessor& plugIn, const juce::File& file)
{
    constexpr std::array legacyIds {"wave", "blend", "detune", "ratio", "shape", "octave", "cutoff", "resonance",
                                    "sweep", "drive", "attack", "decay", "sustain", "release", "motion-rate",
                                    "motion", "spread", "output"};
    static_assert(legacyIds.size() == legacyParameterCount);
    for (size_t i = 0; i < legacyIds.size(); ++i)
        require(parameter(plugIn, legacyIds[i]).getParameterIndex() == static_cast<int>(i), "Legacy parameter order changed");

    constexpr std::array v2Ids {"tone-attack", "tone-decay", "tone-sustain", "tone-release",
                                 "cutoff-expression", "phase-expression"};
    static_assert(v2Ids.size() == cutoffWheel);
    for (size_t i = 0; i < v2Ids.size(); ++i)
        require(parameter(plugIn, v2Ids[i]).getParameterIndex() == static_cast<int>(legacyParameterCount + i),
                "Version 2 parameter order changed");

    set(plugIn, "cutoff", 390);
    set(plugIn, "sweep", 63);
    set(plugIn, "blend", 59);
    plugIn.prepareToPlay(48000, 256);
    const auto baseline = render(plugIn);
    require(std::any_of(baseline.begin(), baseline.end(), [](float sample) { return std::abs(sample) > .002f; }),
            "No synth output");
    const auto initial = parameters(plugIn);
    juce::MemoryOutputStream legacy;
    legacy.writeInt(1);
    for (size_t i = 0; i < legacyParameterCount; ++i) legacy.writeFloat(initial[i]);

    const std::array changes {std::pair{"tone-attack", 480.f}, std::pair{"tone-decay", 15.f},
                              std::pair{"tone-sustain", 82.f}, std::pair{"tone-release", 8.f},
                              std::pair{"cutoff-expression", 0.f}, std::pair{"phase-expression", 0.f}};
    for (const auto& [id, value] : changes)
    {
        set(plugIn, id, value);
        require(difference(baseline, render(plugIn)) > .0001f, id);
        load(plugIn, legacy.getMemoryBlock());
        require(parameters(plugIn) == initial, "Version 1 state failed to reset Advanced controls");
    }
    require(difference(baseline, render(plugIn, true)) == 0, "Version 1 state changed the sound");

    const auto channelPressure = render(plugIn, false, Expression::channelPressure);
    const auto polyPressure = render(plugIn, false, Expression::polyPressure);
    require(difference(channelPressure, polyPressure) == 0 && difference(baseline, channelPressure) > .0001f,
            "Channel and note pressure should feed the same routes");
    for (size_t i = 0; i < routeIds.size(); ++i)
    {
        const auto* id = routeIds[i];
        const auto wheelRoute = i % 2 == 0;
        set(plugIn, id, 0);
        const auto wheelSound = render(plugIn);
        const auto pressureSound = render(plugIn, false, Expression::channelPressure);
        require(wheelRoute ? difference(baseline, wheelSound) > .0001f && difference(channelPressure, pressureSound) == 0
                           : difference(baseline, wheelSound) == 0 && difference(channelPressure, pressureSound) > .0001f,
                id);
        set(plugIn, id, 100);
    }

    set(plugIn, "cutoff-expression", 42);
    set(plugIn, "phase-expression", 67);
    const auto v2Values = parameters(plugIn);
    const auto v2Sound = render(plugIn, false, Expression::both);
    juce::MemoryOutputStream v2;
    v2.writeInt(sharedExpressionVersion);
    for (size_t i = 0; i < legacyParameterCount + cutoffWheel; ++i) v2.writeFloat(v2Values[i]);

    set(plugIn, "cutoff-pressure", 15);
    load(plugIn, v2.getMemoryBlock());
    require(parameters(plugIn) == v2Values && difference(v2Sound, render(plugIn, true, Expression::both)) == 0,
            "Version 2 state failed to preserve the shared expression sound");

    set(plugIn, "tone-attack", 480);
    set(plugIn, "tone-decay", 15);
    set(plugIn, "tone-sustain", 82);
    set(plugIn, "tone-release", 8);
    for (size_t i = 0; i < routeIds.size(); ++i) set(plugIn, routeIds[i], 17.f + 16.f * static_cast<float>(i));
    const auto edited = parameters(plugIn);
    const auto advanced = render(plugIn, false, Expression::both);
    juce::MemoryBlock state;
    plugIn.getStateInformation(state);
    load(plugIn, legacy.getMemoryBlock());
    load(plugIn, state);
    require(parameters(plugIn) == edited && difference(advanced, render(plugIn, true, Expression::both)) == 0,
            "Version 3 state failed to restore Advanced controls and sound");
    plugIn.setStateInformation(legacy.getData(), static_cast<int>(legacy.getDataSize()) - 1);
    require(parameters(plugIn) == edited, "Truncated legacy state altered sound");

    const juce::TemporaryFile temporary {juce::String(patchExtension)};
    const auto& patchFile = temporary.getFile();
    juce::MemoryOutputStream v1Patch;
    v1Patch.writeInt(patchMagic);
    v1Patch.write(legacy.getData(), legacy.getDataSize());
    require(patchFile.replaceWithData(v1Patch.getData(), v1Patch.getDataSize()) &&
                readPatch(patchFile) == std::optional<Patch>{initial}, "Version 1 user patch did not migrate");
    juce::MemoryOutputStream v2Patch;
    v2Patch.writeInt(patchMagic);
    v2Patch.write(v2.getData(), v2.getDataSize());
    require(patchFile.replaceWithData(v2Patch.getData(), v2Patch.getDataSize()) &&
                readPatch(patchFile) == std::optional<Patch>{v2Values}, "Version 2 user patch did not migrate");
    require(savePatch(patchFile, edited).isEmpty() && readPatch(patchFile) == std::optional<Patch>{edited},
            "Version 3 user patch did not round-trip");
    v1Patch.writeByte(0);
    require(patchFile.replaceWithData(v1Patch.getData(), v1Patch.getDataSize()) && !readPatch(patchFile),
            "Accepted malformed user patch");

    load(plugIn, legacy.getMemoryBlock());
    checkEditor(plugIn, baseline, file);
    plugIn.releaseResources();
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        std::unique_ptr<juce::AudioProcessor> plugIn(createPluginFilter());
        const auto file = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File{};
        check(*plugIn, file);
        std::puts("Glass Current v1/v2/v3 state, user patches, expression and editor draft passed");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "Glass Current regression: %s\n", error.what());
        return 1;
    }
}
