#pragma once

#include "SoundToolViews.h"

namespace studio
{
class DrumStepsView final : public SoundToolView
{
public:
    explicit DrumStepsView(DrumSteps);
    std::function<bool(const DrumSteps&)> commit;
    std::function<void(MidiPattern)> audition;
    std::function<void(int, int)> hit;

private:
    class Matrix final : public juce::Component
    {
    public:
        explicit Matrix(DrumStepsView& owner) : view(owner) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
    private:
        static constexpr int labelWidth = 116;
        DrumStepsView& view;
    };

    static constexpr int pageLength = 16;
    int visibleSteps() const { return std::min(pageLength, current.columns - first); }
    int sourceColumn() const { return current.columnAt(row, position); }
    DrumStep& active() { return current.rows[row][static_cast<size_t>(sourceColumn())]; }
    void select(size_t lane, int column, bool toggle);
    void refresh();
    void changePage(int index);
    void refreshPages();

    DrumSteps current;
    size_t row = 0;
    int first = 0, position = 0;
    Matrix matrix;
    juce::ComboBox pages, direction;
    juce::Slider columns, count, phase;
    juce::Label columnsLabel, countLabel, phaseLabel, directionLabel;
    juce::TextButton preview {"Preview"};
    std::array<juce::Slider, 5> values;
    std::array<juce::Label, 5> labels;
};
}
