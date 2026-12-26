#include "Timeline.h"
#include "../AudioTrim.h"
#include "../AudioZeroCrossing.h"
#include "../ClipEnvelope.h"
#include "../CrossfadeTools.h"
#include "../EditLockChecks.h"
#include "../../Shared/Ui/UiLanguage.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio::app
{
juce::String Timeline::audioPath(const Clip& clip) const
{
    if (const auto stored = projectAudioFiles.find(clip.source->id); stored != projectAudioFiles.end())
        return stored->second.getFullPathName();
    return clip.source->externalFile.getFullPathName();
}

double Timeline::snapTime(double time) const { return snapDivision ? tempo.map().snap(time, *snapDivision) : time; }

void Timeline::flashAudioCutCrossing(double time)
{
    audioCutCrossing = time;
    const auto revision = audioCutGuideRevision = session.revision();
    repaint();
    juce::Timer::callAfterDelay(1800, [safe = juce::Component::SafePointer<Timeline>(this), revision] {
        if (safe && safe->audioCutGuideRevision == revision)
        {
            safe->audioCutCrossing.reset();
            safe->repaint();
        }
    });
}

double Timeline::snapClipMove(double from, double to) const
{
    if (!relativeClipSnap || !snapDivision) return snapTime(to);
    const auto timing = tempo.map();
    const auto offset = timing.quarterAtTime(from) - timing.quarterAtTime(snapTime(from));
    const auto adjusted = timing.timeAtQuarter(timing.quarterAtTime(to) - offset);
    return timing.timeAtQuarter(timing.quarterAtTime(snapTime(adjusted)) + offset);
}

int Timeline::xAt(double time) const { return juce::roundToInt(time * pixelsPerSecond); }

double Timeline::timeAt(int x) const { return x / pixelsPerSecond; }

std::optional<int> Timeline::findAlignment(const Arrangement& project, double start, double end,
                                           std::optional<juce::Uuid> movingMidi) const
{
    const std::array edges {xAt(start), xAt(end)};
    auto distance = 4;
    std::optional<int> result;
    const auto consider = [&](double time) {
        const auto candidate = xAt(time);
        for (const auto edge : edges)
            if (const auto gap = std::abs(candidate - edge); gap < distance)
            {
                result = candidate;
                distance = gap;
            }
    };
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& other = project.clips[static_cast<size_t>(i)];
        if ((!movingMidi && selectedClips.contains(i)) || clipBounds(other).isEmpty()) continue;
        consider(other.start);
        consider(other.end());
    }
    const auto timing = project.timing();
    for (const auto& other : project.midiClips)
        if (!movingMidi || other.id != *movingMidi)
        {
            consider(timing.timeAtQuarter(other.beat));
            consider(timing.timeAtQuarter(other.end()));
        }
    return result;
}

void Timeline::completeClipDrop(const juce::MouseEvent& event)
{
    if (movePreview.empty())
        return;
    const auto project = session.arrangement();
    if (project.revision != moveRevision)
    {
        movePreview.clear();
        repaint();
        return;
    }
    const auto underPointer = clipAt(project.clips, event.getPosition());
    const auto findOverlap = [&](int preferred) -> std::optional<std::pair<int, double>> {
        for (const auto& [index, moved] : movePreview)
            for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
            {
                if (selectedClips.contains(i) || (preferred >= 0 && i != preferred))
                    continue;
                const auto& other = project.clips[static_cast<size_t>(i)];
                if (moved.track == other.track && moved.lane == other.lane &&
                    moved.start < other.end() - 1.0e-6 && other.start < moved.end() - 1.0e-6)
                    return std::pair{i, moved.start};
            }
        return {};
    };
    auto overlap = underPointer >= 0 ? findOverlap(underPointer) : std::nullopt;
    if (!overlap)
        overlap = findOverlap(-1);
    if (!overlap)
    {
        applyClipDrop(ClipDropAction::keepOverlap);
        return;
    }
    const auto [target, movedStart] = *overlap;
    const auto& existing = project.clips[static_cast<size_t>(target)];
    auto groupStart = movedStart;
    for (const auto& [index, clip] : movePreview)
        if (clip.track == existing.track && clip.lane == existing.lane)
            groupStart = std::min(groupStart, clip.start);
    const auto afterAdjustment = existing.end() - groupStart;
    const auto replacementAdjustment = existing.start - movedStart;
    UiMenu menu;
    menu.addItem(static_cast<int>(ClipDropAction::push), "Push existing clip");
    menu.addItem(static_cast<int>(ClipDropAction::insertAfter), "Insert after");
    menu.addItem(static_cast<int>(ClipDropAction::replace), "Replace");
    menu.addSeparator();
    const auto& moved = movePreview.front().second;
    const auto fading = autoCrossfade && movePreview.size() == 1 &&
        crossfadeOverlap(moved.start < existing.start ? moved : existing, moved.start < existing.start ? existing : moved) > 0;
    menu.addItem(static_cast<int>(ClipDropAction::keepOverlap), fading ? "Crossfade overlap" : "Keep overlap");
    const auto position = event.getScreenPosition();
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({position.x, position.y, 1, 1}),
        [safe = juce::Component::SafePointer<Timeline>(this), gesture = moveGesture, target,
         afterAdjustment, replacementAdjustment](int result) {
            auto* view = safe.getComponent();
            if (!view || view->moveGesture != gesture)
                return;
            if (result == 0)
            {
                view->movePreview.clear();
                view->repaint();
                return;
            }
            const auto action = static_cast<ClipDropAction>(result);
            const auto adjustment = action == ClipDropAction::insertAfter ? afterAdjustment :
                                    action == ClipDropAction::replace ? replacementAdjustment : 0.0;
            view->applyClipDrop(action, target, adjustment);
        });
}

void Timeline::applyClipDrop(ClipDropAction action, int target, double adjustment)
{
    auto edits = std::exchange(movePreview, {});
    repaint();
    if (!session.applyClipDrop(edits, action, target, adjustment, moveRevision, autoCrossfade))
    {
        if (onDropRejected) onDropRejected();
        return;
    }
    std::vector<int> indices;
    int primary = -1, track = -1;
    for (const auto& [index, clip] : edits)
    {
        const auto result = action == ClipDropAction::replace && index > target ? index - 1 : index;
        if (index == selected)
        {
            primary = result;
            track = clip.track;
        }
        else
            indices.push_back(result);
    }
    if (primary >= 0)
        indices.push_back(primary);
    if (onClipsMoved) onClipsMoved();
    selectMany(indices, track);
    if (onEdited) onEdited();
    if (onLayoutChange) onLayoutChange();
}

void Timeline::beginMixedDrag(const Arrangement& project, double anchor)
{
    moveOriginals.clear();
    for (const auto index : selectedClips)
    {
        const auto& clip = project.clips[static_cast<size_t>(index)];
        if (project.tracks[static_cast<size_t>(clip.track)].frozen || studio::lockedClip(project, clip)) return;
        moveOriginals.emplace_back(index, clip);
    }
    for (const auto& clip : project.midiClips)
        if (isMidiClipSelected(clip.id))
        {
            if (studio::lockedClip(project, clip)) return;
            midiDragOriginals.push_back(clip);
        }
    mixedDragAnchor = anchor;
    moveRevision = project.revision;
}

void Timeline::updateMixedDrag(double offset)
{
    const auto project = session.arrangement();
    if (project.revision != moveRevision || session.hasRecording())
    {
        movePreview.clear();
        midiPreview.clear();
        repaint();
        return;
    }
    const auto anchor = *mixedDragAnchor;
    const auto timing = project.timing();
    const auto lastQuarter = timing.quarterAtTime(Session::maxTime);
    double lower = -Session::maxTime, upper = Session::maxTime;
    for (const auto& [index, clip] : moveOriginals)
    {
        juce::ignoreUnused(index);
        lower = std::max(lower, -clip.start);
        upper = std::min(upper, Session::maxTime - clip.end());
    }
    for (const auto& clip : midiDragOriginals)
    {
        const auto start = timing.timeAtQuarter(clip.beat);
        lower = std::max(lower, -start);
        upper = std::min(upper, timing.timeAtQuarter(lastQuarter - clip.length) - start);
    }
    if (lower > upper) return;
    const auto delta = std::clamp(offset == 0 ? 0.0 : snapClipMove(anchor, anchor + offset) - anchor, lower, upper);
    if (delta == 0)
    {
        movePreview.clear();
        midiPreview.clear();
        repaint();
        return;
    }
    movePreview = moveOriginals;
    midiPreview = midiDragOriginals;
    for (auto& [index, clip] : movePreview)
    {
        juce::ignoreUnused(index);
        clip.start = std::clamp(clip.start + delta, 0.0, Session::maxTime - clip.duration());
    }
    for (auto& clip : midiPreview)
        clip.beat = std::clamp(timing.quarterAtTime(std::max(0.0, timing.timeAtQuarter(clip.beat) + delta)),
                              0.0, std::max(0.0, lastQuarter - clip.length));
    repaint();
}

juce::Point<float> Timeline::gainPosition(const Clip& clip, juce::Rectangle<int> bounds, AutomationPoint point) const
{
    const auto y = bounds.reduced(0, 4).toFloat();
    return {static_cast<float>(xAt(clip.start + point.time)), y.getBottom() - std::sqrt(point.value) * 0.5f * y.getHeight()};
}

std::optional<size_t> Timeline::gainPointAt(const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> at) const
{
    for (size_t index = 0; index < clip.gainEnvelope.size(); ++index)
    {
        const auto& point = clip.gainEnvelope[index];
        if (point.time <= clip.duration() && gainPosition(clip, bounds, point).getDistanceFrom(at.toFloat()) <= 6.0f) return index;
    }
    return {};
}

void Timeline::beginGainGesture(Clip clip, int index, uint64_t revision, juce::Rectangle<int> bounds, juce::Point<int> position)
{
    if (bounds.getHeight() < 12 || bounds.getWidth() < 8) return;
    auto point = gainPointAt(clip, bounds, position);
    auto& points = clip.gainEnvelope;
    if (!point)
    {
        if (points.size() >= Clip::maxGainPoints) return;
        const auto time = std::clamp(timeAt(position.x) - clip.start, 0.0, clip.duration());
        if (points.empty()) points = {{0, 1}, {clip.duration(), 1}};
        const auto target = std::lower_bound(points.begin(), points.end(), time,
            [](const auto& item, double at) { return item.time < at; });
        point = static_cast<size_t>(target - points.begin());
        if (target == points.end() || target->time != time) points.insert(target, {time, studio::clipGainAt(points, time)});
    }
    gainGesture = GainGesture {index, revision, std::move(clip), *point, bounds};
    updateGainGesture(position);
}

void Timeline::updateGainGesture(juce::Point<int> position)
{
    const auto& gesture = *gainGesture;
    auto edited = gesture.clip;
    const auto index = gesture.point;
    auto& points = edited.gainEnvelope;
    const auto margin = 1.0 / edited.source->rate;
    const auto first = index == 0 ? 0.0 : points[index - 1].time + margin;
    const auto last = index + 1 == points.size() ? edited.duration() : std::min(edited.duration(), points[index + 1].time - margin);
    if (first <= last) points[index].time = std::clamp(timeAt(position.x) - edited.start, first, last);
    const auto area = gesture.bounds.reduced(0, 4).toFloat();
    const auto value = 2.0f * std::clamp((area.getBottom() - position.y) / area.getHeight(), 0.0f, 1.0f);
    points[index].value = value * value;
    trimPreview = std::move(edited);
    repaint();
}

double Timeline::snappedTime(int x) const
{
    const auto time = timeAt(x);
    return std::clamp(snapTime(time), 0.0, Session::maxTime);
}

void Timeline::beginTrimGesture(const Arrangement& project, int index, juce::Rectangle<int> bounds, int x)
{
    const auto& clip = project.clips[static_cast<size_t>(index)];
    const auto onRight = x >= bounds.getCentreX();
    const auto handle = std::min(12, bounds.getWidth() / 3);
    const auto atEdge = x < bounds.getX() + handle || x >= bounds.getRight() - handle;
    if (!atEdge && trimTool != AudioTrimTool::slip && trimTool != AudioTrimTool::crossfade)
    {
        if (onTrimMessage)
            onTrimMessage(trimTool == AudioTrimTool::roll ? "Drag a shared clip edge to roll the cut."
                                                           : "Drag a clip edge to stretch it.");
        return;
    }
    TrimGesture gesture {index, project.revision, clip, onRight, {}, {}};
    if (trimTool == AudioTrimTool::roll || trimTool == AudioTrimTool::crossfade)
    {
        for (size_t i = 0; i < project.clips.size(); ++i)
        {
            const auto& candidate = project.clips[i];
            if (static_cast<int>(i) == index || candidate.track != clip.track || candidate.lane != clip.lane)
                continue;
            if (trimTool == AudioTrimTool::crossfade)
            {
                const auto first = clip.start < candidate.start;
                const auto& left = first ? clip : candidate;
                const auto& right = first ? candidate : clip;
                if (timeAt(x) < right.start || timeAt(x) >= left.end() || !hasCrossfade(left, right)) continue;
                gesture.rightEdge = first;
            }
            else
            {
                const auto difference = onRight ? candidate.start - clip.end() : clip.start - candidate.end();
                if (std::abs(difference) > 1.0e-7) continue;
            }
            if (gesture.neighbor)
            {
                gesture.neighbor.reset();
                break;
            }
            gesture.neighbor = std::pair{static_cast<int>(i), candidate};
        }
        if (!gesture.neighbor)
        {
            if (onTrimMessage)
                onTrimMessage(trimTool == AudioTrimTool::roll ? "Roll trim needs one adjacent clip on the same lane."
                                                             : "Drag within a crossfade to move it.");
            return;
        }
    }
    moveRevision = project.revision;
    trimGesture = std::move(gesture);
}

void Timeline::updateTrimGesture(double delta)
{
    auto& gesture = *trimGesture;
    movePreview.clear();
    gesture.stretched = {};
    audioCutCrossing.reset();
    if (delta == 0 || session.revision() != gesture.revision || session.hasRecording())
    {
        repaint();
        return;
    }
    const auto& clip = gesture.original;
    const auto edge = gesture.rightEdge ? clip.end() : clip.start;
    if (trimTool == AudioTrimTool::slip)
    {
        auto slipped = slipAudio(clip, -delta);
        if (slipped != clip) movePreview.emplace_back(gesture.index, std::move(slipped));
    }
    else if ((trimTool == AudioTrimTool::roll || trimTool == AudioTrimTool::crossfade) && gesture.neighbor)
    {
        const auto& [otherIndex, other] = *gesture.neighbor;
        const auto& left = gesture.rightEdge ? clip : other;
        const auto& right = gesture.rightEdge ? other : clip;
        const auto timing = tempo.map();
        const auto target = snapTime(edge + delta);
        if (trimTool == AudioTrimTool::roll && snapAudioCuts())
            if (const auto bounds = rollAudioBounds(left, right))
            {
                const auto boundary = std::clamp(target, bounds->start, bounds->end);
                if (boundary != edge)
                    audioCutCrossing = nearestClipZeroCrossing(clip, boundary, *bounds, timing);
            }
        auto pair = trimTool == AudioTrimTool::roll ? rollAudio(left, right, audioCutCrossing.value_or(target), timing) :
            slideCrossfade(left, right, snapClipMove(right.start, right.start + delta) - right.start, timing);
        if (pair)
        {
            movePreview = {{gesture.rightEdge ? gesture.index : otherIndex, std::move(pair->first)},
                           {gesture.rightEdge ? otherIndex : gesture.index, std::move(pair->second)}};
            std::sort(movePreview.begin(), movePreview.end(), [](const auto& first, const auto& second) {
                return first.first < second.first;
            });
        }
    }
    else if (trimTool == AudioTrimTool::stretch)
    {
        const auto minimum = std::min(0.02, clip.duration());
        const auto target = snapTime(edge + delta);
        const auto start = gesture.rightEdge ? clip.start : std::clamp(target, 0.0, clip.end() - minimum);
        const auto end = gesture.rightEdge ? std::clamp(target, clip.start + minimum, Session::maxTime) : clip.end();
        if (start != clip.start || end != clip.end()) gesture.stretched = {start, end};
    }
    repaint();
}
}
