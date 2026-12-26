#include "Timeline.h"
#include "../ClipGrouping.h"
#include "../EditLockChecks.h"
#include "../../Shared/Ui/UiLanguage.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace studio::app
{
void Timeline::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    const auto project = session.arrangement();
    const auto index = trackAt(event.y);
    const auto popup = event.mods.isPopupMenu();
    drag = Drag::none;
    newTrackDropPreview.reset();
    takeSwipe.reset();
    alignmentGuide.reset();
    audioCutCrossing.reset();
    audioCutGuideRevision = 0;
    if (!movePreview.empty())
    {
        movePreview.clear();
        repaint();
    }
    ++moveGesture;
    automationDrag.reset();
    pluginPointDrag.reset();
    trimPreview.reset();
    trimGesture.reset();
    gainGesture.reset();
    midiDrag.reset();
    midiDragOriginals.clear();
    midiPreview.clear();
    mixedDragAnchor.reset();
    clipMarquee.reset();
    pressedMute = {};
    pressedClipSettings.reset();
    rangeAnchor.reset();
    rangeMovePreview.reset();
    samplerDragPending = false;
    launcherDragPending = false;
    launcherDrag.reset();
    if (const auto key = pluginLaneAt(index, event.getPosition()))
    {
        beginPluginPointEdit(project, index, *key, event);
        return;
    }
    if (notationAt(index, event.getPosition()))
    {
        if (popup || event.mods.isLeftButtonDown()) select(-1, index);
        if (popup && onTrackMenu) onTrackMenu(index);
        else if (event.mods.isLeftButtonDown() && onSeek && !session.hasRecording()) onSeek(timeAt(event.x));
        return;
    }
    if (event.mods.isLeftButtonDown() && event.mods.isCtrlDown() && event.mods.isAltDown() &&
        canDragToClipLauncher && canDragToClipLauncher() && !session.hasRecording())
    {
        if (isMidiRow(index))
        {
            if (const auto* clip = midiAt(project, index, event.getPosition()))
                launcherDrag = LauncherDrag{clip->id, project.revision};
        }
        else if (const auto hit = clipAt(project.clips, event.getPosition()); hit >= 0 &&
                 project.clips[static_cast<size_t>(hit)].lane != Clip::frozenLane)
            launcherDrag = LauncherDrag{hit, project.revision};
        if (launcherDrag)
        {
            launcherDragPending = true;
            return;
        }
    }
    if (event.mods.isLeftButtonDown() && event.mods.isAltDown() && event.mods.isShiftDown() &&
        canDragToSampler && canDragToSampler() && !session.hasRecording())
    {
        const auto hit = clipAt(project.clips, event.getPosition());
        if (hit >= 0)
        {
            const auto& clip = project.clips[static_cast<size_t>(hit)];
            if (clip.source && !clip.source->disk && !clip.compound && !clip.loop)
            {
                samplerDragSample = SampleInstrument{clip.source, clip.in, clip.out};
                samplerDragPending = true;
                return;
            }
        }
    }
    const auto at = timeAt(event.x);
    const auto insideRange = index >= 0 && editRange.valid() && event.x >= xAt(editRange.start) &&
        event.x <= xAt(editRange.end) &&
        std::find(rangeTracks.begin(), rangeTracks.end(), trackId(index)) != rangeTracks.end() &&
        event.y < trackTop(index) + trackHeight(index);
    if (insideRange && popup)
    {
        if (onRangeMenu) onRangeMenu(event.getScreenPosition());
        return;
    }
    if (insideRange && event.mods.isLeftButtonDown() && !event.mods.isAnyModifierKeyDown() && !session.hasRecording())
    {
        rangeMovePreview = editRange.start;
        return;
    }
    clearEditRange();
    if (index >= 0 && event.y < trackTop(index) + trackHeight(index) && event.mods.isLeftButtonDown() &&
        (rangeTool || event.mods.isAltDown()) && !session.hasRecording())
    {
        select(-1, index);
        rangeAnchor = std::pair{index, std::clamp(snapTime(at), 0.0, Session::maxTime)};
        return;
    }
    if (const auto parameter = automationAt(index, event.getPosition()))
    {
        handleAutomationDown(event, index, project.tracks[static_cast<size_t>(index)], *parameter);
        return;
    }
    if (event.mods.isLeftButtonDown() && !popup && !rangeTool && trimTool == AudioTrimTool::select &&
        !session.hasRecording() && (event.mods.isShiftDown() || event.mods.isCtrlDown()) &&
        (index < 0 || event.y < trackTop(index) + trackHeight(index)))
    {
        clipMarquee = ClipMarquee{event.getPosition(), {}, event.mods.isCtrlDown(), project.revision};
        return;
    }
    if (index >= 0 && project.tracks[static_cast<size_t>(index)].isMidi)
    {
        const auto* clip = midiAt(project, index, event.getPosition());
        if (clip)
        {
            const auto grouped = suspendClipGroups ? std::vector{clip->id} : groupedMidiClips(project.midiClips, *clip);
            if (event.mods.isCtrlDown() && !popup)
            {
                toggleClipAt(project, event.getPosition());
                return;
            }
            if (!isMidiClipSelected(clip->id))
                selectMidiMany(grouped, index);
            else if (selectedMidi != clip->id)
            {
                auto selection = selectedMidiClips;
                std::erase(selection, clip->id);
                selection.push_back(clip->id);
                selectClipSets(this->selection(), std::move(selection), index);
            }
            if (popup && onMidiMenu)
                onMidiMenu(index, clip->id, timeAt(event.x));
            else if (!popup && !session.hasRecording() && event.mods.isLeftButtonDown() && clip->takeLane == 0 &&
                     clip->compSource && onCompSource && compSourceBadge(clipControls(midiBounds(*clip, index, project.timing()))).contains(event.getPosition()))
            {
                onCompSource(*clip->compSource, clip->length);
                return;
            }
            else if (!session.hasRecording() && !studio::lockedClip(project, *clip, false))
            {
                const auto bounds = midiBounds(*clip, index, project.timing());
                if (event.mods.isLeftButtonDown() && clipControls(bounds).mute.contains(event.getPosition()))
                    pressMute(clip->id, project.revision);
                else if (clip->takeLane > 0 && event.mods.isLeftButtonDown() && event.mods.isShiftDown() &&
                         !studio::lockedClip(project, *clip))
                {
                    const auto timing = project.timing();
                    const TimeRange span {timing.midiTimeAtQuarter(clip->beat), timing.midiTimeAtQuarter(clip->end())};
                    takeSwipe = TakeSwipe{clip->id, project.revision, std::clamp(at, span.start, span.end), span, {}, bounds.reduced(1)};
                }
                else if (!studio::lockedClip(project, *clip))
                {
                    if (hasMixedSelection())
                    {
                        beginMixedDrag(project, project.timing().timeAtQuarter(clip->beat));
                        return;
                    }
                    midiDrag = *clip;
                    midiDragRevision = project.revision;
                    midiDragMode = midiDragAt(bounds, event.x);
                    if (trimTool != AudioTrimTool::select && midiDragMode == Drag::left) midiDragMode = Drag::move;
                    for (const auto& item : project.midiClips)
                        if (isMidiClipSelected(item.id))
                            midiDragOriginals.push_back(item);
                }
            }
            return;
        }
        if (popup && onMidiMenu)
        {
            select(-1, index);
            onMidiMenu(index, std::nullopt, timeAt(event.x));
            return;
        }
    }
    const auto hit = clipAt(project.clips, event.getPosition());
    if (hit >= 0)
    {
        const auto& clip = project.clips[static_cast<size_t>(hit)];
        const auto bounds = clipBounds(clip);
        const auto grouped = suspendClipGroups ? std::vector{hit} : groupedAudioClips(project.clips, hit);
        if (event.mods.isCtrlDown() && !popup)
        {
            toggleClipAt(project, event.getPosition());
            return;
        }
        if (!selectedClips.contains(hit))
            selectMany(grouped, index);
        else
        {
            selected = hit;
            selectedTrack = index;
        }
        if (popup)
        {
            if (trimTool == AudioTrimTool::gain && !session.hasRecording() && !studio::lockedClip(project, clip, false))
                if (const auto point = gainPointAt(clip, bounds, event.getPosition()))
                {
                    auto edited = clip;
                    edited.gainEnvelope.erase(edited.gainEnvelope.begin() + static_cast<std::ptrdiff_t>(*point));
                    if (session.editClips({{hit, edited}}) && onEdited) onEdited();
                    return;
                }
            if (onClipMenu)
                onClipMenu(event.getScreenPosition());
            return;
        }
        const auto controls = clipControls(bounds);
        if (!session.hasRecording() && event.mods.isLeftButtonDown() && clip.lane == 0 && clip.compSource &&
            onCompSource && compSourceBadge(controls).contains(event.getPosition()))
        {
            onCompSource(*clip.compSource, clip.duration());
            return;
        }
        if (project.tracks[static_cast<size_t>(index)].frozen || session.hasRecording() || studio::lockedClip(project, clip, false))
            return;
        if (event.mods.isLeftButtonDown() && controls.mute.contains(event.getPosition()))
        {
            pressMute(hit, project.revision);
            return;
        }
        if (event.mods.isLeftButtonDown() && controls.settings.contains(event.getPosition()))
        {
            pressedClipSettings = ClipSettingsPress{hit, project.revision};
            updateClipSettingsHover(hit);
            repaint();
            return;
        }
        if (clip.lane > 0 && event.mods.isLeftButtonDown() && event.mods.isShiftDown())
        {
            if (studio::lockedClip(project, clip)) return;
            takeSwipe = TakeSwipe{hit, project.revision, std::clamp(timeAt(event.x), clip.start, clip.end()),
                                  {clip.start, clip.end()}, {}, bounds.reduced(1)};
            return;
        }
        if (trimTool != AudioTrimTool::select)
        {
            if (trimTool == AudioTrimTool::gain) beginGainGesture(clip, hit, project.revision, bounds, event.getPosition());
            else beginTrimGesture(project, hit, bounds, event.x);
            return;
        }
        if (hasMixedSelection())
        {
            beginMixedDrag(project, clip.start);
            return;
        }
        original = clip;
        dragChanged = false;
        moveOriginals.clear();
        moveRevision = project.revision;
        linkedTrim = !project.tracks[static_cast<size_t>(clip.track)].editGroup.isNull();
        drag = audioDragAt(clip, bounds, event.getPosition());
        if (studio::lockedClip(project, clip) && drag != Drag::fadeIn && drag != Drag::fadeOut)
            drag = Drag::none;
        if (drag == Drag::move)
            for (const auto item : selectedClips)
                moveOriginals.emplace_back(item, project.clips[static_cast<size_t>(item)]);
        return;
    }
    if (popup)
    {
        if (onTrackMenu)
            onTrackMenu(index);
        return;
    }
    if (index >= 0)
        select(-1, index);
    if (onSeek)
        onSeek(snapTime(timeAt(event.x)));
}

void Timeline::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu() || event.mods.isAltDown()) return;
    const auto track = trackAt(event.y);
    if (track < 0 || pluginLaneAt(track, event.getPosition()) || notationAt(track, event.getPosition())) return;
    const auto project = session.arrangement();
    if (const auto parameter = automationAt(track, event.getPosition()))
    {
        auto lane = project.tracks[static_cast<size_t>(track)].automationLanes[static_cast<size_t>(*parameter)];
        if (lane.compact && !session.hasRecording())
        {
            lane.compact = false;
            if (session.setAutomationLaneSettings(track, *parameter, lane))
            {
                if (onLayoutChange) onLayoutChange();
                if (onEdited) onEdited();
            }
        }
        return;
    }
    if (rangeTool || trimTool != AudioTrimTool::select) return;
    if (project.tracks[static_cast<size_t>(track)].isMidi && onPianoRoll && !session.hasRecording())
    {
        const auto* clip = midiAt(project, track, event.getPosition());
        if (!clip || !clipControls(midiBounds(*clip, track, project.timing())).mute.contains(event.getPosition()))
            onPianoRoll(track, clip ? std::optional{clip->id} : std::nullopt, timeAt(event.x));
        return;
    }
    if (std::holds_alternative<int>(audioMuteAt(project.clips, event.getPosition())) ||
        audioSettingsAt(project.clips, event.getPosition()) >= 0) return;
    const auto audio = clipAt(project.clips, event.getPosition());
    if (audio >= 0 && onWaveformEditor) onWaveformEditor(audio);
    else if (onCycleView) onCycleView(track);
}

void Timeline::mouseEnter(const juce::MouseEvent& event) { mouseMove(event); }

void Timeline::mouseMove(const juce::MouseEvent& event)
{
    const auto point = event.getPosition();
    const auto track = trackAt(point.y);
    if (notationAt(track, point))
    {
        updateMuteHover({});
        updateClipSettingsHover(-1);
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }
    if (pluginLaneAt(track, point))
    {
        updateMuteHover({});
        updateClipSettingsHover(-1);
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        return;
    }
    const auto normalTool = !rangeTool && trimTool == AudioTrimTool::select;
    const auto insideRange = hasEditRange() && point.x >= xAt(editRange.start) && point.x <= xAt(editRange.end) &&
        track >= 0 && point.y < trackTop(track) + trackHeight(track) &&
        std::find(rangeTracks.begin(), rangeTracks.end(), trackId(track)) != rangeTracks.end();
    const auto canResize = normalTool && !insideRange && !event.mods.isAltDown() && !event.mods.isCtrlDown() &&
        !event.mods.isShiftDown();
    auto cursor = normalTool ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor;
    if (isMidiRow(track))
    {
        const auto project = session.arrangement();
        const auto* clip = midiAt(project, track, point);
        const auto bounds = clip ? midiBounds(*clip, track, project.timing()) : juce::Rectangle<int>{};
        const auto controls = clipControls(bounds);
        const auto overMute = clip && controls.mute.contains(point);
        const auto overSource = clip && clip->takeLane == 0 && clip->compSource && compSourceBadge(controls).contains(point);
        updateMuteHover(overMute ? MuteTarget{clip->id} : MuteTarget{});
        updateClipSettingsHover(-1);
        if (overSource && !session.hasRecording()) cursor = juce::MouseCursor::PointingHandCursor;
        else if (canResize && clip && !overMute && isTrimDrag(midiDragAt(bounds, point.x)) &&
            !studio::lockedClip(project, *clip) &&
            (!hasMixedSelection() || !isMidiClipSelected(clip->id)) &&
            !session.hasRecording())
            cursor = juce::MouseCursor::LeftRightResizeCursor;
    }
    else
    {
        const auto clips = session.snapshot();
        const auto mute = audioMuteAt(clips, point);
        const auto settings = audioSettingsAt(clips, point);
        updateMuteHover(mute);
        updateClipSettingsHover(settings);
        const auto hit = settings < 0 && std::holds_alternative<std::monostate>(mute) ? clipAt(clips, point) : -1;
        if (hit >= 0 && !session.hasRecording())
        {
            const auto& clip = clips[static_cast<size_t>(hit)];
            const auto bounds = clipBounds(clip);
            if (clip.lane == 0 && clip.compSource && compSourceBadge(clipControls(bounds)).contains(point))
                cursor = juce::MouseCursor::PointingHandCursor;
            else if (canResize && (!hasMixedSelection() || !selectedClips.contains(hit)) && isTrimDrag(audioDragAt(clip, bounds, point)))
            {
                const auto project = session.arrangement();
                if (juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size())) &&
                    !project.tracks[static_cast<size_t>(track)].frozen && !studio::lockedClip(project, clip))
                    cursor = juce::MouseCursor::LeftRightResizeCursor;
            }
        }
    }
    if (getMouseCursor() != cursor) setMouseCursor(cursor);
}

void Timeline::mouseExit(const juce::MouseEvent&)
{
    updateMuteHover({});
    updateClipSettingsHover(-1);
    setMouseCursor(rangeTool || trimTool != AudioTrimTool::select ? juce::MouseCursor::CrosshairCursor
                                                                : juce::MouseCursor::NormalCursor);
}

juce::String Timeline::getTooltip() { return tooltipAt(getMouseXYRelative()); }

juce::String Timeline::tooltipAt(juce::Point<int> point) const
{
    if (const auto track = trackAt(point.y); isMidiRow(track))
    {
        const auto project = session.arrangement();
        if (const auto* clip = midiAt(project, track, point); clip && clip->takeLane == 0 && clip->compSource &&
            compSourceBadge(clipControls(midiBounds(*clip, track, project.timing()))).contains(point))
            return tr("Audition the source take");
        if (const auto* clip = midiMuteAt(project, track, point))
            return tr(clip->muted ? "Unmute Pattern" : "Mute Pattern");
        return {};
    }
    const auto clips = session.snapshot();
    const auto hit = clipAt(clips, point);
    if (hit < 0)
        return {};
    const auto& clip = clips[static_cast<size_t>(hit)];
    const auto path = audioPath(clip);
    const auto controls = clipControls(clipBounds(clip));
    if (clip.lane == 0 && clip.compSource && compSourceBadge(controls).contains(point))
        return tr("Audition the source take");
    if (clip.lane != Clip::frozenLane && controls.settings.contains(point))
        return tr("Clip overrides");
    if (controls.mute.contains(point))
    {
        const auto action = tr(clip.muted ? "Unmute clip" : "Mute clip");
        return path.isEmpty() ? action : action + "\n" + path;
    }
    if (!controls.caption.contains(point))
        return path;
    const auto& source = *clip.source;
    const auto channels = source.channels() == 1 ? "Mono" : "Stereo";
    const auto depth = source.bitDepth > 0
        ? juce::String(source.bitDepth) + (source.floatingPoint ? "-bit float" : "-bit")
        : juce::String("32-bit float decoded");
    auto details = clip.displayName() + "\n" + source.format + "  |  " + ProjectAudioRates::label(source.rate) +
                   "  |  " + channels + "  |  " + depth;
    const auto originalPath = source.externalFile.getFullPathName();
    if (originalPath.isNotEmpty() && originalPath != path)
        details += "\n" + originalPath;
    if (path.isNotEmpty())
        details += "\n" + path;
    return details;
}

void Timeline::toggleClipMute(int index, bool group)
{
    const auto clips = session.snapshot();
    if (session.hasRecording() || !juce::isPositiveAndBelow(index, static_cast<int>(clips.size())))
        return;
    const auto muted = !clips[static_cast<size_t>(index)].muted;
    std::vector<std::pair<int, Clip>> edits;
    for (const auto i : group ? selection() : std::vector<int>{index})
    {
        auto clip = clips[static_cast<size_t>(i)];
        clip.muted = muted;
        edits.emplace_back(i, std::move(clip));
    }
    if (!session.editClips(edits))
        return;
    repaint();
    if (onEdited)
        onEdited();
}

void Timeline::toggleMidiMute(MidiClip clip)
{
    clip.muted = !clip.muted;
    if (session.putMidiClip(std::move(clip)))
    {
        repaint();
        if (onEdited) onEdited();
    }
}

void Timeline::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCtrlDown() && onZoom)
        onZoom(wheel.deltaY > 0 ? 1 : -1);
    else
        juce::Component::mouseWheelMove(event, wheel);
}

int Timeline::clipAt(const std::vector<Clip>& clips, juce::Point<int> position) const
{
    const auto track = trackAt(position.y);
    if (track >= 0)
        for (int i = static_cast<int>(clips.size()) - 1; i >= 0; --i)
            if (const auto& clip = clips[static_cast<size_t>(i)]; clip.track == track && clipBounds(clip).contains(position))
                return i;
    return -1;
}

Timeline::MuteTarget Timeline::audioMuteAt(const std::vector<Clip>& clips, juce::Point<int> position) const
{
    const auto clip = clipAt(clips, position);
    if (clip >= 0 && clipControls(clipBounds(clips[static_cast<size_t>(clip)])).mute.contains(position))
        return clip;
    return {};
}

int Timeline::audioSettingsAt(const std::vector<Clip>& clips, juce::Point<int> position) const
{
    const auto hit = clipAt(clips, position);
    if (hit >= 0)
    {
        const auto& clip = clips[static_cast<size_t>(hit)];
        if (clip.lane != Clip::frozenLane && clipControls(clipBounds(clip)).settings.contains(position))
            return hit;
    }
    return -1;
}

void Timeline::updateClipSettingsHover(int clip)
{
    if (hoveredClipSettings != clip)
    {
        hoveredClipSettings = clip;
        repaint();
    }
}

void Timeline::pressMute(MuteTarget clip, uint64_t revision)
{
    hoveredMute = pressedMute = clip;
    pressedMuteRevision = revision;
    repaint();
}

void Timeline::updateMuteHover(MuteTarget clip)
{
    if (hoveredMute != clip)
    {
        hoveredMute = clip;
        repaint();
    }
}

const MidiClip* Timeline::midiAt(const Arrangement& project, int track, juce::Point<int> point) const
{
    const auto id = project.tracks[static_cast<size_t>(track)].id;
    for (auto it = project.midiClips.rbegin(); it != project.midiClips.rend(); ++it)
        if (it->track == id && midiBounds(*it, track, project.timing()).contains(point))
            return &*it;
    return nullptr;
}

const MidiClip* Timeline::midiMuteAt(const Arrangement& project, int track, juce::Point<int> point) const
{
    const auto* clip = midiAt(project, track, point);
    return clip && clipControls(midiBounds(*clip, track, project.timing())).mute.contains(point) ? clip : nullptr;
}

bool Timeline::isTrimDrag(Drag mode) { return mode == Drag::left || mode == Drag::right; }

Timeline::Drag Timeline::audioDragAt(const Clip& clip, juce::Rectangle<int> bounds, juce::Point<int> point) const
{
    const auto handle = juce::jmin(8, bounds.getWidth() / 3);
    if (fadeHandle(clip, bounds, false).expanded(2).contains(point)) return Drag::fadeIn;
    if (fadeHandle(clip, bounds, true).expanded(2).contains(point)) return Drag::fadeOut;
    if (point.x < bounds.getX() + handle) return Drag::left;
    return point.x >= bounds.getRight() - handle ? Drag::right : Drag::move;
}

Timeline::Drag Timeline::midiDragAt(juce::Rectangle<int> bounds, int x)
{
    const auto left = juce::jlimit(1, 6, bounds.getWidth() / 3);
    const auto right = std::min(6, bounds.getWidth() - left);
    if (x >= bounds.getRight() - right) return Drag::right;
    return x < bounds.getX() + left ? Drag::left : Drag::move;
}
}
