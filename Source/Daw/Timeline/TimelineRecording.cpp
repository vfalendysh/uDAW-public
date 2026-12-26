#include "Timeline.h"
#include "../../Shared/Ui/ControlStyle.h"
#include <algorithm>

namespace studio::app
{
bool Timeline::setRecordingPreviews(const Session::RecordingPreviews& next)
{
    std::array<int, 64> lanes {};
    for (size_t i = 0; i < next.count; ++i)
    {
        const auto& track = next.tracks[i];
        if (track.firstLane > 0)
            lanes[static_cast<size_t>(track.track)] = 1 + track.completePasses + (track.tail.valid() ? 1 : 0);
    }
    const auto layoutChanged = lanes != recordingLanes;
    if (!layoutChanged)
    {
        const auto repaintCurrent = [this](const Session::RecordingPreviews& preview) {
            for (size_t i = 0; i < preview.count; ++i)
            {
                const auto& track = preview.tracks[i];
                const auto range = track.tail.valid() ? track.tail : track.completePasses > 0 ? track.loop : track.first;
                const auto index = track.firstLane > 0 ? recordingLanes[static_cast<size_t>(track.track)] - 1 : -1;
                repaint(recordingBounds(track.track, index, range));
            }
        };
        repaintCurrent(recordingPreviews);
        repaintCurrent(next);
    }
    recordingLanes = lanes;
    recordingPreviews = next;
    return layoutChanged;
}

juce::Rectangle<int> Timeline::recordingBounds(int track, int pass, TimeRange range) const
{
    if (!juce::isPositiveAndBelow(track, trackCount()) || trackHidden(track) || !range.valid()) return {};
    if (pass < 0) return mediaBounds(track, 0, range.start, range.end);
    const auto committed = static_cast<int>(visibleTakeLanes(track).size());
    return {xAt(range.start), automationBottom(track) + (committed + pass) * takeHeight + 6,
            std::max(3, xAt(range.end) - xAt(range.start)), takeHeight - 12};
}

void Timeline::paintRecordingPreviews(juce::Graphics& g, juce::Rectangle<int> visible) const
{
    const auto red = juce::Colour(0xffe45860);
    const auto ink = isLightScheme() ? red.darker(0.75f) : red.brighter(0.65f);
    for (size_t i = 0; i < recordingPreviews.count; ++i)
    {
        const auto& track = recordingPreviews.tracks[i];
        const auto last = track.completePasses + (track.tail.valid() ? 1 : 0);
        const auto paint = [&](TimeRange range, int pass, bool active) {
            const auto bounds = recordingBounds(track.track, pass, range);
            if (!visible.intersects(bounds)) return;
            g.setColour(tintedSurface(red, active ? 0.48f : 0.32f));
            g.fillRoundedRectangle(bounds.toFloat(), 4.0f);
            g.setColour(red);
            g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 4.0f, 1.0f);
            if (bounds.getWidth() < 16) return;
            auto content = bounds.reduced(6, 2);
            g.setColour(ink);
            if (active)
            {
                g.fillEllipse(content.removeFromLeft(6).withSizeKeepingCentre(6, 6).toFloat());
                content.removeFromLeft(4);
                if (!track.midi && bounds.getWidth() > 130)
                {
                    const auto meter = content.removeFromRight(28).withSizeKeepingCentre(28, 3);
                    g.setColour(ink.withAlpha(0.25f));
                    g.fillRect(meter);
                    g.setColour(ink);
                    g.fillRect(meter.withWidth(juce::roundToInt(meter.getWidth() * juce::jlimit(0.0f, 1.0f, track.peak))));
                    content.removeFromRight(6);
                }
            }
            if (!content.isEmpty())
            {
                g.setFont(11.0f);
                g.drawFittedText(tr("Recording"), content, juce::Justification::centredLeft, 1);
            }
        };
        paint(track.first, track.firstLane > 0 ? 0 : -1, last == 0);
        for (int pass = 1; pass <= track.completePasses; ++pass)
            paint(track.loop, pass, pass == last);
        if (track.tail.valid()) paint(track.tail, last, true);
    }
}
}
