#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../AudioTrim.h"
#include "../../ClipGrouping.h"
#include "../../MidiNoteEdits.h"
#include "../../MidiGroove.h"
#include "../../CrossfadeTools.h"
#include "../../PluginHost.h"
#include <cmath>

namespace workflow_tests
{
int exerciseTrackRange(const juce::File& root, const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty() || studio.addTrack({}, true) != 1 ||
        studio.importAudio(audio, 0.5).isNotEmpty())
        return 501;
    const auto initial = studio.arrangement();
    const std::vector<juce::Uuid> selected {initial.tracks[0].id, initial.tracks[1].id};
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.5, 1.0, 60, 100, 1}};
    if (!studio.putMidiClip({juce::Uuid{}, selected[1], "Phrase", 1, 3, pattern}))
        return 502;
    studio.setRange({3, 4});
    const auto before = studio.arrangement();
    using Action = Session::RangeEdit;
    Session::RangeClipboard copied;
    const TimeRange section {0.75, 1.25};
    if (studio.editTrackRange(section, selected, Action::copy, &copied).isNotEmpty() || studio.revision() != before.revision ||
        copied.audio.size() != 1 || copied.midi.size() != 1 || copied.audio[0].in != 0.25 || copied.audio[0].start != 0 ||
        copied.midi[0].clip.beat != 0 || copied.midi[0].trackOffset != 1)
        return 503;
    if (studio.pasteTrackRange(copied, 1, 4).isEmpty() || studio.revision() != before.revision ||
        studio.pasteTrackRange(copied, 0, 4).isNotEmpty() || !studio.undo())
        return 504;
    if (studio.editTrackRange(section, selected, Action::move, nullptr, Session::maxTime).isEmpty() ||
        studio.editTrackRange(section, selected, Action::move, nullptr, 4.0).isNotEmpty())
        return 510;
    const auto moved = studio.arrangement();
    if (moved.clips.size() != 4 || moved.midiClips.size() != 3 || moved.range != before.range ||
        moved.clips.back().start != 4 || moved.clips.back().in != 0.25 ||
        moved.clips.back().source != before.clips.front().source || moved.midiClips.back().beat != 8 ||
        moved.midiClips.back().track != selected[1] || !studio.undo() ||
        studio.arrangement().clips != before.clips || studio.arrangement().midiClips != before.midiClips)
        return 511;
    if (studio.editTrackRange(section, selected, Action::silence).isNotEmpty())
        return 505;
    const auto after = studio.arrangement();
    if (after.clips.size() != 4 || after.midiClips.size() != 3 || after.range != before.range ||
        !after.clips[1].muted || !after.midiClips[1].muted || after.clips[2].start != 1.25 ||
        after.clips[3] != before.clips[1] || !studio.undo() || studio.arrangement().midiClips != before.midiClips)
        return 506;
    if (studio.editTrackRange(section, selected, Action::trim).isNotEmpty() ||
        studio.arrangement().clips.size() != 2 || studio.arrangement().clips.front().start != section.start ||
        !studio.undo() || studio.editTrackRange(section, selected, Action::split).isNotEmpty() ||
        studio.arrangement().midiClips.size() != 3 || !studio.undo())
        return 507;
    if (studio.editTrackRange(section, selected, Action::cut, &copied).isNotEmpty() ||
        studio.arrangement().clips.size() != 3 || studio.arrangement().midiClips.size() != 2 ||
        studio.pasteTrackRange(copied, 0, 4).isNotEmpty())
        return 508;
    const auto file = root.getChildFile("Track Range").getChildFile("Project.udaw");
    Session reopened;
    if (studio.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.snapshot().back().start != 4 || reopened.arrangement().midiClips.back().beat != 8)
        return 509;
    return 0;
}

int exerciseClipSync(const juce::File& root, const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty()) return 518;
    auto clip = studio.snapshot().front();
    clip.syncPoint = 0.4;
    if (!studio.editClips({{0, clip}}) || studio.split(0, 0.75) != 1)
        return 519;
    const auto split = studio.snapshot();
    if (split.front().visibleSyncOffset() || !split.back().visibleSyncOffset() ||
        !near(*split.back().visibleSyncOffset(), 0.15))
        return 520;
    ProjectView view;
    view.relativeClipSnap = true;
    view.nudgeAmount = 1;
    const auto file = root.getChildFile("Clip Time").getChildFile("Project.udaw");
    Session reopened;
    ProjectLoadInfo info;
    if (studio.saveProject(file, true, view).isNotEmpty() || reopened.openProject(file, &info).isNotEmpty() ||
        !info.view.relativeClipSnap || info.view.nudgeAmount != 1 || reopened.snapshot().back().syncPoint != clip.syncPoint ||
        !reopened.undo() || reopened.snapshot().front().syncPoint != clip.syncPoint ||
        !reopened.undo() || reopened.snapshot().front().syncPoint.has_value())
        return 521;
    return 0;
}

int exerciseAudioTrim(const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty()) return 522;
    auto whole = studio.snapshot().front();
    whole.fadeIn = 0.25;
    whole.fadeOut = 0.75;
    if (!studio.editClips({{0, whole}}) || studio.split(0, 1.0) != 1)
        return 523;
    const auto parts = studio.snapshot();
    const auto slipped = studio::slipAudio(parts.front(), 0.75);
    if (slipped.start != parts.front().start || slipped.duration() != parts.front().duration() ||
        slipped.out != whole.out || slipped.in != 0.5)
        return 524;
    const auto rolled = studio::rollAudio(parts[0], parts[1], 1.25);
    if (!rolled || rolled->first.end() != 1.25 || rolled->second.start != 1.25 ||
        rolled->second.end() != whole.end() || rolled->second.in != 0.75)
        return 525;
    int merged = -1;
    if (!studio.healAudioClips(1, 0, merged) || merged != 0 || studio.snapshot() != std::vector<Clip>{whole} ||
        !studio.undo() || studio.snapshot() != parts)
        return 526;
    auto changed = parts[1];
    changed.gain = 0.7f;
    if (!studio.editClips({{1, changed}}) || studio.healAudioClips(0, 1, merged) || studio.snapshot().size() != 2)
        return 527;
    return 0;
}

int exerciseCrossfadeEditing(const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0.5).isNotEmpty()) return 528;
    auto left = session.snapshot().front();
    left.in = 0.1;
    left.out = 0.8;
    auto right = left;
    right.in = 0.2;
    right.out = 0.9;
    int index = -1;
    if (!session.editClips({{0, left}}) || session.pasteClip(right, 0, 2, index).isNotEmpty() || index != 1)
        return 529;
    const auto before = session.snapshot();
    right.start = 1.0;
    if (!session.applyClipDrop({{index, right}}, ClipDropAction::keepOverlap, 0, 0, session.revision(), true))
        return 530;
    const auto faded = session.snapshot();
    if (!studio::hasCrossfade(faded[0], faded[1]) || !near(faded[0].fadeOut, 0.2) ||
        !session.undo() || session.snapshot() != before || !session.redo())
        return 531;
    const auto slipped = studio::slideCrossfade(faded[0], faded[1], 0.05);
    if (!slipped || !studio::hasCrossfade(slipped->first, slipped->second) ||
        !near(slipped->first.end(), 1.25) || !near(slipped->second.start, 1.05) || !near(slipped->second.end(), faded[1].end()) ||
        !session.editClips({{0, slipped->first}, {1, slipped->second}}) || !session.undo() || session.snapshot() != faded)
        return 532;
    return 0;
}

int exerciseBatchTracks(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0.5).isNotEmpty() || session.addTrack({}, false, true) != 1 ||
        session.addTrack({}, true) != 2)
        return 533;
    const auto first = session.arrangement();
    const std::vector selection {first.tracks[0].id, first.tracks[1].id};
    if (!session.setTrackOutput(selection[0], selection[1]) || !session.renameTracks(selection, "Band") ||
        !session.colourTracks(selection, 14) || !session.moveTracks(selection, 1))
        return 534;
    const auto ordered = session.arrangement();
    if (ordered.tracks[0].id != first.tracks[2].id || ordered.tracks[1].name != "Band 1" || ordered.tracks[2].name != "Band 2" ||
        ordered.tracks[1].colourPreset != 14 || ordered.tracks[1].outputGroup != ordered.tracks[2].id ||
        ordered.clips.front().track != 1 || !session.undo() || session.snapshot().front().track != 0 || !session.redo())
        return 535;
    std::vector<juce::Uuid> copies;
    if (session.duplicateTracks({ordered.tracks[1], ordered.tracks[2]}, false, session.revision(), copies).isNotEmpty() ||
        copies.size() != 2)
        return 536;
    const auto doubled = session.arrangement();
    if (doubled.tracks[3].outputGroup != copies[1] || doubled.clips.size() != 2 ||
        doubled.clips.back().track != 3 || doubled.clips.back().source != ordered.clips.front().source)
        return 537;
    if (!session.removeTracks(copies) || session.arrangement().tracks.size() != 3 || !session.undo() ||
        session.arrangement().tracks.size() != 5 ||
        session.duplicateTracks({ordered.tracks[1]}, true, session.revision(), copies).isNotEmpty() ||
        session.arrangement().clips.size() != 2 || session.arrangement().tracks.size() != 6)
        return 538;
    ProjectView view;
    view.hiddenTracks.push_back(selection[1].toString());
    view.trackFolders.push_back({juce::Uuid(), "Band", selection, true, TrackFolder::Size::compact});
    view.trackFolders.push_back({juce::Uuid(), "Empty", {}});
    ProjectLoadInfo info;
    Session reopened;
    const auto file = root.getChildFile("Batch Tracks").getChildFile("Project.udaw");
    if (session.saveProject(file, true, view).isNotEmpty() || reopened.openProject(file, &info).isNotEmpty() ||
        info.view.hiddenTracks != view.hiddenTracks || info.view.trackFolders != view.trackFolders ||
        reopened.arrangement().tracks.size() != 6)
        return 539;
    const auto instrument = first.tracks[2].id;
    MidiClip phrase {juce::Uuid{}, instrument, "Phrase", 2, 4, std::make_shared<MidiPattern>()};
    phrase.drummer = DrummerRegion{};
    phrase.drummer->rhythm = selection[0];
    if (!reopened.putMidiClip(phrase) || reopened.createTrackAlternative(instrument, "Band", false).isNotEmpty())
        return 770;
    phrase.drummer.reset();
    phrase.band = BandDesign{};
    phrase.band->harmony = instrument;
    phrase.band->rhythm = selection[0];
    if (!reopened.putMidiClip(phrase) || !reopened.editAutomation(1, AutomationParameter::gain, 0, 0.72f))
        return 770;
    const auto source = reopened.arrangement();
    const auto copied = Session::copyTracks(source, {selection[0], instrument, selection[1]});
    if (copied.tracks.size() != 3 || copied.tracks[0].id != instrument || copied.clips.size() != 1 ||
        copied.clips.front().track != 1 || copied.midiClips.size() != 1)
        return 771;
    Session destination;
    if (destination.addTrack() != 0) return 772;
    const auto anchor = destination.arrangement().tracks.front().id;
    std::vector<juce::Uuid> inserted;
    if (destination.pasteTracks(copied, anchor, inserted).isNotEmpty() || inserted.size() != 3) return 773;
    const auto pasted = destination.arrangement();
    if (pasted.tracks[3].id != anchor || pasted.tracks[1].id != inserted[1] || pasted.tracks[1].outputGroup != inserted[2] ||
        pasted.tracks[1].automation != source.tracks[1].automation || pasted.clips.size() != 1 ||
        pasted.clips.front().source != source.clips.front().source || pasted.clips.front().track != 1 ||
        pasted.midiClips.size() != 1 || pasted.midiClips.front().id == phrase.id ||
        pasted.midiClips.front().track != inserted.front() || pasted.midiClips.front().beat != phrase.beat ||
        !pasted.midiClips.front().band || pasted.midiClips.front().band->harmony != inserted.front() ||
        pasted.midiClips.front().band->rhythm != inserted[1])
        return 774;
    // A copied comp without its source take must not retain a dangling source badge.
    auto detached = copied;
    detached.midiClips.front().compSource = CompSource{juce::Uuid(), 1, 0};
    Session detachedDestination;
    std::vector<juce::Uuid> detachedTracks;
    if (detachedDestination.pasteTracks(detached, {}, detachedTracks).isNotEmpty() ||
        detachedDestination.arrangement().midiClips.front().compSource || !detachedDestination.undo() ||
        !detachedDestination.redo() || detachedDestination.arrangement().midiClips.front().compSource) return 774;
    auto linked = copied;
    auto take = linked.midiClips.front();
    take.id = juce::Uuid();
    take.takeLane = 1;
    linked.midiClips.front().compSource = CompSource{take.id, 1, 0};
    linked.midiClips.push_back(take);
    auto& variant = linked.trackAlternatives.at(instrument).stored.front();
    auto alternative = std::make_shared<AlternativeContent>(*variant.content);
    // Alternative snapshots replace just the main lane. Take lanes remain on the track.
    alternative->midi.front().compSource = CompSource{take.id, 1, 0};
    variant.content = std::move(alternative);
    Session linkedDestination;
    if (linkedDestination.pasteTracks(linked, {}, detachedTracks).isNotEmpty()) return 774;
    const auto linkedClips = linkedDestination.arrangement().midiClips;
    if (linkedClips.size() != 2 || !linkedClips.front().compSource ||
        linkedClips.front().compSource->id != linkedClips.back().id || linkedClips.back().id == take.id ||
        !linkedDestination.undo() || !linkedDestination.redo()) return 774;
    const auto redoneClips = linkedDestination.arrangement().midiClips;
    if (redoneClips.size() != 2 || !redoneClips.front().compSource ||
        redoneClips.front().compSource->id != linkedClips.back().id) return 774;
    if (linkedDestination.chooseTrackAlternative(detachedTracks.front(), 0).isNotEmpty()) return 774;
    const auto alternativeClips = linkedDestination.arrangement().midiClips;
    const auto recalled = std::find_if(alternativeClips.begin(), alternativeClips.end(),
                                      [](const auto& clip) { return clip.takeLane == 0; });
    if (alternativeClips.size() != 2 || recalled == alternativeClips.end() || !recalled->compSource ||
        recalled->compSource->id != linkedClips.back().id ||
        std::none_of(alternativeClips.begin(), alternativeClips.end(), [&](const auto& clip) {
            return clip.takeLane == 1 && clip.id == recalled->compSource->id;
        })) return 774;
    if (destination.chooseTrackAlternative(inserted.front(), 0).isNotEmpty()) return 774;
    const auto drum = destination.arrangement().midiClips.front();
    if (!drum.drummer || drum.drummer->rhythm != inserted[1] || !destination.undo()) return 774;
    const auto moving = std::vector{inserted[0], inserted[2]};
    if (!destination.canMoveTrackBlock(moving, anchor) || !destination.moveTrackBlock(moving, anchor))
        return 775;
    const auto moved = destination.arrangement();
    if (moved.tracks[0].id != inserted[1] || moved.tracks[1].id != inserted[0] || moved.tracks[2].id != inserted[2] ||
        moved.clips.front().track != 0 || moved.midiClips != pasted.midiClips || !destination.undo() ||
        destination.snapshot() != pasted.clips || !destination.undo() || destination.arrangement().tracks.size() != 1)
        return 776;
    if (!destination.redo() || !destination.setTrackEditLocks({inserted[1]}, EditLock::position) ||
        destination.canMoveTrackBlock(moving, anchor) || destination.moveTrackBlock(moving, anchor))
        return 777;
    const auto row = destination.arrangement().tracks.front().isMidi ? 0 : 1;
    auto automated = destination.arrangement().tracks[static_cast<size_t>(row)];
    if (!automated.isMidi) return 1407;
    const auto effect = PluginRuntime::stockEffects().getFirst();
    const auto instrumentType = PluginRuntime::stockInstruments().getFirst();
    automated.plugins = {{effect.name, effect.createXml()->toString()}};
    automated.instrument = PluginSlot{instrumentType.name, instrumentType.createXml()->toString()};
    const PluginAutomation lane{"test-parameter", {{0, 0.25f}, {1, 0.75f}}};
    automated.plugins.front().automation = automated.instrument->automation = {lane};
    if (!destination.setTrackSettings(row, automated)) return 1407;
    const auto beforeCopy = destination.arrangement();
    if (destination.duplicateTracks({beforeCopy.tracks[static_cast<size_t>(row)]}, true, beforeCopy.revision, inserted).isNotEmpty())
        return 1407;
    const auto settings = destination.arrangement();
    const auto& copy = settings.tracks[static_cast<size_t>(row + 1)];
    if (!copy.instrument || !copy.instrument->automation.empty() || copy.plugins.size() != 1 ||
        !copy.plugins.front().automation.empty() || settings.tracks[static_cast<size_t>(row)].plugins.front().automation.empty() ||
        settings.tracks[static_cast<size_t>(row)].instrument->automation.empty()) return 1407;
    return 0;
}

int exerciseClipGroups(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty() || session.addTrack({}, true) != 1 || session.duplicate(0) != 1)
        return 540;
    const auto group = juce::Uuid();
    auto clips = session.snapshot();
    clips[0].clipGroup = clips[1].clipGroup = group;
    if (!session.editClips({{0, clips[0]}, {1, clips[1]}}) || studio::groupedAudioClips(session.snapshot(), 0) != std::vector{1, 0})
        return 541;
    std::vector<int> pasted;
    if (session.pasteClips(clips, 0, 6, pasted).isNotEmpty() || pasted != std::vector{2, 3})
        return 542;
    clips = session.snapshot();
    const auto copiedGroup = clips[2].clipGroup;
    if (copiedGroup.isNull() || copiedGroup == group || clips[3].clipGroup != copiedGroup ||
        !session.undo() || session.snapshot().size() != 2 || !session.redo())
        return 543;
    const auto track = session.arrangement().tracks[1].id;
    const auto pattern = std::make_shared<MidiPattern>();
    MidiClip first {juce::Uuid{}, track, "First", 0, 4, pattern};
    MidiClip second {juce::Uuid{}, track, "Second", 4, 4, pattern};
    first.clipGroup = second.clipGroup = juce::Uuid();
    if (!session.editMidiClips({first, second}, {}))
        return 544;
    ProjectView view;
    view.suspendClipGroups = true;
    ProjectLoadInfo info;
    Session reopened;
    const auto file = root.getChildFile("Clip Groups").getChildFile("Project.udaw");
    if (session.saveProject(file, true, view).isNotEmpty() || reopened.openProject(file, &info).isNotEmpty() ||
        !info.view.suspendClipGroups || reopened.snapshot()[3].clipGroup != copiedGroup ||
        studio::groupedMidiClips(reopened.arrangement().midiClips, first) != std::vector{second.id, first.id} ||
        !reopened.undo() || !reopened.arrangement().midiClips.empty())
        return 545;

    Session linked;
    if (linked.importAudio(audio, 0).isNotEmpty() || linked.addTrack() != 1 ||
        linked.appendAudio(audio, 1).isNotEmpty()) return 546;
    auto original = linked.arrangement();
    const auto firstTrack = original.tracks[0].id, secondTrack = original.tracks[1].id;
    original.clips[0].clipGroup = original.clips[1].clipGroup = group;
    if (!linked.editClips({{0, original.clips[0]}, {1, original.clips[1]}}) ||
        !linked.setLinkedTracks(firstTrack, {firstTrack, secondTrack}, linked.revision()) ||
        linked.saveLinkedComp(firstTrack, "Grouped take").isNotEmpty()) return 546;
    const auto source = linked.arrangement();
    std::vector<juce::Uuid> tracks;
    if (linked.duplicateTracks(source.tracks, false, source.revision, tracks).isNotEmpty() || tracks.size() != 2)
        return 546;
    const auto installed = linked.snapshot();
    if (installed.size() != 4 || installed[2].clipGroup.isNull() ||
        installed[2].clipGroup == group || installed[2].clipGroup != installed[3].clipGroup) return 546;

    const auto path = root.getChildFile("Linked comp copy").getChildFile("Project.udaw");
    Session onDisk;
    if (linked.saveProject(path).isNotEmpty() || onDisk.openProject(path).isNotEmpty() ||
        onDisk.recallLinkedComp(tracks.front(), "Grouped take").isNotEmpty()) return 546;
    const auto recalled = onDisk.snapshot();
    if (recalled.size() != 4 || recalled[0].clipGroup != group || recalled[1].clipGroup != group ||
        recalled[2].clipGroup != installed[2].clipGroup || recalled[3].clipGroup != installed[2].clipGroup ||
        !onDisk.undo() || !onDisk.redo() || onDisk.snapshot()[3].clipGroup != installed[2].clipGroup)
        return 546;
    return 0;
}

int exerciseReusableSection(const juce::File& root, const juce::File& audio)
{
    Session source;
    if (source.importAudio(audio, 0.25).isNotEmpty() || source.addTrack({}, true) != 1) return 616;
    const auto track = source.arrangement().tracks[1].id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 0.5;
    pattern->notes = {{0.125, 0.25, 60, 100, 1}};
    if (!source.putMidiClip({juce::Uuid(), track, "Phrase", 1, 0.5, pattern}) ||
        !source.editAutomation(0, AutomationParameter::gain, 0.625, 0.7f)) return 617;
    const auto file = root.getChildFile("Reusable Sections").getChildFile("Verse.udawsection");
    if (source.saveReusableSection(file, {0.5, 0.875}).isNotEmpty()) return 618;
    Session::TimeClipboard saved;
    if (Session::readReusableSection(file, saved).isNotEmpty() || saved.range != TimeRange{0.5, 0.875}) return 619;
    Session destination;
    if (destination.pasteTime(saved, 2, true).isNotEmpty()) return 620;
    const auto project = destination.arrangement();
    if (project.tracks.size() != 2 || project.clips.size() != 1 || project.midiClips.size() != 1 ||
        !near(project.clips[0].start, 2) || !near(project.clips[0].in, 0.25) || !near(project.clips[0].duration(), 0.375) ||
        !near(project.midiClips[0].beat, 4) || project.midiClips[0].pattern->notes != pattern->notes ||
        project.markers != std::vector<TimelineMarker>{{"Verse", 2, 2.375}} ||
        std::none_of(project.tracks[0].automation[0].begin(), project.tracks[0].automation[0].end(), [](const auto& point) {
            return point.time == 2.125 && point.value == 0.7f;
        }) || !destination.undo() || !destination.arrangement().tracks.empty()) return 621;
    return 0;
}

int exerciseLinkedMidi(const juce::File& root)
{
    Session session;
    if (session.addTrack({}, true) != 0) return 608;
    const auto track = session.arrangement().tracks.front().id;
    auto phrase = std::make_shared<MidiPattern>();
    phrase->notes = {{0.1, 0.5, 60, 100, 1}};
    const MidiClip original {juce::Uuid(), track, "Phrase", 0, 4, phrase};
    if (!session.putMidiClip(original)) return 609;
    const auto linked = session.duplicateLinkedMidiClip(original.id);
    if (!linked || !session.setClipEditLocks({}, {*linked}, EditLock::all)) return 610;
    auto parts = session.arrangement().midiClips;
    auto edited = std::make_shared<MidiPattern>(*phrase);
    edited->notes[0].key = 65;
    parts[0].pattern = edited;
    if (session.putMidiClip(parts[0]) || !session.setClipEditLocks({}, {*linked}, EditLock::none) || !session.putMidiClip(parts[0])) return 611;
    const auto changed = session.arrangement().midiClips;
    if (changed.size() != 2 || changed[1].beat != 4 || changed[0].patternLink.isNull() || changed[0].patternLink != changed[1].patternLink ||
        changed[0].pattern != changed[1].pattern || changed[1].pattern->notes[0].key != 65 ||
        !session.undo() || session.arrangement().midiClips[1].pattern->notes[0].key != 60 || !session.redo()) return 612;
    const auto file = root.getChildFile("Linked Patterns").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 613;
    const auto restored = reopened.arrangement().midiClips;
    if (restored.size() != 2 || restored[0].pattern != restored[1].pattern || !reopened.makeMidiPatternIndependent(*linked)) return 614;
    parts = reopened.arrangement().midiClips;
    parts[1].pattern = phrase;
    if (!reopened.putMidiClip(parts[1]) || reopened.arrangement().midiClips[0].pattern->notes[0].key != 65) return 615;
    const auto project = session.arrangement();
    std::vector<juce::Uuid> copies;
    if (session.duplicateTracks({project.tracks.front()}, false, project.revision, copies).isNotEmpty() ||
        session.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 1408;
    parts = reopened.arrangement().midiClips;
    if (parts.size() != 4 || parts[2].patternLink.isNull() || parts[2].patternLink == parts[0].patternLink ||
        parts[2].patternLink != parts[3].patternLink) return 1408;
    parts[2].pattern = phrase;
    if (!reopened.putMidiClip(parts[2])) return 1408;
    parts = reopened.arrangement().midiClips;
    if (parts[3].pattern->notes.front().key != 60 || parts[0].pattern->notes.front().key != 65 ||
        parts[1].pattern->notes.front().key != 65) return 1408;
    return 0;
}

int exerciseMidiNoteTools(const juce::File& root)
{
    MidiPattern pattern;
    pattern.notes = {{0.1, 0.29, 60, 100, 1}, {0.6, 0.11, 62, 60, 1}, {3.8, 0.2, 67, 110, 2}};
    const auto third = pattern.notes.back();
    studio::quantizeMidiNotes(pattern, {0}, 0.25, 0.5, studio::MidiQuantize::both);
    if (!near(pattern.notes[0].beat, 0.05) || !near(pattern.notes[0].beat + pattern.notes[0].length, 0.445) ||
        !near(pattern.notes[1].beat, 0.6) || !pattern.valid()) return 604;
    studio::legatoMidiNotes(pattern, {0});
    if (!near(pattern.notes[0].length, pattern.notes[1].beat - pattern.notes[0].beat)) return 605;
    studio::adjustMidiVelocity(pattern, {0}, 1.2, 10);
    if (pattern.notes[0].velocity != 127 || pattern.notes[1].velocity != 60) return 606;
    juce::Random random(73);
    const auto reference = pattern.notes[1];
    studio::humanizeMidiNotes(pattern, {1}, 0.04, 5, random);
    if (std::abs(pattern.notes[1].beat - reference.beat) > 0.04 ||
        std::abs(pattern.notes[1].velocity - reference.velocity) > 5 || pattern.notes.back() != third || !pattern.valid()) return 607;
    MidiPattern chords;
    chords.notes = {{0.29, 0.3, 67, 99, 1}, {0.29, 0.3, 60, 110, 1}, {0.75, 0.2, 72, 96, 1}};
    studio::strumMidiNotes(chords, {0, 1}, {.spread = 0.04});
    if (!near(chords.notes[1].beat, 0.29) || !near(chords.notes[0].beat, 0.33) || !near(chords.notes[2].beat, 0.75) ||
        !chords.valid()) return 1188;
    const auto captured = studio::MidiGroove::capture(chords, {1}, 0.25);
    const auto file = root.getChildFile("Practice.udaw-groove");
    if (!captured || !captured->save(file)) return 1189;
    const auto loaded = studio::MidiGroove::load(file);
    if (!loaded || loaded->offsets.size() != captured->offsets.size() || !loaded->offsets[1] ||
        !near(*loaded->offsets[1], *captured->offsets[1])) return 1190;
    MidiPattern aligned;
    aligned.notes = {{0.25, 0.25, 60, 100, 1}, {0.75, 0.25, 63, 90, 1}};
    loaded->apply(aligned, {}, 0.5);
    if (!near(aligned.notes[0].beat, 0.27) || !near(aligned.notes[1].beat, 0.75) || !aligned.valid()) return 1191;
    return exerciseMidiTimingTransforms(root);
}
}
