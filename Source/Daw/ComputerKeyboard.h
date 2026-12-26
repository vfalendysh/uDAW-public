#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <bitset>
#include <functional>

namespace studio
{
class ComputerKeyboard final : public juce::Component, private juce::Timer
{
public:
    static constexpr int height = 142;
    ComputerKeyboard();
    ~ComputerKeyboard() override;

    void setTarget(juce::Uuid, const juce::String& name);
    void releaseAll();
    void focusKeyboard();
    void resized() override;
    void paint(juce::Graphics&) override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
    void visibilityChanged() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    std::function<void(const juce::Uuid&, int pitch, int velocity)> send;
    std::function<void()> close;

#if defined(UDAW_ENABLE_TESTS)
    std::function<bool(int)> testKeyDown;
    juce::Rectangle<int> testKeyBounds(int index) const { return keyBounds(index); }
    int testOctave() const { return octave; }
#endif

private:
    static constexpr std::array keys {'Z', 'S', 'X', 'D', 'C', 'V', 'G', 'B', 'H', 'N', 'J', 'M',
                                      'Q', '2', 'W', '3', 'E', 'R', '5', 'T', '6', 'Y', '7', 'U', 'I'};
    static bool isBlack(int index);
    int note(int index) const { return (octave + 1) * 12 + index; }
    juce::Rectangle<int> keyBounds(int index) const;
    bool physicallyDown(int key) const;
    bool sounding(int index) const;
    void sendNote(int index, bool down);
    void changeOctave(int amount);
    void refreshOctave();
    void refreshTarget();
    void refreshReleasedKeys();
    void timerCallback() override;

    juce::Uuid target = juce::Uuid::null();
    juce::String targetName;
    juce::Label heading, destination, octaveLabel, velocityLabel, octaveValue, focusHint;
    juce::TextButton lower, higher, dismiss;
    juce::Slider velocity;
    juce::Rectangle<int> keyboard;
    std::bitset<keys.size()> held, suppressed;
    int octave = 3;
    int mouseKey = -1;
};
}
