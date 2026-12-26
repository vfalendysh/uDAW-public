#include "Timeline.h"
#include "../ClipEnvelope.h"
#include "../AudioZeroCrossing.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace studio::app
{
void Timeline::mouseDrag(const juce::MouseEvent& event)
{
    if (updateNewTrackClipDrop(event)) return;
    if ((drag == Drag::move || (midiDrag && midiDragMode == Drag::move) || mixedDragAnchor) &&
        notationAt(trackAt(event.y), event.getPosition()))
    {
        movePreview.clear();
        midiPreview.clear();
        alignmentGuide.reset();
        repaint();
        return;
    }
    if (pluginPointDrag)
    {
        auto& gesture = *pluginPointDrag;
        const auto area = pluginLaneBounds(gesture.track, gesture.key.insert, gesture.key.parameter);
        if (area.isEmpty()) return;
        auto& points = gesture.curve.points;
        const auto index = gesture.point;
        const auto minimum = index == 0 ? 0.0 : points[index - 1].time + 1.0e-6;
        const auto maximum = index + 1 == points.size() ? Session::maxTime : points[index + 1].time - 1.0e-6;
        auto& point = points[index];
        if (minimum <= maximum)
            point.time = std::clamp(snapTime(timeAt(event.x)), minimum, maximum);
        point.value = pluginLaneValue(area, event.y);
        repaint(area);
        return;
    }
    if (launcherDragPending)
    {
        if (event.getDistanceFromDragStart() >= 5)
        {
            launcherDragPending = false;
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                container->startDragging("udaw-launcher-clip", this, juce::ScaledImage(), true);
        }
        return;
    }
    if (samplerDragPending)
    {
        if (event.getDistanceFromDragStart() >= 5)
        {
            samplerDragPending = false;
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
                container->startDragging("udaw-sampler-clip", this, juce::ScaledImage(), true);
        }
        return;
    }
    if (rangeMovePreview)
    {
        const auto destination = editRange.start + event.getDistanceFromDragStartX() / pixelsPerSecond;
        rangeMovePreview = std::clamp(snapClipMove(editRange.start, destination), 0.0,
                                       Session::maxTime - (editRange.end - editRange.start));
        repaint();
        return;
    }
    if (clipMarquee)
    {
        const auto a = clipMarquee->anchor;
        const auto b = event.getPosition();
        clipMarquee->bounds = juce::Rectangle<int>::leftTopRightBottom(
            std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x) + 1, std::max(a.y, b.y) + 1);
        repaint();
        return;
    }
    if (mixedDragAnchor)
    {
        updateMixedDrag(event.getDistanceFromDragStartX() / pixelsPerSecond);
        return;
    }
    if (gainGesture)
    {
        updateGainGesture(event.getPosition());
        return;
    }
    if (rangeAnchor)
    {
        const auto [first, begin] = *rangeAnchor;
        if (first >= trackCount()) return;
        const auto finish = std::clamp(snapTime(timeAt(event.x)), 0.0, Session::maxTime);
        const auto [top, bottom] = std::minmax({trackTop(first), event.y});
        editRange = {std::min(begin, finish), std::max(begin, finish)};
        rangeTracks.clear();
        for (int row : displayedRows)
            if (trackTop(row) <= bottom && trackBottom(row) > top) rangeTracks.push_back(trackId(row));
        repaint();
        return;
    }
    if (trimGesture)
    {
        updateTrimGesture(event.getDistanceFromDragStartX() / pixelsPerSecond);
        return;
    }
    if (takeSwipe)
    {
        const auto to = std::clamp(timeAt(event.x), takeSwipe->limits.start, takeSwipe->limits.end);
        takeSwipe->range = {std::min(takeSwipe->anchor, to), std::max(takeSwipe->anchor, to)};
        repaint();
        return;
    }
    alignmentGuide.reset();
    if (midiDrag)
    {
        const auto project = session.arrangement();
        if (project.revision != midiDragRevision || session.hasRecording())
            return;
        const auto delta = event.getDistanceFromDragStartX() / pixelsPerSecond;
        const auto timing = project.timing();
        const auto anchor = midiDragMode == Drag::right ? midiDrag->end() : midiDrag->beat;
        const auto start = timing.timeAtQuarter(anchor);
        const auto targetTime = isTrimDrag(midiDragMode) ? snapTime(start + delta) : snapClipMove(start, start + delta);
        double amount = delta == 0 ? 0.0 : timing.quarterAtTime(targetTime) - anchor;
        const auto maximum = timing.quarterAtTime(Session::maxTime);
        midiPreview = midiDragOriginals;
        if (midiDragMode == Drag::left)
        {
            double lower = -maximum, upper = maximum;
            for (const auto& item : midiPreview)
            {
                lower = std::max(lower, -item.beat);
                upper = std::min(upper, std::max(0.0, item.length - MidiPattern::minimumLength));
            }
            amount = std::clamp(amount, lower, upper);
            if (amount != 0)
                for (auto& item : midiPreview)
                {
                    const auto begin = item.beat + amount;
                    auto edited = sliceMidiClip(item, std::max(begin, item.beat), item.end(), begin, true, amount < 0);
                    if (!edited)
                    {
                        midiPreview.clear();
                        repaint();
                        return;
                    }
                    if (amount < 0)
                    {
                        // Prefix silence without shifting the existing events on the timeline.
                        auto pattern = std::make_shared<MidiPattern>(*edited->pattern);
                        pattern->beats -= amount;
                        for (auto& note : pattern->notes) note.beat -= amount;
                        for (auto& control : pattern->controls) control.beat -= amount;
                        edited->length -= amount;
                        edited->pattern = std::move(pattern);
                    }
                    item = std::move(*edited);
                }
        }
        else if (midiDragMode == Drag::right)
        {
            double lower = -maximum, upper = maximum;
            for (const auto& item : midiPreview)
            {
                lower = std::max(lower, std::min(0.0, MidiPattern::minimumLength - item.length));
                upper = std::min(upper, std::max(0.0, maximum - item.end()));
            }
            amount = std::clamp(amount, lower, upper);
            for (auto& item : midiPreview) item.length += amount;
        }
        else
        {
            const auto target = trackAt(event.y);
            const auto first = std::find(rowIds.begin(), rowIds.end(), midiDrag->track) - rowIds.begin();
            const auto trackShift = target < 0 ? 0 : displayedPosition(target) - displayedPosition(static_cast<int>(first));
            double lower = -maximum, upper = maximum;
            for (const auto& item : midiPreview)
            {
                lower = std::max(lower, -item.beat);
                upper = std::min(upper, std::max(0.0, maximum - item.end()));
            }
            amount = std::clamp(amount, lower, upper);
            for (auto& item : midiPreview)
            {
                const auto source = static_cast<int>(std::find(rowIds.begin(), rowIds.end(), item.track) - rowIds.begin());
                const auto row = shiftedTrack(source, trackShift);
                if (target < 0 || !isMidiRow(row))
                {
                    midiPreview.clear();
                    repaint();
                    return;
                }
                item.track = rowIds[static_cast<size_t>(row)];
                item.beat += amount;
            }
        }
        const auto primary = std::find_if(midiPreview.begin(), midiPreview.end(),
            [&](const auto& item) { return item.id == midiDrag->id; });
        if (primary == midiPreview.end()) return;
        const auto& next = *primary;
        if (isTrimDrag(midiDragMode))
        {
            const auto edge = timing.timeAtQuarter(midiDragMode == Drag::left ? next.beat : next.end());
            alignmentGuide = findAlignment(project, edge, edge, next.id);
        }
        else
            alignmentGuide = findAlignment(project, timing.timeAtQuarter(next.beat), timing.timeAtQuarter(next.end()), next.id);
        repaint();
        return;
    }
    if (automationDrag)
    {
        dragAutomationPoint(event);
        return;
    }
    if (!std::holds_alternative<std::monostate>(pressedMute) || pressedClipSettings)
    {
        mouseMove(event);
        return;
    }
    if (drag == Drag::none)
        return;
    auto clip = original;
    const auto delta = event.getDistanceFromDragStartX() / pixelsPerSecond;
    const auto snapped = [&](double time) { return snapTime(time); };
    const auto minimumTrim = juce::jmin(0.02, clip.out - clip.in);
    switch (drag)
    {
        case Drag::move:
        {
            movePreview.clear();
            const auto target = trackAt(event.y);
            const auto trackShift = target < 0 ? 0 : displayedPosition(target) - displayedPosition(clip.track);
            if (target < 0 || session.revision() != moveRevision || std::any_of(moveOriginals.begin(), moveOriginals.end(),
                [&](const auto& edit) {
                    const auto destination = shiftedTrack(edit.second.track, trackShift);
                    return !juce::isPositiveAndBelow(destination, static_cast<int>(frozenTracks.size())) ||
                           frozenTracks[static_cast<size_t>(destination)] || frozenTracks[static_cast<size_t>(edit.second.track)];
                }))
            {
                repaint();
                return;
            }
            const auto anchor = clip.start + clip.visibleSyncOffset().value_or(0.0);
            auto shift = delta == 0 ? 0.0 : snapClipMove(anchor, anchor + delta) - anchor;
            double lower = -Session::maxTime, upper = Session::maxTime;
            for (const auto& [index, item] : moveOriginals)
            {
                juce::ignoreUnused(index);
                lower = std::max(lower, -item.start);
                upper = std::min(upper, Session::maxTime - item.end());
            }
            shift = juce::jlimit(lower, upper, shift);
            if (shift != 0 || trackShift != 0)
            {
                movePreview = moveOriginals;
                for (auto& [index, item] : movePreview)
                {
                    juce::ignoreUnused(index);
                    item.start += shift;
                    item.track = shiftedTrack(item.track, trackShift);
                    if (trackShift != 0)
                        item.lane = 0;
                }
            }
            if (!movePreview.empty())
                alignmentGuide = findAlignment(session.arrangement(), clip.start + shift, clip.end() + shift, {});
            repaint();
            return;
        }
        case Drag::left:
        {
            const auto follows = clip.loop && clip.loop->followsTempo();
            const auto lower = follows ? -clip.start : -juce::jmin(clip.start, clip.in);
            const auto upper = clip.out - clip.in - minimumTrim;
            auto shift = juce::jlimit(lower, upper, snapped(clip.start + delta) - clip.start);
            audioCutCrossing.reset();
            if (snapAudioCuts() && shift != 0 && session.revision() == moveRevision)
            {
                audioCutCrossing = nearestClipZeroCrossing(clip, clip.start + shift, {clip.start + lower, clip.start + upper}, tempo.map());
                if (audioCutCrossing) shift = *audioCutCrossing - clip.start;
            }
            if (follows) clip = clip.section(clip.start + shift, clip.end(), tempo.map());
            else
            {
                clip.start += shift;
                clip.in += shift;
                clip.gainEnvelope = studio::offsetClipEnvelope(clip.gainEnvelope, shift);
            }
            break;
        }
        case Drag::right:
        {
            const auto lower = juce::jmin(clip.out, clip.in + minimumTrim);
            const auto upper = juce::jmax(clip.out, juce::jmin(clip.sourceLimit(), Session::maxTime - clip.start + clip.in));
            const auto out = juce::jlimit(lower, upper, clip.out + snapped(clip.end() + delta) - clip.end());
            audioCutCrossing.reset();
            if (snapAudioCuts() && out != clip.out && session.revision() == moveRevision)
                audioCutCrossing = nearestClipZeroCrossing(clip, clip.start + out - clip.in,
                    {clip.start + lower - clip.in, clip.start + upper - clip.in}, tempo.map());
            clip.out = audioCutCrossing ? clip.in + *audioCutCrossing - clip.start : out;
            break;
        }
        case Drag::fadeIn:
            clip.fadeIn = juce::jlimit(0.0, clip.duration(), std::min(clip.duration(), original.fadeIn - original.fadeInOffset) + delta);
            clip.fadeInOffset = 0;
            break;
        case Drag::fadeOut:
            clip.fadeOut = juce::jlimit(0.0, clip.duration(), std::min(clip.duration(), original.fadeOut - original.fadeOutOffset) - delta);
            clip.fadeOutOffset = 0;
            break;
        case Drag::none: break;
    }
    if (drag == Drag::left || drag == Drag::right)
    {
        const auto edge = drag == Drag::left ? clip.start : clip.end();
        alignmentGuide = findAlignment(session.arrangement(), edge, edge, {});
    }
    clip.normalizeFades();
    if ((ripple != RippleMode::off || linkedTrim || snapAudioCuts()) && (drag == Drag::left || drag == Drag::right))
        trimPreview = clip;
    else if (clip != original || dragChanged)
    {
        dragChanged |= session.editClips({{selected, clip}}, !dragChanged);
    }
    repaint();
}

void Timeline::mouseUp(const juce::MouseEvent& event)
{
    if (std::exchange(launcherDragPending, false) || std::exchange(samplerDragPending, false)) return;
    if (event.mouseWasDraggedSinceMouseDown() && updateNewTrackClipDrop(event))
    {
        completeNewTrackClipDrop();
        return;
    }
    if (rangeMovePreview)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        const auto destination = *std::exchange(rangeMovePreview, std::nullopt);
        if (std::abs(destination - editRange.start) > 1.0e-6 && onRangeMove) onRangeMove(destination);
        repaint();
        return;
    }
    if (clipMarquee)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        const auto marquee = std::exchange(clipMarquee, std::nullopt);
        const auto project = session.arrangement();
        if (project.revision == marquee->revision)
        {
            if (!marquee->bounds.isEmpty()) selectBox(project, marquee->bounds, marquee->add);
            else toggleClipAt(project, marquee->anchor);
        }
        repaint();
        return;
    }
    if (mixedDragAnchor)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        mixedDragAnchor.reset();
        auto audio = std::exchange(movePreview, {});
        auto midi = std::exchange(midiPreview, {});
        if ((!audio.empty() || !midi.empty()) &&
            session.editMixedClips(audio, midi, Session::MixedClipEdit::move, moveRevision) && onEdited) onEdited();
        repaint();
        return;
    }
    if (gainGesture)
    {
        updateGainGesture(event.getPosition());
        const auto gesture = std::exchange(gainGesture, std::nullopt);
        const auto clip = std::exchange(trimPreview, std::nullopt);
        if (clip && session.revision() == gesture->revision && session.editClips({{gesture->index, *clip}}) && onEdited) onEdited();
        repaint();
        return;
    }
    if (rangeAnchor)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        rangeAnchor.reset();
        if (hasEditRange())
            selectedTrack = static_cast<int>(std::find(rowIds.begin(), rowIds.end(), rangeTracks.front()) - rowIds.begin());
        if (onSelectionChange) onSelectionChange();
        return;
    }
    if (trimGesture)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        const auto gesture = std::exchange(trimGesture, std::nullopt);
        auto edits = std::exchange(movePreview, {});
        if (session.revision() == gesture->revision && event.mouseWasDraggedSinceMouseDown())
        {
            if (gesture->stretched.valid() && onStretchEdge)
                onStretchEdge(gesture->index, gesture->original, gesture->stretched, gesture->revision);
            else if (!edits.empty() && session.editClips(edits))
            {
                if (audioCutCrossing) flashAudioCutCrossing(*audioCutCrossing);
                if (onEdited) onEdited();
            }
            else audioCutCrossing.reset();
        }
        repaint();
        return;
    }
    const auto clearGuide = juce::ScopeGuard{[this] {
        if (std::exchange(alignmentGuide, std::nullopt)) repaint();
    }};
    if (takeSwipe)
    {
        if (event.mouseWasDraggedSinceMouseDown()) mouseDrag(event);
        const auto swipe = std::exchange(takeSwipe, std::nullopt);
        if (swipe->range.valid() && event.mouseWasDraggedSinceMouseDown() && session.revision() == swipe->revision)
        {
            if (const auto* audio = std::get_if<int>(&swipe->clip); audio && onTakeSwipe)
                onTakeSwipe(*audio, swipe->range);
            if (const auto* midi = std::get_if<juce::Uuid>(&swipe->clip); midi && onMidiTakeSwipe)
                onMidiTakeSwipe(*midi, swipe->range);
        }
        repaint();
        return;
    }
    if (midiDrag)
    {
        if (event.mouseWasDraggedSinceMouseDown())
            mouseDrag(event);
        const auto dragStart = std::exchange(midiDrag, {});
        const auto next = std::exchange(midiPreview, {});
        const auto before = std::exchange(midiDragOriginals, {});
        const auto primary = std::find_if(next.begin(), next.end(), [&](const auto& item) { return item.id == dragStart->id; });
        if (primary != next.end() && next != before && session.editMidiClips(next, {}, midiDragRevision))
        {
            const auto row = std::find(rowIds.begin(), rowIds.end(), primary->track);
            if (row != rowIds.end()) selectMidiMany(selectedMidiClips, static_cast<int>(row - rowIds.begin()));
            if (onEdited) onEdited();
        }
        repaint();
        return;
    }
    if (auto gesture = std::exchange(pluginPointDrag, std::nullopt))
    {
        if (session.setPluginEnvelope(gesture->key, std::move(gesture->curve), gesture->revision) && onEdited)
            onEdited();
        repaint();
        return;
    }
    if (automationDrag)
    {
        const auto pointEdit = std::exchange(automationDrag, std::nullopt);
        if (pointEdit->edited && onEdited) onEdited();
        repaint();
        return;
    }
    if (const auto press = std::exchange(pressedClipSettings, std::nullopt))
    {
        const auto project = session.arrangement();
        const auto hit = audioSettingsAt(project.clips, event.getPosition());
        updateClipSettingsHover(hit);
        repaint();
        if (event.mouseWasClicked() && project.revision == press->revision && hit == press->clip && onClipOverrides)
        {
            if (selectedClips.size() != 1 || selected != hit)
                select(hit, project.clips[static_cast<size_t>(hit)].track);
            onClipOverrides(event.getScreenPosition());
        }
        return;
    }
    if (!std::holds_alternative<std::monostate>(pressedMute))
    {
        const auto pressed = std::exchange(pressedMute, {});
        const auto project = session.arrangement();
        const auto point = event.getPosition();
        const auto track = trackAt(point.y);
        const auto* midi = isMidiRow(track) ? midiMuteAt(project, track, point) : nullptr;
        const auto hit = midi ? MuteTarget{midi->id} : audioMuteAt(project.clips, point);
        updateMuteHover(hit);
        if (event.mouseWasClicked() && project.revision == pressedMuteRevision && hit == pressed)
        {
            if (midi)
                toggleMidiMute(*midi);
            else
                toggleClipMute(std::get<int>(hit));
        }
        repaint();
        return;
    }
    if (drag == Drag::none)
        return;
    if (drag == Drag::move)
    {
        mouseDrag(event);
        original = {};
        drag = Drag::none;
        completeClipDrop(event);
        return;
    }
    if (trimPreview)
    {
        const auto edited = session.rippleTrim(selected, *trimPreview, ripple, moveRevision);
        dragChanged |= edited;
        if (edited && audioCutCrossing)
        {
            const auto clips = session.snapshot();
            const auto& clip = clips[static_cast<size_t>(selected)];
            flashAudioCutCrossing(drag == Drag::left ? clip.start : clip.end());
        }
        else
            audioCutCrossing.reset();
    }
    trimPreview.reset();
    if (onEdited && dragChanged)
        onEdited();
    original = {};
    drag = Drag::none;
    if (onLayoutChange)
        onLayoutChange();
}
}
