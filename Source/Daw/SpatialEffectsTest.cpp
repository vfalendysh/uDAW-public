#include "../Shared/Ui/PluginValueButton.h"
#include "TimelineControls.h"
#include "../Inserts/AcousticSpaces/AcousticSpaces.h"
#include "../Inserts/BloomReverb/BloomReverb.h"
#include "../Inserts/EchoChamber/EchoChamber.h"
#include "../Inserts/VinylCrackle/VinylCrackle.h"
#include "../Inserts/ReflectionSequencer/ReflectionSequencer.h"
#include "../Inserts/ResonanceRoom/ResonanceRoom.h"
#include "../Inserts/SpringTank/SpringTank.h"
#include <set>
#include <tuple>

namespace
{
constexpr int frames = 512;
constexpr double rate = 48000;

struct EditorDialog final : juce::DialogWindow
{
    explicit EditorDialog(const char* title) : DialogWindow(title, juce::Colours::black, true, false) {}
    void closeButtonPressed() override { ++closeRequests; }
    int closeRequests = 0;
};

void set(juce::AudioProcessor& processor, const char* id, float value)
{
    for (auto* parameter : processor.getParameters())
        if (auto* control = dynamic_cast<juce::RangedAudioParameter*>(parameter); control && control->getParameterID() == id)
        {
            control->setValueNotifyingHost(control->convertTo0to1(value));
            return;
        }
    std::abort();
}

struct Response
{
    int first = -1;
    float peak = 0, stereoDifference = 0;
    double energy = 0;
    bool finite = true;
};

Response render(juce::AudioProcessor& processor, bool resonator = false, int length = 32768)
{
    processor.reset();
    juce::AudioBuffer<float> audio(2, frames);
    juce::MidiBuffer midi;
    Response result;
    for (int start = 0; start < length; start += frames)
    {
        audio.clear();
        for (int i = 0; i < frames; ++i)
        {
            const auto sample = resonator
                ? (start + i < 5500 ? static_cast<float>(0.49 * std::sin(juce::MathConstants<double>::twoPi * 130.8128 * (start + i) / rate)) : 0)
                : (start + i == 0 ? 1.0f : 0.0f);
            audio.setSample(0, i, sample);
            audio.setSample(1, i, resonator ? sample : 0.0f);
        }
        processor.processBlock(audio, midi);
        for (int i = 0; i < frames; ++i)
        {
            const auto left = audio.getSample(0, i), right = audio.getSample(1, i);
            if (!std::isfinite(left) || !std::isfinite(right)) { result.finite = false; return result; }
            const auto level = std::max(std::abs(left), std::abs(right));
            if (result.first < 0 && level > 0.0001f) result.first = start + i;
            if (!resonator || start > 5500)
            {
                result.peak = std::max(result.peak, level);
                result.energy += static_cast<double>(left) * left + static_cast<double>(right) * right;
                result.stereoDifference = std::max(result.stereoDifference, std::abs(left - right));
            }
        }
    }
    return result;
}

bool screenshot(juce::AudioProcessorEditor& editor, const char* filename)
{
    const auto save = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
    if (!juce::File::isAbsolutePath(save)) return true;
    const auto output = juce::File(save).getSiblingFile(filename);
    if (output.getParentDirectory().createDirectory().failed()) return false;
    auto result = output.createOutputStream();
    return result && result->setPosition(0) && result->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *result);
}

bool verifyEditor(juce::AudioProcessor& effect, const char* filename, int minHeight = 480)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    return editor && editor->getHeight() >= minHeight && screenshot(*editor, filename);
}

bool roundTrip(juce::AudioProcessor& original, juce::AudioProcessor& other)
{
    juce::MemoryBlock before, after;
    original.getStateInformation(before);
    other.setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    other.getStateInformation(after);
    return before == after;
}

juce::Component* findPresetControl(juce::Component& parent, const char* id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id) return child;
        if (auto* match = findPresetControl(*child, id)) return match;
    }
    return nullptr;
}

bool verifyInstrumentLayout(juce::AudioProcessor& processor, const char* displayId, int expectedKnobs,
                            juce::Rectangle<int>& referenceScreen, const char* snapshot,
                            const char* headerPickerId = "effect-factory-presets")
{
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    if (!editor) return false;
    auto* display = findPresetControl(*editor, displayId);
    auto* name = dynamic_cast<juce::Label*>(findPresetControl(*editor, "reverb-screen-preset"));
    auto* picker = dynamic_cast<juce::TextButton*>(findPresetControl(*editor, headerPickerId));
    if (!display || !name || name->getText().isEmpty() || !picker || !picker->onClick) return false;
    const auto screen = editor->getLocalArea(display, display->getLocalBounds());
    if (referenceScreen.isEmpty()) referenceScreen = screen;
    if (screen != referenceScreen || screen.isEmpty()) return false;
    const auto checkKnobs = [&](const auto& visit, juce::Component& parent) -> int {
        int count = 0;
        for (auto* child : parent.getChildren())
        {
            if (auto* knob = dynamic_cast<studio::ValueHintSlider*>(child))
            {
                using Layout = studio::instrumentPanel::SpaceControls;
                const auto bounds = editor->getLocalArea(knob, knob->getLocalBounds());
                const auto footerTop = editor->getHeight() - studio::instrumentPanel::footerHeight;
                if (bounds.getWidth() != Layout::dialSize || bounds.getHeight() != Layout::dialSize ||
                    bounds.getY() != screen.getBottom() + Layout::dialTop ||
                    footerTop - bounds.getBottom() - Layout::labelHeight != Layout::padding + Layout::rackBottomInset) return -1;
                ++count;
            }
            const int nested = visit(visit,*child);
            if (nested < 0) return -1;
            count += nested;
        }
        return count;
    };
    if (checkKnobs(checkKnobs,*editor) != expectedKnobs || !screenshot(*editor, snapshot)) return false;
    picker->onClick();
    return editor->getWidth() == 1000 && editor->getHeight() == 594 &&
           editor->getLocalArea(display,display->getLocalBounds()) == screen;
}

bool verifyBloomProfiles()
{
    studio::BloomReverb effect;
    effect.prepareToPlay(rate, frames);
    constexpr std::array ids {"level", "tone", "time", "mode", "predelayOffset", "earlyLate", "tankDamping"};
    if (effect.getParameters().size() != static_cast<int>(ids.size())) return false;
    for (int i = 0; i < effect.getParameters().size(); ++i)
    {
        auto* p = effect.getHostedParameter(i);
        if (!p || !p->isAutomatable() || p->getParameterID() != ids[i]) return false;
    }

    const auto impulse = [&] {
        effect.reset();
        juce::AudioBuffer<float> audio(2, frames);
        juce::MidiBuffer midi;
        std::vector<float> wave;
        for (int block = 0; block < 32; ++block)
        {
            audio.clear();
            if (block == 0) audio.setSample(0, 0, 1.f);
            effect.processBlock(audio, midi);
            wave.insert(wave.end(), audio.getReadPointer(0), audio.getReadPointer(0) + frames);
        }
        return wave;
    };
    const auto onset = [](const std::vector<float>& wave) {
        // Skip the dry impulse at sample zero.
        return std::find_if(wave.begin() + 1, wave.end(), [](float x) { return std::abs(x) > .00001f; }) - wave.begin();
    };
    const auto finite = [](const std::vector<float>& wave) {
        return std::all_of(wave.begin(), wave.end(), [](float x) { return std::isfinite(x); });
    };
    constexpr std::array profilePredelay {4., 22., 9., 5., 18., 12., 28., 18.};
    constexpr std::array profileSize {.46, 1.05, .69, .53, .99, .78, 1.37, 1.11};
    for (int mode = 0; mode < 8; ++mode)
    {
        set(effect, "mode", static_cast<float>(mode));
        juce::MemoryBlock legacy;
        effect.getStateInformation(legacy);
        if (legacy.getSize() != 20) return false;
        const auto neutral = impulse();
        const auto first = (profilePredelay[mode] + 4.7 * profileSize[mode]) * rate * .001;
        if (!finite(neutral) || std::abs(onset(neutral) - first) > 1.1)
        {
            std::fprintf(stderr, "Bloom mode %d: first reflection %d, expected %.2f.\n",
                         mode, static_cast<int>(onset(neutral)), first);
            return false;
        }
        set(effect, "predelayOffset", 10);
        if (onset(impulse()) != onset(neutral) + 480) return false;
        set(effect, "predelayOffset", 0);
        set(effect, "earlyLate", 100);
        const auto late = impulse();
        if (!finite(late) || onset(late) <= onset(neutral) || onset(late) == static_cast<int>(late.size())) return false;
        set(effect, "earlyLate", 0);
        set(effect, "tankDamping", 90);
        const auto dark = impulse();
        if (dark == neutral || !finite(dark) || !std::equal(dark.begin(), dark.begin() + onset(late), neutral.begin()))
            return false;

        set(effect, "predelayOffset", 80);
        set(effect, "earlyLate", -100);
        const auto early = impulse();
        studio::BloomReverb copy;
        if (!finite(early) || !roundTrip(effect, copy)) return false;
        if (mode == 5)
        {
            // With the tank muted, the direct repeat must arrive unchanged
            // despite a new reflection offset and a different feedback filter.
            set(effect, "predelayOffset", -28);
            set(effect, "tankDamping", -100);
            const auto repeat = impulse();
            if (!finite(repeat) || std::none_of(early.begin() + 9500, early.begin() + 10500,
                                                [](float x) { return std::abs(x) > .01f; }) ||
                !std::equal(early.begin() + 9500, early.begin() + 10500, repeat.begin() + 9500,
                            [](float a, float b) { return std::abs(a - b) < .00001f; })) return false;
        }
        effect.setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
        if (impulse() != neutral)
        {
            std::fprintf(stderr, "Bloom mode %d: legacy state changed the neutral impulse response.\n", mode);
            return false;
        }
    }
    return true;
}

bool verifyBloomPages()
{
    studio::BloomReverb effect;
    effect.prepareToPlay(rate, frames);
    std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    if (!editor) return false;
    editor->setVisible(true);
    const auto button = [&](const char* id) {
        return dynamic_cast<juce::Button*>(findPresetControl(*editor, id));
    };
    const auto dial = [&](const char* id) {
        return dynamic_cast<juce::Slider*>(findPresetControl(*editor, id));
    };
    auto* settings = button("advanced-settings");
    auto* drawer = button("effect-factory-presets");
    auto* cancel = button("bloom-edit-cancel");
    auto* apply = button("bloom-edit-ok");
    if (!settings || !drawer || !cancel || !apply || !dial("tone")) return false;
    juce::MemoryBlock original, state;
    effect.getStateInformation(original);
    const auto normal = render(effect);
    dial("tone")->setValue(80, juce::sendNotificationSync);
    const auto bounds = editor->getLocalBounds();
    settings->setToggleState(true, juce::sendNotificationSync);
    if (editor->getLocalBounds() != bounds || !dial("predelayOffset") || !dial("earlyLate") ||
        !dial("tankDamping") || dial("tone") || !screenshot(*editor, "Bloom Reverb Advanced.png")) return false;
    for (const auto* id : {"predelayOffset", "earlyLate", "tankDamping"})
    {
        auto* control = dial(id);
        const auto boundsOnPage = editor->getLocalArea(control, control->getLocalBounds());
        auto* hit = editor->getComponentAt(boundsOnPage.getCentre());
        if (!control->getWantsKeyboardFocus() || control->getTitle().isEmpty() || !hit ||
            (hit != control && !control->isParentOf(hit))) return false;
    }
    dial("predelayOffset")->setValue(26, juce::sendNotificationSync);
    dial("earlyLate")->setValue(-37, juce::sendNotificationSync);
    dial("tankDamping")->setValue(30, juce::sendNotificationSync);
    drawer->onClick();
    if (!drawer->getToggleState() || !screenshot(*editor, "Bloom Reverb Advanced Open.png")) return false;
    settings->setToggleState(false, juce::sendNotificationSync);
    if (!drawer->getToggleState() || !dial("tone") || dial("tone")->getValue() != 80) return false;
    settings->setToggleState(true, juce::sendNotificationSync);
    if (!dial("predelayOffset") || dial("predelayOffset")->getValue() != 26) return false;
    const auto audition = render(effect);
    effect.getStateInformation(state);
    effect.setNonRealtime(true);
    const auto offline = render(effect);
    effect.setNonRealtime(false);
    if (!audition.finite || audition.energy == normal.energy || offline.energy != normal.energy || state != original)
        return false;
    cancel->onClick();
    if (dial("predelayOffset")->getValue() != 0 || render(effect).energy != normal.energy) return false;
    dial("predelayOffset")->setValue(20, juce::sendNotificationSync);
    settings->setToggleState(false, juce::sendNotificationSync);
    dial("tone")->setValue(72, juce::sendNotificationSync);
    apply->onClick();
    effect.getStateInformation(state);
    const auto committed = render(effect);
    effect.setNonRealtime(true);
    return state.getSize() == 32 && committed.energy != normal.energy && render(effect).energy == committed.energy;
}

bool verifyResonanceControls(studio::ResonanceRoom& effect)
{
    const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    if (!editor || editor->getHeight() != 594 || editor->getWidth() != 768) return false;
    auto* screen = findPresetControl(*editor, "resonance-room-view");
    auto* title = findPresetControl(*editor, "effect-current-preset");
    auto* root = dynamic_cast<juce::Slider*>(findPresetControl(*editor, "root-dial"));
    const auto button = [&](const juce::String& id) {
        return dynamic_cast<juce::Button*>(findPresetControl(*editor, id.toRawUTF8()));
    };
    auto* readout = button("root-readout");
    auto* cancel = button("effect-presets-cancel");
    auto* ok = button("effect-presets-use");
    if (!screen || !title || !root || !readout || !cancel || !ok || !cancel->onClick || !ok->onClick) return false;
    const auto bounds = [&](const juce::Component& control) {
        return editor->getLocalArea(&control, control.getLocalBounds());
    };
    const auto visibleGlass = bounds(*screen).reduced(studio::reverbLab::screenGlassInset);
    if (bounds(*title).getPosition() != visibleGlass.reduced(studio::SettingsPanel::padding).getPosition()) return false;
    constexpr auto size = studio::reverbLab::selectorSize;
    if (!root->isRotary() || root->getInterval() != 1 || root->getMaximum() != 11 ||
        bounds(*root).getY() != 400 ||
        bounds(*readout).getY() != 324 || readout->getWidth() != size || readout->getHeight() != size ||
        readout->onClick || readout->hitTest(size / 2, size / 2)) return false;

    std::vector<int> dialCentres;
    for (auto* control : root->getParentComponent()->getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(control); slider && slider->isRotary())
        {
            if (slider->getWidth() != 88 || bounds(*slider).getY() != 400) return false;
            dialCentres.push_back(bounds(*slider).getCentreX());
        }
    std::sort(dialCentres.begin(), dialCentres.end());
    if (dialCentres != std::vector<int>{165, 311, 457, 603}) return false;
    std::array<std::array<juce::Button*, 6>, 2> groups {};
    const std::array ids {"voicing-", "octave-"};
    int right = bounds(*readout).getRight();
    for (size_t group = 0; group < groups.size(); ++group)
    {
        for (size_t index = 0; index < groups[group].size(); ++index)
        {
            auto* key = button(ids[group] + juce::String(static_cast<int>(index)));
            if (!key || !key->onClick || key->getWidth() != size || key->getHeight() != size) return false;
            const auto keyBounds = bounds(*key);
            const auto gap = index == 0 ? studio::instrumentPanel::SpaceControls::groupGap : studio::SettingsPanel::padding;
            if (keyBounds.getY() != 324 || keyBounds.getX() - right != gap) return false;
            right = keyBounds.getRight();
            groups[group][index] = key;
        }
    }

    EditorDialog dialog("Resonance Room");
    dialog.setContentNonOwned(editor.get(), true);
    juce::MemoryBlock opening, during;
    effect.getStateInformation(opening);
    constexpr std::array names {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    for (size_t index = 0; index < names.size(); ++index)
    {
        root->setValue(static_cast<double>(index), juce::sendNotificationSync);
        if (readout->getButtonText() != studio::tr(names[index])) return false;
    }
    for (auto& group : groups)
        for (auto* key : group)
        {
            key->onClick();
            if (!key->getToggleState() ||
                std::count_if(group.begin(), group.end(), [](auto* other) { return other->getToggleState(); }) != 1) return false;
        }
    effect.getStateInformation(during);
    if (during != opening) return false;
    cancel->onClick();
    if (dialog.closeRequests != 1 || readout->getButtonText() != "C" ||
        !groups[0][0]->getToggleState() || !groups[1][2]->getToggleState()) return false;

    root->setValue(11, juce::sendNotificationSync);
    groups[0][5]->onClick();
    groups[1][5]->onClick();
    ok->onClick();
    const auto& parameters = effect.getParameters();
    if (dialog.closeRequests != 2 || parameters[0]->getValue() != 1.f ||
        parameters[1]->getValue() != 1.f || parameters.getLast()->getValue() != 1.f) return false;
    studio::ResonanceRoom copy;
    if (!roundTrip(effect, copy)) return false;

    // A project saved with a four-step octave parameter must reopen on the same octave.
    for (int index = 0; index < 4; ++index)
    {
        juce::MemoryInputStream saved(opening, false);
        juce::MemoryBlock legacy;
        juce::MemoryOutputStream legacyStream(legacy, false);
        legacyStream.writeInt(saved.readInt());
        for (int parameter = 0; parameter < parameters.size() - 1; ++parameter)
        {
            const auto value = saved.readFloat();
            legacyStream.writeFloat(parameter == 2 ? index / 3.f : value);
        }
        legacyStream.flush();
        effect.setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
        if (!groups[1][index + 1]->getToggleState() || parameters.getLast()->getValue() != 0.f) return false;
    }
    return true;
}

bool verifyEffectPresetBrowser(juce::AudioProcessor& effect, juce::AudioProcessor& copy, const char* searchText,
                               const char* applyId = nullptr, const char* cancelId = nullptr, int presets = 10, int groups = 3)
{
    effect.prepareToPlay(rate, frames);
    const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
    auto* button = editor ? dynamic_cast<juce::TextButton*>(findPresetControl(*editor, "effect-factory-presets")) : nullptr;
    if (!button || !button->onClick) return false;
    const auto open = [&]() -> juce::Component* {
        if (!button->getToggleState()) button->onClick();
        return findPresetControl(*editor, "effect-presets-browser");
    };
    const auto choose = [&](juce::Component& page) {
        auto* query = dynamic_cast<juce::TextEditor*>(findPresetControl(page, "effect-presets-search"));
        auto* results = dynamic_cast<juce::ListBox*>(findPresetControl(page, "effect-presets-results"));
        auto* group = dynamic_cast<studio::PluginValueButton*>(findPresetControl(page, "effect-presets-style"));
        if (!results || !query || !group || group->getNumItems() != groups + 1) return false;
        query->setText({}, false);
        query->onTextChange();
        if (results->getListBoxModel()->getNumRows() != presets) return false;
        query->setText(searchText, false);
        query->onTextChange();
        if (results->getListBoxModel()->getNumRows() != 1) return false;
        results->deselectAllRows();
        results->selectRow(0);
        return true;
    };
    const auto signature = [](const Response& output) { return std::tuple{output.first, output.peak, output.stereoDifference, output.energy}; };
    const auto opening = render(effect);
    juce::MemoryBlock confirmed, during;
    effect.getStateInformation(confirmed);
    auto* browser = open();
    if (!browser || !browser->isVisible() || !editor->isEnabled() || !choose(*browser)) return false;
    const auto preview = render(effect);
    effect.getStateInformation(during);
    effect.setNonRealtime(true);
    const auto offline = render(effect);
    effect.setNonRealtime(false);
    if (!preview.finite || signature(preview) == signature(opening) ||
        signature(offline) != signature(opening) || during != confirmed)
    {
        std::fprintf(stderr, "Preset %s audition failed: opening energy %.9f, preview %.9f, offline %.9f, state unchanged %d.\n",
                     searchText, opening.energy, preview.energy, offline.energy, during == confirmed);
        return false;
    }
    auto& actions = *editor;
    auto* cancel = dynamic_cast<juce::TextButton*>(findPresetControl(actions, cancelId ? cancelId : "effect-presets-cancel"));
    if (!cancel || !cancel->onClick) return false;
    cancel->onClick();
    if (!editor->isEnabled() || signature(render(effect)) != signature(opening)) return false;
    button->onClick();
    if (browser->isVisible()) return false;
    browser = open();
    if (!browser || !choose(*browser)) return false;
    auto* use = dynamic_cast<juce::TextButton*>(findPresetControl(*editor, applyId ? applyId : "effect-presets-use"));
    if (!use || !use->isEnabled() || !use->onClick) return false;
    use->onClick();
    juce::MemoryBlock applied;
    effect.getStateInformation(applied);
    return editor->isEnabled() && applied != confirmed && roundTrip(effect, copy);
}
}

int runSpatialEffectsTest()
{
    if (!verifyBloomProfiles()) return 2097;
    if (!verifyBloomPages()) return 2098;
    {
        studio::AcousticSpaces acoustic;
        studio::BloomReverb bloom;
        studio::EchoChamber echo;
        juce::Rectangle<int> referenceScreen;
        if (!verifyInstrumentLayout(acoustic, "acoustic-spaces-reflections", 3, referenceScreen, "Acoustic Spaces Layout.png",
                                    "acoustic-spaces-preset") ||
            !verifyInstrumentLayout(bloom, "bloom-decay-display", 3, referenceScreen, "Bloom Reverb Layout.png") ||
            !verifyInstrumentLayout(echo, "echo-chamber-room", 4, referenceScreen, "Echo Chamber Layout.png")) return 2094;
    }
    studio::BloomReverb bloom, bloomCopy;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(bloom.createEditor());
        struct GestureProbe final : juce::AudioProcessorListener
        {
            void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++values; }
            void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
            void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int parameter) override { began = parameter; }
            void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int parameter) override { ended = parameter; }
            int began = -1, ended = -1, values = 0;
        } probe;
        auto* effectLevel = bloom.getParameters()[0];
        juce::Array<juce::Component*> controls {editor.get()};
        juce::Slider* knob = nullptr;
        for (int i = 0; i < controls.size() && !knob; ++i)
        {
            const auto child = controls[i];
            if (child->getTitle() == effectLevel->getName(128)) knob = dynamic_cast<juce::Slider*>(child);
            controls.addArray(child->getChildren());
        }
        if (!knob || !knob->onDragStart) return 2095;
        bloom.addListener(&probe);
        knob->onDragStart();
        bloom.removeListener(&probe);
        if (probe.began != effectLevel->getParameterIndex() || probe.ended != probe.began || probe.values != 0) return 2095;
        const auto find = [](const auto& locate, juce::Component& parent, const char* id) -> juce::Component* {
            if (parent.getComponentID() == id) return &parent;
            for (auto* child : parent.getChildren())
                if (auto* result = locate(locate, *child, id)) return result;
            return nullptr;
        };
        auto* spring = dynamic_cast<juce::TextButton*>(find(find, *editor, "bloom-mode-3"));
        auto* plate = dynamic_cast<juce::TextButton*>(find(find, *editor, "bloom-mode-2"));
        auto* cancel = dynamic_cast<juce::TextButton*>(find(find, *editor, "bloom-edit-cancel"));
        auto* ok = dynamic_cast<juce::TextButton*>(find(find, *editor, "bloom-edit-ok"));
        EditorDialog dialog("Bloom Reverb");
        dialog.setContentNonOwned(editor.get(), true);
        const auto* mode = dynamic_cast<const juce::AudioParameterChoice*>(bloom.getParameters()[3]);
        if (!spring || !plate || !cancel || !ok || !mode || !ok->isEnabled() ||
            editor->getWidth() != 640 || editor->getHeight() != 594 ||
            spring->getX() - plate->getRight() != studio::SettingsPanel::padding) return 1614;
        const auto original = mode->getIndex();
        spring->onClick();
        if (!spring->getToggleState() || mode->getIndex() != original) return 1614;
        cancel->onClick();
        if (spring->getToggleState() || mode->getIndex() != original || dialog.closeRequests != 1) return 1614;
        ok->onClick();
        if (mode->getIndex() != original || dialog.closeRequests != 2) return 1614;
        spring->onClick();
        ok->onClick();
        if (!spring->getToggleState() || mode->getIndex() != 3 || dialog.closeRequests != 3) return 1614;
        ok->onClick();
        if (mode->getIndex() != 3 || dialog.closeRequests != 4) return 1614;
    }
    studio::EchoChamber chamber, chamberCopy;
    studio::ReflectionSequencer rhythms, rhythmsCopy;
    studio::VinylCrackle vinyl, vinylCopy;
    if (!verifyEffectPresetBrowser(bloom, bloomCopy, "Bright Vocal Plate", "bloom-edit-ok", "bloom-edit-cancel")) return 2090;
    {
        std::unique_ptr<juce::AudioProcessorEditor> reopened(bloom.createEditor());
        auto* browser = findPresetControl(*reopened, "effect-presets-browser");
        if (!browser || !browser->isVisible() || reopened->getWidth() != 1000 || reopened->getHeight() != 594) return 2090;
    }
    if (!verifyEffectPresetBrowser(chamber, chamberCopy, "Hallway Slap", "echo-edit-ok", "echo-edit-cancel")) return 2091;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(chamber.createEditor());
        EditorDialog dialog("Echo Chamber");
        dialog.setContentNonOwned(editor.get(), true);
        const auto button = [&](const char* id) {
            return dynamic_cast<juce::Button*>(findPresetControl(*editor, id));
        };
        auto* presets = button("effect-factory-presets");
        auto* ok = button("echo-edit-ok");
        auto* cancel = button("echo-edit-cancel");
        auto* grid = button("echo-timing-1");
        if (!presets || !presets->getToggleState() || editor->getWidth() != 1000 || editor->getHeight() != 594 ||
            !ok || !ok->isEnabled() || !cancel || !grid || grid->getToggleState()) return 2091;
        presets->onClick();
        if (editor->getWidth() != 640 || editor->getHeight() != 594) return 2091;
        const auto* referenceBank = grid->getParentComponent();
        int previousRight = -1;
        for (auto* base : chamber.getParameters())
        {
            auto* choice = dynamic_cast<juce::AudioParameterChoice*>(base);
            if (!choice) continue;
            for (int i = 0; i < choice->choices.size(); ++i)
            {
                const auto id = "echo-" + choice->getParameterID() + "-" + juce::String(i);
                auto* control = button(id.toRawUTF8());
                if (!control || control->getTooltip().isEmpty() || control->getTitle() != control->getTooltip() ||
                    !control->getWantsKeyboardFocus() || control->getWidth() != studio::reverbLab::selectorSize ||
                    control->getHeight() != studio::reverbLab::selectorSize) return 2091;
                const auto* bank = control->getParentComponent();
                if (bank->getWidth() != studio::reverbLab::selectorRowWidth(choice->choices.size()) || bank->getHeight() != referenceBank->getHeight() ||
                    bank->getNumChildComponents() != choice->choices.size()) return 2091;
                const auto bounds = editor->getLocalArea(control, control->getLocalBounds());
                const int expectedGap = (i == 0 ? 3 : 1) * studio::SettingsPanel::padding;
                if (previousRight >= 0 && bounds.getX() - previousRight != expectedGap) return 2091;
                previousRight = bounds.getRight();
            }
        }
        grid->onClick();
        if (!grid->getToggleState() || chamber.getParameters()[0]->getValue() != 0.f) return 2091;
        cancel->onClick();
        if (grid->getToggleState() || dialog.closeRequests != 1) return 2091;
        ok->onClick();
        if (dialog.closeRequests != 2 || chamber.getParameters()[0]->getValue() != 0.f) return 2091;
        grid->onClick();
        ok->onClick();
        if (dialog.closeRequests != 3 || chamber.getParameters()[0]->getValue() != 1.f) return 2091;
    }
    if (!verifyEffectPresetBrowser(rhythms, rhythmsCopy, "Short Stereo Steps")) return 2092;
    if (!verifyEffectPresetBrowser(vinyl, vinylCopy, "Needle Flecks")) return 2093;

    {
        studio::SpringTank tank, tankCopy;
        studio::ResonanceRoom resonator, resonatorCopy;
        if (!verifyEffectPresetBrowser(tank, tankCopy, "Muted Coil", nullptr, nullptr, 10, 2) ||
            !verifyEffectPresetBrowser(resonator, resonatorCopy, "Suspended Air", nullptr, nullptr, 20, 2)) return 2095;
    }

    studio::SpringTank spring, springCopy;
    spring.prepareToPlay(rate, frames);
    if (!verifyEditor(spring, "Spring Tank.png")) return 1610;
    set(spring, "mix", 100);
    const auto longPath = render(spring);
    if (!longPath.finite || longPath.first < 950 || longPath.first > 1700 || longPath.peak < 0.05f) return 1611;
    set(spring, "pickup", 28);
    const auto shortPath = render(spring);
    if (shortPath.first <= 0 || shortPath.first >= longPath.first ||
        !roundTrip(spring, springCopy)) return 1611;
    for (const auto* name : {"damp-1", "damp-2", "damp-3"}) set(spring, name, 1);
    if (render(spring).peak != 0) return 1611;

    studio::ReflectionSequencer sequencer, sequencerCopy;
    sequencer.prepareToPlay(rate, frames);
    if (!verifyEditor(sequencer, "Reflection Sequencer.png")) return 1612;
    set(sequencer, "dry", 0);
    set(sequencer, "mix", 100);
    const auto sixteenths = render(sequencer);
    if (!sixteenths.finite || sixteenths.first != 12000 || sixteenths.peak < 0.05f ||
        sixteenths.stereoDifference < 0.02f) return 1613;
    set(sequencer, "division", 2);
    set(sequencer, "step-1", 1);
    if (render(sequencer).first != 3000 || !roundTrip(sequencer, sequencerCopy)) return 1613;
    set(sequencer, "mix", 0);
    if (sequencer.getTailLengthSeconds() != 0) return 1613;
    set(sequencer, "mix", 100);
    set(sequencer, "division", 0);
    set(sequencer, "step-1", 16);
    set(sequencer, "feedback", 55);
    if (sequencer.getTailLengthSeconds() <= 32 || sequencer.tailAtTempo(120) >= sequencer.tailAtTempo(30)) return 1613;

    {
        studio::ResonanceRoom controlFixture;
        if (!verifyResonanceControls(controlFixture)) return 2096;
    }
    studio::ResonanceRoom room, roomCopy;
    room.prepareToPlay(rate, frames);
    if (!verifyEditor(room, "Resonance Room.png", 594)) return 1614;
    set(room, "mix", 100);
    const auto tuned = render(room, true);
    set(room, "root", 6);
    const auto detuned = render(room, true);
    if (!tuned.finite || tuned.peak < 0.009f || tuned.stereoDifference < 0.003f ||
        detuned.peak > tuned.peak * 0.28f || !roundTrip(room, roomCopy)) return 1615;

    studio::AcousticSpaces spaces, spacesCopy;
    spaces.prepareToPlay(rate, frames);
    const auto editor = std::unique_ptr<juce::AudioProcessorEditor>(spaces.createEditor());
    if (!editor || editor->getHeight() < 480 || !screenshot(*editor, "Acoustic Spaces.png")) return 1680;
    set(spaces, "mix", 100);
    constexpr std::array firstMs {29.0, 3.8, 238.0, 17.0, 22.0, 2.8, 54.0, 33.0, 41.0};
    std::array<float, firstMs.size()> peaks {};
    for (size_t i = 0; i < firstMs.size(); ++i)
    {
        set(spaces, "environment", static_cast<float>(i));
        const auto response = render(spaces);
        const auto expected = juce::roundToInt(firstMs[i] * rate / 1000.0);
        if (!response.finite || std::abs(response.first - expected) > 2 || response.peak < .01f ||
            response.stereoDifference < .002f) return 1681 + static_cast<int>(i);
        peaks[i] = response.peak;
    }
    if (peaks[1] >= peaks[0] || peaks[1] >= peaks[2] || !roundTrip(spaces, spacesCopy)) return 1690;
    set(spaces, "environment", 2);
    set(spaces, "size", 50);
    if (std::abs(render(spaces).first - juce::roundToInt(119.0 * rate / 1000.0)) > 2) return 1691;
    set(spaces, "mix", 0);
    const auto dry = render(spaces);
    if (!dry.finite || dry.first != 0 || dry.peak != 1.0f) return 1692;

    const auto findChild = [](const auto& find, juce::Component& parent, const char* id) -> juce::Component* {
        for (auto* child : parent.getChildren())
        {
            if (child->getComponentID() == id) return child;
            if (auto* match = find(find, *child, id)) return match;
        }
        return nullptr;
    };
    const auto collapsedWidth = editor->getWidth();
    auto* presetsButton = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "acoustic-spaces-preset"));
    const auto openBrowser = [&]() -> juce::Component* {
        if (!presetsButton || !presetsButton->onClick) return nullptr;
        presetsButton->onClick();
        auto* browser = findChild(findChild, *editor, "acoustic-spaces-browser");
        if (!browser || !browser->isVisible()) return nullptr;
        constexpr auto gutter = studio::SettingsPanel::padding;
        constexpr auto inset = studio::reverbLab::faceplateInset;
        const auto innerFace = editor->getLocalBounds().withTrimmedBottom(studio::instrumentPanel::footerHeight).reduced(inset);
        const auto drawer = editor->getLocalArea(browser, browser->getLocalBounds());
        const auto button = editor->getLocalArea(presetsButton, presetsButton->getLocalBounds());
        constexpr auto rowInset = (studio::instrumentPanel::SpaceControls::headerHeight - studio::pluginActionSize) / 2;
        return drawer.getX() == collapsedWidth - inset &&
            button.getWidth() == 36 && button.getHeight() == 36 &&
            button.getY() - innerFace.getY() == rowInset &&
            innerFace.getRight() - button.getRight() == gutter &&
            drawer.getY() - button.getBottom() == rowInset &&
            innerFace.getRight() - drawer.getRight() == gutter &&
            innerFace.getBottom() - drawer.getBottom() == gutter ? browser : nullptr;
    };
    const auto choose = [&](juce::Component& browser, const juce::String& name) {
        auto* search = dynamic_cast<juce::TextEditor*>(findChild(findChild, browser, "acoustic-space-search"));
        auto* results = dynamic_cast<juce::ListBox*>(findChild(findChild, browser, "acoustic-space-results"));
        if (!search || !results || !search->onTextChange) return false;
        search->setText(name, false);
        search->onTextChange();
        if (results->getListBoxModel()->getNumRows() != 1) return false;
        results->deselectAllRows();
        results->selectRow(0);
        return true;
    };

    set(spaces, "environment", 0);
    set(spaces, "mix", 100);
    set(spaces, "size", 100);
    juce::MemoryBlock opening;
    spaces.getStateInformation(opening);
    const auto previous = render(spaces).first;
    auto* browser = openBrowser();
    if (!browser) return 2071;
    auto* style = dynamic_cast<studio::PluginValueButton*>(findChild(findChild, *browser, "acoustic-space-style"));
    auto* results = dynamic_cast<juce::ListBox*>(findChild(findChild, *browser, "acoustic-space-results"));
    if (!style || !results || style->getNumItems() != 7 || results->getListBoxModel()->getNumRows() != 64 ||
        findChild(findChild, *browser, "acoustic-space-source")) return 2071;
    style->setSelectedId(2, juce::sendNotificationSync);
    if (results->getListBoxModel()->getNumRows() != 12) return 2071;
    style->setSelectedId(1, juce::sendNotificationSync);
    if (!choose(*browser, "silk booth")) return 2071;
    const auto audition = render(spaces).first;
    juce::MemoryBlock during;
    spaces.getStateInformation(during);
    spaces.setNonRealtime(true);
    const auto offline = render(spaces).first;
    spaces.setNonRealtime(false);
    if (audition <= 0 || audition >= previous || during != opening || offline != previous) return 2072;
    if (findChild(findChild, *browser, "acoustic-space-cancel") || findChild(findChild, *browser, "acoustic-space-use"))
        return 2071;
    presetsButton->onClick();
    if (browser->isVisible() || editor->getWidth() != collapsedWidth || render(spaces).first != audition) return 2072;
    EditorDialog dialog("Acoustic Spaces");
    dialog.setContentNonOwned(editor.get(), true);
    auto* editorOk = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "acoustic-spaces-ok"));
    auto* editorCancel = dynamic_cast<juce::TextButton*>(findChild(findChild, *editor, "acoustic-spaces-cancel"));
    auto* sizeDial = dynamic_cast<juce::Slider*>(findChild(findChild, *editor, "acoustic-spaces-size"));
    if (!editorOk || !editorCancel || !sizeDial || !editorOk->isEnabled() ||
        sizeDial->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag) return 2073;
    juce::MemoryBlock staged;
    spaces.getStateInformation(staged);
    if (staged != opening || render(spaces).first != audition) return 2073;
    sizeDial->setValue(150, juce::sendNotificationSync);
    editorCancel->onClick();
    if (sizeDial->getValue() != 100 || render(spaces).first != previous || dialog.closeRequests != 1) return 2073;
    if (!editorOk->isEnabled()) return 2073;
    editorOk->onClick();
    if (dialog.closeRequests != 2 || render(spaces).first != previous) return 2073;

    browser = openBrowser();
    if (!browser || !choose(*browser, "silk booth")) return 2073;
    sizeDial->setValue(150, juce::sendNotificationSync);
    const auto editedTiming = render(spaces).first;
    if (editedTiming <= audition) return 2073;
    editorOk->onClick();
    juce::MemoryBlock applied;
    spaces.getStateInformation(applied);
    spacesCopy.prepareToPlay(rate, frames);
    if (dialog.closeRequests != 3 || applied == opening || render(spaces).first != editedTiming ||
        !roundTrip(spaces, spacesCopy) || render(spacesCopy).first != editedTiming) return 2073;

    const auto setSpace = [&](size_t index) {
        const auto original = index < studio::acousticSpaces::originalCount;
        if (original) set(spaces, "environment", static_cast<float>(index));
        set(spaces, "additional-space", original ? 0.0f : static_cast<float>(index - studio::acousticSpaces::originalCount + 1));
    };

    set(spaces, "mix", 100);
    set(spaces, "size", 150);
    set(spaces, "absorption", 0);
    for (const auto sampleRate : {44100.0, 48000.0, 96000.0})
    {
        spaces.prepareToPlay(sampleRate, frames);
        std::set<std::tuple<int, float, float>> responses;
        for (size_t index = 0; index < studio::acousticSpaces::presets.size(); ++index)
        {
            setSpace(index);
            const auto output = render(spaces, false, static_cast<int>(sampleRate * 1.1));
            if (!output.finite || output.first <= 0 ||
                output.peak < 0.005f || output.peak >= 1.0f || output.stereoDifference < 0.001f ||
                !responses.emplace(output.first, output.peak, output.stereoDifference).second)
            {
                const auto& preset = studio::acousticSpaces::presets[index];
                std::fprintf(stderr, "Acoustic Spaces preset %s at %.0f Hz: first %d, peak %.6f, stereo %.6f\n",
                    preset.name, sampleRate, output.first, output.peak, output.stereoDifference);
                return 2060;
            }
        }
    }
    if (!roundTrip(spaces, spacesCopy)) return 2061;

    // Original states store normalized Environment values followed by Size, Absorption and Mix.
    for (size_t index = 0; index < studio::acousticSpaces::originalCount; ++index)
    {
        setSpace(studio::acousticSpaces::presets.size() - 1);
        juce::MemoryOutputStream legacy;
        legacy.writeInt(1);
        legacy.writeFloat(static_cast<float>(index) / 8);
        legacy.writeFloat(0.25f);
        legacy.writeFloat(0.65f);
        legacy.writeFloat(0.5f);
        spaces.setStateInformation(legacy.getData(), static_cast<int>(legacy.getDataSize()));
        const auto& controls = spaces.getParameters();
        if (controls[0]->getValue() != static_cast<float>(index) / 8 ||
            controls[1]->getValue() != 0.25f || controls[2]->getValue() != 0.65f ||
            controls[3]->getValue() != 0.5f || controls[4]->getValue() != 0.0f)
            return 2062;
    }
    return 0;
}
