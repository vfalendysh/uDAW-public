#include "Editor.h"
#include "../EditLockChecks.h"

namespace studio::app
{
std::optional<MidiClip> Editor::findMidiClip(const std::optional<juce::Uuid>& id) const
{
    if (!id)
        return {};
    const auto project = session.arrangement();
    const auto clip = std::find_if(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& part) { return part.id == *id; });
    return clip == project.midiClips.end() ? std::nullopt : std::optional{*clip};
}

void Editor::midiEdited()
{
    refreshDirty();
    updateControls();
    fitTimeline();
    timeline.repaint();
}

void Editor::closePianoRoll()
{
    pianoRoll.showEditor(false);
    pianoRollOwner.reset();
    pianoRollClip.reset();
    if (timeline.setPianoRollTrack(std::nullopt))
        fitTimeline();
}

double Editor::midiNoteResizeLimit(const Arrangement& project, const MidiClip& clip)
{
    const auto patternBeats = clip.pattern->beats;
    if (std::abs(clip.length - patternBeats) > 1.e-8 || !clip.patternLink.isNull() ||
        clip.compSource || lockedClip(project, clip))
        return patternBeats;
    auto end = std::min(clip.beat + MidiPattern::maximumLength, project.timing().quarterAtTime(Session::maxTime));
    for (const auto& other : project.midiClips)
        if (other.id != clip.id && other.track == clip.track && other.takeLane == clip.takeLane && other.end() > clip.end())
            end = std::min(end, std::max(clip.end(), other.beat));
    return std::max(patternBeats, end - clip.beat);
}

void Editor::syncPianoRoll(const Arrangement& project, bool taking)
{
    if (!pianoRollOwner)
        return;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [this](const Track& candidate) { return candidate.id == *pianoRollOwner && candidate.isMidi; });
    if (track == project.tracks.end())
    {
        closePianoRoll();
        return;
    }
    std::vector<MidiClip> clips;
    for (const auto& clip : project.midiClips)
        if (clip.track == track->id)
            clips.push_back(clip);
    const auto contains = [&](const std::optional<juce::Uuid>& id) {
        return id && std::any_of(clips.begin(), clips.end(), [&](const MidiClip& clip) { return clip.id == *id; });
    };
    if (contains(timeline.selectedMidi))
        pianoRollClip = timeline.selectedMidi;
    else if (!contains(pianoRollClip))
        pianoRollClip = clips.empty() ? std::nullopt : std::optional{clips.front().id};
    if (timeline.setPianoRollTrack(track->id))
        fitTimeline();
    const auto selected = std::find_if(clips.begin(), clips.end(), [&](const auto& clip) { return pianoRollClip == clip.id; });
    const auto editable = !taking && !preventsEdit(track->editLock, false) &&
                          (selected == clips.end() || !preventsEdit(selected->editLock, false));
    const auto lane = selected == clips.end() ? 0 : selected->takeLane;
    const auto resizeLimit = selected == clips.end() ? 0.0 : midiNoteResizeLimit(project, *selected);
    std::erase_if(clips, [&](const auto& clip) { return clip.takeLane != lane; });
    pianoRoll.update(*track, std::move(clips), pianoRollClip, editable, resizeLimit);
    pianoRoll.showEditor(true);
}

void Editor::openPianoRoll(int track, const std::optional<juce::Uuid>& id, double time)
{
    const auto project = session.arrangement();
    if (session.hasRecording() || !juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size())) ||
        !project.tracks[static_cast<size_t>(track)].isMidi)
        return;
    auto clip = findMidiClip(id);
    const auto& owner = project.tracks[static_cast<size_t>(track)].id;
    if (!clip)
    {
        if (id)
            return;
        MidiPattern pattern;
        const auto map = project.timing();
        const auto at = map.quarterAtTime(time);
        const auto number = std::floor(map.barAtTime(time) + 1.0e-9);
        auto beat = std::max(0.0, map.quarterAtBar(number));
        auto end = std::min(map.quarterAtBar(number + 1), map.quarterAtTime(Session::maxTime));
        for (const auto& existing : project.midiClips)
            if (existing.track == owner && existing.takeLane == 0)
            {
                if (existing.end() <= at) beat = std::max(beat, existing.end());
                else if (existing.beat > at) end = std::min(end, existing.beat);
            }
        pattern.beats = end - beat;
        const auto drumPattern = project.tracks[static_cast<size_t>(track)].drumKit ||
                                 (pianoRollOwner == owner && pianoRoll.isDrumGrid());
        clip = MidiClip {juce::Uuid{}, owner, drumPattern ? tr("Drum pattern") : tr("MIDI Pattern"), beat, pattern.beats,
                         std::make_shared<const MidiPattern>(pattern)};
        if (!session.putMidiClip(*clip))
        {
            setStatus("Could not create a MIDI pattern here.");
            return;
        }
    }
    showInlineMidiEditor(track, owner, clip->id);
}

void Editor::toggleTrackPianoRoll(int track)
{
    const auto project = session.arrangement();
    if (session.hasRecording() || projectOpenJob || !juce::isPositiveAndBelow(track, project.tracks.size())) return;
    const auto& owner = project.tracks[static_cast<size_t>(track)];
    if (!owner.isMidi) return;
    if (pianoRollOwner == owner.id)
    {
        closePianoRoll();
        return;
    }
    const auto selected = findMidiClip(timeline.selectedMidi);
    showInlineMidiEditor(track, owner.id, selected && selected->track == owner.id ? std::optional{selected->id} : std::nullopt);
}

void Editor::openDrumEditor(int track)
{
    const auto project = session.arrangement();
    if (session.hasRecording() || !juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size()))) return;
    const auto& owner = project.tracks[static_cast<size_t>(track)];
    if (!owner.drumKit) return;
    const auto selected = findMidiClip(timeline.selectedMidi);
    showInlineMidiEditor(track, owner.id, selected && selected->track == owner.id ? std::optional{selected->id} : std::nullopt);
}

void Editor::showInlineMidiEditor(int track, const juce::Uuid& owner, std::optional<juce::Uuid> clip)
{
    if (pianoRollOwner != owner)
        pianoRoll.showEditor(false);
    pianoRollOwner = owner;
    if (clip) timeline.selectMidi(*clip, track);
    else selectTrack(track);
    pianoRollClip = clip;
    midiEdited();
    const auto top = timeline.pianoRollTop(track);
    const auto shownTop = viewport.getViewPositionY();
    const auto shownHeight = viewport.getViewHeight();
    const auto height = timeline.pianoRollHeight();
    if (top < shownTop || top + height > shownTop + shownHeight)
        viewport.setViewPosition(viewport.getViewPositionX(),
                                 std::min(top, std::max(0, top + height - shownHeight)));
}
}
