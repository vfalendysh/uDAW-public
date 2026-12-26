#pragma once
#include "MixerView.h"
#include <deque>

namespace studio
{
enum class ConsoleMode { normal, narrow, overview };

// The console and dock share the fader, automation, button and meter logic.
class ConsoleChannel final : public juce::Component, private juce::ScrollBar::Listener
{
public:
    static constexpr int width = 96, minimumWidth = 88, maximumWidth = 220, minimumHeight = 522;
    ConsoleChannel(int channel, MixerView& source);
    ~ConsoleChannel() override;
    void update(const Track&, const Arrangement&, bool recording, bool selected, bool writing);
    void showFaders(const MixSettings& mix) { strip.showFaders(mix); }
    void updateMeters(const TrackLevels& levels, double now) { strip.setLevels(levels, now); }
    void showEq(bool open) { strip.setEqualizerOpen(open); }
    int visibleInsertRows() const { return reservedRows; }
    bool hasExtendedControls() const { return extendedControls; }
    void setSections(bool insertsVisible, bool extended, ConsoleMode mode = ConsoleMode::normal);
    bool slim() const { return presentation != ConsoleMode::normal; }
    bool overview() const { return presentation == ConsoleMode::overview; }
    juce::Colour tint() const { return channelColour; }
    std::function<void(int)> expand;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    TrackInsertPanel inserts {true};
    std::function<void(int)> openEq, openSettings;
    std::function<void(int, juce::Button&)> chooseOutput, addInsert;
    std::function<void(int, bool, float, bool)> sendLevel;

private:
    void configure(ValueHintSlider&, const char*, bool);
    const int index;
    MixerView& mixer;
    MixerView::Strip strip;
    juce::TextButton destination;
    struct SendLook final : juce::LookAndFeel_V4
    {
        void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float,
                              juce::Slider::SliderStyle, juce::Slider&) override;
    };
    struct SlotButton final : juce::Button
    {
        SlotButton() : juce::Button("Inserts") { setMouseClickGrabsKeyboardFocus(false); }
        void paintButton(juce::Graphics&, bool, bool) override;
        bool dimmed = false;
    };
    struct SlotRow
    {
        SlotButton name;
        TrackIcon bypass {TrackIcon::Kind::bypass, "Bypass", "Bypass insert"};
        InsertAction action = InsertAction::load;
        bool occupied = false;
    };
    void ensureRows(int count);
    std::deque<SlotRow> rows;
    void layoutSlots();
    void scrollBarMoved(juce::ScrollBar*, double) override;
    juce::ScrollBar slotScroll {true};
    juce::Rectangle<int> slotArea;
    ConsoleMode presentation = ConsoleMode::normal;
    bool showSlots = true, extendedControls = false;
    int reservedRows = 0, firstRow = 0;
    size_t occupiedRows = 0;
    SendLook look;
    ValueHintSlider verb, delay;
    SlotButton rackButton;
    juce::Label shortLevel;
    std::unique_ptr<juce::CallOutBox> rackBox;
    juce::Rectangle<int> tile;
    juce::Colour channelColour;
    juce::String level;
    bool draggingSend = false, editedSend = false;
};
}
