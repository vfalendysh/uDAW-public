#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>
#include <set>
#include <tuple>

namespace studio::app
{
bool Editor::testComputerKeyboard()
{
#if JUCE_WINDOWS
    const auto failed = [](const char* what) {
        std::fprintf(stderr, "Virtual Keyboard test: %s\n", what);
        return false;
    };
    if (session.addTrack({}, true, false, false, 0, false, false, "Keyboard A") != 0 ||
        session.addTrack({}, true, false, false, 0, false, false, "Keyboard B") != 1 ||
        session.addTrack({}, false, false, false, 0, false, false, "Audio") != 2)
        return failed("fixture tracks");
    midiEdited();
    selectTrack(0);
    const auto project = session.arrangement();
    const auto first = project.tracks[0].id, second = project.tracks[1].id;

    std::set<int> physical;
    std::vector<std::tuple<juce::Uuid, int, int>> events;
    const auto route = computerKeyboard.send;
    const juce::ScopeGuard restore{[&] {
        physical.clear();
        computerKeyboard.releaseAll();
        computerKeyboard.testKeyDown = {};
        computerKeyboard.send = route;
        if (computerKeyboard.isVisible()) toggleVirtualKeyboard();
    }};
    computerKeyboard.testKeyDown = [&](int key) { return physical.contains(key); };
    computerKeyboard.send = [&](const juce::Uuid& owner, int pitch, int velocity) {
        events.emplace_back(owner, pitch, velocity);
        route(owner, pitch, velocity);
    };
    const auto command = shortcuts::find(viewVirtualKeyboard);
    if (!command) return failed("command registration");
    const auto key = keyBindings().keys(*command)[0];
    if (!keyPressed(juce::KeyPress(key.code, juce::ModifierKeys(key.modifiers), 0)) || !computerKeyboard.isVisible() ||
        !dispatchWindowMessagesUntil([&] { return computerKeyboard.hasKeyboardFocus(false); }) ||
        !usesComputerMidi(project.tracks, project.tracks[0]) || !project.tracks[0].midiInput.isEmpty())
        return failed("show, focus, and arm without a MIDI device");
    // The track header arm action uses the same transient input test as the transport.
    auto* arm = findSettingsControl<TrackIcon>(*trackHeaders[0], tr("Record arm"));
    if (!arm || !arm->isEnabled()) return failed("track arm enabled");
    arm->onClick();
    if (!armed.contains(first)) return failed("arm with computer input");
    arm->onClick();

    const auto press = [&](int letter) {
        physical.insert(letter);
        return computerKeyboard.keyPressed(juce::KeyPress(letter));
    };
    const auto release = [&](int letter) {
        physical.erase(letter);
        computerKeyboard.keyStateChanged(false);
    };
    if (computerKeyboard.keyPressed(juce::KeyPress('Z', juce::ModifierKeys::ctrlModifier, 0)) ||
        computerKeyboard.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) || !events.empty())
        return failed("modified shortcuts and transport keys pass through");
    if (!press('Z') || !press('C') || !press('B') || !press('Z') ||
        events != std::vector{std::tuple{first, 48, 100}, std::tuple{first, 52, 100}, std::tuple{first, 55, 100}})
        return failed("three simultaneous notes and no key autorepeat");

    auto* higher = findSettingsControl<juce::TextButton>(computerKeyboard, tr("Raise octave"));
    auto* velocity = findSettingsControl<juce::Slider>(computerKeyboard, tr("Velocity"));
    auto* octave = findSettingsControl<juce::Label>(computerKeyboard, tr("Octave value"));
    if (!higher || !velocity || !octave) return failed("labeled controls");
    higher->onClick();
    if (computerKeyboard.testOctave() != 4 || events.size() != 6 || events[3] != std::tuple{first, 48, 0} ||
        events[4] != std::tuple{first, 52, 0} || events[5] != std::tuple{first, 55, 0} || !press('Z') || events.size() != 6)
        return failed("octave change releases the original notes and suppresses held repeats");
    release('Z');
    release('C');
    release('B');
    velocity->setValue(87);
    if (!press('Z') || events.back() != std::tuple{first, 60, 87}) return failed("new octave and velocity");

    juce::TextEditor textField;
    addAndMakeVisible(textField);
    textField.setBounds(0, 0, 100, 26);
    textField.grabKeyboardFocus();
    if (!dispatchWindowMessagesUntil([&] { return textField.hasKeyboardFocus(false); }) ||
        events.back() != std::tuple{first, 60, 0})
        return failed("moving focus to an editor releases the note");
    const auto beforeTyping = events.size();
    if (!static_cast<juce::Component&>(textField).keyPressed(juce::KeyPress('Z', juce::ModifierKeys{}, 'z')) ||
        textField.getText() != "z" || events.size() != beforeTyping ||
        computerKeyboard.keyPressed(juce::KeyPress('C')))
        return failed("text editor receives characters without triggering notes");
    removeChildComponent(&textField);
    release('Z');
    computerKeyboard.focusKeyboard();
    if (!press('Z') || events.back() != std::tuple{first, 60, 87}) return failed("focus returns to keyboard");
    timeline.select(-1, 1);
    if (events.back() != std::tuple{first, 60, 0} || !press('Z') || events.back() != std::tuple{first, 60, 0})
        return failed("track change releases on the old instrument");
    release('Z');
    if (!press('Z') || events.back() != std::tuple{second, 60, 87}) return failed("new instrument receives new presses");
    timeline.select(-1, 2);
    if (events.back() != std::tuple{second, 60, 0} || computerKeyboard.keyPressed(juce::KeyPress('Z')))
        return failed("switching to audio releases and disables note entry");

    release('Z');
    timeline.select(-1, 0);
    computerKeyboard.focusKeyboard();
    if (!press('C') || events.back() != std::tuple{first, 64, 87}) return failed("screenshot note");
    const auto left = computerKeyboard.testKeyBounds(0);
    const auto black = computerKeyboard.testKeyBounds(1);
    const auto right = computerKeyboard.testKeyBounds(24);
    if (!computerKeyboard.getLocalBounds().contains(left) || !computerKeyboard.getLocalBounds().contains(right) ||
        left.getHeight() <= black.getHeight() || left.getRight() <= black.getX() || left.getRight() >= black.getRight() ||
        higher->getHeight() != SettingsGrid::rowHeight || velocity->getHeight() != SettingsGrid::rowHeight)
        return failed("piano key hit bounds");

    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_VIRTUAL_KEYBOARD_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        const auto image = computerKeyboard.createComponentSnapshot(computerKeyboard.getLocalBounds());
        auto letters = juce::Rectangle<int>{};
        const auto label = left.reduced(5, 0).withTrimmedBottom(17).removeFromBottom(16);
        if (label.intersects(black)) return failed("white key legend overlaps a black key");
        for (int y = label.getY(); y < label.getBottom(); ++y)
            for (int x = label.getX(); x < label.getRight(); ++x)
            {
                const auto pixel = image.getPixelAt(x, y);
                if (pixel.getRed() < 50 && pixel.getGreen() < 50 && pixel.getBlue() < 60)
                    letters = letters.getUnion({x, y, 1, 1});
            }
        auto stream = juce::File(screenshot).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(image, *stream))
            return failed("screenshot");
        std::fprintf(stderr, "Virtual Keyboard geometry: first white %dx%d, first black %dx%d, octave %dx%d, velocity %dx%d, first label %dx%d at %d,%d\n",
                     left.getWidth(), left.getHeight(), black.getWidth(), black.getHeight(),
                     higher->getWidth(), higher->getHeight(), velocity->getWidth(), velocity->getHeight(),
                     letters.getWidth(), letters.getHeight(), letters.getX(), letters.getY());
        if (letters.isEmpty() || std::abs(letters.getCentreX() - left.getCentreX()) > 4)
            return failed("rendered key label alignment");
    }
    runCommand(viewVirtualKeyboard);
    return (!computerKeyboard.isVisible() && events.back() == std::tuple{first, 64, 0}) || failed("close releases final note");
#else
    return true;
#endif
}
}
