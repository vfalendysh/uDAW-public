#include "Editor.h"
#include "../CompTransitions.h"
#include "../EditLockChecks.h"
#include "../RecordingEditDialog.h"

namespace studio::app
{
std::optional<Clip> Editor::selectedTake() const
{
    const auto clips = session.snapshot();
    if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(clips.size())) ||
        clips[static_cast<size_t>(timeline.selected)].lane <= 0)
        return {};
    return clips[static_cast<size_t>(timeline.selected)];
}

std::optional<std::pair<int, int>> Editor::compTransitionPair(const Arrangement& project) const
{
    const auto selected = timeline.selection();
    if (selected.size() != 2 || selected.front() < 0 || selected.back() >= static_cast<int>(project.clips.size())) return {};
    auto left = selected.front(), right = selected.back();
    if (project.clips[static_cast<size_t>(left)].start > project.clips[static_cast<size_t>(right)].start) std::swap(left, right);
    const auto& first = project.clips[static_cast<size_t>(left)];
    const auto& last = project.clips[static_cast<size_t>(right)];
    if (!studio::compNeighbors(first, last)) return {};
    if (std::none_of(project.clips.begin(), project.clips.end(), [&](const auto& clip) {
            return clip.track == first.track && clip.lane > 0 && (clip.source == first.source || clip.source == last.source);
        })) return {};
    return std::pair{left, right};
}

void Editor::showCompTransition()
{
    const auto project = session.arrangement();
    const auto pair = compTransitionPair(project);
    if (!pair || !clipEditingAllowed(true)) return;
    const auto [left, right] = *pair;
    const auto& first = project.clips[static_cast<size_t>(left)];
    const auto& last = project.clips[static_cast<size_t>(right)];
    const auto center = (first.end() + last.start) * 0.5;
    const auto fade = std::max(0.0, first.end() - last.start);
    auto form = std::make_unique<RecordingEditDialog>("Comp transition", "Set the join between two selected comp clips.",
        "Crossfade (ms)", juce::String(fade * 1000, 3), 12, "0123456789.", "Apply");
    form->addMode("Boundary", {tr("Keep current boundary"), tr("Move to playhead")}, {});
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision, left, right, first, last,
                      center, playhead = session.position()](juce::String input, int mode, juce::String) -> juce::String {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision || editor->session.hasRecording())
            return "The clips changed before the transition could be applied.";
        const auto value = input.getDoubleValue();
        if (input.containsOnly("0123456789.") && input.containsAnyOf("0123456789") &&
            input.indexOfChar('.') == input.lastIndexOfChar('.'))
        {
            const auto edit = studio::compTransition(first, last, mode == 2 ? playhead : center, value / 1000.0,
                                                      editor->session.arrangement().timing());
            if (edit)
            {
                if (editor->session.editClips({{left, edit->first}, {right, edit->second}})) editor->midiEdited();
                return {};
            }
        }
        return "Choose a boundary and crossfade within the available take audio.";
    };
    launchRecordingEdit("Comp transition", std::move(form));
}

void Editor::clearAudition()
{
    endInlineTakeAudition();
    const auto audioAudition = std::exchange(auditionClip, -1);
    const auto midiAudition = std::exchange(auditionMidiClip, std::nullopt);
    if (audioAudition >= 0 || midiAudition)
        session.auditionTake(-1, 0);
}

void Editor::auditionSelectedTake()
{
    const auto clip = selectedTake();
    if (!clip)
        return;
    if (auditionClip == timeline.selected)
    {
        clearAudition();
        setStatus("Audition ended.");
        return;
    }
    clearAudition();
    auditionClip = timeline.selected;
    session.auditionTake(clip->track, clip->lane);
    session.seek(clip->start);
    if (!session.isPlaying()) togglePlayback();
    setStatus(clip->name.isEmpty() ? trf("Auditioning take {0}.", {juce::String(clip->lane)}) :
                                    trf("Auditioning {0}.", {clip->name}));
}

void Editor::commitSelectedTake(bool useRange)
{
    commitTake(timeline.selected, useRange ? bar.range : TimeRange{});
}

void Editor::confirmFlattenComp()
{
    if (!enabledCommand(trackFlattenComp)) return;
    const auto project = session.arrangement();
    const auto& track = project.tracks[static_cast<size_t>(timeline.selectedTrack)];
    confirming = true;
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Flatten comp?"),
        track.name + "\n\n" + tr("Remove the takes fully covered by the main lane? The comp and any other takes stay in place. You can undo this edit."),
        tr("Flatten"), tr("Cancel"), this, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<Editor>(this), id = track.id, revision = project.revision](int result) {
                auto* editor = safe.getComponent();
                if (!editor) return;
                editor->confirming = false;
                if (result == 0) return;
                if (!editor->session.flattenComp(id, revision))
                {
                    editor->setStatus("The comp changed before it could be flattened.");
                    return;
                }
                editor->clearAudition();
                editor->timeline.select(-1, editor->trackIndex(id));
                editor->midiEdited();
                editor->setStatus("Flattened the comp.");
            }));
}

void Editor::commitTake(int index, TimeRange range)
{
    if (!session.compTake(index, range))
    {
        setStatus("The ruler range needs to overlap the take.");
        return;
    }
    clearAudition();
    const auto clip = session.snapshot().back();
    timeline.select(static_cast<int>(session.snapshot().size()) - 1, clip.track);
    refreshDirty();
    fitTimeline();
    setStatus("Take added to the track's main lane.");
}

void Editor::auditionMidiTake(const MidiClip& clip)
{
    const auto alreadyAuditioning = auditionMidiClip == clip.id;
    clearAudition();
    if (alreadyAuditioning)
    {
        setStatus("Audition ended.");
        return;
    }
    const auto row = trackIndex(clip.track);
    if (row < 0 || clip.takeLane <= 0) return;
    auditionMidiClip = clip.id;
    session.auditionTake(row, clip.takeLane);
    session.seek(session.arrangement().timing().timeAtQuarter(clip.beat));
    if (!session.isPlaying()) togglePlayback();
    setStatus(trf("Auditioning {0}.", {clip.name}));
}

void Editor::commitMidiTake(const juce::Uuid& id, TimeRange range)
{
    const auto take = findMidiClip(id);
    if (!take) return;
    const auto comp = session.compMidiTake(id, range);
    if (!comp)
    {
        setStatus("Choose a range that overlaps the take and can replace the main lane.");
        return;
    }
    clearAudition();
    timeline.selectMidi(*comp, trackIndex(take->track));
    midiEdited();
    setStatus("Take added to the track's main lane.");
}

bool Editor::hasManagedTakes(const Arrangement& project, int row)
{
    if (!juce::isPositiveAndBelow(row, project.tracks.size()) || project.tracks[static_cast<size_t>(row)].frozen) return false;
    const auto id = project.tracks[static_cast<size_t>(row)].id;
    return std::any_of(project.clips.begin(), project.clips.end(), [&](const Clip& clip) { return clip.track == row && clip.lane > 0; }) ||
           std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) { return clip.track == id && clip.takeLane > 0; });
}

std::vector<ManagedTake> Editor::managedTakes(const Arrangement& project, int row)
{
    std::vector<ManagedTake> takes;
    if (!juce::isPositiveAndBelow(row, project.tracks.size())) return takes;
    const auto id = project.tracks[static_cast<size_t>(row)].id;
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& clip = project.clips[static_cast<size_t>(i)];
        if (clip.track == row && clip.lane > 0)
            takes.push_back({i, clip.lane, juce::Uuid::null(), clip.name, {clip.start, clip.end()},
                             !studio::lockedClip(project, clip, false), !studio::lockedClip(project, clip), clip.starred});
    }
    const auto timing = project.timing();
    for (const auto& clip : project.midiClips)
        if (clip.track == id && clip.takeLane > 0)
            takes.push_back({-1, clip.takeLane, clip.id, clip.name, {timing.midiTimeAtQuarter(clip.beat), timing.midiTimeAtQuarter(clip.end())},
                             !studio::lockedClip(project, clip, false), !studio::lockedClip(project, clip), clip.starred});
    std::stable_sort(takes.begin(), takes.end(), [](const auto& a, const auto& b) {
        return std::pair{a.lane, a.range.start} < std::pair{b.lane, b.range.start};
    });
    return takes;
}

TimeRange Editor::takeComparisonRange(const juce::Uuid& track) const
{
    const auto& rows = timeline.rangeTracks;
    return timeline.hasEditRange() && std::find(rows.begin(), rows.end(), track) != rows.end() ? timeline.editRange : bar.range;
}

std::optional<Editor::InlineTakeTarget> Editor::findInlineTake(const std::vector<ManagedTake>& takes, int lane, TimeRange phrase) const
{
    const auto selected = [this](const ManagedTake& take) {
        return take.index >= 0 ? take.index == timeline.selected : timeline.selectedMidi == take.midi;
    };
    std::optional<InlineTakeTarget> best;
    for (const auto& take : takes)
    {
        if (take.lane != lane) continue;
        const auto span = phrase.valid() ? TimeRange{std::max(phrase.start, take.range.start), std::min(phrase.end, take.range.end)}
                                         : take.range;
        if (selected(take)) return InlineTakeTarget{take, span};
        if (!best || (phrase.valid() && span.length() > best->span.length()))
            best = InlineTakeTarget{take, span};
    }
    return best;
}

bool Editor::setTakeStar(const ManagedTake& take)
{
    bool changed = false;
    if (take.index >= 0)
    {
        auto clip = session.snapshot()[static_cast<size_t>(take.index)];
        clip.starred = !take.starred;
        changed = session.editClips({{take.index, std::move(clip)}});
    }
    else if (auto clip = findMidiClip(take.midi))
    {
        clip->starred = !take.starred;
        changed = session.putMidiClip(*clip);
    }
    if (changed) midiEdited();
    return changed;
}

bool Editor::endInlineTakeAudition()
{
    const auto active = std::exchange(inlineTakeAudition, std::nullopt);
    if (!active) return false;
    session.endTakeRangeAudition();
    if (const auto header = takeHeaders.find(*active); header != takeHeaders.end())
        header->second->setAuditioning(false);
    return true;
}

void Editor::toggleInlineTakes(int row)
{
    if (session.hasRecording() || timeline.takeLaneCount(row) == 0) return;
    if (inlineTakeAudition && inlineTakeAudition->first == timeline.trackId(row)) endInlineTakeAudition();
    timeline.toggleTakes(row);
    updateControls();
}

void Editor::runInlineTakeAction(const TakeLaneKey& key, InlineTakeAction action)
{
    const auto row = trackIndex(key.first);
    if (session.hasRecording() || !timeline.visibleTakeLanes(row).contains(key.second)) return;
    if (action == InlineTakeAction::audition && inlineTakeAudition == key)
    {
        endInlineTakeAudition();
        return;
    }
    const auto project = session.arrangement();
    const auto target = findInlineTake(managedTakes(project, row), key.second, takeComparisonRange(key.first));
    if (!target) return;
    const auto& take = target->take;
    if (action == InlineTakeAction::star)
    {
        if (take.editable && setTakeStar(take))
            setStatus(take.starred ? "Unstarred the take." : "Starred the take.");
        return;
    }
    if (!target->span.valid()) return;
    if (action == InlineTakeAction::comp)
    {
        if (!take.removable) return;
        clearAudition();
        if (take.index >= 0) commitTake(take.index, target->span);
        else commitMidiTake(take.midi, target->span);
        return;
    }
    if (!devices.getCurrentAudioDevice())
    {
        setStatus("Choose an available playback device.");
        return;
    }
    if (!inlineTakeAudition) clearAudition();
    if (!session.auditionTakeRange(row, take.lane, target->span, false, project.revision))
    {
        setStatus("Stop scene playback before auditioning a take.");
        return;
    }
    if (inlineTakeAudition)
        if (const auto previous = takeHeaders.find(*inlineTakeAudition); previous != takeHeaders.end())
            previous->second->setAuditioning(false);
    inlineTakeAudition = key;
    if (const auto next = takeHeaders.find(key); next != takeHeaders.end())
        next->second->setAuditioning(true);
    setStatus(trf("Auditioning {0}.", {TakeManagerView::title(take)}));
}

void Editor::syncTakeHeaders(const Arrangement& project, bool taking)
{
    std::erase_if(takeHeaders, [this](const auto& entry) {
        const auto& [track, lane] = entry.first;
        return !timeline.visibleTakeLanes(trackIndex(track)).contains(lane);
    });
    for (int row = 0; row < timeline.trackCount(); ++row)
    {
        const auto& lanes = timeline.visibleTakeLanes(row);
        if (lanes.empty()) continue;
        const auto& track = project.tracks[static_cast<size_t>(row)];
        const auto takes = managedTakes(project, row);
        const auto phrase = takeComparisonRange(track.id);
        for (const auto lane : lanes)
        {
            const auto target = findInlineTake(takes, lane, phrase);
            if (!target) continue;
            const TakeLaneKey key{track.id, lane};
            auto& header = takeHeaders[key];
            if (!header)
            {
                header = std::make_unique<TakeLaneHeader>();
                header->menuRequested = [this, owner = track.id] {
                    if (const auto row = trackIndex(owner); row >= 0) showTrackMenu(row);
                };
                header->audition.onClick = [this, key] { runInlineTakeAction(key, InlineTakeAction::audition); };
                header->star.onClick = [this, key] { runInlineTakeAction(key, InlineTakeAction::star); };
                header->comp.onClick = [this, key] { runInlineTakeAction(key, InlineTakeAction::comp); };
                header->scroll = [this](const juce::MouseWheelDetails& wheel) {
                    viewport.setViewPosition(viewport.getViewPositionX(),
                        viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
                };
                headers.addAndMakeVisible(*header);
            }
            const auto active = inlineTakeAudition == key;
            const auto available = !taking && target->span.valid();
            header->update(TakeManagerView::title(target->take), trackColour(track), lane != *lanes.rbegin() || !timeline.analysisBounds(row).isEmpty(),
                           target->take.starred, active || available, !taking && target->take.editable,
                           available && target->take.removable);
            header->setAuditioning(active);
        }
    }
}

void Editor::showTakePicker(std::optional<CompSource> source, double length)
{
    const auto project = session.arrangement();
    const auto row = timeline.selectedTrack;
    if (session.hasRecording()) return;
    if (!hasManagedTakes(project, row))
    {
        if (source) setStatus("The source take is unavailable.");
        return;
    }
    const auto& track = project.tracks[static_cast<size_t>(row)];
    endInlineTakeAudition();
    auto takes = managedTakes(project, row);
    TimeRange sourcePhrase;
    const auto timing = project.timing();
    const auto selected = std::find_if(takes.begin(), takes.end(), [&](const auto& take) {
        if (!source) return take.index >= 0 ? take.index == timeline.selected : timeline.selectedMidi == take.midi;
        if (take.lane != source->lane) return false;
        TimeRange span;
        if (take.index >= 0)
        {
            const auto& clip = project.clips[static_cast<size_t>(take.index)];
            if (clip.source->id != source->id) return false;
            const auto begin = clip.start + source->offset - clip.in;
            span = {begin, begin + length};
        }
        else
        {
            if (take.midi != source->id) return false;
            const auto clip = findMidiClip(take.midi);
            if (!clip) return false;
            const auto first = clip->beat + source->offset;
            span = {timing.midiTimeAtQuarter(first), timing.midiTimeAtQuarter(first + length)};
        }
        sourcePhrase = {std::max(take.range.start, span.start), std::min(take.range.end, span.end)};
        return sourcePhrase.valid();
    });
    if (source && selected == takes.end())
    {
        setStatus("The source take is unavailable.");
        return;
    }
    auto phrase = source ? sourcePhrase : takeComparisonRange(track.id);
    if (!phrase.valid() && selected != takes.end()) phrase = selected->range;
    if (!phrase.valid() && juce::isPositiveAndBelow(timeline.selected, project.clips.size()))
    {
        const auto& clip = project.clips[static_cast<size_t>(timeline.selected)];
        if (clip.track == row) phrase = {clip.start, clip.end()};
    }
    if (!phrase.valid())
        if (const auto midi = findMidiClip(timeline.selectedMidi); midi && midi->track == track.id)
        {
            const auto timing = project.timing();
            phrase = {timing.midiTimeAtQuarter(midi->beat), timing.midiTimeAtQuarter(midi->end())};
        }
    const auto preferred = selected == takes.end() ? static_cast<int>(takes.size()) - 1 : static_cast<int>(selected - takes.begin());
    auto form = std::make_unique<TakeManagerView>(track.name, phrase);
    const juce::Component::SafePointer<TakeManagerView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto revision = std::make_shared<uint64_t>(project.revision);
    const auto valid = [safe, view, revision] {
        if (!safe || !view) return false;
        if (!safe->session.hasRecording() && safe->session.revision() == *revision) return true;
        view->setStatus("The project changed. Reopen Manage takes to continue.");
        return false;
    };
    const auto reload = [safe, view, revision, id = track.id](const char* status) {
        if (!safe || !view) return;
        const auto updated = safe->session.arrangement();
        *revision = updated.revision;
        view->setTakes(managedTakes(updated, safe->trackIndex(id)), view->selectedRow());
        view->setStatus(status);
    };
    form->setTakes(std::move(takes), preferred);
    form->onPlay = [safe, view, valid, revision, row](ManagedTake take, TimeRange span, bool repeat) {
        if (!valid()) return false;
        if (!safe->devices.getCurrentAudioDevice())
        {
            view->setStatus("Choose an available playback device.");
            return false;
        }
        safe->clearAudition();
        const auto started = safe->session.auditionTakeRange(row, take.lane, span, repeat, *revision);
        if (started)
            view->setStatus(trf("Auditioning {0}.", {TakeManagerView::title(take)}));
        else view->setStatus("Stop scene playback before auditioning a take.");
        return started;
    };
    form->stopPreview = [safe] { if (safe) safe->session.endTakeRangeAudition(); };
    form->onRename = [safe, valid, reload](ManagedTake take, juce::String name) {
        if (!valid() || !take.editable || name.isEmpty()) return;
        bool changed = false;
        if (take.index >= 0)
        {
            auto clip = safe->session.snapshot()[static_cast<size_t>(take.index)];
            clip.name = name;
            changed = safe->session.editClips({{take.index, std::move(clip)}});
        }
        else if (auto clip = safe->findMidiClip(take.midi))
        {
            clip->name = name;
            changed = safe->session.putMidiClip(*clip);
        }
        if (changed) safe->midiEdited();
        reload(changed ? "Renamed the take." : "Could not rename the take.");
    };
    form->onStar = [safe, valid, reload](ManagedTake take) {
        if (!valid() || !take.editable) return;
        const auto changed = safe->setTakeStar(take);
        reload(changed ? (take.starred ? "Unstarred the take." : "Starred the take.") : "Could not change the take star.");
    };
    form->onUse = [safe, view, valid, revision, reload](ManagedTake take, TimeRange span) {
        if (!valid() || !take.editable) return;
        safe->session.endTakeRangeAudition();
        view->setPreviewActive(false);
        if (take.index >= 0) safe->commitTake(take.index, span);
        else safe->commitMidiTake(take.midi, span);
        reload(safe->session.revision() != *revision ? "Take added to the track's main lane." : "Could not use the take in the comp.");
    };
    form->onRemove = [safe, view, valid, reload, row](ManagedTake take) {
        if (!valid() || !take.removable) return;
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Delete take?"),
            TakeManagerView::title(take) + "\n\n" + tr("Remove this take from the track? You can undo this edit."),
            tr("Delete"), tr("Cancel"), view.getComponent(), juce::ModalCallbackFunction::create([safe, view, valid, reload, row, take](int answer) {
                if (!answer || !valid()) return;
                safe->session.endTakeRangeAudition();
                view->setPreviewActive(false);
                safe->clearAudition();
                const auto removed = take.index >= 0 ? safe->session.removeClips({take.index}, RippleMode::off) :
                                                       safe->session.removeMidiClip(take.midi);
                if (removed)
                {
                    safe->timeline.select(-1, row);
                    safe->midiEdited();
                }
                reload(removed ? "Deleted the take." : "Could not delete the take.");
            }));
    };
    launchRecordingEdit("Manage takes", std::move(form));
    if (source && view) view->auditionSelected();
}
}
