#include "ComputerKeyboard.h"
#include "../Shared/Ui/ControlStyle.h"
#include "DawShortcuts.h"

namespace studio
{
namespace
{
constexpr int whiteKeys = 15;
constexpr std::array pitchNames {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
}

ComputerKeyboard::ComputerKeyboard()
{
    setName("Virtual Keyboard");
    setUiTitle(*this, "Play virtual keyboard");
    setWantsKeyboardFocus(true);
    styleChannelTitle(heading);
    setUiCaption(heading, "Virtual Keyboard");
    SettingsGrid::styleLabel(destination, "");
    setUiTitle(destination, "Keyboard target");
    SettingsGrid::styleLabel(octaveLabel, "Octave");
    SettingsGrid::styleLabel(velocityLabel, "Velocity");
    SettingsGrid::styleLabel(octaveValue, "");
    setUiTitle(octaveValue, "Octave value");
    SettingsGrid::styleLabel(focusHint, "");
    focusHint.setColour(juce::Label::textColourId, secondary);
    octaveValue.setJustificationType(juce::Justification::centred);
    for (auto* label : {&heading, &destination, &octaveLabel, &velocityLabel, &octaveValue, &focusHint})
    {
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    }

    for (auto* button : {&lower, &higher, &dismiss})
    {
        styleButton(*button);
        button->setWantsKeyboardFocus(true);
        addAndMakeVisible(button);
    }
    setUiCaption(lower, "-");
    setUiTitle(lower, "Lower octave");
    setUiCaption(higher, "+");
    setUiTitle(higher, "Raise octave");
    setUiCaption(dismiss, "Close");
    lower.onClick = [this] { changeOctave(-1); };
    higher.onClick = [this] { changeOctave(1); };
    dismiss.onClick = [this] { if (close) close(); };

    setUiTitle(velocity, "Velocity");
    velocity.setSliderStyle(juce::Slider::LinearHorizontal);
    velocity.setTextBoxStyle(juce::Slider::TextBoxRight, true, 35, SettingsGrid::rowHeight);
    velocity.setRange(1, 127, 1);
    velocity.setValue(100, juce::dontSendNotification);
    velocity.setWantsKeyboardFocus(true);
    addAndMakeVisible(velocity);
    refreshOctave();
    refreshTarget();
}

ComputerKeyboard::~ComputerKeyboard() { releaseAll(); }

void ComputerKeyboard::resized()
{
    constexpr auto gap = SettingsGrid::padding;
    auto area = getLocalBounds().reduced(gap);
    auto header = SettingsGrid::nextRow(area);
    dismiss.setBounds(header.removeFromRight(64));
    header.removeFromRight(gap);
    heading.setBounds(header.removeFromLeft(132));
    header.removeFromLeft(gap);
    destination.setBounds(header.removeFromLeft(std::min(280, header.getWidth() / 2)));
    focusHint.setBounds(header.withTrimmedLeft(gap));
    auto settings = area.removeFromLeft(196);
    area.removeFromLeft(gap);
    keyboard = area;
    auto octaveRow = SettingsGrid::nextRow(settings);
    octaveLabel.setBounds(octaveRow.removeFromLeft(74));
    lower.setBounds(octaveRow.removeFromLeft(SettingsGrid::rowHeight));
    octaveRow.removeFromLeft(gap);
    higher.setBounds(octaveRow.removeFromRight(SettingsGrid::rowHeight));
    octaveValue.setBounds(octaveRow.withTrimmedRight(gap));
    auto velocityRow = SettingsGrid::nextRow(settings);
    velocityLabel.setBounds(velocityRow.removeFromLeft(74));
    velocity.setBounds(velocityRow);
}

bool ComputerKeyboard::isBlack(int index)
{
    switch (index % 12)
    {
        case 1: case 3: case 6: case 8: case 10: return true;
        default: return false;
    }
}

juce::Rectangle<int> ComputerKeyboard::keyBounds(int index) const
{
    int whitesBefore = 0;
    for (int i = 0; i < index; ++i)
        if (!isBlack(i)) ++whitesBefore;
    const auto left = keyboard.getX() + whitesBefore * keyboard.getWidth() / whiteKeys;
    if (isBlack(index))
    {
        const auto width = keyboard.getWidth() * 3 / (whiteKeys * 5);
        return {left - width / 2, keyboard.getY(), width, keyboard.getHeight() * 3 / 5};
    }
    const auto right = keyboard.getX() + (whitesBefore + 1) * keyboard.getWidth() / whiteKeys;
    return {left, keyboard.getY(), right - left, keyboard.getHeight()};
}

void ComputerKeyboard::paint(juce::Graphics& g)
{
    g.fillAll(panel);
    g.setColour(grid);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    const auto drawKeys = [&](bool black) {
        for (int index = 0; index < static_cast<int>(keys.size()); ++index)
        {
            if (isBlack(index) != black) continue;
            const auto bounds = keyBounds(index).reduced(1, 0);
            g.setColour(sounding(index) ? accent : juce::Colour(black ? 0xff272a31 : 0xfff0f1f2));
            g.fillRoundedRectangle(bounds.toFloat(), 3);
            g.setColour(juce::Colour(black ? 0xfff0f1f2 : 0xff181b21));
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            const auto label = juce::String::charToString(static_cast<juce::juce_wchar>(keys[static_cast<size_t>(index)]));
            g.drawFittedText(label, bounds.withTrimmedBottom(black ? 6 : 17).removeFromBottom(16),
                             juce::Justification::centred, 1);
            if (!black)
            {
                g.setFont(juce::FontOptions(10.0f));
                g.drawFittedText(juce::String(pitchNames[static_cast<size_t>(index % 12)]) + juce::String(note(index) / 12 - 1),
                                 bounds.withTrimmedBottom(2).removeFromBottom(15), juce::Justification::centred, 1);
            }
        }
    };
    drawKeys(false);
    drawKeys(true);
    if (hasKeyboardFocus(false))
    {
        g.setColour(accent);
        g.drawRect(keyboard.expanded(2), 2);
    }
}

bool ComputerKeyboard::physicallyDown(int key) const
{
#if defined(UDAW_ENABLE_TESTS)
    if (testKeyDown) return testKeyDown(key);
#endif
    return juce::KeyPress::isKeyCurrentlyDown(key);
}

bool ComputerKeyboard::sounding(int index) const
{
    return index == mouseKey || held.test(static_cast<size_t>(index));
}

void ComputerKeyboard::sendNote(int index, bool down)
{
    if (send && !target.isNull())
        send(target, note(index), down ? static_cast<int>(velocity.getValue()) : 0);
    repaint(keyBounds(index));
}

bool ComputerKeyboard::keyPressed(const juce::KeyPress& key)
{
    const auto action = shortcuts::fromPress(key);
    if (!hasKeyboardFocus(false) || !isShowing() || action.modifiers != 0 || target.isNull())
        return false;
    const auto found = std::find(keys.begin(), keys.end(), action.code);
    if (found == keys.end()) return false;
    const auto index = static_cast<size_t>(found - keys.begin());
    if (!suppressed.test(index) && !held.test(index))
    {
        const auto wasSounding = sounding(static_cast<int>(index));
        held.set(index);
        if (!wasSounding) sendNote(static_cast<int>(index), true);
        if (!isTimerRunning()) startTimerHz(30);
    }
    return true;
}

void ComputerKeyboard::refreshReleasedKeys()
{
    for (size_t i = 0; i < keys.size(); ++i)
        if (!physicallyDown(keys[i]))
        {
            suppressed.reset(i);
            if (held.test(i))
            {
                held.reset(i);
                if (mouseKey != static_cast<int>(i)) sendNote(static_cast<int>(i), false);
            }
        }
    if (held.none()) stopTimer();
}

void ComputerKeyboard::timerCallback()
{
    if (isShowing() && hasKeyboardFocus(false)) refreshReleasedKeys();
    else releaseAll();
}

bool ComputerKeyboard::keyStateChanged(bool)
{
    refreshReleasedKeys();
    // JUCE continues dispatching key-state notifications for other shortcuts.
    return false;
}

void ComputerKeyboard::releaseAll()
{
    stopTimer();
    const auto pointer = std::exchange(mouseKey, -1);
    const auto active = std::exchange(held, {});
    for (size_t i = 0; i < keys.size(); ++i)
    {
        suppressed.set(i, physicallyDown(keys[i]));
        if (active.test(i) || pointer == static_cast<int>(i)) sendNote(static_cast<int>(i), false);
    }
}

void ComputerKeyboard::focusKeyboard()
{
    if (isShowing()) grabKeyboardFocus();
}

void ComputerKeyboard::focusGained(FocusChangeType) { releaseAll(); refreshTarget(); }
void ComputerKeyboard::focusLost(FocusChangeType) { releaseAll(); refreshTarget(); }
void ComputerKeyboard::visibilityChanged() { if (!isShowing()) releaseAll(); }

void ComputerKeyboard::mouseDown(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown()) return;
    focusKeyboard();
    if (target.isNull() || !keyboard.contains(event.getPosition())) return;
    for (const auto black : {true, false})
        for (int index = 0; index < static_cast<int>(keys.size()); ++index)
            if (isBlack(index) == black && keyBounds(index).contains(event.getPosition()))
            {
                const auto wasSounding = sounding(index);
                mouseKey = index;
                if (!wasSounding) sendNote(index, true);
                return;
            }
}

void ComputerKeyboard::mouseUp(const juce::MouseEvent&)
{
    const auto pointer = std::exchange(mouseKey, -1);
    if (pointer >= 0 && !held.test(static_cast<size_t>(pointer))) sendNote(pointer, false);
}

void ComputerKeyboard::setTarget(juce::Uuid id, const juce::String& name)
{
    if (target != id) releaseAll();
    if (target == id && targetName == name) return;
    target = id;
    targetName = name;
    refreshTarget();
}

void ComputerKeyboard::changeOctave(int amount)
{
    const auto next = juce::jlimit(0, 7, octave + amount);
    if (next != octave)
    {
        releaseAll();
        octave = next;
        refreshOctave();
    }
    focusKeyboard();
}

void ComputerKeyboard::refreshOctave()
{
    octaveValue.setText("C" + juce::String(octave), juce::dontSendNotification);
    lower.setEnabled(octave > 0);
    higher.setEnabled(octave < 7);
    repaint();
}

void ComputerKeyboard::refreshTarget()
{
    destination.setText(target.isNull() ? tr("Select an instrument track") : targetName, juce::dontSendNotification);
    setUiCaption(focusHint, hasKeyboardFocus(false) ? "Keyboard focused" : "Click a key to focus");
    repaint();
}
}
