#include "Timeline.h"
#include "../EditLockChecks.h"
#include "../TimelineControls.h"
#include <utility>

namespace studio::app
{
juce::Rectangle<int> Timeline::newTrackDropBounds() const
{
    return getLocalBounds().withTrimmedTop(rowsHeight);
}

bool Timeline::updateNewTrackClipDrop(const juce::MouseEvent& event)
{
    const auto audio = drag == Drag::move && !moveOriginals.empty();
    const auto midi = midiDrag.has_value() && midiDragMode == Drag::move;
    const auto mixed = mixedDragAnchor.has_value();
    if (!audio && !midi && !mixed) return false;

    auto pointer = event.getPosition();
    auto* viewport = findParentComponentOfClass<juce::Viewport>();
    if (viewport && event.mods.isLeftButtonDown())
    {
        const auto relative = viewport->getLocalPoint(this, pointer);
        const auto bottom = viewport->getViewHeight();
        const auto scroll = relative.y >= bottom - 18 && relative.y < bottom &&
            viewport->autoScroll(viewport->getViewWidth() / 2, relative.y, 18, 12);
        beginDragAutoRepeat(scroll ? 35 : 0);
        if (scroll) pointer = getLocalPoint(viewport, relative);
    }

    if (!newTrackDropBounds().contains(pointer))
    {
        if (std::exchange(newTrackDropPreview, std::nullopt)) repaint();
        return false;
    }

    auto& preview = newTrackDropPreview.emplace();
    preview.revision = midi ? midiDragRevision : moveRevision;
    preview.drop.copy = event.mods.isCtrlDown();
    movePreview.clear();
    midiPreview.clear();
    alignmentGuide.reset();
    const auto project = session.arrangement();
    if (viewport && !viewport->getViewArea().contains(pointer))
        preview.error = "Drop inside the visible arrangement.";
    else if (mixed)
        preview.error = "Drop audio and MIDI clips separately.";
    else if (session.hasRecording() || project.revision != preview.revision)
        preview.error = "The project changed before the clips could be dropped.";
    else
    {
        const auto delta = event.getDistanceFromDragStartX() / pixelsPerSecond;
        const auto timing = project.timing();
        if (audio)
        {
            auto lower = -Session::maxTime;
            auto upper = Session::maxTime;
            for (const auto& [index, clip] : moveOriginals)
            {
                lower = std::max(lower, -clip.start);
                upper = std::min(upper, Session::maxTime - clip.end());
                preview.drop.audio.push_back(index);
                preview.tracks.push_back(clip.track);
            }
            const auto anchor = original.start + original.visibleSyncOffset().value_or(0.0);
            preview.drop.offset = std::clamp(delta == 0 ? 0.0 : snapClipMove(anchor, anchor + delta) - anchor, lower, upper);
            for (const auto& item : moveOriginals)
            {
                const auto& clip = item.second;
                preview.spans.push_back({clip.track, {clip.start + preview.drop.offset, clip.end() + preview.drop.offset}});
            }
        }
        else
        {
            const auto maximum = timing.quarterAtTime(Session::maxTime);
            auto lower = -maximum;
            auto upper = maximum;
            for (const auto& clip : midiDragOriginals)
            {
                lower = std::max(lower, -clip.beat);
                upper = std::min(upper, maximum - clip.end());
                preview.drop.midi.push_back(clip.id);
                const auto row = std::find(rowIds.begin(), rowIds.end(), clip.track);
                if (row != rowIds.end()) preview.tracks.push_back(static_cast<int>(row - rowIds.begin()));
            }
            const auto anchor = timing.timeAtQuarter(midiDrag->beat);
            preview.drop.offset = std::clamp(delta == 0 ? 0.0 : timing.quarterAtTime(snapClipMove(anchor, anchor + delta)) - midiDrag->beat,
                                             lower, upper);
            for (const auto& clip : midiDragOriginals)
            {
                const auto row = std::find(rowIds.begin(), rowIds.end(), clip.track);
                if (row != rowIds.end())
                    preview.spans.push_back({static_cast<int>(row - rowIds.begin()),
                                            {timing.timeAtQuarter(clip.beat + preview.drop.offset),
                                             timing.timeAtQuarter(clip.end() + preview.drop.offset)}});
            }
        }
        std::sort(preview.tracks.begin(), preview.tracks.end());
        preview.tracks.erase(std::unique(preview.tracks.begin(), preview.tracks.end()), preview.tracks.end());
        if (project.tracks.size() + preview.tracks.size() > 64)
            preview.error = "The project supports up to 64 tracks.";
    }
    repaint();
    return true;
}

bool Timeline::cancelNewTrackClipDrop()
{
    if (!newTrackDropPreview) return false;
    newTrackDropPreview.reset();
    original = {};
    drag = Drag::none;
    moveOriginals.clear();
    movePreview.clear();
    midiDrag.reset();
    midiDragOriginals.clear();
    midiPreview.clear();
    mixedDragAnchor.reset();
    alignmentGuide.reset();
    beginDragAutoRepeat(0);
    repaint();
    return true;
}

void Timeline::completeNewTrackClipDrop()
{
    auto drop = std::move(*newTrackDropPreview);
    cancelNewTrackClipDrop();
    if (drop.error.isNotEmpty())
    {
        if (onNewTrackClipDropRejected) onNewTrackClipDropRejected(drop.error);
    }
    else if (onNewTrackClipDrop)
        onNewTrackClipDrop(drop.drop, drop.revision);
}

void Timeline::paintNewTrackClipDrop(juce::Graphics& g, const Arrangement& project) const
{
    if (!newTrackDropPreview) return;
    const auto& preview = *newTrackDropPreview;
    const auto error = preview.revision == project.revision ? preview.error :
                       juce::String("The project changed before the clips could be dropped.");
    const auto allowed = error.isEmpty();
    auto target = newTrackDropBounds().removeFromTop(newTrackDropHeight).reduced(0, 2);
    const auto ink = allowed ? accent : secondary;
    g.setColour(background.interpolatedWith(ink, 0.12f));
    g.fillRect(target);
    g.setColour(ink.withAlpha(0.75f));
    g.drawRect(target);
    const auto* viewport = findParentComponentOfClass<juce::Viewport>();
    const auto visible = viewport ? viewport->getViewArea() : getLocalBounds();
    const auto title = target.removeFromTop(22).getIntersection(visible);
    if (!title.isEmpty())
    {
        const auto count = static_cast<int>(preview.tracks.size());
        const auto message = !allowed ? tr(error) : preview.drop.copy
            ? (count == 1 ? tr("Copy to a matching track") : trf("Copy to {0} matching tracks", {juce::String(count)}))
            : (count == 1 ? tr("Move to a matching track (hold Ctrl to copy)") :
               trf("Move to {0} matching tracks (hold Ctrl to copy)", {juce::String(count)}));
        g.setColour(text);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawFittedText(message, title.reduced(8, 0), juce::Justification::centredLeft, 1);
    }
    if (!allowed || preview.tracks.empty()) return;
    const auto height = std::max(2, target.getHeight() / static_cast<int>(preview.tracks.size()));
    for (const auto& [row, span] : preview.spans)
    {
        const auto order = static_cast<int>(std::lower_bound(preview.tracks.begin(), preview.tracks.end(), row) - preview.tracks.begin());
        const auto bounds = juce::Rectangle<int>(xAt(span.start), target.getY() + order * height,
                         std::max(3, xAt(span.end) - xAt(span.start)), height).getIntersection(target);
        if (bounds.isEmpty()) continue;
        g.setColour(trackColour(project.tracks[static_cast<size_t>(row)]).withAlpha(0.75f));
        g.fillRoundedRectangle(bounds.toFloat().reduced(1), 2.f);
    }
}
}
