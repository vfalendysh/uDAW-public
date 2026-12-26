#pragma once

#include "../Session.h"
#include "../PlayheadStyle.h"
#include "../TempoMap.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace studio::app
{
class BarRuler final : public juce::Component
{
public:
    void paint(juce::Graphics& g) override;
    void mouseEnter(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    double bpm = 120, scale = 100, position = 0;
    PlayheadAppearance playheadAppearance;
    std::optional<int> snapDivision;
    TimeSignature signature;
    std::vector<TempoChange> tempoChanges;
    TempoMap timing() const;
    bool showTime = false;
    bool looping = false, punching = false;
    int offset = 0;
    TimeRange range;
    std::vector<TimelineMarker> markers;
    uint64_t markerRevision = 0;
    bool editRuler = true;
    std::function<void(double)> seek;
    std::function<void(TimeRange)> rangeChanged;
    std::function<void(int, double, uint64_t)> markerMoved;
    std::function<void(int, int, uint64_t)> sectionReordered;
    std::function<void(double, int)> menu;
    int xAt(double time) const;

private:
    enum class RangeEdge { start, end };
    struct RangeResize
    {
        TimeRange original;
        RangeEdge edge;
        double pointerOffset;
    };

    bool isPlayheadHandle(juce::Point<int> point) const;
    int markerAt(juce::Point<int> point) const;
    std::optional<RangeEdge> rangeEdgeAt(juce::Point<int> point) const;
    void resizeRange(int mouseX);
    int markerWidth(const TimelineMarker& marker) const;
    int sectionAt(double time, int excluded) const;
    double timeAt(int x) const;
    double unsnappedTimeAt(int x) const;
    double snappedTime(double time) const;
    struct MarkerDrag
    {
        int index;
        double original, time;
        uint64_t revision;
        int mouseX;
        bool moved, section;
        int target = -1;
    };
    std::optional<MarkerDrag> markerDrag;
    std::optional<RangeResize> rangeResize;
    double anchor = 0;
    TimeRange preview;
    bool dragging = false, draggingPlayhead = false;
};
}
