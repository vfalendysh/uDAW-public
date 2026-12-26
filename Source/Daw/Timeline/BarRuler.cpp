#include "BarRuler.h"
#include "../PlayheadDisplay.h"
#include "../TimelineControls.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio::app
{
void BarRuler::paint(juce::Graphics& g)
{
    g.fillAll(panel.brighter(0.15f));
    const auto shown = dragging ? preview : range;
    if (shown.valid())
    {
        const auto left = xAt(shown.start), right = xAt(shown.end);
        g.setColour((looping || punching ? accent : secondary).withAlpha(0.21f));
        g.fillRect(left, 0, right - left, getHeight());
        g.setColour(looping || punching ? accent : secondary);
        g.fillRect(left, 0, right - left, 3);
        g.fillRect(left, 3, 1, getHeight() - 3);
        g.fillRect(right, 3, 1, getHeight() - 3);
    }
    const auto map = timing();
    drawBeatGrid(g, map, scale, offset, getHeight(), true, showTime);
    for (const auto& change : tempoChanges)
    {
        const auto x = xAt(map.timeAtBar(change.bar));
        if (x < -130 || x >= getWidth()) continue;
        const auto local = map.atBar(change.bar);
        const auto caption = juce::String(local.bpm, local.bpm == std::floor(local.bpm) ? 0 : 1) +
                             " BPM  " + local.meter.text();
        const auto label = juce::Rectangle<int>(x, 0, 105, 12);
        g.setColour(panel.darker(0.21f));
        g.fillRect(label);
        g.setColour(accent);
        g.fillRect(x, 0, 2, 12);
        g.setFont(juce::FontOptions(10.5f));
        g.drawFittedText(caption, label.withTrimmedLeft(4), juce::Justification::centredLeft, 1);
    }
    for (size_t i = 0; i < markers.size(); ++i)
    {
        const auto& marker = markers[i];
        const auto x = xAt(markerDrag && !markerDrag->section && markerDrag->index == static_cast<int>(i) ? markerDrag->time : marker.time);
        if (marker.end)
        {
            g.setColour(juce::Colour(0xffd6b775).withAlpha(0.55f));
            g.fillRect(x, getHeight() - 2, xAt(*marker.end) - x, 2);
        }
        const auto label = juce::Rectangle<int>(x, getHeight() - 14, markerWidth(marker), 12);
        g.setColour(panel.darker(0.19f));
        g.fillRect(label);
        g.setColour(juce::Colour(0xffd6b775));
        g.fillRect(x, getHeight() - 15, 2, 15);
        g.setFont(juce::FontOptions(10.5f));
        g.drawFittedText(marker.name, label.withTrimmedLeft(4), juce::Justification::centredLeft, 1);
    }
    if (markerDrag && markerDrag->target >= 0)
    {
        const auto& target = markers[static_cast<size_t>(markerDrag->target)];
        const auto x = xAt(target.time < markerDrag->original ? target.time : target.end.value_or(target.time));
        g.setColour(accent);
        g.fillRect(x - 1, getHeight() - 17, 3, 17);
    }
    paintPlayhead(g, xAt(position), getHeight(), playheadAppearance, 2);
}

void BarRuler::mouseEnter(const juce::MouseEvent& event) { mouseMove(event); }

void BarRuler::mouseMove(const juce::MouseEvent& event)
{
    const auto cursor = rangeEdgeAt(event.getPosition()) ? juce::MouseCursor::LeftRightResizeCursor
                                                         : juce::MouseCursor::NormalCursor;
    if (getMouseCursor() != cursor) setMouseCursor(cursor);
}

void BarRuler::mouseExit(const juce::MouseEvent&)
{
    if (!rangeResize) setMouseCursor(juce::MouseCursor::NormalCursor);
}

void BarRuler::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        if (menu) menu(timeAt(event.x), event.x);
        return;
    }
    dragging = false;
    draggingPlayhead = false;
    markerDrag.reset();
    rangeResize.reset();
    if (event.mods.isLeftButtonDown())
    {
        if (const auto i = markerAt(event.getPosition()); i >= 0)
        {
            const auto& marker = markers[static_cast<size_t>(i)];
            markerDrag = MarkerDrag{i, marker.time, marker.time, markerRevision, event.x, false, marker.end.has_value()};
            return;
        }
        if (const auto edge = rangeEdgeAt(event.getPosition()))
        {
            const auto originalEdge = *edge == RangeEdge::start ? range.start : range.end;
            preview = range;
            rangeResize = RangeResize{range, *edge, (event.x + offset) / scale - originalEdge};
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return;
        }
    }
    anchor = timeAt(event.x);
    if (event.mods.isLeftButtonDown() && seek)
    {
        draggingPlayhead = isPlayheadHandle(event.getPosition());
        seek(timeAt(event.x));
    }
}

void BarRuler::mouseDrag(const juce::MouseEvent& event)
{
    if (rangeResize)
    {
        if (editRuler && event.mods.isLeftButtonDown() && (dragging || std::abs(event.getDistanceFromDragStartX()) >= 4))
        {
            resizeRange(event.x);
            dragging = true;
            repaint();
        }
        return;
    }
    if (markerDrag)
    {
        if (event.mods.isLeftButtonDown() && (markerDrag->moved || event.getDistanceFromDragStart() >= 4))
        {
            markerDrag->moved = true;
            if (markerDrag->section)
            {
                markerDrag->target = sectionAt(unsnappedTimeAt(event.x), markerDrag->index);
            }
            else
                markerDrag->time = snappedTime(markerDrag->original + (event.x - markerDrag->mouseX) / scale);
            repaint();
        }
        return;
    }
    if (!event.mods.isLeftButtonDown() || (event.getDistanceFromDragStart() < 4 && !dragging))
        return;
    if (draggingPlayhead)
    {
        if (seek) seek(timeAt(event.x));
        return;
    }
    const auto end = timeAt(event.x);
    preview = {std::min(anchor, end), std::max(anchor, end)};
    dragging = true;
    repaint();
}

void BarRuler::mouseUp(const juce::MouseEvent& event)
{
    draggingPlayhead = false;
    if (rangeResize && dragging && editRuler) resizeRange(event.x);
    const auto resized = std::exchange(rangeResize, std::nullopt);
    if (const auto marker = std::exchange(markerDrag, std::nullopt))
    {
        if (marker->moved)
        {
            if (marker->section)
            {
                const auto target = sectionAt(unsnappedTimeAt(event.x), marker->index);
                if (sectionReordered && target >= 0) sectionReordered(marker->index, target, marker->revision);
            }
            else if (markerMoved)
                markerMoved(marker->index, marker->time, marker->revision);
        }
        else if (seek)
            seek(marker->original);
        repaint();
        return;
    }
    if (std::exchange(dragging, false) && preview.valid() && rangeChanged &&
        (!resized || (editRuler && range == resized->original && preview != range)))
        rangeChanged(preview);
    mouseMove(event);
    repaint();
}

TempoMap BarRuler::timing() const { return {bpm, signature, tempoChanges}; }

int BarRuler::xAt(double time) const { return juce::roundToInt(time * scale) - offset; }

bool BarRuler::isPlayheadHandle(juce::Point<int> point) const
{
    return point.y < 8 && std::abs(point.x - xAt(position)) <= 3;
}

int BarRuler::markerAt(juce::Point<int> point) const
{
    if (!editRuler || point.y < getHeight() - 15) return -1;
    for (auto i = static_cast<int>(markers.size()); --i >= 0;)
    {
        const auto& marker = markers[static_cast<size_t>(i)];
        const auto x = xAt(marker.time);
        if (point.x >= x - 3 && point.x < x + markerWidth(marker)) return i;
    }
    return -1;
}

std::optional<BarRuler::RangeEdge> BarRuler::rangeEdgeAt(juce::Point<int> point) const
{
    if (!editRuler || !range.valid() || !getLocalBounds().contains(point) ||
        isPlayheadHandle(point) || markerAt(point) >= 0) return {};
    constexpr int gripPixels = 5;
    const auto edgeDistance = [&](double time) {
        const auto x = xAt(time);
        return x >= 0 && x <= getWidth() ? std::abs(point.x - x) : gripPixels + 1;
    };
    const auto left = edgeDistance(range.start), right = edgeDistance(range.end);
    if (std::min(left, right) > gripPixels) return {};
    return left < right || (left == right && point.x <= xAt(range.start)) ? RangeEdge::start : RangeEdge::end;
}

void BarRuler::resizeRange(int mouseX)
{
    const auto& gesture = *rangeResize;
    const auto movingStart = gesture.edge == RangeEdge::start;
    const auto proposed = snappedTime((mouseX + offset) / scale - gesture.pointerOffset);
    const auto shortest = std::min(gesture.original.length(), 0.0010001);
    const auto limit = movingStart ? gesture.original.end - shortest : gesture.original.start + shortest;
    const auto target = movingStart ? std::min(proposed, limit) : std::max(proposed, limit);
    // Keep the last valid grid position if snapping would collapse the range.
    if (snapDivision && target != proposed) return;
    preview = movingStart ? TimeRange{target, gesture.original.end} : TimeRange{gesture.original.start, target};
}

int BarRuler::markerWidth(const TimelineMarker& marker) const
{
    return marker.end ? std::clamp(xAt(*marker.end) - xAt(marker.time), 4, 95) : 95;
}

int BarRuler::sectionAt(double time, int excluded) const
{
    for (int i = static_cast<int>(markers.size()); --i >= 0;)
    {
        const auto& item = markers[static_cast<size_t>(i)];
        if (i != excluded && item.end && time >= item.time && time < *item.end)
            return i;
    }
    return -1;
}

double BarRuler::timeAt(int x) const { return snappedTime((x + offset) / scale); }

double BarRuler::unsnappedTimeAt(int x) const { return std::clamp((x + offset) / scale, 0.0, Session::maxTime); }

double BarRuler::snappedTime(double time) const
{
    return std::clamp(snapDivision ? timing().snap(time, *snapDivision) : time, 0.0, Session::maxTime);
}
}
