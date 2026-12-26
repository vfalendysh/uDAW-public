#include "HelixWheel.h"
#include "../../Daw/PluginHost.h"
#include "../../Daw/PluginBrowser.h"
#include "../../Daw/Project/ProjectInternal.h"
#include "../../Daw/InsertActions.h"
#include "../DeviceEditorChecks.h"
#include "../../Shared/UserWorkspace.h"
#include "../../Shared/Ui/PluginAbout.h"
#include <cstring>

namespace
{
using studio::Helix13;
using namespace studio::helix13;
constexpr double rate = 48000.0;

class Clock final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    PositionInfo position;
};

void prepare(Helix13& synth)
{
    synth.setRateAndBufferSizeDetails(rate, 512);
    synth.prepareToPlay(rate, 512);
}

bool lowContour()
{
    Voice voice;
    voice.init(rate);
    auto p = defaults();
    p[Steps] = p[Wave] = p[Pluck] = 0;
    p[Sustain] = 1;
    for (int i = 0; i < 4; ++i) p[Lock + i] = 1;
    for (int key : {0, 20, 21, 22})
    {
        voice.start(p, 0, key, -1, 1, 1, rate);
        const auto expected = 27.5 * std::exp2((key - 21) / 12.) / 2;
        if (rate / expected > voice.string.data.size() - 2 ||
            .72 * rate / expected > voice.mod.data.size() - 2) return false;
        double previous = 0;
        int first = -1, last = -1, periods = 0;
        for (int sample = 0; sample < 3 * rate; ++sample)
        {
            const auto value = voice.tick(p, rate, 0, 1, 1, 1, 1);
            if (!std::isfinite(value)) return false;
            if (sample > rate && previous <= 0 && value > 0)
            {
                if (first < 0) first = sample;
                else ++periods;
                last = sample;
            }
            previous = value;
        }
        if (periods < 1 || std::abs(periods * rate / (last - first) - expected) > .001) return false;
    }
    return true;
}

bool wheelMotion()
{
    auto params = defaults();
    params[Phase] = 0;
    WheelMotion motion;
    motion.update(params, 0, 0);
    if (motion.update(params, 0, 10)) return false;
    motion.update(params, 1, 20);
    motion.update(params, 1, 82.5);
    if (motion.pitch.position != .5f || motion.effects.position != 0) return false;
    motion.update(params, 2, 82.5);
    if (motion.pitch.position != .5f) return false;
    motion.update(params, 3, 220);
    motion.update(params, 3, 282.5);
    if (motion.pitch.position != 2.5f || motion.effects.position != .5f) return false;

    // Both rings cross zero on the same event, without a long reverse spin.
    for (int hold : {1, 3})
    {
        params[Hold] = hold == 3 ? 1 : 0;
        WheelMotion seam;
        seam.update(params, 260 * hold - 1, 0);
        seam.update(params, 0, 20);
        seam.update(params, 0, 82.5);
        if (seam.pitch.position != -.5f || seam.effects.position != -.5f) return false;
        seam.update(params, 0, 145);
        if (seam.pitch.position != 0 || seam.effects.position != 0 || seam.update(params, 0, 160)) return false;
    }
    return true;
}

bool cycles(Helix13& synth)
{
    juce::AudioBuffer<float> audio(2, 16);
    synth.setValue(Timing, 0.0f);
    for (const int hold : {1, 3})
    {
        synth.setValue(Hold, hold == 3 ? 1.0f : 0.0f);
        synth.reset();
        const int length = 13 * 20 * hold;
        for (int event = 0; event <= length; ++event)
        {
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 62, 0.8f), 4);
            if (event == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, 65, 0.8f), 4);
            midi.addEvent(juce::MidiMessage::noteOff(1, 62), 12);
            if (event == 0)
                midi.addEvent(juce::MidiMessage::noteOff(1, 65), 12);
            audio.clear();
            synth.processBlock(audio, midi);
            if (synth.displayStep() != event % length) return false;
        }
        auto pattern = defaults();
        pattern[Hold] = hold == 3 ? 1.0 : 0.0;
        pattern[Phase] = 0.0;
        for (int event = 0; event < length; ++event)
            if (step(event) != event % 13 || glyph(pattern, event) != event / hold % 20)
                return false;
    }
    return true;
}

bool projectClock(Helix13& synth)
{
    Clock clock;
    clock.position.setBpm(120.0);
    clock.position.setIsPlaying(true);
    synth.setPlayHead(&clock);
    const juce::ScopeGuard detach{[&] { synth.setPlayHead(nullptr); }};
    synth.reset();
    synth.setValue(Hold, 1.0f);
    synth.setValue(Timing, 1.0f);
    juce::AudioBuffer<float> audio(2, 512);
    constexpr int noteOffset = 240;
    for (const double beat : {257.0, 1.5, -0.25})
    {
        // The note arrives at the following semiquaver, irrespective of which block contains it.
        clock.position.setPpqPosition(beat - 0.006);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 62, 0.8f), noteOffset);
        audio.clear();
        synth.processBlock(audio, midi);
        const auto tick = static_cast<int>(beat * 4.0);
        const auto expected = (tick % 780 + 780) % 780;
        if (synth.displayStep() != expected) return false;
    }
    return true;
}

bool tempoRampClock(PluginRuntime& runtime)
{
    if (!runtime.setPatchParameter("timing", 1.f) || !runtime.setPatchParameter("hold", 1.f))
        return false;
    for (int i = Lock; i < Steps; ++i)
        if (!runtime.setPatchParameter(parameterIds[static_cast<size_t>(i)], 1.f)) return false;

    constexpr double beat = 6.25;
    constexpr int targetStep = 25 % 13;
    constexpr int tail = 512;
    for (const auto [from, to] : {std::pair{120., 300.}, std::pair{300., 120.}, std::pair{120., 120.}})
    {
        std::array changes {TempoChange{2, from}, TempoChange{3, to}};
        changes.front().overrides.endBpm = to;
        const TempoMap timing {120, {}, changes};
        const auto frame = std::llround(timing.timeAtQuarter(beat) * rate);
        for (const int size : {64, 512})
        {
            const auto start = frame / size * size;
            const auto render = [&](bool reference) {
                std::vector<float> wave;
                runtime.reset();
                for (int step = 0; step < 13; ++step)
                    if (!runtime.setPatchParameter(parameterIds[static_cast<size_t>(Steps + step)],
                                                   reference || step == targetStep ? 1.f : 0.f))
                        return wave;
                std::array<float, tail> left {}, right {};
                for (int offset = 0; offset < size + tail; offset += size)
                {
                    juce::MidiBuffer midi;
                    if (offset == 0)
                        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), static_cast<int>(frame - start));
                    runtime.process(left.data(), right.data(), size, start + offset, rate, timing, &midi);
                    wave.insert(wave.end(), left.begin(), left.begin() + size);
                }
                return wave;
            };
            // The flat contour renders the intended pitch whichever clock step is selected. The
            // other contour renders it only at the exact semiquaver, for both callback sizes.
            const auto reference = render(true);
            const auto contour = render(false);
            if (reference.empty() || contour.size() != reference.size() ||
                std::none_of(contour.begin(), contour.end(), [](float value) { return std::abs(value) > .01f; }) ||
                !std::equal(contour.begin(), contour.end(), reference.begin(),
                            [](float x, float y) { return std::abs(x - y) < .0001f; }))
                return false;
        }
    }
    return true;
}

bool outputLevel(PluginRuntime& runtime)
{
    const auto render = [&](float level, bool chord) {
        runtime.reset();
        if (!runtime.setPatchParameter("level", level)) return -1.f;
        std::array<float, 512> left {}, right {};
        juce::MidiBuffer midi;
        if (chord)
        {
            for (int key : {48, 52, 55, 60, 64, 67})
                midi.addEvent(juce::MidiMessage::noteOn(1, key, 1.f), 0);
        }
        else
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(90)), 0);
        float peak = 0.f;
        for (int block = 0; block < 47; ++block)
        {
            runtime.process(left.data(), right.data(), 512, block * 512, rate, {120, {}, {}}, &midi);
            midi.clear();
            for (size_t i = 0; i < left.size(); ++i)
            {
                if (!std::isfinite(left[i]) || !std::isfinite(right[i])) return -1.f;
                peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
            }
        }
        return peak;
    };
    const auto quiet = render(0, false);
    const auto original = render(.57f, false);
    const auto full = render(1, false);
    const auto chord = render(1, true);
    std::printf("Helix 13 hosted peaks at 0, 57, 100 percent and full chord: %.4f %.4f %.4f %.4f\n",
                quiet, original, full, chord);
    runtime.reset();
    return runtime.setPatchParameter("level", .57f) && quiet == 0 && original > .14f && original < .17f &&
           full > .51f && full < .57f && chord > full && chord < .98f;
}

bool playback(PluginRuntime& runtime)
{
    std::array<float, 512> left {}, right {};
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 62, 0.83f), 79);
    runtime.process(left.data(), right.data(), 512, 0, rate, {120, {}, {}}, &midi,
                    {}, nullptr, nullptr, false);
    if (!std::all_of(left.begin(), left.begin() + 79, [](float sample) { return sample == 0.0f; }) ||
        !std::all_of(right.begin(), right.begin() + 79, [](float sample) { return sample == 0.0f; }))
        return false;
    float peak = 0.0f;
    for (int block = 0; block < 12; ++block)
    {
        for (size_t i = 0; i < left.size(); ++i)
        {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i])) return false;
            peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
        }
        midi.clear();
        runtime.process(left.data(), right.data(), 512, (block + 1) * 512, rate, {120, {}, {}}, &midi,
                        {}, nullptr, nullptr, false);
    }
    if (peak < 0.01f || peak >= 1.0f) return false;
    midi.addEvent(juce::MidiMessage::allSoundOff(1), 20);
    runtime.process(left.data(), right.data(), 512, 13 * 512, rate, {120, {}, {}}, &midi,
                    {}, nullptr, nullptr, false);
    if (!std::all_of(left.begin() + 20, left.end(), [](float sample) { return sample == 0.0f; }) ||
        !std::all_of(right.begin() + 20, right.end(), [](float sample) { return sample == 0.0f; }))
        return false;
    midi.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, 0.9f), 0);
    runtime.process(left.data(), right.data(), 512, 14 * 512, rate, {120, {}, {}}, &midi,
                    {}, nullptr, nullptr, false);
    return std::any_of(left.begin(), left.end(), [](float sample) { return std::abs(sample) > 0.001f; });
}

juce::Component* findControl(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren())
        if (auto* result = findControl(*child, id)) return result;
    return nullptr;
}

constexpr std::array extraIds {"lfoRate", "lfoShape", "delayDivision", "delayFeedback", "roomDecay", "stereoSpread"};

bool advancedSound()
{
    const auto fail = [](const char* reason) {
        std::fprintf(stderr, "Helix 13 Advanced: %s.\n", reason);
        return false;
    };
    Helix13 synth;
    prepare(synth);
    if (synth.getParameters().size() != Count || LegacyCount != 35 || Count != 41) return fail("parameter count");
    for (int i = 0; i < Count; ++i)
    {
        auto* control = synth.getHostedParameter(i);
        const auto expected = i < LegacyCount ? parameterIds[i] : extraIds[i - LegacyCount];
        if (!control || !control->isAutomatable() || control->getParameterID() != expected) return fail("parameter ID or automation flag");
    }
    const auto render = [&] {
        synth.reset();
        juce::AudioBuffer<float> audio(2, 512);
        std::vector<float> wave;
        for (int block = 0; block < 96; ++block)
        {
            juce::MidiBuffer midi;
            if (block == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, .85f), 0);
            if (block == 18) midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            synth.processBlock(audio, midi);
            for (int channel = 0; channel < 2; ++channel)
                wave.insert(wave.end(), audio.getReadPointer(channel), audio.getReadPointer(channel) + 512);
        }
        return wave;
    };
    juce::MemoryBlock oldState;
    synth.getStateInformation(oldState);
    if (oldState.getSize() != 4 + 35 * 8) return fail("legacy state size");
    const auto original = render();
    for (int i = LegacyCount; i < Count; ++i)
    {
        synth.setValue(i, 1.f);
        const auto changed = render();
        float difference = 0;
        for (size_t j = 0; j < changed.size(); ++j)
        {
            if (!std::isfinite(changed[j]) || std::abs(changed[j]) > .981f) return fail("peak out of bounds");
            difference = std::max(difference, std::abs(changed[j] - original[j]));
        }
        if (difference < .0001f)
        {
            std::fprintf(stderr, "Helix 13: %s had no audible effect.\n", extraIds[i - LegacyCount]);
            return fail("unchanged signal");
        }
        synth.setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
        if (synth.value(i) != synth.getParameters()[i]->getDefaultValue()) return fail("restoring factory value");
    }
    if (render() != original) return fail("legacy render recall");
    // JUCE snaps a loaded step to n * float(1/24), which can differ from float(n/24).
    // Preserve pitches exactly and compare the extension against that loaded representation.
    juce::MemoryBlock loaded;
    synth.getStateInformation(loaded);
    if (loaded.getSize() != oldState.getSize()) return fail("loaded legacy size");
    juce::MemoryInputStream raw(oldState, false);
    if (raw.readInt() != 1301) return fail("legacy tag");
    for (int i = 0; i < LegacyCount; ++i)
        if (std::abs(synth.value(i) - raw.readDouble()) > 1.e-7)
            return fail("legacy control changed on load");
    for (int i = LegacyCount; i < Count; ++i) synth.setValue(i, 1.f);
    const auto extended = render();
    juce::MemoryBlock saved;
    synth.getStateInformation(saved);
    if (saved.getSize() != oldState.getSize() + 4 + 6 * 8 ||
        std::memcmp(saved.getData(), loaded.getData(), loaded.getSize()) != 0) return fail("extended data header");
    synth.resetToDefaults();
    synth.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()) - 1);
    if (render() != original) return fail("partial state accepted");
    synth.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    return render() == extended || fail("extended audio recall");
}

bool advancedEditor(const juce::File* directory)
{
    Helix13 synth;
    prepare(synth);
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    if (!editor) return false;
    // Exercise the same three-button header as ExternalPlugin::createEditor.
    studio::addPluginAbout(*editor, {productName, {}, "uDAW", "VST3", true});
    editor->setVisible(true);
    auto control = [&](const char* id) { return findControl(*editor, id); };
    auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(control(id)); };
    auto* settings = button("advanced-settings");
    auto* drawer = button("helix-presets");
    auto* cancel = button("helix-cancel");
    auto* apply = button("helix-use");
    auto* advanced = control("helix-advanced");
    auto* wave = dynamic_cast<juce::Slider*>(control("wave"));
    auto* speed = dynamic_cast<juce::Slider*>(control("lfoRate"));
    auto* shape = dynamic_cast<studio::PluginValueButton*>(control("lfoShape"));
    if (!settings || !settings->onClick || !drawer || !cancel || !apply || !button("plugin-about") ||
        !advanced || advanced->isVisible() || !wave || !speed || !shape) return false;
    int headerButtons = 0;
    for (auto* child : settings->getParentComponent()->getChildren())
        if (auto* key = dynamic_cast<juce::Button*>(child);
            key && dynamic_cast<studio::PluginHeaderLook*>(&key->getLookAndFeel())) ++headerButtons;
    if (headerButtons != 3) return false;
    const auto show = [&](bool second) {
        const auto bounds = editor->getLocalBounds();
       #if JUCE_WINDOWS
        if (!static_cast<juce::Component&>(*settings).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
            !studio::app::dispatchWindowMessagesUntil([&] { return settings->getToggleState() == second; })) return false;
       #else
        settings->setToggleState(second, juce::sendNotificationSync);
       #endif
        return editor->getLocalBounds() == bounds && advanced->isVisible() == second && wave->isVisible() != second &&
               !settings->getTooltip().isEmpty() && !settings->getTitle().isEmpty();
    };
    const auto inspect = [&](const char* file) {
        int count = 0;
        juce::TextButton* presets = nullptr;
        if (!studio::deviceChecks::inspect(*editor, presets, count) || presets != drawer) return false;
        for (const auto* id : extraIds)
        {
            auto* item = control(id);
            if (!item || !item->getWantsKeyboardFocus() || !item->isVisible()) return false;
            const auto centre = editor->getLocalArea(item, item->getLocalBounds()).getCentre();
            auto* hit = editor->getComponentAt(centre);
            if (!hit || (hit != item && !item->isParentOf(hit))) return false;
        }
        if (!directory) return true;
        auto stream = directory->getChildFile(file).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
    };
    const auto initial = synth.value(Wave);
    if (!show(true) || !inspect("Helix13-advanced.png")) return false;
    speed->setValue(.8, juce::sendNotificationSync);
    shape->setSelectedItemIndex(1, juce::sendNotificationSync);
    drawer->onClick();
    auto* results = dynamic_cast<juce::ListBox*>(control("effect-presets-results"));
    if (!results || !results->getListBoxModel() || results->getListBoxModel()->getNumRows() != 6 ||
        !drawer->getToggleState() || !inspect("Helix13-advanced-open.png") || !show(false) ||
        !drawer->getToggleState()) return false;
    wave->setValue(.1, juce::sendNotificationSync);
    if (!show(true) || std::abs(synth.value(LfoRate) - .8f) > .001f || std::abs(synth.value(LfoShape) - 1.f / 3) > .001f ||
        synth.getParameters()[LfoRate]->getValue() != .5f || synth.getParameters()[Wave]->getValue() != initial) return false;
    cancel->onClick();
    if (synth.value(LfoRate) != .5f || synth.value(LfoShape) != 0 || synth.value(Wave) != initial) return false;
    speed->setValue(.7, juce::sendNotificationSync);
    if (!show(false)) return false;
    wave->setValue(.2, juce::sendNotificationSync);
    apply->onClick();
    editor.reset();
    return std::abs(synth.value(LfoRate) - .7f) < .001f && std::abs(synth.value(Wave) - .2f) < .001f;
}

bool editorChanges()
{
    Helix13 synth;
    prepare(synth);
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    auto* pitch = findControl(*editor, "helix-contour");
    auto* wave = dynamic_cast<juce::Slider*>(findControl(*editor, "wave"));
    auto* cancel = dynamic_cast<juce::Button*>(findControl(*editor, "helix-cancel"));
    auto* apply = dynamic_cast<juce::Button*>(findControl(*editor, "helix-use"));
    if (!pitch || !wave || !cancel || !apply || cancel->getTitle() != studio::tr("Discard changes and close") ||
        apply->getTitle() != studio::tr("Apply changes and close")) return false;
    for (int i = Wave; i <= Gain; ++i)
    {
        auto* dial = dynamic_cast<juce::Slider*>(findControl(*editor, synth.getHostedParameter(i)->getParameterID()));
        if (!dial || !dial->getWantsKeyboardFocus() || !dial->isVisible() || dial->getBounds().isEmpty()) return false;
    }
    for (const auto* id : {"helix-contour", "drive", "motion", "filter", "harmony"})
    {
        auto* client = dynamic_cast<juce::TooltipClient*>(findControl(*editor, id));
        if (!client || client->getTooltip().isEmpty()) return false;
    }
    // JUCE creates accessibility handlers only for components with a native peer.
    editor->setTopLeftPosition(-10000, -10000);
    editor->addToDesktop(juce::ComponentPeer::windowHasTitleBar);
    auto* handler = pitch->getAccessibilityHandler();
    auto* value = handler ? handler->getValueInterface() : nullptr;
    if (!value || value->isReadOnly() || value->getCurrentValue() != 0) return false;
    const auto first = value->getCurrentValueAsString();
    if (!handler->getTitle().contains(first) || !first.contains("+0")) return false;
    for (int i = 1; i < 13; ++i)
    {
        if (!pitch->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) ||
            !handler->getTitle().contains(value->getCurrentValueAsString()) ||
            !handler->getTitle().contains(juce::String(i + 1))) return false;
    }
    for (int i = 1; i < 13; ++i)
        if (!pitch->keyPressed(juce::KeyPress(juce::KeyPress::leftKey))) return false;
    for (int i = Wave; i <= Gain; ++i)
    {
        auto* dial = findControl(*editor, synth.getHostedParameter(i)->getParameterID());
        if (!dial || !dial->getAccessibilityHandler() ||
            dial->getAccessibilityHandler()->getDescription() != Helix13::parameterText(i, synth.value(i)) ||
            !dial->getAccessibilityHandler()->getHelp().contains(Helix13::parameterText(i, synth.value(i)))) return false;
    }
    if (!pitch->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) ||
        value->getCurrentValueAsString() == first) return false;
    value->setValue(-5);
    if (value->getCurrentValue() != -5 || !handler->getTitle().contains("-5") || !value->getCurrentValueAsString().contains("-5")) return false;
    if (!pitch->keyPressed(juce::KeyPress(juce::KeyPress::leftKey))) return false;
    editor->removeFromDesktop();
    const auto initial = synth.value(Wave);
    const auto up = juce::KeyPress(juce::KeyPress::upKey);
    wave->setValue(.8, juce::sendNotificationSync);
    if (!pitch->keyPressed(up) || synth.value(Steps) <= .5f || std::abs(synth.value(Wave) - .8f) > .001f ||
        synth.getParameters()[Wave]->getValue() != initial) return false;
    cancel->onClick();
    if (synth.value(Wave) != initial || synth.value(Steps) != .5f) return false;
    wave->setValue(.7, juce::sendNotificationSync);
    if (!pitch->keyPressed(up)) return false;
    apply->onClick();
    editor.reset();
    return std::abs(synth.value(Wave) - .7f) < .001f && std::abs(synth.value(Steps) - 13.f / 24) < .001f;
}

// Reproduce the 96-note handoff performance at 120 BPM through the native processor.
bool captureWheel(const juce::File& directory, WheelMotion& motion, const Helix13& synth, int frame)
{
    const auto params = synth.displayParameters();
    const int event = synth.displayStep();
    motion.update(params, event, frame * (1000.0 / 60));
    constexpr int inset = studio::reverbLab::screenGlassInset + studio::SettingsPanel::padding;
    constexpr int size = 376 + 2 * inset;
    juce::Image image(juce::Image::RGB, size, size, true, juce::SoftwareImageType{});
    {
        juce::Graphics g(image);
        studio::reverbLab::screen(g, image.getBounds().toFloat());
        drawWheel(g, image.getBounds().reduced(inset), params, event, motion);
    }
    auto out = directory.getChildFile("wheel-" + juce::String(frame).paddedLeft('0', 3) + ".png").createOutputStream();
    return out && out->setPosition(0) && out->truncate().wasOk() && juce::PNGImageFormat().writeImageToStream(image, *out);
}

bool referencePerformance(const juce::File* directory)
{
    Helix13 synth;
    synth.setNonRealtime(true);
    prepare(synth);
    constexpr int frames = 15 * 48000, blockSize = 512;
    constexpr int roots[] {48, 48, 45, 41, 48, 43};
    juce::MidiBuffer pattern;
    for (int n = 0; n < 96; ++n)
    {
        const int key = roots[n / 16] + (n % 8 == 6 ? 12 : 0);
        const auto velocity = static_cast<juce::uint8>(n % 4 == 0 ? 110 : n % 4 == 2 ? 90 : 68);
        pattern.addEvent(juce::MidiMessage::noteOn(1, key, velocity), n * 6000);
        pattern.addEvent(juce::MidiMessage::noteOff(1, key), n * 6000 + 4200);
    }
    juce::AudioBuffer<float> audio(2, frames);
    double power = 0, peak = 0;
    WheelMotion motion;
    int frame = 0;
    const bool capture = directory && juce::SystemStats::getEnvironmentVariable("UDAW_HELIX_MOTION_FRAMES", {}).isNotEmpty();
    for (int start = 0; start < frames; start += blockSize)
    {
        const int length = std::min(blockSize, frames - start);
        juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), 2, start, length);
        juce::MidiBuffer events;
        events.addEvents(pattern, start, length, -start);
        synth.processBlock(block, events);
        if (capture && frame < 360 && frame * 800 < start + length)
            if (!captureWheel(*directory, motion, synth, frame++)) return false;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < length; ++i)
            {
                const double sample = block.getSample(ch, i);
                if (!std::isfinite(sample)) return false;
                power += sample * sample;
                peak = std::max(peak, std::abs(sample));
            }
    }
    const double rms = std::sqrt(power / (frames * 2));
    std::printf("Helix 13: reference performance peak %.6f, RMS %.6f\n", peak, rms);
    if (std::abs(peak - .312) > .005 || std::abs(rms - .062) > .002 || synth.displayStep() != 95) return false;
    if (!directory) return true;
    auto stream = directory->getChildFile("Helix13-native.wav").createOutputStream();
    if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
    std::unique_ptr<juce::OutputStream> output = std::move(stream);
    auto writer = juce::WavAudioFormat().createWriterFor(output, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(2).withBitsPerSample(16));
    if (!writer) return false;
    return writer->writeFromAudioSampleBuffer(audio, 0, frames);
}

template<class T>
T* findChild(juce::Component& parent)
{
    if (auto* result = dynamic_cast<T*>(&parent)) return result;
    for (auto* child : parent.getChildren())
        if (auto* result = findChild<T>(*child)) return result;
    return nullptr;
}

// Older projects store the VST3 description without a class ID or a slot UUID.
bool externalProjectRecall(const juce::PluginDescription& external, const juce::PluginDescription& bundled)
{
    const auto saved = udaw::project::object({{"name", external.name},
                                               {"description", external.createXml()->toString()},
                                               {"state", ""}, {"bypass", false}});
    PluginSlot slot;
    if (!udaw::project::decodePlugin(saved, slot) || PluginRuntime::isStockPlugin(slot)) return false;
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription requested;
    if (!xml || !requested.loadFromXml(*xml) || !PluginRuntime::sameVst3Class(requested, external) ||
        requested.manufacturerName != external.manufacturerName ||
        requested.fileOrIdentifier != external.fileOrIdentifier) return false;
    auto namesake = external;
    ++namesake.uniqueId;
    const auto available = [&](const juce::Array<juce::PluginDescription>& enabled) {
        return PluginRuntime::patchPluginAvailable(slot.description, slot.vst3ClassId, true, enabled);
    };
    return !available(PluginRuntime::stockInstruments()) && !available({bundled, namesake}) &&
           available({bundled, external});
}

bool pickerSelection(const juce::PluginDescription& bundled)
{
    studio::PluginBrowser browser(true, 0);
    auto* list = findChild<juce::ListBox>(browser);
    if (!list) return false;
    studio::PluginCatalog::PickerState view;
    view.search = "Helix 13";
    browser.restoreView(view);
    juce::PluginDescription external;
    external.name = "Helix 13";
    external.manufacturerName = "Helix Workshop";
    external.pluginFormatName = "VST3";
    external.isInstrument = true;
    external.uniqueId = 13;
    external.fileOrIdentifier = "Helix13.vst3";
    if (!externalProjectRecall(external, bundled)) return false;
    browser.replaceCatalog({external, bundled});
    browser.replaceCatalog({external, bundled});
    if (list->getListBoxModel()->getNumRows() != 2) return false;
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_CREATIVE_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(folder))
    {
        list->selectRow(0);
        auto file = juce::File(folder).getChildFile("Helix13-picker.png").createOutputStream();
        if (!file || !file->setPosition(0) || file->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(browser.createComponentSnapshot(browser.getLocalBounds()), *file))
            return false;
    }
    browser.replaceCatalog({bundled});
    if (list->getListBoxModel()->getNumRows() != 1) return false;
    bool loaded = false;
    browser.chosen = [&](const auto& item, int mode) {
        loaded = mode == 0 && PluginRuntime::sameVst3Class(item, bundled) &&
                 item.fileOrIdentifier == bundled.fileOrIdentifier && item.name == productName &&
                 item.manufacturerName == "uDAW" && studio::PluginCatalog::isEnabled(item);
    };
    list->selectRow(0);
    list->getListBoxModel()->returnKeyPressed(0);
    return loaded;
}

PluginSlot legacyInstrument()
{
    juce::PluginDescription native;
    native.name = native.descriptiveName = "uDAW Helix 13";
    native.manufacturerName = "uDAW";
    native.pluginFormatName = "uDAW";
    native.fileOrIdentifier = "udaw.helix-13";
    native.uniqueId = native.deprecatedUid = 0x48313353;
    native.isInstrument = true;
    native.numOutputChannels = 2;
    auto values = defaults();
    values[Hold] = 1;
    values[Timing] = 1;
    values[Steps + 12] = .75;
    values[Gain] = .42;
    juce::MemoryBlock state;
    {
        juce::MemoryOutputStream stream(state, false);
        // 0.7.11 projects store this native payload, with no VST3 state wrapper.
        stream.writeInt(1301);
        for (int i = 0; i < LegacyCount; ++i) stream.writeDouble(values[i]);
    }
    PluginSlot slot {native.name, native.createXml()->toString()};
    slot.savedState = std::make_shared<const juce::MemoryBlock>(std::move(state));
    slot.automation = {
        {"level", {{0, 0}, {.32, 0}, {.43, .8f}, {.9, .8f}}},
        {"step13", {{0, .25f}, {.7, .75f}}}
    };
    return slot;
}

bool matchingInstrument(const PluginSlot& slot, const juce::PluginDescription& bundled)
{
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    return xml && description.loadFromXml(*xml) && PluginRuntime::sameVst3Class(description, bundled) &&
           description.isInstrument && description.name == bundled.name &&
           description.manufacturerName == bundled.manufacturerName;
}

bool migratedState(const Session& session, const PluginSlot& original, const juce::Uuid& trackId,
                   const juce::PluginDescription& bundled)
{
    const auto project = session.arrangement();
    if (project.tracks.size() != 1 || project.tracks.front().id != trackId || project.midiClips.size() != 1 ||
        !project.tracks.front().instrument)
        return false;
    const auto& instrument = *project.tracks.front().instrument;
    if (!matchingInstrument(instrument, bundled) || instrument.id != original.id ||
        instrument.automation != original.automation || !instrument.live || !instrument.live->canProcess() ||
        PluginRuntime::isStockPlugin(instrument) || !PluginRuntime::sameVst3Class(instrument.live->description(), bundled))
        return false;
    const auto parameterMatches = [&](const char* id, float value) {
        const auto actual = instrument.live->describeAutomationParameter(id);
        return actual && actual->id == id && std::abs(actual->value - value) < .0001f;
    };
    const juce::String vst3LevelId(juce::VST3ClientExtensions::convertJuceParameterId("level", true));
    const auto alias = instrument.live->describeAutomationParameter(vst3LevelId);
    return alias && alias->id == "level" && std::abs(alias->value - .42f) < .0001f &&
           parameterMatches("level", .42f) && parameterMatches("step13", .75f) &&
           parameterMatches("hold", 1.f) && parameterMatches("timing", 1.f);
}

bool migrationAudible(const juce::AudioBuffer<float>& audio)
{
    constexpr int quietFrames = static_cast<int>(rate * .28);
    constexpr int noteStart = static_cast<int>(rate * .52);
    constexpr int noteEnd = static_cast<int>(rate * .7);
    if (audio.getNumChannels() != 2 || audio.getNumSamples() < noteEnd) return false;
    float peak = 0;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        const auto* samples = audio.getReadPointer(channel);
        if (!std::all_of(samples, samples + audio.getNumSamples(), [](float sample) { return std::isfinite(sample); }) ||
            audio.getMagnitude(channel, 0, quietFrames) > .0001f)
            return false;
        peak = std::max(peak, audio.getMagnitude(channel, noteStart, noteEnd - noteStart));
    }
    // Both phrases use the same level-independent MIDI velocity. Silence in the first
    // phrase and audible output in the second demonstrate that the old level lane runs.
    return peak > .02f && peak < 1.f;
}

bool migratedWav(const Session& session, const juce::File& file)
{
    if (const auto error = session.exportWav(file, static_cast<int>(rate), 32); error.isNotEmpty())
    {
        std::fprintf(stderr, "Helix 13 export: %s\n", error.toRawUTF8());
        return false;
    }
    auto stream = file.createInputStream();
    if (!stream) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(stream.release(), true));
    const auto frames = static_cast<int>(rate);
    juce::AudioBuffer<float> audio(2, frames);
    return reader && reader->sampleRate == rate && reader->numChannels == 2 && reader->lengthInSamples >= frames &&
           reader->read(&audio, 0, frames, 0, true, true) && migrationAudible(audio);
}

bool legacyMigration(const juce::PluginDescription& bundled)
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Helix 13 migration: %s\n", stage);
        return false;
    };
    const juce::TemporaryFile temporary(".helix-migration");
    const auto directory = temporary.getFile();
    const juce::ScopeGuard cleanup{[&] { directory.deleteRecursively(); }};
    if (directory.createDirectory().failed()) return fail("could not stage the fixture");
    const auto original = legacyInstrument();
    auto unrelatedClass = bundled;
    unrelatedClass.uniqueId ^= 1;
    if (PluginRuntime::patchPluginAvailable(original.description, {}, true, {unrelatedClass}) ||
        !PluginRuntime::patchPluginAvailable(original.description, {}, true, {bundled}))
        return fail("the native identity did not resolve exclusively to the official VST3 class");
    const auto legacy = directory.getChildFile("0.7.11 Helix.udaw");
    const auto updated = directory.getChildFile("Migrated Helix.udaw");
    const auto authored = std::make_unique<Session>();
    if (authored->addTrack("Legacy Helix", true) != 0) return false;
    authored->setTempo(120);
    const auto trackId = authored->arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->notes = {{.125, .4, 60, 110, 1}, {1, .5, 60, 110, 1}};
    if (!authored->setMidiInstrument(trackId, original) ||
        !authored->putMidiClip({juce::Uuid{}, trackId, "Two notes", 0, 2, pattern}) ||
        authored->saveProject(legacy).isNotEmpty())
        return fail("could not write the native project");
    {
        PreparedProject disk;
        if (Session::prepareProject(legacy, disk).isNotEmpty() || disk.arrangement.tracks.size() != 1 ||
            !disk.arrangement.tracks.front().instrument)
            return fail("could not read the native fixture without loading plug-ins");
        const auto& slot = *disk.arrangement.tracks.front().instrument;
        if (slot.description != original.description || !slot.savedState || *slot.savedState != *original.savedState)
            return fail("the fixture must contain the original native ID and unwrapped state bytes");
    }

    const auto migrated = std::make_unique<Session>();
    if (const auto error = migrated->openProject(legacy); error.isNotEmpty())
    {
        std::fprintf(stderr, "Helix 13 migration open: %s\n", error.toRawUTF8());
        return false;
    }
    if (!migratedState(*migrated, original, trackId, bundled))
        return fail("the VST3 did not restore the native state, lane and slot identities");
    constexpr int callback = 512;
    constexpr int blocks = 90;
    juce::AudioBuffer<float> live(2, callback * blocks);
    migrated->seek(0);
    migrated->togglePlayback();
    for (int block = 0; block < blocks; ++block)
    {
        float* output[] {live.getWritePointer(0, block * callback), live.getWritePointer(1, block * callback)};
        migrated->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, callback, {});
    }
    migrated->stop();
    if (!migrationAudible(live)) return fail("legacy level automation did not shape live callback audio");
    if (!migratedWav(*migrated, directory.getChildFile("Migrated.wav")))
        return fail("legacy level automation did not shape the WAV export");
    if (migrated->saveProject(updated).isNotEmpty()) return fail("could not save the migrated project");

    // Inspect the saved identity before opening, so another successful migration
    // cannot hide an accidental write of the retired native description.
    PreparedProject saved;
    if (Session::prepareProject(updated, saved).isNotEmpty() || saved.arrangement.tracks.size() != 1 ||
        !saved.arrangement.tracks.front().instrument ||
        !matchingInstrument(*saved.arrangement.tracks.front().instrument, bundled))
        return fail("the saved project still requests the retired instrument");
    const auto reopened = std::make_unique<Session>();
    if (reopened->openProject(updated).isNotEmpty() || !migratedState(*reopened, original, trackId, bundled) ||
        !migratedWav(*reopened, directory.getChildFile("Reopened.wav")))
        return fail("the saved VST3 could not restore its state, automation and render");
    std::puts("Helix 13: native project migrated to VST3 and retained its state, automation and mix on reopen.");
    return true;
}

int failure(int code, const char* check)
{
    std::fprintf(stderr, "Helix 13: %s failed.\n", check);
    return code;
}
}

int testHelix13()
{
    const juce::ScopedJuceInitialiser_GUI gui;
    Helix13 synth;
    prepare(synth);
    if (!lowContour()) return failure(1735, "low contour fundamentals and delay capacity");
    if (!advancedSound()) return failure(1739, "advanced parameters, legacy defaults, audible edits and extended state");
    if (!wheelMotion()) return failure(1734, "ring interpolation, hold, retarget and wrap");
    if (!cycles(synth)) return failure(1720, "260 and 780 event cycles with chord grouping");
    if (!projectClock(synth)) return failure(1721, "project clock seeks and MIDI sample offsets");
    if (!editorChanges()) return failure(1729, "audition, cancel and apply pitch and dial edits");

    const auto instruments = PluginRuntime::stockInstruments();
    if (std::any_of(instruments.begin(), instruments.end(), [](const auto& item) {
            return item.fileOrIdentifier == instrumentId || item.name == productName;
        }))
        return failure(1722, "standalone instrument is absent from the stock catalog");
    const auto bundle = studio::userWorkspace::bundledInserts().getChildFile(juce::String(productName) + ".vst3");
    juce::String error;
    const auto classes = PluginRuntime::inspect(bundle, true, &error);
    if (classes.size() != 1 || classes[0].pluginFormatName != "VST3" || classes[0].name != productName ||
        classes[0].manufacturerName != "uDAW" || !classes[0].isInstrument ||
        classes[0].numInputChannels != 0 || classes[0].numOutputChannels != 2 ||
        !juce::File::isAbsolutePath(classes[0].fileOrIdentifier) || juce::File(classes[0].fileOrIdentifier) != bundle)
    {
        std::fprintf(stderr, "Helix 13 VST3 scan: %s (%s)\n", bundle.getFullPathName().toRawUTF8(), error.toRawUTF8());
        return failure(1737, "bundled VST3 scan and instrument identity");
    }
    const auto& description = classes.getReference(0);
    if (!pickerSelection(description)) return failure(1731, "instrument picker and external namesake");
    if (!legacyMigration(description)) return failure(1738, "legacy project migration, automation, playback, export and reopen");

    PluginSlot slot {description.name, description.createXml()->toString()};
    slot.live = PluginRuntime::load(slot, rate, false, error, true);
    if (!slot.live || PluginRuntime::isStockPlugin(slot) || !slot.live->canProcess() ||
        !slot.live->setPatchParameter("hold", 0.0f) ||
        !slot.live->setPatchParameter("timing", 0.0f) || !slot.live->setPatchParameter("step13", 0.75f))
        return failure(1723, "load instrument and edit host parameters");
   #if JUCE_WINDOWS
    {
        juce::Component owner;
        owner.setBounds(-10000, -10000, 720, 540);
        owner.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        owner.setVisible(true);
        const juce::ScopeGuard cleanup{[&] { studio::HostedPluginWindow::disposeOwned(owner); }};
        if (studio::showPluginEditor(slot, owner, studio::panel).isNotEmpty() ||
            !studio::HostedPluginWindow::isOpen(*slot.live) || owner.isCurrentlyBlockedByAnotherModalComponent() ||
            !IsWindowEnabled(static_cast<HWND>(owner.getWindowHandle())))
            return failure(1732, "Helix editor blocked the arrangement or transport");
        std::puts("Helix 13: modeless VST3 editor and enabled owner passed.");
    }
   #endif
    if (!outputLevel(*slot.live)) return failure(1733, "level range and chord headroom");
    for (const auto* id : extraIds)
        if (!slot.live->hasAutomationParameter(juce::String(juce::VST3ClientExtensions::convertJuceParameterId(id, true))))
            return failure(1741, "advanced VST3 automation parameter");
    const juce::String speedId(juce::VST3ClientExtensions::convertJuceParameterId("lfoRate", true));
    if (!slot.live->setPatchParameter(speedId, .72f)) return failure(1742, "edit hosted LFO rate");
    slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
    auto recalled = PluginRuntime::load(slot, rate, true, error, true);
    const auto speed = recalled ? recalled->describeAutomationParameter(speedId) : std::nullopt;
    if (!speed || std::abs(speed->value - .72f) > .0001f || !slot.live->setPatchParameter(speedId, .5f) ||
        !recalled->setPatchParameter(speedId, .5f)) return failure(1743, "recall hosted LFO rate");
    const auto stepValue = recalled ? recalled->describeAutomationParameter("step13") : std::nullopt;
    const auto holdValue = recalled ? recalled->describeAutomationParameter("hold") : std::nullopt;
    if (!stepValue || !holdValue || std::abs(stepValue->value - 0.75f) > 0.0001f || holdValue->value != 0.0f)
        return failure(1724, "VST3 instrument state recall");
    if (!playback(*slot.live) || !playback(*recalled))
        return failure(1725, "live and offline onset, output and panic");
    if (!tempoRampClock(*recalled)) return failure(1736, "hosted ascending and descending ramp sample boundaries");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_CREATIVE_SCREENSHOTS", {});
    const auto directory = juce::File::getCurrentWorkingDirectory().getChildFile(folder);
    const auto path = directory.getChildFile("Helix13.png").getFullPathName();
    if (folder.isNotEmpty() && directory.createDirectory().failed()) return failure(1726, "capture directory");
    if (!advancedEditor(folder.isNotEmpty() ? &directory : nullptr))
        return failure(1740, "advanced navigation, header, drawer and cross-page edits");
    if (!referencePerformance(folder.isNotEmpty() ? &directory : nullptr)) return failure(1730, "96-note render");
    if (!studio::deviceChecks::verifyEditor(folder.isNotEmpty() ? path.toRawUTF8() : nullptr, std::make_unique<Helix13>()))
        return failure(1727, "shared editor and preset drawer checks");
    if (folder.isNotEmpty())
    {
        Helix13 fixture;
        prepare(fixture);
        const std::unique_ptr<juce::AudioProcessorEditor> editor(fixture.createEditor());
        auto output = directory.getChildFile("Helix13-idle.png").createOutputStream();
        if (!editor || !output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *output))
            return failure(1728, "idle editor capture");
    }
    std::puts("Helix 13: MIDI and project clocks, device state, live/offline playback, panic and editor passed.");
    return 0;
}
