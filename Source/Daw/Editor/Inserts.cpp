#include "Editor.h"
#include "../Bounce.h"
#include "../InsertAutomationView.h"
#include "../SynthView.h"
#include "../MergeTracksView.h"
#include "../SidechainRouting.h"

namespace studio::app
{
void Editor::configureInlineInserts(TrackHeader& header, int index)
{
    header.deviceDrop = [this, index](const DeviceDrag& source, bool copy, bool commit) {
        const auto project = session.arrangement();
        if (index != -1 && !juce::isPositiveAndBelow(index, project.tracks.size())) return juce::String("This track is unavailable.");
        const auto& target = index == -1 ? project.master : project.tracks[static_cast<size_t>(index)];
        return receiveDeviceDrop(source, {target.id, juce::Uuid::null(), DevicePlacement::append, copy}, commit);
    };
    connectInsertRack(*header.inserts(), index);
}

void Editor::connectInsertRack(TrackInsertPanel& rack, int index)
{
    rack.add.onClick = [this, index, anchor = &rack.add] { chooseTrackInsert(index, *anchor); };
    rack.list.requested = [this, index](int slot, InsertAction action) { editTrackInsert(index, slot, action); };
    rack.list.reordered = [this, index](int from, int to) {
        const auto project = session.arrangement();
        if (settingsWindow || session.hasRecording() ||
            (index != -1 && !juce::isPositiveAndBelow(index, project.tracks.size()))) return;
        auto track = index == -1 ? project.master : project.tracks[static_cast<size_t>(index)];
        const auto latency = PluginRuntime::chainLatency(track);
        if (!track.frozen && moveInsert(track.plugins, from, to))
            applyTrackInserts(index, track, project.revision, to, latency);
    };
    rack.list.allowAutomation = true;
}

void Editor::editTrackInsert(int index, int row, InsertAction action)
{
    const auto project = session.arrangement();
    if (settingsWindow || session.hasRecording() ||
        (index != -1 && !juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())))) return;
    auto track = index == -1 ? project.master : project.tracks[static_cast<size_t>(index)];
    if (track.frozen || !canRunInsertAction(track.plugins, row, action))
        return;
    const auto previousLatency = PluginRuntime::chainLatency(track);
    if ((action == InsertAction::load || action == InsertAction::edit) &&
        !insertAvailable(track.plugins[static_cast<size_t>(row)])) return setStatus(unavailableInsert);
    if (action == InsertAction::load)
    {
        auto source = track.plugins[static_cast<size_t>(row)];
        const auto rate = session.sampleRate();
        loadPluginWithProgress(*this, std::move(source), rate, false,
            [safe = juce::Component::SafePointer<Editor>(this), track = std::move(track), row, index, rate,
             revision = project.revision, previousLatency](PluginSlot slot, const juce::String& error) mutable {
                if (!safe) return;
                if (error.isNotEmpty()) return safe->setStatus(error);
                if (safe->session.sampleRate() != rate) return safe->setStatus("The track changed. Try editing the insert again.");
                track.plugins[static_cast<size_t>(row)] = std::move(slot);
                safe->applyTrackInserts(index, track, revision, row, previousLatency);
            });
        return;
    }
    if (action == InsertAction::sidechain)
    {
        const auto callback = [safe = juce::Component::SafePointer<Editor>(this), track, row, index,
                               revision = project.revision, previousLatency](const juce::Uuid& source, SidechainTap tap) mutable -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor || editor->session.revision() != revision) return "The track changed. Try editing the insert again.";
            const auto project = editor->session.arrangement();
            auto candidate = track;
            auto& slot = candidate.plugins[static_cast<size_t>(row)];
            slot.sidechainSource = source;
            slot.sidechainTap = tap;
            if (!sidechainRoutingValid(project.tracks, index < 0 ? candidate : project.master,
                                       index < 0 ? nullptr : &candidate))
                return "This source and tap would create a feedback loop.";
            slot = track.plugins[static_cast<size_t>(row)];
            juce::String error;
            if (!PluginRuntime::setSidechainSource(slot, source, editor->session.sampleRate(), error, tap)) return error;
            return editor->applyTrackInserts(index, candidate, revision, row, previousLatency)
                ? juce::String{} : juce::String("Could not apply the plug-in sidechain.");
        };
        showPluginSidechain(*this, track.plugins[static_cast<size_t>(row)], pluginKeySources(project, track.id), callback);
        return;
    }
    if (action == InsertAction::automation)
    {
        const auto& slot = track.plugins[static_cast<size_t>(row)];
        const auto callback = [safe = juce::Component::SafePointer<Editor>(this), track, row, index,
                               revision = project.revision, previousLatency](std::vector<PluginAutomation> lanes) mutable {
            auto* editor = safe.getComponent();
            if (!editor) return false;
            track.plugins[static_cast<size_t>(row)].automation = std::move(lanes);
            return editor->applyTrackInserts(index, track, revision, row, previousLatency);
        };
        showInsertAutomation(*this, slot, session.position(), session.songLength(), callback);
        return;
    }
    if (action == InsertAction::edit)
    {
        editChannelPlugin(track, track.plugins[static_cast<size_t>(row)]);
        return;
    }
    juce::String error;
    const auto selection = runInsertAction(track.plugins, row, action, track.mix, *this, panel, error);
    if (error.isNotEmpty()) setStatus(error);
    else applyTrackInserts(index, track, project.revision, selection, previousLatency);
}

bool Editor::canChangeTrackInstrument(const Track& track) const
{
    return track.isMidi && !track.frozen && !session.hasRecording() &&
           (!settingsWindow || !settingsWindow->isShowing()) && !projectOpenJob;
}

void Editor::chooseTrackInstrument(int index)
{
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, project.tracks.size())) return;
    const auto& track = project.tracks[static_cast<size_t>(index)];
    if (!canChangeTrackInstrument(track)) return;
    selectTrack(index);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    PluginPicker::Callbacks callbacks;
    callbacks.sampleRate = session.sampleRate();
    callbacks.status = [safe](const juce::String& message) {
        if (safe && message.isNotEmpty()) safe->setStatus(message);
    };
    const auto apply = [safe, id = track.id, source = projectFile, rate = callbacks.sampleRate]
                       (std::optional<PluginSlot> plugin, int builtIn) {
        if (!safe) return;
        const auto current = safe->session.arrangement();
        const auto row = std::find_if(current.tracks.begin(), current.tracks.end(),
            [&](const Track& candidate) { return candidate.id == id; });
        if (row == current.tracks.end() || safe->projectFile != source || safe->session.sampleRate() != rate ||
            !safe->canChangeTrackInstrument(*row))
            return safe->setStatus("This track is no longer available for editing.");
        auto edited = *row;
        edited.instrument = std::move(plugin);
        edited.synth = builtIn == 4 ? std::optional{edited.synth.value_or(SynthSettings::preset(0))} : std::nullopt;
        edited.drumKit = builtIn == 5;
        edited.sampleInstrument.reset();
        if (safe->session.setTrackSettings(static_cast<int>(row - current.tracks.begin()), edited))
            safe->midiEdited();
    };
    callbacks.builtInChosen = [apply](int choice) { apply(std::nullopt, choice); };
    callbacks.chosen = [apply](PluginSlot slot) { apply(std::move(slot), 0); };
    instrumentPicker.open(*this, std::move(callbacks),
                          track.instrument || track.sampleInstrument ? 0 : track.synth ? 4 : track.drumKit ? 5 : 3);
}

void Editor::editTrackInstrument(int index)
{
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, project.tracks.size())) return;
    const auto& track = project.tracks[static_cast<size_t>(index)];
    if (!canChangeTrackInstrument(track) || !hasInstrumentEditor(track)) return;
    selectTrack(index);
    if (track.instrument)
    {
        const auto& instrument = *track.instrument;
        if (!insertAvailable(instrument)) return setStatus(unavailableInsert);
        if (instrument.live) return editChannelPlugin(track, instrument);
        const auto rate = session.sampleRate();
        loadPluginWithProgress(*this, instrument, rate, true,
            [safe = juce::Component::SafePointer<Editor>(this), id = track.id, previous = instrument,
             source = projectFile, rate](PluginSlot slot, const juce::String& error) {
                if (!safe) return;
                if (error.isNotEmpty()) return safe->setStatus(error);
                auto current = safe->session.arrangement();
                const auto row = std::find_if(current.tracks.begin(), current.tracks.end(),
                    [&](const Track& candidate) { return candidate.id == id; });
                if (row == current.tracks.end() || row->instrument != previous || safe->projectFile != source ||
                    safe->session.sampleRate() != rate || !safe->canChangeTrackInstrument(*row) ||
                    !safe->session.setMidiInstrument(id, slot))
                    return safe->setStatus("This track is no longer available for editing.");
                row->instrument = std::move(slot);
                safe->midiEdited();
                safe->editChannelPlugin(*row, *row->instrument);
            });
    }
    else if (track.synth)
    {
        const auto safe = juce::Component::SafePointer<Editor>(this);
        auto form = std::make_unique<SynthView>(*track.synth, session.isPlaying(), analogPresetsOpen(track.id));
        form->onPreview = [safe, id = track.id](const SynthSettings& patch) {
            if (safe) safe->session.setSynthPreview(id, patch);
        };
        form->onDismiss = [safe, id = track.id] {
            if (safe && !safe->editorClosing) safe->session.setSynthPreview(id, std::nullopt);
        };
        form->onApply = [safe, id = track.id, opening = track.synth](SynthSettings patch) {
            if (!safe) return;
            auto current = safe->session.arrangement();
            const auto row = std::find_if(current.tracks.begin(), current.tracks.end(),
                [&](const Track& candidate) { return candidate.id == id; });
            if (row == current.tracks.end() || row->synth != opening || !safe->canChangeTrackInstrument(*row))
                return safe->setStatus("This track is no longer available for editing.");
            row->synth = patch;
            if (safe->session.setTrackSettings(static_cast<int>(row - current.tracks.begin()), *row))
                safe->midiEdited();
        };
        form->onTogglePlayback = [safe] {
            if (!safe) return false;
            safe->togglePlayback();
            return safe->session.isPlaying();
        };
        launchSettingsDialog(std::move(form), *this, tr("Analog Synth"));
    }
    else if (track.sampleInstrument)
        showSampler();
    else
        openDrumEditor(index);
}

std::shared_ptr<bool> Editor::analogPresetsOpen(const juce::Uuid& id)
{
    auto& state = analogPresetPanels[id];
    if (!state) state = std::make_shared<bool>(false);
    return state;
}

void Editor::editChannelPlugin(const Track& opening, const PluginSlot& slot)
{
    if (!insertAvailable(slot)) return setStatus(unavailableInsert);
    if (!slot.live || HostedPluginWindow::raiseExisting(*slot.live, this)) return;
    effectsRack.releaseDeviceEditor(*slot.live);
    slot.live->supplyEditorTempo(bar.timing().bpmAtTime(session.position()));
    const PluginHistoryEdit change{slot.live, std::make_shared<const juce::MemoryBlock>(slot.live->captureState())};
    const auto closed = [safe = juce::Component::SafePointer<Editor>(this), track = opening.id, change] {
        auto* owner = safe.getComponent();
        if (!owner) return;
        change.runtime->closeTouchWrite();
        const auto wrote = owner->session.updateDeviceTouchWrite();
        const auto closingState = change.runtime->captureState();
        change.runtime->rememberCabinetResponse(closingState);
        const auto changed = closingState != *change.openingState &&
                             owner->session.keepPluginEditorState(track, change);
        if (wrote || changed) owner->midiEdited();
    };
    const auto error = showPluginEditor(slot, *this, panel, insertSignalStatus(opening.mix, slot), closed, opening.id);
    if (effectsRack.docked()) effectsRack.resized();
    if (error.isNotEmpty()) setStatus(error);
}

void Editor::chooseTrackInsert(int index, juce::Component& anchor)
{
    const auto project = session.arrangement();
    if (settingsWindow || session.hasRecording() ||
        (index != -1 && !juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())))) return;
    const auto& track = index == -1 ? project.master : project.tracks[static_cast<size_t>(index)];
    if (track.frozen || track.plugins.size() >= PluginRuntime::maxSlots)
        return;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    PluginPicker::Callbacks callbacks;
    callbacks.status = [safe](const juce::String& message) {
        if (auto* editor = safe.getComponent())
        {
            if (message.isNotEmpty())
                editor->setStatus(message);
            else if (editor->toast.lastMessage() == tr("Scanning VST3 plug-in..."))
                editor->toast.setVisible(false);
        }
    };
    callbacks.sampleRate = session.sampleRate();
    callbacks.chosen = [safe, id = track.id, master = index == -1, sourceProject = projectFile,
                        rate = callbacks.sampleRate](PluginSlot slot) {
        auto* editor = safe.getComponent();
        if (!editor)
            return;
        const auto current = editor->session.arrangement();
        if (sourceProject != editor->projectFile || editor->projectOpenJob || editor->session.hasRecording() ||
            editor->settingsWindow || editor->session.sampleRate() != rate)
        {
            editor->setStatus("The track changed. Try adding the insert again.");
            return;
        }
        const auto found = std::find_if(current.tracks.begin(), current.tracks.end(),
            [&id](const Track& candidate) { return candidate.id == id; });
        const auto* channel = master ? &current.master : found == current.tracks.end() ? nullptr : &*found;
        if (!channel || channel->id != id)
        {
            editor->setStatus("The track changed. Try adding the insert again.");
            return;
        }
        if (channel->frozen || channel->plugins.size() >= PluginRuntime::maxSlots)
        {
            editor->setStatus(channel->frozen ? "Unfreeze the track before adding an insert." : "The track has no free insert slots.");
            return;
        }
        auto updated = *channel;
        updated.plugins.push_back(std::move(slot));
        const auto channelIndex = master ? -1 : static_cast<int>(found - current.tracks.begin());
        if (editor->applyTrackInserts(channelIndex, updated, current.revision,
                                      static_cast<int>(updated.plugins.size()) - 1, PluginRuntime::chainLatency(*channel)))
            editor->setStatus("Added plug-in insert.");
    };
    insertPicker.open(anchor, std::move(callbacks));
}

bool Editor::applyTrackInserts(int index, const Track& track, uint64_t revision, int selection, int previousLatency)
{
    if (PluginRuntime::chainLatency(track) > std::max(previousLatency, PluginRuntime::maxChainLatency))
    {
        setStatus(trf("Bypass an insert to keep this channel under {0} samples of plug-in delay.",
                      {juce::String(PluginRuntime::maxChainLatency)}));
        return false;
    }
    const auto project = session.arrangement();
    const auto* prior = index == -1 ? &project.master :
        juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ? &project.tracks[static_cast<size_t>(index)] : nullptr;
    ProjectEdits edit;
    edit.revision = revision;
    if (prior) edit.insertChains.push_back({index, track.id, prior->plugins, track.plugins});
    if (settingsWindow || projectOpenJob || !prior || !session.applyProjectEdits(edit))
    {
        setStatus("The track changed. Try editing the insert again.");
        return false;
    }
    refreshDirty();
    updateControls();
    auto& header = index == -1 ? masterHeader : *trackHeaders[static_cast<size_t>(index)];
    if (auto* rack = header.inserts())
    {
        if (selection >= 0)
            rack->list.selectRow(selection);
        else
            rack->list.deselectAllRows();
    }
    return true;
}

void Editor::launchBounce(std::unique_ptr<InstrumentBounce> job, const char* status)
{
    try
    {
        bounceThread = std::thread([renderJob = job.get()] { renderJob->render(); });
    }
    catch (const std::system_error&)
    {
        setStatus("Could not start the audio bounce.");
        return;
    }
    bounceJob = std::move(job);
    setStatus(status);
}

void Editor::startBounce(bool muteSource)
{
    const auto track = selectedTrackData();
    if (!track || !enabledCommand(trackBounce))
        return;
    auto job = std::make_unique<InstrumentBounce>();
    if (const auto error = session.prepareInstrumentBounce(track->id, muteSource, *job); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    launchBounce(std::move(job), "Bouncing instrument to audio...");
}

void Editor::showMergeTracks()
{
    if (!enabledCommand(trackMerge)) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<MergeTracksView>(project.tracks, timeline.trackSelection());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision]
                    (const std::vector<juce::Uuid>& tracks, bool muteSources) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision || !editor->enabledCommand(trackMerge)) return;
        auto job = std::make_unique<InstrumentBounce>();
        const auto error = editor->session.prepareTrackMerge(tracks, muteSources, *job);
        if (error.isNotEmpty()) { editor->setStatus(error); return; }
        editor->launchBounce(std::move(job), "Merging tracks to audio...");
    };
    launchRecordingEdit("Merge tracks", std::move(form));
}

void Editor::finishBounce()
{
    if (!bounceJob || !bounceJob->ready.load(std::memory_order_acquire))
        return;
    bounceThread.join();
    auto job = std::move(bounceJob);
    if (job->outputFile != juce::File{})
    {
        if (job->source) return setStatus("Exported the selected paths.");
        if (job->cancelled.load(std::memory_order_relaxed)) return setStatus("Render cancelled.");
        return setStatus(job->error.isEmpty() ? "Could not export the selected paths." : job->error);
    }
    if (job->cancelled.load(std::memory_order_relaxed)) return setStatus("Render cancelled.");
    int destination = -1;
    const bool merging = !job->mergedTracks.empty();
    if (const auto error = merging ? session.finishTrackMerge(*job, destination) : session.finishInstrumentBounce(*job, destination);
        error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    timeline.select(static_cast<int>(session.snapshot().size()) - 1, destination);
    midiEdited();
    scrollTrackIntoView(destination);
    setStatus(job->rangeName.isNotEmpty() ? "Bounced the selected range to a new track." : merging ? "Merged the selected tracks." :
              job->muteSource ? "Bounced to audio and muted the editable MIDI track." : "Bounced to audio.");
}
}
