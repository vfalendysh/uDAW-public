#include "Session.h"
#include "ClipGrouping.h"
#include "EditLockChecks.h"
#include "Mixer.h"

namespace
{
constexpr double sectionEpsilon = 1.0e-8;

bool crosses(double start, double end, TimeRange range)
{
    return start < range.end - sectionEpsilon && end > range.start + sectionEpsilon;
}

std::optional<double> constantRate(TempoMap source, TempoMap target, double start, double finish, double shift)
{
    const auto initialRatio = target.bpmAtTime(start + shift) / source.bpmAtTime(start);
    while (start < finish)
    {
        const auto ratio = target.bpmAtTime(start + shift) / source.bpmAtTime(start);
        if (std::abs(ratio - initialRatio) > sectionEpsilon || target.atTime(start + shift).slope != source.atTime(start).slope)
            return {};
        start = std::min(source.nextChange(start), target.nextChange(start + shift) - shift);
    }
    return initialRatio;
}

double shiftedQuarter(TempoMap timing, double quarter, double shift)
{
    return timing.quarterAtTime(timing.timeAtQuarter(quarter) + shift);
}

std::optional<MidiClip> placeMidi(const MidiClip& clip, double begin, double end, TempoMap source, TempoMap target,
                                 double shift, bool retainId)
{
    const auto ratio = constantRate(source, target, source.timeAtQuarter(begin), source.timeAtQuarter(end), shift);
    auto segment = sliceMidiClip(clip, begin, end, begin, retainId, !ratio);
    if (!segment)
        return {};
    const auto shifted = [&](double beat) { return target.quarterAtTime(source.timeAtQuarter(beat) + shift); };
    const auto destination = shifted(begin);
    segment->beat = destination;
    segment->length = ratio ? (end - begin) * *ratio : shifted(end) - destination;
    if (segment->length <= 0)
        return {};
    if (ratio == 1.0)
        return segment;
    segment->drummer.reset();
    segment->steps.reset();
    segment->band.reset();
    segment->patternLink = juce::Uuid::null();

    const auto remap = [&](double offset) {
        return ratio ? offset * *ratio : shifted(begin + offset) - destination;
    };
    auto pattern = std::make_shared<MidiPattern>(*segment->pattern);
    pattern->beats = remap(pattern->beats);
    for (auto& note : pattern->notes)
    {
        const auto start = remap(note.beat);
        note.length = ratio ? note.length * *ratio : remap(note.beat + note.length) - start;
        note.beat = start;
    }
    for (auto& control : pattern->controls)
        control.beat = remap(control.beat);
    if (!pattern->valid())
        return {};
    segment->pattern = std::move(pattern);
    return segment;
}

std::optional<MidiClip> placeMidi(const MidiClip& clip, double begin, double end, TempoMap timing,
                                 double shift, bool retainId)
{
    if (shift == 0) return sliceMidiClip(clip, begin, end, begin, retainId);
    return placeMidi(clip, begin, end, timing, timing, shift, retainId);
}

std::optional<std::vector<ChordEvent>> placeChords(const Arrangement& project, TimeRange from, TimeRange to,
                                                  double shift, bool move)
{
    const auto timing = project.timing();
    auto result = project.chords;
    const auto lookup = [&](double beat) {
        const auto end = std::upper_bound(project.chords.begin(), project.chords.end(), beat + sectionEpsilon,
            [](double position, const ChordEvent& chord) { return position < chord.beat; });
        return end == project.chords.begin() ? ChordEvent{beat, 0, ChordEvent::noChord} : *std::prev(end);
    };
    const auto inRange = [](const ChordEvent& chord, TimeRange range) {
        return chord.beat >= range.start - sectionEpsilon && chord.beat < range.end - sectionEpsilon;
    };
    std::vector<ChordEvent> moved;
    auto first = lookup(from.start);
    first.beat = from.start;
    if (first.quality != ChordEvent::noChord)
        moved.push_back(first);
    for (const auto& chord : project.chords)
        if (inRange(chord, from))
            moved.push_back(chord);
    if (moved.empty())
        return result;
    if (std::any_of(project.chords.begin(), project.chords.end(), [&](const auto& chord) { return inRange(chord, to); }))
        return {};
    const auto set = [&](ChordEvent chord, double beat) {
        if (timing.timeAtQuarter(beat) >= Session::maxTime)
            return;
        chord.beat = beat;
        const auto position = std::lower_bound(result.begin(), result.end(), beat,
            [](const ChordEvent& event, double time) { return event.beat < time - sectionEpsilon; });
        if (position != result.end() && std::abs(position->beat - beat) < sectionEpsilon)
            *position = chord;
        else
            result.insert(position, chord);
    };
    if (move)
    {
        std::erase_if(result, [&](const ChordEvent& chord) { return inRange(chord, from); });
        set({from.start, 0, ChordEvent::noChord}, from.start);
        set(lookup(from.end), from.end);
    }
    if (moved.front().beat > from.start + sectionEpsilon)
        set(first, to.start);
    for (const auto& chord : moved)
        set(chord, shiftedQuarter(timing, chord.beat, shift));
    if (!move || std::abs(to.end - from.start) > sectionEpsilon)
        set(lookup(to.end), to.end);
    if (result.size() > 1024)
        return {};
    return result;
}

bool visitTimeEnvelopes(Track& track, const auto& edit)
{
    for (size_t lane = 0; lane < track.automation.size(); ++lane)
        if (!edit(track.automation[lane], track.automationLanes[lane].shape, size_t{1024})) return false;
    const auto automation = [&](PluginSlot& slot) {
        return std::all_of(slot.automation.begin(), slot.automation.end(), [&](auto& lane) {
            return edit(lane.points, lane.shape, PluginAutomation::maxPoints);
        });
    };
    return (!track.instrument || automation(*track.instrument)) &&
        std::all_of(track.plugins.begin(), track.plugins.end(), automation);
}

bool openAutomationGap(Envelope&, AutomationShape, TimeRange, size_t);
bool placeSectionEnvelopes(Track&, TimeRange, double, bool);

}

juce::String Session::placeSection(int markerIndex, double at, bool move)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(markerIndex, static_cast<int>(state.markers.size())))
        return "Select a song section and stop recording before arranging it.";
    const auto marker = state.markers[static_cast<size_t>(markerIndex)];
    if (!marker.end)
        return "A song section needs a named range.";
    const TimeRange original {marker.time, *marker.end};
    const TimeRange destination {at, at + original.length()};
    if (!std::isfinite(at) || at < 0 || destination.end > maxTime ||
        crosses(original.start, original.end, destination))
        return "Choose a destination outside the current section and within the timeline.";
    if (!move && state.markers.size() >= 256)
        return "The project has reached its section and marker limit.";
    for (size_t index = 0; index < state.markers.size(); ++index)
        if (static_cast<int>(index) != markerIndex)
        {
            const auto& other = state.markers[index];
            if (other.end && crosses(other.time, *other.end, destination))
                return "Choose a destination clear of other song sections.";
        }

    const auto timing = state.timing();
    const TimeRange midiOriginal {timing.quarterAtTime(original.start), timing.quarterAtTime(original.end)};
    const TimeRange midiDestination {timing.quarterAtTime(destination.start), timing.quarterAtTime(destination.end)};
    const auto shift = destination.start - original.start;
    if (std::any_of(state.clips.begin(), state.clips.end(), [&](const Clip& clip) {
            return crosses(clip.start, clip.end(), destination);
        }) || std::any_of(state.midiClips.begin(), state.midiClips.end(), [&](const MidiClip& clip) {
            return crosses(clip.beat, clip.end(), midiDestination);
        }))
        return "Choose an empty destination for the song section.";

    std::map<juce::Uuid, juce::Uuid> copiedGroups;
    std::vector<Clip> audio;
    for (const auto& clip : state.clips)
    {
        if (!crosses(clip.start, clip.end(), original))
        {
            audio.push_back(clip);
            continue;
        }
        if (state.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze the tracks in this section before moving or duplicating it.";
        if ((move && studio::lockedClip(state, clip)) || state.tracks[static_cast<size_t>(clip.track)].editLock != EditLock::none)
            return studio::unlockPositionMessage;
        if (!move)
            audio.push_back(clip);
        else
        {
            if (clip.start < original.start - sectionEpsilon) audio.push_back(clip.section(clip.start, original.start, timing));
            if (clip.end() > original.end + sectionEpsilon) audio.push_back(clip.section(original.end, clip.end(), timing));
        }
        auto segment = clip.section(std::max(clip.start, original.start), std::min(clip.end(), original.end), timing);
        segment.start += at - original.start;
        if (!move)
        {
            studio::assignCopiedClipGroup(segment, copiedGroups);
            segment.editLock = EditLock::none;
        }
        audio.push_back(std::move(segment));
    }

    std::vector<MidiClip> midi;
    const auto add = [&](const MidiClip& clip, double begin, double end, double offset, bool retainId) {
        auto part = placeMidi(clip, begin, end, timing, offset, retainId);
        if (!part)
            return false;
        if (!move)
        {
            studio::assignCopiedClipGroup(*part, copiedGroups);
            part->editLock = EditLock::none;
            part->patternLink = juce::Uuid::null();
            if (studio::lockedClip(state, *part)) return false;
        }
        midi.push_back(std::move(*part));
        return true;
    };
    for (const auto& clip : state.midiClips)
    {
        if (!crosses(clip.beat, clip.end(), midiOriginal))
        {
            midi.push_back(clip);
            continue;
        }
        if (!move)
            midi.push_back(clip);
        else
        {
            if (studio::lockedClip(state, clip)) return studio::unlockPositionMessage;
            if (clip.beat < midiOriginal.start - sectionEpsilon && !add(clip, clip.beat, midiOriginal.start, 0, false))
                return "A MIDI clip could not be split at the section boundary.";
            if (clip.end() > midiOriginal.end + sectionEpsilon && !add(clip, midiOriginal.end, clip.end(), 0, false))
                return "A MIDI clip could not be split at the section boundary.";
        }
        const auto begin = std::max(clip.beat, midiOriginal.start);
        if (!add(clip, begin, std::min(clip.end(), midiOriginal.end), shift, move))
            return "A MIDI clip could not be placed in the song section.";
    }
    if (midi.size() > 4096)
        return "The song section would exceed the MIDI clip limit.";
    auto chords = placeChords(state, midiOriginal, midiDestination, shift, move);
    if (!chords)
        return "Choose a destination without chord changes and within the chord track limit.";

    auto tracks = state.tracks;
    auto master = state.master;
    const auto place = [&](Track& track) { return placeSectionEnvelopes(track, original, at, move); };
    if (!place(master) || !std::all_of(tracks.begin(), tracks.end(), place))
        return "Reordering sections would exceed the automation point limit.";
    checkpoint();
    state.tracks = std::move(tracks);
    state.master = std::move(master);
    state.clips = std::move(audio);
    state.midiClips = std::move(midi);
    state.chords = std::move(*chords);
    const TimelineMarker placed {move ? marker.name : marker.name.substring(0, 91) + " Copy", at, destination.end};
    if (move)
        state.markers[static_cast<size_t>(markerIndex)] = placed;
    else
        state.markers.push_back(placed);
    state.range = destination;
    mixer->reset();
    resetPlugins();
    return {};
}

namespace
{
bool validTimeRange(TimeRange range)
{
    return range.start >= 0 && range.end <= Session::maxTime && range.length() >= sectionEpsilon;
}

juce::String openGap(Arrangement& project, TimeRange gap)
{
    constexpr auto maxTime = Session::maxTime;
    static constexpr auto timelineLimit = "The gap would move material beyond the timeline.";
    const auto timing = project.timing();
    const auto cut = timing.quarterAtTime(gap.start);
    const auto gapEnd = timing.quarterAtTime(gap.end);
    const auto lastBeat = timing.quarterAtTime(maxTime);
    const auto shift = gap.length();

    std::vector<Clip> audio;
    audio.reserve(project.clips.size());
    for (const auto& clip : project.clips)
    {
        if (clip.end() <= gap.start)
        {
            audio.push_back(clip);
            continue;
        }
        if (project.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze affected tracks before inserting a gap.";
        if (studio::lockedClip(project, clip)) return studio::unlockPositionMessage;
        if (clip.end() + shift > maxTime)
            return timelineLimit;
        if (clip.start < gap.start)
            audio.push_back(clip.section(clip.start, gap.start, timing));
        auto part = clip.start < gap.start ? clip.section(gap.start, clip.end(), timing) : clip;
        part.start = gap.end + (part.start - gap.start);
        audio.push_back(std::move(part));
    }

    std::vector<MidiClip> midi;
    midi.reserve(project.midiClips.size());
    for (const auto& clip : project.midiClips)
    {
        if (clip.end() <= cut + sectionEpsilon)
        {
            midi.push_back(clip);
            continue;
        }
        if (timing.timeAtQuarter(clip.end()) + shift > maxTime)
            return timelineLimit;
        if (studio::lockedClip(project, clip)) return studio::unlockPositionMessage;
        const auto split = clip.beat < cut - sectionEpsilon;
        if (split)
        {
            auto left = placeMidi(clip, clip.beat, cut, timing, 0, true);
            if (!left)
                return "A MIDI clip could not be split at the gap boundary.";
            midi.push_back(std::move(*left));
        }
        auto right = placeMidi(clip, split ? cut : clip.beat, clip.end(), timing, shift, !split);
        if (!right || right->end() > lastBeat)
            return "A MIDI clip could not be shifted by the gap.";
        midi.push_back(std::move(*right));
    }
    if (midi.size() > 4096)
        return "The gap would exceed the MIDI clip limit.";

    for (auto& marker : project.markers)
    {
        if (marker.time >= gap.start)
            marker.time = gap.end + (marker.time - gap.start);
        if (marker.end && *marker.end > gap.start)
            *marker.end = gap.end + (*marker.end - gap.start);
        if (marker.time > maxTime || (marker.end && *marker.end > maxTime))
            return timelineLimit;
    }

    auto& chords = project.chords;
    const auto first = std::lower_bound(chords.begin(), chords.end(), cut,
        [](const ChordEvent& chord, double beat) { return chord.beat < beat; });
    const auto previous = first != chords.begin() ? *std::prev(first) : ChordEvent {cut, 0, ChordEvent::noChord};
    const auto restoreChord = first == chords.end() || first->beat > cut;
    for (auto chord = first; chord != chords.end(); ++chord)
    {
        chord->beat = chord->beat == cut ? gapEnd : shiftedQuarter(timing, chord->beat, shift);
        if (chord->beat >= lastBeat)
            return timelineLimit;
    }
    if (previous.quality != ChordEvent::noChord)
    {
        const auto boundary = chords.insert(first, {cut, 0, ChordEvent::noChord});
        if (restoreChord && gapEnd < lastBeat)
            chords.insert(std::next(boundary), {gapEnd, previous.root, previous.quality});
    }
    if (chords.size() > 1024)
        return "The gap would exceed the chord track limit.";

    const auto open = [&](Track& track) {
        return visitTimeEnvelopes(track, [&](auto& points, auto shape, size_t limit) {
            return openAutomationGap(points, shape, gap, limit);
        });
    };
    if (!open(project.master) || !std::all_of(project.tracks.begin(), project.tracks.end(), open))
        return "The gap would exceed the automation point or timeline limit.";
    project.clips = std::move(audio);
    project.midiClips = std::move(midi);
    project.range = gap;
    return {};
}

float envelopeValue(const Envelope& points, AutomationShape shape, double time)
{
    const auto after = std::upper_bound(points.begin(), points.end(), time,
        [](double at, const AutomationPoint& point) { return at < point.time; });
    if (after == points.begin()) return after->value;
    const auto& before = *std::prev(after);
    if (after == points.end() || shape == AutomationShape::stepped) return before.value;
    const auto ratio = static_cast<float>((time - before.time) / (after->time - before.time));
    return juce::jmap(automationFraction(ratio, shape), before.value, after->value);
}

void setEnvelopePoint(Envelope& points, AutomationPoint point)
{
    const auto at = std::lower_bound(points.begin(), points.end(), point.time,
        [](const AutomationPoint& item, double time) { return item.time < time; });
    if (at != points.end() && at->time == point.time) *at = point;
    else points.insert(at, point);
}

// Keep discontinuities within a fraction of one sample. Separate boundary points
// also survive the native project's decimal time serialization.
double beforeBoundary(double time, double lower = 0)
{
    return time - std::min(1.0e-7, (time - lower) * 0.5);
}

// A smooth segment eases at both ends. Moving an endpoint to a cut would
// restart that easing, so interpolate the original curve with extra points.
void approximateSmooth(Envelope& to, const Envelope& from, AutomationShape sourceShape,
                       AutomationShape targetShape, double first, double last, double offset)
{
    if (last - first <= 1.0e-7 || (sourceShape != AutomationShape::smooth && targetShape != AutomationShape::smooth))
        return;
    const auto start = envelopeValue(from, sourceShape, first);
    const auto end = envelopeValue(from, sourceShape, last);
    const auto tolerance = std::max(1.0e-5f, 0.003f * std::abs(end - start));
    const auto approximate = [&](auto& self, double left, float a, double right, float b, int depth) -> void {
        if (depth == 7 || right - left <= 2.0e-7) return;
        for (const auto probe : {0.25f, 0.5f, 0.75f})
        {
            const auto actual = envelopeValue(from, sourceShape, left + (right - left) * probe);
            if (std::abs(actual - juce::jmap(automationFraction(probe, targetShape), a, b)) <= tolerance)
                continue;
            const auto middle = left + (right - left) * 0.5;
            const auto value = envelopeValue(from, sourceShape, middle);
            setEnvelopePoint(to, {middle + offset, value});
            self(self, left, a, middle, value, depth + 1);
            self(self, middle, value, right, b, depth + 1);
            return;
        }
    };
    approximate(approximate, first, start, last, end, 0);
}

void preserveSmoothBefore(Envelope& to, const Envelope& from, AutomationShape shape, double cut)
{
    if (shape != AutomationShape::smooth || from.empty() || cut >= from.back().time) return;
    const auto at = std::lower_bound(from.begin(), from.end(), cut,
        [](const AutomationPoint& point, double time) { return point.time < time; });
    if (at != from.begin())
        approximateSmooth(to, from, shape, shape, std::prev(at)->time, cut, 0);
}

void preserveSmoothAfter(Envelope& to, const Envelope& from, AutomationShape shape, double cut, double offset)
{
    if (shape != AutomationShape::smooth || from.empty() || cut < from.front().time) return;
    const auto at = std::upper_bound(from.begin(), from.end(), cut,
        [](double time, const AutomationPoint& point) { return time < point.time; });
    if (at != from.end())
        approximateSmooth(to, from, shape, shape, cut, at->time, offset);
}

bool openAutomationGap(Envelope& points, AutomationShape shape, TimeRange gap, size_t limit)
{
    const auto right = std::lower_bound(points.begin(), points.end(), gap.start,
        [](const AutomationPoint& point, double time) { return point.time < time; });
    if (right == points.end()) return true;
    if (points.back().time + gap.length() > Session::maxTime) return false;
    const auto original = shape == AutomationShape::smooth ? points : Envelope{};
    const auto hasLeft = right != points.begin();
    const auto split = right->time > gap.start;
    const auto anchor = !split && shape == AutomationShape::stepped ? beforeBoundary(gap.start) : gap.start;
    const auto value = envelopeValue(points, shape, anchor);
    for (auto point = right; point != points.end(); ++point)
        point->time = gap.end + (point->time - gap.start);
    if (hasLeft)
    {
        setEnvelopePoint(points, {gap.start, value});
        if (split) setEnvelopePoint(points, {gap.end, value});
        preserveSmoothBefore(points, original, shape, gap.start);
        preserveSmoothAfter(points, original, shape, gap.start, gap.length());
    }
    return points.size() <= limit;
}

bool pasteEnvelopeSpan(Envelope& to, AutomationShape targetShape, const Envelope& from,
                       AutomationShape shape, TimeRange range, double start, size_t limit)
{
    if (from.empty()) return true;
    const auto end = start + range.length();
    const auto left = beforeBoundary(start);
    const auto last = beforeBoundary(end, start);
    const auto previous = to.empty() ? from.front().value : envelopeValue(to, targetShape, left);
    const auto resume = to.empty() ? from.back().value : envelopeValue(to, targetShape, end);
    const auto original = targetShape == AutomationShape::smooth ? to : Envelope{};
    std::erase_if(to, [&](const auto& point) { return point.time >= start && point.time < end; });
    if (start > 0) setEnvelopePoint(to, {left, previous});
    setEnvelopePoint(to, {start, envelopeValue(from, shape, range.start)});
    const auto sourceLast = range.end - (end - last);
    auto segment = range.start;
    for (const auto& point : from)
        if (point.time > range.start && point.time <= sourceLast)
        {
            if (shape == AutomationShape::stepped && targetShape != AutomationShape::stepped)
            {
                const auto at = beforeBoundary(point.time, segment);
                setEnvelopePoint(to, {start + (at - range.start), envelopeValue(from, shape, at)});
            }
            else
                approximateSmooth(to, from, shape, targetShape, segment, point.time, start - range.start);
            setEnvelopePoint(to, {start + (point.time - range.start), point.value});
            if (to.size() > limit) return false;
            segment = point.time;
        }
    approximateSmooth(to, from, shape, targetShape, segment, sourceLast, start - range.start);
    setEnvelopePoint(to, {last, envelopeValue(from, shape, sourceLast)});
    setEnvelopePoint(to, {end, resume});
    preserveSmoothBefore(to, original, targetShape, left);
    preserveSmoothAfter(to, original, targetShape, end, 0);
    return to.size() <= limit;
}

bool placeSectionEnvelopes(Track& track, TimeRange range, double at, bool move)
{
    return visitTimeEnvelopes(track, [&](Envelope& points, auto shape, size_t limit) {
        if (points.empty()) return true;
        const auto original = points;
        if (move)
        {
            const auto hold = envelopeValue(original, shape, beforeBoundary(range.start));
            const auto resume = envelopeValue(original, shape, range.end);
            std::erase_if(points, [&](const auto& point) { return point.time >= range.start && point.time < range.end; });
            setEnvelopePoint(points, {range.start, hold});
            setEnvelopePoint(points, {beforeBoundary(range.end, range.start), hold});
            setEnvelopePoint(points, {range.end, resume});
            preserveSmoothBefore(points, original, shape, range.start);
            preserveSmoothAfter(points, original, shape, range.end, 0);
        }
        return pasteEnvelopeSpan(points, shape, original, shape, range, at, limit);
    });
}

bool closeAutomationGap(Track& track, TimeRange gap)
{
    return visitTimeEnvelopes(track, [&](auto& points, auto shape, size_t limit) {
        if (points.empty() || points.back().time < gap.start) return true;
        const auto left = beforeBoundary(gap.start);
        const auto original = shape == AutomationShape::smooth ? points : Envelope{};
        const auto prior = envelopeValue(points, shape, left);
        const auto value = envelopeValue(points, shape, gap.end);
        std::erase_if(points, [&](const auto& point) { return point.time >= gap.start && point.time < gap.end; });
        for (auto& point : points)
            if (point.time >= gap.end) point.time = gap.start + (point.time - gap.end);
        if (gap.start > 0) setEnvelopePoint(points, {left, prior});
        setEnvelopePoint(points, {gap.start, value});
        preserveSmoothBefore(points, original, shape, left);
        preserveSmoothAfter(points, original, shape, gap.end, -gap.length());
        return points.size() <= limit;
    });
}

ChordEvent chordAt(const std::vector<ChordEvent>& chords, double beat)
{
    const auto at = std::upper_bound(chords.begin(), chords.end(), beat + sectionEpsilon,
        [](double time, const ChordEvent& chord) { return time < chord.beat; });
    return at == chords.begin() ? ChordEvent {beat, 0, ChordEvent::noChord} : *std::prev(at);
}

void setChordAt(std::vector<ChordEvent>& chords, ChordEvent chord, double beat)
{
    chord.beat = beat;
    const auto at = std::lower_bound(chords.begin(), chords.end(), beat - sectionEpsilon,
        [](const ChordEvent& item, double time) { return item.beat < time; });
    if (at != chords.end() && std::abs(at->beat - beat) <= sectionEpsilon) *at = chord;
    else chords.insert(at, chord);
}

juce::String closeGap(Arrangement& project, TimeRange gap)
{
    const auto timing = project.timing();
    const auto begin = timing.quarterAtTime(gap.start), end = timing.quarterAtTime(gap.end);
    const auto shift = -gap.length();
    std::vector<Clip> audio;
    for (const auto& clip : project.clips)
    {
        if (clip.end() <= gap.start)
        {
            audio.push_back(clip);
            continue;
        }
        if (project.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze affected tracks before editing time.";
        if (studio::lockedClip(project, clip)) return studio::unlockPositionMessage;
        if (clip.start < gap.start) audio.push_back(clip.section(clip.start, gap.start, timing));
        if (clip.end() > gap.end)
        {
            auto right = clip.start < gap.end ? clip.section(gap.end, clip.end(), timing) : clip;
            right.start += shift;
            audio.push_back(std::move(right));
        }
    }
    std::vector<MidiClip> midi;
    for (const auto& clip : project.midiClips)
    {
        if (clip.end() <= begin + sectionEpsilon)
        {
            midi.push_back(clip);
            continue;
        }
        if (studio::lockedClip(project, clip)) return studio::unlockPositionMessage;
        const auto add = [&](double first, double last, double move, bool retainId) {
            if (last - first < MidiPattern::minimumLength) return true;
            auto part = placeMidi(clip, first, last, timing, move, retainId);
            if (!part) return false;
            midi.push_back(std::move(*part));
            return true;
        };
        if (!add(clip.beat, std::min(clip.end(), begin), 0, true) ||
            !add(std::max(clip.beat, end), clip.end(), shift, clip.beat >= begin))
            return "A MIDI clip could not be moved across the time edit.";
    }
    if (midi.size() > 4096)
        return "The selected edit would exceed the MIDI clip limit.";
    const auto map = [&](double time) {
        return time < gap.start ? time : time <= gap.end ? gap.start : time + shift;
    };
    std::erase_if(project.markers, [&](const auto& marker) {
        return marker.time >= gap.start && (marker.end ? *marker.end <= gap.end : marker.time < gap.end);
    });
    for (auto& marker : project.markers)
    {
        marker.time = map(marker.time);
        if (marker.end) *marker.end = map(*marker.end);
    }
    if (!project.chords.empty())
    {
        const auto resume = chordAt(project.chords, end);
        std::erase_if(project.chords, [&](const auto& chord) { return chord.beat >= begin && chord.beat < end; });
        for (auto& chord : project.chords)
            if (chord.beat >= end) chord.beat = shiftedQuarter(timing, chord.beat, shift);
        const auto now = chordAt(project.chords, begin);
        if (now.root != resume.root || now.quality != resume.quality)
            setChordAt(project.chords, resume, begin);
        if (project.chords.size() > 1024)
            return "The gap would exceed the chord track limit.";
    }
    for (auto& track : project.tracks)
        if (!closeAutomationGap(track, gap))
            return "The gap would exceed the automation point or timeline limit.";
    if (!closeAutomationGap(project.master, gap))
        return "The gap would exceed the automation point or timeline limit.";
    project.clips = std::move(audio);
    project.midiClips = std::move(midi);
    project.range = {};
    return {};
}

bool pasteTimeAutomation(Track& target, const Track& source, TimeRange range, double start)
{
    for (size_t lane = 0; lane < source.automation.size(); ++lane)
    {
        if (!pasteEnvelopeSpan(target.automation[lane], target.automationLanes[lane].shape, source.automation[lane],
                               source.automationLanes[lane].shape, range, start, 1024)) return false;
    }
    const auto pasteSlot = [&](PluginSlot& destination, const PluginSlot& origin) {
        const bool same = origin.vst3ClassId.isNotEmpty() && destination.vst3ClassId.isNotEmpty()
            ? origin.vst3ClassId == destination.vst3ClassId
            : origin.description == destination.description;
        if (!same) return true;
        for (const auto& lane : origin.automation)
        {
            auto match = std::find_if(destination.automation.begin(), destination.automation.end(), [&](const auto& item) { return item.id == lane.id; });
            if (match == destination.automation.end())
            {
                if (destination.automation.size() >= PluginAutomation::maxLanes) return false;
                destination.automation.push_back({lane.id, {}, lane.shape, lane.enabled});
                match = std::prev(destination.automation.end());
            }
            if (!pasteEnvelopeSpan(match->points, match->shape, lane.points, lane.shape, range, start,
                                   PluginAutomation::maxPoints)) return false;
        }
        return true;
    };
    if (target.instrument && source.instrument && !pasteSlot(*target.instrument, *source.instrument)) return false;
    for (size_t slot = 0; slot < std::min(source.plugins.size(), target.plugins.size()); ++slot)
        if (!pasteSlot(target.plugins[slot], source.plugins[slot])) return false;
    return true;
}

bool hasTimeAutomation(const Track& track)
{
    const auto hasPluginAutomation = [](const auto& slot) { return !slot.automation.empty(); };
    return std::any_of(track.automation.begin(), track.automation.end(), [](const auto& lane) { return !lane.empty(); }) ||
        (track.instrument && hasPluginAutomation(*track.instrument)) ||
        std::any_of(track.plugins.begin(), track.plugins.end(), hasPluginAutomation);
}

void releaseClipboardProcessors(Track& track)
{
    const auto release = [](PluginSlot& slot) {
        slot.live.reset();
        slot.savedState.reset();
        slot.vst3Preset.reset();
    };
    for (auto& slot : track.plugins) release(slot);
    if (track.instrument) release(*track.instrument);
    if (std::none_of(track.plugins.begin(), track.plugins.end(), [](const auto& slot) { return !slot.automation.empty(); }))
        track.plugins.clear();
    if (track.instrument && track.instrument->automation.empty()) track.instrument.reset();
    track.sampleInstrument.reset();
}

Session::TimeClipboard captureTime(const Arrangement& project, TimeRange range)
{
    Session::TimeClipboard copied {project, range};
    auto& content = copied.content;
    content.trackAlternatives.clear();
    const auto timing = content.timing();
    const TimeRange beats {timing.quarterAtTime(range.start), timing.quarterAtTime(range.end)};
    std::erase_if(content.clips, [&](const Clip& clip) { return !crosses(clip.start, clip.end(), range); });
    std::erase_if(content.midiClips, [&](const MidiClip& clip) { return !crosses(clip.beat, clip.end(), beats); });
    releaseClipboardProcessors(content.master);
    for (auto& track : content.tracks) releaseClipboardProcessors(track);
    return copied;
}

juce::String fillGap(Arrangement& target, const Session::TimeClipboard& clipboard, double start, std::vector<Clip>& audio)
{
    const auto& source = clipboard.content;
    const auto range = clipboard.range;
    const auto end = start + range.length();
    const auto shift = start - range.start;
    if (!validTimeRange({start, end}) || !validTimeRange(range))
        return "Select a valid ruler range and destination.";
    const auto targetRow = [&](int row) {
        const auto& track = source.tracks[static_cast<size_t>(row)];
        const auto same = std::find_if(target.tracks.begin(), target.tracks.end(),
            [&](const Track& candidate) { return candidate.id == track.id; });
        const auto at = same == target.tracks.end() ? row : static_cast<int>(same - target.tracks.begin());
        if (!juce::isPositiveAndBelow(at, static_cast<int>(target.tracks.size()))) return -1;
        const auto& candidate = target.tracks[static_cast<size_t>(at)];
        return candidate.isMidi == track.isMidi && candidate.isGroup == track.isGroup && !candidate.frozen &&
               candidate.editLock == EditLock::none ? at : -1;
    };
    static constexpr auto incompatible = "The copied time needs compatible, editable destination tracks.";
    if (const auto error = openGap(target, {start, end}); error.isNotEmpty()) return error;
    const auto originalTiming = source.timing(), targetTiming = target.timing();
    std::map<juce::Uuid, juce::Uuid> groups;
    for (const auto& clip : source.clips)
    {
        if (clip.lane == Clip::frozenLane || !crosses(clip.start, clip.end(), range)) continue;
        const auto row = targetRow(clip.track);
        if (row < 0 || source.tracks[static_cast<size_t>(clip.track)].frozen) return incompatible;
        auto part = clip.section(std::max(clip.start, range.start), std::min(clip.end(), range.end), originalTiming);
        studio::assignCopiedClipGroup(part, groups);
        part.editLock = EditLock::none;
        part.start += shift;
        part.track = row;
        audio.push_back(std::move(part));
    }
    const auto beginBeat = originalTiming.quarterAtTime(range.start), endBeat = originalTiming.quarterAtTime(range.end);
    for (const auto& clip : source.midiClips)
    {
        const auto begin = std::max(clip.beat, beginBeat), finish = std::min(clip.end(), endBeat);
        if (finish - begin < MidiPattern::minimumLength) continue;
        const auto original = std::find_if(source.tracks.begin(), source.tracks.end(),
            [&](const Track& track) { return track.id == clip.track; });
        if (original == source.tracks.end()) return incompatible;
        const auto row = targetRow(static_cast<int>(original - source.tracks.begin()));
        if (row < 0) return incompatible;
        auto part = placeMidi(clip, begin, finish, originalTiming, targetTiming, shift, false);
        if (!part) return "A MIDI clip could not be moved across the time edit.";
        studio::assignCopiedClipGroup(*part, groups);
        part->editLock = EditLock::none;
        part->patternLink = juce::Uuid::null();
        part->track = target.tracks[static_cast<size_t>(row)].id;
        target.midiClips.push_back(std::move(*part));
    }
    if (target.midiClips.size() > 4096)
        return "The selected edit would exceed the MIDI clip limit.";
    for (auto marker : source.markers)
    {
        if (marker.end)
        {
            if (!crosses(marker.time, *marker.end, range)) continue;
            *marker.end = std::min(*marker.end, range.end) + shift;
            marker.time = std::max(marker.time, range.start);
        }
        else if (marker.time < range.start || marker.time >= range.end) continue;
        marker.time += shift;
        target.markers.push_back(std::move(marker));
    }
    if (target.markers.size() > 256)
        return "The time edit would exceed the marker limit.";
    if (!source.chords.empty())
    {
        setChordAt(target.chords, chordAt(source.chords, beginBeat), targetTiming.quarterAtTime(start));
        for (const auto chord : source.chords)
            if (chord.beat > beginBeat && chord.beat < endBeat)
                setChordAt(target.chords, chord, targetTiming.quarterAtTime(originalTiming.timeAtQuarter(chord.beat) + shift));
    }
    if (target.chords.size() > 1024)
        return "The gap would exceed the chord track limit.";
    for (size_t i = 0; i < source.tracks.size(); ++i)
    {
        const auto& track = source.tracks[i];
        if (!hasTimeAutomation(track))
            continue;
        const auto row = targetRow(static_cast<int>(i));
        if (row < 0) return incompatible;
        if (!pasteTimeAutomation(target.tracks[static_cast<size_t>(row)], track, range, start))
            return "The gap would exceed the automation point or timeline limit.";
    }
    if (!pasteTimeAutomation(target.master, source.master, range, start))
        return "The gap would exceed the automation point or timeline limit.";
    return {};
}
}

juce::String Session::insertGap(TimeRange gap)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !validTimeRange(gap))
        return "Select a ruler range and stop recording before inserting a gap.";
    auto edited = state;
    if (auto error = openGap(edited, gap); error.isNotEmpty()) return error;
    checkpoint();
    edited.revision = state.revision;
    state = std::move(edited);
    mixer->reset();
    resetPlugins();
    return {};
}

juce::String Session::editTime(TimeRange range, TimeEdit edit, std::optional<TimeClipboard>& clipboard)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !validTimeRange(range))
        return "Select a ruler range and stop recording before editing time.";
    if (edit == TimeEdit::copy)
    {
        clipboard = captureTime(state, range);
        return {};
    }
    auto edited = state;
    if (edit == TimeEdit::duplicate)
    {
        std::vector<Clip> inserted;
        if (auto error = fillGap(edited, {state, range}, range.end, inserted); error.isNotEmpty()) return error;
        edited.clips.insert(edited.clips.end(), std::make_move_iterator(inserted.begin()), std::make_move_iterator(inserted.end()));
    }
    else if (auto error = closeGap(edited, range); error.isNotEmpty())
        return error;
    if (edit == TimeEdit::cut) clipboard = captureTime(state, range);
    checkpoint();
    edited.revision = state.revision;
    state = std::move(edited);
    mixer->reset();
    resetPlugins();
    return {};
}

juce::String Session::pasteTime(const TimeClipboard& clipboard, double start, bool createTracksIfEmpty)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before pasting clips.";
    auto edited = state;
    const auto addTracks = createTracksIfEmpty && edited.tracks.empty() && !clipboard.content.tracks.empty();
    if (addTracks)
    {
        edited.tracks = clipboard.content.tracks;
        for (auto& track : edited.tracks)
        {
            track.automation = {};
            track.plugins.clear();
            track.instrument.reset();
            track.sampleInstrument.reset();
        }
    }
    std::vector<Clip> inserted;
    if (auto error = fillGap(edited, clipboard, start, inserted); error.isNotEmpty()) return error;
    if (!preparePastedAudio(inserted))
        return "The copied audio is unavailable or exceeds the project's audio memory budget.";
    edited.clips.insert(edited.clips.end(), std::make_move_iterator(inserted.begin()), std::make_move_iterator(inserted.end()));
    checkpoint();
    edited.revision = state.revision;
    state = std::move(edited);
    if (addTracks) resetMixer();
    else mixer->reset();
    resetPlugins();
    return {};
}

double Session::scenePerformanceDestination(const Arrangement& project, double rate)
{
    const auto timing = project.timing();
    double end = Mixer::endFrame(project, rate) / rate;
    for (const auto& marker : project.markers) end = std::max(end, marker.end.value_or(marker.time));
    if (!project.tempoChanges.empty()) end = std::max(end, timing.timeAtBar(project.tempoChanges.back().bar));
    const auto includeAutomation = [&](const Track& track) {
        for (const auto& lane : track.automation)
            if (!lane.empty()) end = std::max(end, lane.back().time);
        const auto includeSlot = [&](const PluginSlot& slot) {
            for (const auto& lane : slot.automation)
                if (!lane.points.empty()) end = std::max(end, lane.points.back().time);
        };
        if (track.instrument) includeSlot(*track.instrument);
        for (const auto& slot : track.plugins) includeSlot(slot);
    };
    includeAutomation(project.master);
    for (const auto& track : project.tracks) includeAutomation(track);
    return std::max(end, timing.timeAtBar(std::ceil(timing.barAtTime(end) - sectionEpsilon)));
}

juce::String Session::appendScenePerformance(TimeRange& inserted)
{
    const std::scoped_lock guard(mutex);
    inserted = {};
    if (playing || !takes.empty()) return "Stop playback before adding the scene performance.";
    if (sceneCaptureCount == 0) return "Record a scene performance before adding it to the timeline.";
    if (sceneCaptureRevision != state.revision) return "The project changed. Record the scene performance again.";
    const auto start = scenePerformanceDestination(state, rate);
    auto destination = start;
    auto edited = state;
    std::vector<Clip> audio;
    for (size_t i = 0; i < sceneCaptureCount; ++i)
    {
        const auto range = sceneCapture[i];
        auto source = captureTime(state, range);
        auto name = juce::String("Scene ") + juce::String(static_cast<int>(i + 1));
        const auto marker = std::find_if(state.markers.begin(), state.markers.end(), [&](const auto& item) {
            return item.end && range.start >= item.time - 0.5 / rate && range.start < *item.end && range.end <= *item.end + 0.5 / rate;
        });
        if (marker != state.markers.end()) name = marker->name;
        source.content.markers = {{name, range.start, range.end}};
        if (const auto error = fillGap(edited, source, destination, audio); error.isNotEmpty()) return error;
        if (edited.clips.size() + audio.size() > 8192) return "The performance would exceed the audio clip limit.";
        destination += range.length();
    }
    if (audio.empty() && edited.midiClips.size() == state.midiClips.size())
        return "There are no audio or MIDI clips in the captured scenes.";
    if (!preparePastedAudio(audio)) return "The copied audio is unavailable or exceeds the project's audio memory budget.";
    edited.clips.insert(edited.clips.end(), std::make_move_iterator(audio.begin()), std::make_move_iterator(audio.end()));
    edited.range = {start, destination};
    checkpoint();
    edited.revision = state.revision;
    state = std::move(edited);
    resetScenePlayback();
    sceneCapturing = false;
    sceneCaptureCount = 0;
    inserted = state.range;
    mixer->reset();
    resetPlugins();
    return {};
}

juce::String Session::reorderSection(int from, int target)
{
    const std::scoped_lock lock(mutex);
    const auto count = static_cast<int>(state.markers.size());
    if (!takes.empty() || !juce::isPositiveAndBelow(from, count) || !juce::isPositiveAndBelow(target, count) || from == target)
        return "Drag a song section onto another named section.";
    const auto& source = state.markers[static_cast<size_t>(from)];
    const auto& destination = state.markers[static_cast<size_t>(target)];
    if (!source.end || !destination.end)
        return "Drag a song section onto another named section.";
    const TimeRange picked {source.time, *source.end};
    const TimeRange other {destination.time, *destination.end};
    if (crosses(picked.start, picked.end, other))
        return "Separate overlapping song sections before reordering them.";
    const bool left = other.start < picked.start;
    const TimeRange between = left ? TimeRange{other.start, picked.start} : TimeRange{picked.end, other.end};
    const auto begin = std::min(picked.start, between.start);
    const auto end = std::max(picked.end, between.end);
    const auto pickedShift = (left ? -1.0 : 1.0) * between.length();
    const auto otherShift = (left ? 1.0 : -1.0) * picked.length();
    const std::array pieces {std::pair{TimeRange{0, begin}, 0.0}, std::pair{picked, pickedShift},
                             std::pair{between, otherShift}, std::pair{TimeRange{end, maxTime}, 0.0}};
    const auto shiftAt = [&](double time) {
        for (const auto& [span, shift] : pieces)
            if (time >= span.start && time < span.end)
                return shift;
        return 0.0;
    };
    auto edited = state;
    for (auto& marker : edited.markers)
    {
        const auto shift = shiftAt(marker.time);
        if (marker.end)
        {
            if (std::any_of(pieces.begin(), pieces.end(), [&](const auto& part) {
                    return part.second != shift && crosses(marker.time, *marker.end, part.first);
                }))
                return "Separate overlapping song sections before reordering them.";
            *marker.end += shift;
        }
        marker.time += shift;
    }
    edited.clips.clear();
    const auto timing = state.timing();
    for (const auto& clip : state.clips)
    {
        if (!crosses(clip.start, clip.end(), {begin, end}))
        {
            edited.clips.push_back(clip);
            continue;
        }
        if (state.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze affected tracks before reordering song sections.";
        if (studio::lockedClip(state, clip)) return studio::unlockPositionMessage;
        for (const auto& [span, shift] : pieces)
            if (crosses(clip.start, clip.end(), span))
            {
                auto part = clip.section(std::max(clip.start, span.start), std::min(clip.end(), span.end), timing);
                part.start += shift;
                edited.clips.push_back(std::move(part));
            }
    }
    const auto firstBeat = timing.quarterAtTime(begin);
    const auto endBeat = timing.quarterAtTime(end);
    edited.midiClips.clear();
    for (const auto& clip : state.midiClips)
    {
        if (!crosses(clip.beat, clip.end(), {firstBeat, endBeat}))
        {
            edited.midiClips.push_back(clip);
            continue;
        }
        if (studio::lockedClip(state, clip)) return studio::unlockPositionMessage;
        bool keepId = true;
        for (const auto& [span, shift] : pieces)
        {
            const auto first = std::max(clip.beat, timing.quarterAtTime(span.start));
            const auto last = std::min(clip.end(), timing.quarterAtTime(span.end));
            if (last <= first + sectionEpsilon)
                continue;
            auto part = placeMidi(clip, first, last, timing, shift, keepId);
            if (!part)
                return "A MIDI clip could not be split at the section boundary.";
            edited.midiClips.push_back(std::move(*part));
            keepId = false;
        }
    }
    if (edited.midiClips.size() > 4096)
        return "Reordering sections would exceed the MIDI clip limit.";
    if (!state.chords.empty())
    {
        edited.chords.clear();
        for (const auto& [span, shift] : pieces)
        {
            if (!span.valid()) continue;
            const auto startBeat = timing.quarterAtTime(span.start);
            const auto finishBeat = timing.quarterAtTime(span.end);
            auto after = std::upper_bound(state.chords.begin(), state.chords.end(), startBeat + sectionEpsilon,
                [](double beat, const ChordEvent& chord) { return beat < chord.beat; });
            if (span.start > 0 || after != state.chords.begin())
            {
                auto chord = after == state.chords.begin() ? ChordEvent{0, 0, ChordEvent::noChord} : *std::prev(after);
                chord.beat = timing.quarterAtTime(span.start + shift);
                edited.chords.push_back(chord);
            }
            for (; after != state.chords.end() && after->beat < finishBeat - sectionEpsilon; ++after)
            {
                auto chord = *after;
                chord.beat = shiftedQuarter(timing, chord.beat, shift);
                edited.chords.push_back(chord);
            }
        }
        std::sort(edited.chords.begin(), edited.chords.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
        if (edited.chords.size() > 1024)
            return "Reordering sections would exceed the chord track limit.";
    }
    const auto reorderAutomation = [&](Track& track) {
        return visitTimeEnvelopes(track, [&](Envelope& envelope, AutomationShape shape, size_t limit) {
            if (envelope.empty()) return true;
            const auto original = std::exchange(envelope, {});
            constexpr double boundary = 1e-6;
            for (const auto& [span, shift] : pieces)
            {
                if (!span.valid()) continue;
                if (span.start > 0)
                    envelope.push_back({span.start + shift, envelopeValue(original, shape, span.start)});
                for (const auto& point : original)
                    if ((span.start == 0 || point.time > span.start) &&
                        (span.end == maxTime || point.time < span.end - boundary))
                        envelope.push_back({point.time + shift, point.value});
                if (span.end < maxTime && span.length() > boundary)
                    envelope.push_back({(span.end + shift) - boundary, envelopeValue(original, shape, span.end - boundary)});
            }
            std::sort(envelope.begin(), envelope.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
            return envelope.size() <= limit;
        });
    };
    if (!reorderAutomation(edited.master) || !std::all_of(edited.tracks.begin(), edited.tracks.end(), reorderAutomation))
        return "Reordering sections would exceed the automation point limit.";
    const auto moved = TimeRange{picked.start + pickedShift, picked.end + pickedShift};
    checkpoint();
    edited.revision = state.revision;
    edited.range = moved;
    state = std::move(edited);
    mixer->reset();
    resetPlugins();
    return {};
}
