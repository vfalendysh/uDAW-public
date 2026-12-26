#include "ProgramBank.h"
#include <cmath>
#include <cstdio>
#include <set>

#include "../DeviceEditorChecks.h"

namespace
{
using Bank = studio::ProgramBank;
using Midi = juce::MidiMessage;
using Events = juce::MidiBuffer;
using Audio = juce::AudioBuffer<float>;

void play(Bank& bank, Audio& out, const Events& sequence, int size = 256)
{
    Audio block(2, size);
    Events current;
    for (int first = 0; first < out.getNumSamples(); first += size)
    {
        const int count = std::min(size, out.getNumSamples() - first);
        block.setSize(2, count, false, false, true);
        current.clear();
        current.addEvents(sequence, first, count, -first);
        bank.processBlock(block, current);
        for (int ch = 0; ch < 2; ++ch) out.copyFrom(ch, first, block, ch, 0, count);
    }
}

bool same(const Audio& a, const Audio& b, int start, int end)
{
    for (int ch = 0; ch < 2; ++ch)
        for (int i = start; i < end; ++i)
            if (std::abs(a.getSample(ch, i) - b.getSample(ch, i)) > .000002f)
                return false;
    return true;
}

bool finiteSignal(const Audio& audio)
{
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto value = audio.getSample(ch, i);
            if (!std::isfinite(value) || std::abs(value) > 1.00001f) return false;
        }
    return audio.getMagnitude(0, audio.getNumSamples()) > .0001f;
}

bool catalog(Bank& bank)
{
    std::set<juce::String> names;
    std::set<std::array<int, 20>> sounds;
    Audio out(2, 6144);
    if (bank.getNumPrograms() != 128 || !bank.acceptsMidi() ||
        bank.getProgramName(0) != studio::tr("Hall Piano") ||
        bank.getProgramName(87) != studio::tr("Bass And Lead")) return false;
    for (int p = 0; p < 128; ++p)
    {
        auto name = bank.getProgramName(p);
        if (name.isEmpty() || !names.insert(name).second) return false;
        bank.reset();
        Events notes;
        notes.addEvent(Midi::programChange(1, p), 0);
        notes.addEvent(Midi::noteOn(1, 60, .9f), 0);
        play(bank, out, notes);
        if (!finiteSignal(out) || bank.getCurrentProgram() != 0) return false;
        std::array<int, 20> signature {};
        for (int i = 0; i < 20; ++i)
            signature[static_cast<size_t>(i)] = juce::roundToInt(out.getSample(0, i * 293 + 37) * 1.e6f);
        if (!sounds.insert(signature).second) return false;
    }
    return true;
}

bool percussion(Bank& bank)
{
    Audio out(2, 4096), expected(2, 4096);
    std::set<std::array<int, 12>> hits;
    for (int key = 35; key <= 81; ++key)
    {
        bank.reset();
        Events notes;
        notes.addEvent(Midi::noteOn(10, key, .8f), 0);
        notes.addEvent(Midi::noteOff(10, key), 60);
        play(bank, expected, notes);
        if (!finiteSignal(expected)) return false;
        std::array<int, 12> signature {};
        for (int i = 0; i < 12; ++i)
            signature[static_cast<size_t>(i)] = juce::roundToInt(expected.getSample(0, i * 103 + 13) * 1.e6f);
        if (!hits.insert(signature).second) return false;
        bank.reset();
        Events changed;
        changed.addEvent(Midi::programChange(10, 78), 0);
        changed.addEvent(Midi::noteOn(10, key, .8f), 0);
        play(bank, out, changed, 137);
        if (!same(expected, out, 0, 4096)) return false;
    }

    bank.reset();
    Events choke;
    choke.addEvent(Midi::noteOn(10, 46, .9f), 0);
    choke.addEvent(Midi::noteOn(10, 42, .8f), 512);
    Audio choked(2, 10000);
    play(bank, choked, choke);
    if (choked.getMagnitude(7000, 3000) != 0) return false;
    bank.reset();
    Events alone;
    alone.addEvent(Midi::noteOn(10, 46, .9f), 0);
    play(bank, choked, alone);
    return choked.getMagnitude(7000, 3000) > .0001f;
}

bool channelChanges(Bank& bank)
{
    Audio a(2, 12288), b(2, 12288);
    Events line;
    line.addEvent(Midi::programChange(1, 22), 0);
    line.addEvent(Midi::noteOn(1, 69, .7f), 110);
    line.addEvent(Midi::programChange(2, 11), 272);
    line.addEvent(Midi::programChange(1, 79), 1007);
    line.addEvent(Midi::noteOn(1, 54, .8f), 3001);
    line.addEvent(Midi::noteOn(2, 55, .6f), 3100);
    line.addEvent(Midi::noteOn(10, 38, .8f), 3200);
    line.addEvent(Midi::pitchWheel(1, 14832), 3540);
    line.addEvent(Midi::controllerEvent(2, 1, 127), 4173);
    line.addEvent(Midi::noteOff(1, 69), 5308);
    line.addEvent(Midi::controllerEvent(2, 64, 127), 5751);
    line.addEvent(Midi::noteOff(2, 55), 5893);
    line.addEvent(Midi::controllerEvent(2, 64, 0), 7425);
    line.addEvent(Midi::allSoundOff(1), 8000);
    bank.reset();
    play(bank, a, line);
    if (!finiteSignal(a) || a.getMagnitude(0, 110) != 0) return false;

    bank.reset();
    bank.setNonRealtime(true);
    play(bank, b, line, 97);
    bank.setNonRealtime(false);
    if (!same(a, b, 0, a.getNumSamples())) return false;

    // Compare with an unchanged line. The held note retains its sound until
    // another note is struck, regardless of changes on either channel.
    Events reference;
    reference.addEvent(Midi::programChange(1, 22), 0);
    reference.addEvent(Midi::noteOn(1, 69, .7f), 110);
    reference.addEvent(Midi::noteOn(1, 54, .8f), 3001);
    bank.reset();
    play(bank, b, reference);
    if (!same(a, b, 0, 3001) || same(a, b, 3001, 3100)) return false;

    // Seek simulation. Explicitly chased settings on channel two must not
    // change channel one's default or its note at the same sample.
    bank.reset();
    Events chased;
    chased.addEvent(Midi::programChange(1, 22), 0);
    chased.addEvent(Midi::noteOn(1, 69, .7f), 110);
    play(bank, a, chased);
    if (!same(a, b, 0, 3001)) return false;
    bank.reset();
    chased.clear();
    chased.addEvent(Midi::programChange(2, 22), 0);
    chased.addEvent(Midi::noteOn(1, 69, .7f), 110);
    play(bank, a, chased);
    if (same(a, b, 110, 3001)) return false;
    bank.reset();
    Events fallback;
    fallback.addEvent(Midi::noteOn(1, 69, .7f), 110);
    play(bank, b, fallback);
    return same(a, b, 0, 3001);
}

bool controllers(Bank& bank)
{
    bank.reset();
    Events line;
    line.addEvent(Midi::programChange(3, 16), 0);
    line.addEvent(Midi::controllerEvent(3, 10, 0), 0);
    line.addEvent(Midi::noteOn(3, 60, .9f), 0);
    line.addEvent(Midi::controllerEvent(3, 64, 127), 100);
    line.addEvent(Midi::noteOff(3, 60), 102);
    line.addEvent(Midi::controllerEvent(3, 11, 0), 6201);
    line.addEvent(Midi::controllerEvent(3, 121, 0), 6700);
    line.addEvent(Midi::noteOn(3, 48, .8f), 12000);
    line.addEvent(Midi::allSoundOff(3), 12711);
    Audio out(2, 14000);
    play(bank, out, line);
    if (out.getMagnitude(1, 0, 6201) != 0 || out.getMagnitude(0, 5500, 700) < .01f ||
        out.getMagnitude(6201, 499) != 0 || out.getMagnitude(10800, 1100) != 0 ||
        out.getMagnitude(12000, 711) < .01f || out.getMagnitude(12711, 1289) != 0) return false;

    bank.reset();
    line.clear();
    line.addEvent(Midi::noteOn(4, 62, .9f), 0);
    line.addEvent(Midi::controllerEvent(4, 7, 0), 444);
    line.addEvent(Midi::controllerEvent(4, 7, 127), 999);
    line.addEvent(Midi::allNotesOff(4), 1200);
    Audio tail(2, 48000);
    play(bank, tail, line);
    return tail.getMagnitude(444, 555) == 0 && tail.getMagnitude(999, 201) > .001f &&
           tail.getMagnitude(43000, 5000) == 0;
}

bool recall(Bank& bank)
{
    bank.reset();
    bank.setCurrentProgram(67);
    auto* parameter = bank.getParameters()[1];
    parameter->setValueNotifyingHost(.81f);
    juce::MemoryBlock state;
    bank.getStateInformation(state);
    Events notes;
    notes.addEvent(Midi::noteOn(1, 64, .88f), 7);
    Audio original(2, 8000), reloaded(2, 8000);
    play(bank, original, notes);
    Bank clone;
    clone.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    clone.prepareToPlay(48000, 256);
    play(clone, reloaded, notes);
    if (clone.getCurrentProgram() != 67 || !same(original, reloaded, 0, 8000)) return false;
    clone.getParameters()[1]->setValueNotifyingHost(.1f);
    clone.reset();
    play(clone, reloaded, notes);
    if (same(original, reloaded, 0, 8000)) return false;
    clone.processBlockBypassed(reloaded, notes);
    if (reloaded.getMagnitude(0, 8000) != 0) return false;
    clone.processBlock(reloaded, notes);
    return reloaded.getMagnitude(0, 8000) == 0;
}
}

static bool checkBankLayout(juce::Component& editor, bool open, const juce::File* preview)
{
    using Rect = juce::Rectangle<int>;
    Rect display, browser;
    std::vector<Rect> dials;
    const auto inspect = [&](auto&& self, juce::Component& item) -> void {
        if (!item.isVisible()) return;
        const auto bounds = editor.getLocalArea(&item, item.getLocalBounds());
        if (item.getComponentID() == "effect-presets-browser") browser = bounds;
        else if (dynamic_cast<studio::PluginGraph*>(&item)) display = bounds;
        else if (dynamic_cast<studio::ValueHintSlider*>(&item))
        {
            auto* hit = editor.getComponentAt(bounds.getCentre());
            if (hit && item.isEnabled() && (hit == &item || item.isParentOf(hit))) dials.push_back(bounds);
        }
        else
            for (auto* child : item.getChildren()) self(self, *child);
    };
    inspect(inspect, editor);
    const auto state = open ? "open" : "closed";
    const auto fail = [state](const char* reason, int percent = 100) {
        std::fprintf(stderr, "Program Bank %s at %d%%: %s\n", state, percent, reason);
        return false;
    };
    if (display.isEmpty() || dials.size() != 6) return fail("missing display or unreachable dial");
    if (open ? browser.isEmpty() || browser.getX() - display.getRight() != 12 : !browser.isEmpty())
        return fail("preset drawer spacing");
    for (auto dial : dials)
        if (dial.getY() - display.getBottom() != 12 || !editor.getLocalBounds().contains(dial) ||
            dial.getX() < display.getX() || dial.getRight() > display.getRight())
            return fail("display to dial spacing");

    // Render the component tree at each pixel density. The amber title must
    // extend past the three-digit number, even with the drawer open.
    for (const int percent : {100, 125, 150, 175, 200})
    {
        const auto scale = percent / 100.0f;
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, scale);
        if (!image.isValid() || std::abs(image.getWidth() - editor.getWidth() * scale) > 1 ||
            std::abs(image.getHeight() - editor.getHeight() * scale) > 1)
            return fail("snapshot dimensions", percent);
        if (preview && percent > 100)
        {
            auto file = preview->getSiblingFile("ProgramBank-" + juce::String(state) + "-" + juce::String(percent) + ".png");
            auto stream = file.createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(image, *stream))
                return fail("write snapshot", percent);
        }
        const auto title = (display.withTrimmedLeft(100).withTrimmedTop(36).withHeight(42).toFloat() * scale).toNearestInt();
        int titlePixels = 0;
        for (int y = title.getY(); y < title.getBottom(); ++y)
            for (int x = title.getX(); x < title.getRight(); ++x)
            {
                const auto pixel = image.getPixelAt(x, y);
                if (pixel.getRed() > 175 && pixel.getRed() > pixel.getGreen() + 30 &&
                    pixel.getGreen() > pixel.getBlue() + 30) ++titlePixels;
            }
        if (titlePixels < 20) return fail("missing program title", percent);
        for (auto dial : dials)
        {
            const auto centre = (dial.getCentre().toFloat() * scale).roundToInt();
            // Ignore fractional edge pixels, then check for clear enamel
            // above each knob and a dark grip at its hit target.
            for (int y = juce::roundToInt(display.getBottom() * scale) + 1; y < juce::roundToInt(dial.getY() * scale); ++y)
                if (image.getPixelAt(centre.x, y).getBrightness() < .45f)
                    return fail("obstructed dial gap", percent);
            if (image.getPixelAt(centre.x, centre.y).getBrightness() > .45f)
                return fail("missing dial face", percent);
        }
    }
    std::printf("Program Bank %s: title, six dials and 12 px spacing at 100/125/150/175/200%% passed.\n", state);
    return true;
}

static bool checkPresetDrawer(const juce::File* preview)
{
    Bank bank;
    bank.setRateAndBufferSizeDetails(48000, 512);
    bank.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(bank.createEditor());
    editor->setVisible(true);
    const auto find = [](auto&& self, juce::Component& component, const char* id) -> juce::Component* {
        if (component.getComponentID() == id) return &component;
        for (auto* child : component.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto control = [&](const char* id) { return find(find, *editor, id); };
    auto* drawer = dynamic_cast<juce::TextButton*>(control("effect-factory-presets"));
    auto* duplicate = control("effect-current-preset");
    if (!drawer || !drawer->onClick || !duplicate || duplicate->isVisible()) return false;

    if (!checkBankLayout(*editor, false, preview)) return false;
    drawer->onClick();
    auto* search = dynamic_cast<juce::TextEditor*>(control("effect-presets-search"));
    auto* results = dynamic_cast<juce::ListBox*>(control("effect-presets-results"));
    auto* apply = dynamic_cast<juce::TextButton*>(control("effect-presets-use"));
    if (!search || !results || !results->getModel() || !apply || !apply->onClick ||
        !drawer->getToggleState() || duplicate->isVisible()) return false;

    if (!checkBankLayout(*editor, true, preview)) return false;
    search->setText("bass and lead", false);
    search->onTextChange();
    if (results->getModel()->getNumRows() != 1) return false;
    results->selectRow(0);
    if (bank.getCurrentProgram() != 0) return false;
    apply->onClick();
    if (bank.getCurrentProgram() != 87) return false;

    juce::MemoryBlock state;
    bank.getStateInformation(state);
    Bank recalled;
    recalled.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    return recalled.getCurrentProgram() == 87;
}

static int checkPrograms()
{
    Bank bank;
    bank.setRateAndBufferSizeDetails(48000, 256);
    bank.prepareToPlay(48000, 256);
    if (!catalog(bank)) return 1701;
    if (!percussion(bank)) return 1702;
    if (!channelChanges(bank)) return 1703;
    if (!controllers(bank)) return 1704;
    if (!recall(bank)) return 1705;
    return 0;
}

int testProgramBank()
{
    if (const int result = checkPrograms()) return result;
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_CREATIVE_SCREENSHOTS", {});
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(folder).getChildFile("ProgramBank.png");
    const auto path = file.getFullPathName();
    const char* preview = folder.isNotEmpty() ? path.toRawUTF8() : nullptr;
    if (!studio::deviceChecks::verifyEditor(preview, std::make_unique<Bank>())) return 1706;
    if (!checkPresetDrawer(preview ? &file : nullptr)) return 1708;
    if (preview)
    {
        Bank bank;
        bank.prepareToPlay(48000, 256);
        std::unique_ptr<juce::AudioProcessorEditor> editor(bank.createEditor());
        const auto capture = [&](const juce::File& imageFile) {
            auto stream = imageFile.createOutputStream();
            return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
        };
        if (!capture(file.getSiblingFile("ProgramBank-idle.png"))) return 1709;
        Events chord;
        chord.addEvent(Midi::noteOn(1, 60, .8f), 0);
        chord.addEvent(Midi::programChange(4, 33), 0);
        chord.addEvent(Midi::noteOn(4, 39, .75f), 0);
        chord.addEvent(Midi::noteOn(10, 36, .8f), 0);
        chord.addEvent(Midi::programChange(12, 48), 0);
        chord.addEvent(Midi::noteOn(12, 67, .9f), 0);
        Audio out(2, 1024);
        play(bank, out, chord);
        if (!capture(file)) return 1707;
    }
    std::puts("Program Bank: 128 programs, 47 drums, MIDI channels, seek, controls, recall, bypass and editor passed.");
    return 0;
}
