#include "Editor.h"
#include "EditorProjectJobs.h"

namespace studio::app
{
void Editor::toggleFreeze()
{
    const auto track = selectedTrackData();
    if (!track || session.isPlaying())
        return;
    const auto index = timeline.selectedTrack;
    if (track->frozen)
    {
        if (!session.unfreezeTrack(index)) return;
        setStatus(trf("Unfroze {0}.", {track->name}));
    }
    else
    {
        if (exportJob || projectOpenJob) return;
        auto job = std::make_unique<ExportJob>();
        job->freeze = std::make_unique<Session::FreezeRequest>();
        if (const auto error = session.prepareFreeze(index, *job->freeze); error.isNotEmpty())
            return setStatus(error);
        launchExport(std::move(job));
        return;
    }
    clearAudition();
    timeline.select(-1, index);
    refreshDirty();
    fitTimeline();
}

void Editor::chooseTrackColour()
{
    if (session.hasRecording()) return;
    const auto track = masterSelected ? std::optional{session.arrangement().master} : selectedTrackData();
    if (!track) return;
    auto& header = masterSelected ? masterHeader : *trackHeaders[static_cast<size_t>(timeline.selectedTrack)];
    auto picker = std::make_unique<TrackColourPicker>(track->colourPreset);
    auto selection = masterSelected ? std::vector{track->id} : timeline.trackSelection();
    picker->chosen = [safe = juce::Component::SafePointer<Editor>(this), selected = std::move(selection)](int preset) {
        auto* editor = safe.getComponent();
        if (!editor) return;
        if (!editor->session.colourTracks(selected, preset)) return;
        editor->refreshDirty();
        editor->updateControls();
        editor->timeline.repaint();
    };
    juce::CallOutBox::launchAsynchronously(std::move(picker),
        header.getScreenBounds().withWidth(72), nullptr);
}

RecordingInput Editor::newAudioTrackInput()
{
    if (appPreferences.useDefaultRecordingInput)
    {
        const auto input = appPreferences.defaultRecordingInput;
        probeRecordingInput(input.device);
        return input;
    }
    inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
    return inputProblem(RecordingDevices::defaultInput, 0).isEmpty() ? RecordingInput{} : RecordingInput{juce::String{}};
}

void Editor::addTrack(bool midi, bool group, bool drums)
{
    const auto audio = !midi && !group && !drums;
    const auto input = audio ? newAudioTrackInput() : RecordingInput{juce::String{}};
    const auto track = session.addTrack(input.device, midi, group, drums, input.channel, input.stereo, input.duplicate);
    if (track < 0)
        return;
    timeline.select(-1, track);
    fitTimeline();
    scrollTrackIntoView(track);
    refreshDirty();
    if (audio && appPreferences.useDefaultRecordingInput)
        if (const auto problem = inputProblem(input.device, input.channel, input.usesInputPair()); problem.isNotEmpty())
            setStatus(trf("Default recording input needs attention: {0}", {tr(problem)}));
    if (drums) openDrumEditor(track);
}

void Editor::addSynthTrack()
{
    const auto index = session.addSynthTrack(session.position());
    if (index < 0)
    {
        setStatus("Could not add a synth track. Check the track and pattern limits.");
        return;
    }
    timeline.select(-1, index);
    midiEdited();
    scrollTrackIntoView(index);
    setStatus("Added a synth track with a four-bar tone. Open Track Settings to shape its sound.");
}

void Editor::addSequencerTrack(const juce::PluginDescription& description, TrackBadge badge,
                       const char* clipName, int gateNote, int bars,
                       std::optional<double> at, const juce::String& name)
{
    juce::String error;
    auto instrument = loadNewPlugin(description, session.sampleRate(), true, error);
    if (!instrument.live)
    {
        setStatus(error.isNotEmpty() ? error : trf("Could not open {0}.", {tr(description.name)}));
        return;
    }

    const auto project = session.arrangement();
    const auto timing = project.timing();
    const auto bar = std::floor(timing.barAtTime(at.value_or(session.position())) + 1.0e-9);
    const auto length = timing.quarterAtBar(bar + bars) - timing.quarterAtBar(bar);
    const auto start = std::clamp(timing.quarterAtBar(bar), 0.0, timing.quarterAtTime(Session::maxTime) - length);
    Arrangement starter;
    auto& track = starter.tracks.emplace_back();
    track.name = name.isEmpty() ? tr(description.name) : name;
    track.badge = badge;
    track.isMidi = true;
    track.instrument = std::move(instrument);
    auto gate = std::make_shared<MidiPattern>();
    gate->beats = length;
    gate->notes.push_back({0, length, gateNote, 100, 1});
    starter.midiClips.push_back({juce::Uuid{}, track.id, tr(clipName), start, length, std::move(gate)});
    std::vector<juce::Uuid> added;
    if (const auto failure = session.pasteTracks(std::move(starter), {}, added); failure.isNotEmpty())
    {
        setStatus(failure);
        return;
    }
    const auto index = static_cast<int>(project.tracks.size());
    timeline.select(-1, index);
    midiEdited();
    scrollTrackIntoView(index);
    if (const auto created = selectedTrackData(); !at && created && created->instrument)
        editChannelPlugin(*created, *created->instrument);
}

void Editor::removeSelectedTrack()
{
    const auto project = session.arrangement();
    const auto selected = timeline.selectedTrack;
    if (!juce::isPositiveAndBelow(selected, static_cast<int>(project.tracks.size())) || session.hasRecording())
        return;
    const auto selection = timeline.trackSelection();
    if (selection.size() > 1)
    {
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Delete selected tracks?"),
            trf("Delete {0} selected tracks and their clips? You can undo this edit.", {juce::String(static_cast<int>(selection.size()))}),
            tr("Delete Tracks"), tr("Cancel"), this,
            juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), selection, selected](int result) {
                auto* editor = safe.getComponent();
                if (!editor || result != 1 || !editor->session.removeTracks(selection)) return;
                editor->clearAudition();
                const auto remaining = static_cast<int>(editor->session.arrangement().tracks.size());
                editor->timeline.select(-1, std::min(selected, remaining - 1));
                editor->midiEdited();
            }));
        return;
    }
    const auto& track = project.tracks[static_cast<size_t>(selected)];
    const auto hasMembers = track.isGroup && std::any_of(project.tracks.begin(), project.tracks.end(),
        [&](const Track& item) { return item.outputGroup == track.id; });
    const auto hasSends = track.isGroup && std::any_of(project.tracks.begin(), project.tracks.end(), [&](const Track& item) {
        return std::any_of(item.sends.begin(), item.sends.end(), [&](const BusSend& send) { return send.bus == track.id; });
    });
    if (!hasMembers && !hasSends && std::none_of(project.clips.begin(), project.clips.end(), [=](const Clip& clip) { return clip.track == selected; }) &&
        std::none_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) { return clip.track == track.id; }))
    {
        removeTrackById(track.id);
        return;
    }
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Delete track?"),
        hasSends ? trf("Delete \"{0}\" and disconnect its sends? Any tracks routed directly to it will go to Master.", {track.name})
        : hasMembers ? trf("Delete \"{0}\" and route its tracks to Master? You can undo this edit.", {track.name})
                   : trf("Delete \"{0}\" and all its clips and takes? You can undo this edit.", {track.name}),
        tr("Delete Track"), tr("Cancel"), this,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), id = track.id](int result) {
            if (auto* editor = safe.getComponent(); result == 1 && editor)
                editor->removeTrackById(id);
        }));
}

void Editor::removeTrackById(const juce::Uuid& id)
{
    const auto project = session.arrangement();
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& track) { return track.id == id; });
    if (found == project.tracks.end())
        return;
    const auto selected = static_cast<int>(found - project.tracks.begin());
    if (!session.removeTrack(selected))
        return;
    clearAudition();
    const auto remaining = static_cast<int>(project.tracks.size()) - 1;
    const auto next = std::min(selected, remaining - 1);
    timeline.select(-1, next);
    refreshDirty();
    fitTimeline();
    if (next >= 0)
        scrollTrackIntoView(next);
    setStatus(trf("Removed {0}. Use {1} to revert.", {found->name, shortcutTooltip("Undo", editUndo)}));
}

void Editor::chooseTrackMoveDestination()
{
    const auto selected = timeline.trackSelection();
    if (selected.empty()) return;
    DawMenu menu{appPreferences.keyBindings};
    const auto project = session.arrangement();
    std::vector<juce::Uuid> targets;
    for (int row = 0; row < timeline.trackCount(); ++row)
        if (!timeline.isTrackSelected(row) && !timeline.trackHidden(row))
            targets.push_back(timeline.trackId(row));
    const auto atTop = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& track) {
        return std::find(selected.begin(), selected.end(), track.id) == selected.end();
    });
    menu.addItem(1, "Move to top", atTop != project.tracks.end() && session.canMoveTrackBlock(selected, atTop->id));
    menu.addItem(2, "Move to bottom", session.canMoveTrackBlock(selected, std::nullopt));
    if (!targets.empty()) menu.addSeparator();
    for (size_t i = 0; i < targets.size(); ++i)
    {
        const auto row = trackIndex(targets[i]);
        const auto name = juce::String(row + 1) + ". " + project.tracks[static_cast<size_t>(row)].name;
        menu.addItem(static_cast<int>(i) + 3, trf("Move before {0}", {name}), session.canMoveTrackBlock(selected, targets[i]));
    }
    const auto first = atTop != project.tracks.end() ? std::optional{atTop->id} : std::nullopt;
    menu.showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), selected, first, targets = std::move(targets)](int action) {
        auto* editor = safe.getComponent();
        if (!editor || action == 0) return;
        auto before = action == 1 ? first : std::nullopt;
        if (juce::isPositiveAndBelow(action - 3, static_cast<int>(targets.size())))
            before = targets[static_cast<size_t>(action - 3)];
        if (editor->session.moveTrackBlock(selected, before))
        {
            editor->clearAudition();
            editor->midiEdited();
            editor->timeline.selectTracks(selected);
            if (editor->timeline.selectedTrack >= 0) editor->scrollTrackIntoView(editor->timeline.selectedTrack);
            editor->setStatus("Moved selected tracks.");
        }
        else
            editor->setStatus("The selected tracks cannot be moved to that position.");
    });
}

void Editor::renameSelectedTrack()
{
    if (!session.hasRecording() && juce::isPositiveAndBelow(timeline.selectedTrack, static_cast<int>(trackHeaders.size())))
    {
        if (timeline.hasMultipleTracksSelected())
        {
            promptText("Rename selected tracks", "Name prefix", {}, 116, {},
                [safe = juce::Component::SafePointer<Editor>(this), ids = timeline.trackSelection()](const juce::String& prefix) {
                    if (auto* editor = safe.getComponent(); editor && editor->session.renameTracks(ids, prefix))
                        editor->midiEdited();
                });
            return;
        }
        const auto row = timeline.selectedTrack;
        if (timeline.targetTrackHeight(row) == superCompactTrackHeight)
        {
            const auto track = session.arrangement().tracks[static_cast<size_t>(row)];
            promptText("Rename track", "Track name", track.name, 116, {},
                [safe = juce::Component::SafePointer<Editor>(this), id = track.id](const juce::String& name) {
                    if (auto* editor = safe.getComponent())
                        if (const auto found = editor->trackIndex(id); found >= 0)
                        {
                            editor->session.renameTrack(found, name, id);
                            editor->midiEdited();
                        }
                });
            return;
        }
        scrollTrackIntoView(row);
        trackHeaders[static_cast<size_t>(row)]->rename();
    }
}
}
