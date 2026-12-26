#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../../Inserts/BuiltIn/ModularSynth.h"
#include "../NewProjectView.h"

namespace studio::app
{
juce::String Editor::applyAssistantEditorAction(ai::EditorAction& edit, uint64_t clipboardRevision, bool& changed)
{
    using Type = ai::EditorActionType;
    const auto project = session.arrangement();
    const auto track = juce::isPositiveAndBelow(edit.track, static_cast<int>(project.tracks.size()))
        ? &project.tracks[static_cast<size_t>(edit.track)] : nullptr;
    const auto id = track ? track->id : juce::Uuid::null();
    const auto unavailable = [] { return juce::String("That command is unavailable with the current project or selection."); };
    const auto completed = [&](bool ok) {
        changed = ok && session.revision() != project.revision;
        return ok ? juce::String{} : unavailable();
    };
    switch (edit.type)
    {
        case Type::newProject:
            return unavailable(); // Project replacement uses the normal save/discard flow.
        case Type::menu:
        {
            const auto found = std::find_if(ai::menuActions.begin(), ai::menuActions.end(),
                [&](const auto& command) { return command.command == edit.command; });
            if (found == ai::menuActions.end() || (found->trackRequired && !track)) return unavailable();
            if (found->trackRequired) selectTrack(edit.track);
            if (!enabledCommand(edit.command)) return unavailable();
            runCommand(edit.command);
            changed = found->changesProject && session.revision() != project.revision;
            return {};
        }
        case Type::copyTrack:
        case Type::cutTrack:
            if (!track) return unavailable();
            if (edit.type == Type::cutTrack || edit.command == 0)
                return completed(copyTracksToClipboard({id}, edit.type == Type::cutTrack));
            else
            {
                auto copied = captureTrackClipboard(project, {id});
                if (copied.empty()) return unavailable();
                bool unloaded = false;
                if (auto error = pasteTrackClipboard(copied, edit.anchor, unloaded); error.isNotEmpty()) return error;
                storeTrackClipboard(std::move(copied));
                if (unloaded) setStatus("Some VST3 inserts need to be loaded in Track Settings.");
                return completed(true);
            }
        case Type::pasteTrack:
        {
            if (clipboardRevision != trackClipboardRevision)
                return "The track clipboard changed. Send the paste request again.";
            bool unloaded = false;
            if (auto error = pasteTrackClipboard(trackClipboard, edit.anchor, unloaded); error.isNotEmpty()) return error;
            if (unloaded) setStatus("Some VST3 inserts need to be loaded in Track Settings.");
            return completed(true);
        }
        case Type::duplicateTrack:
        {
            if (!track) return unavailable();
            std::optional<int> insertion;
            if (edit.command)
            {
                insertion = edit.anchor ? trackIndex(*edit.anchor) : static_cast<int>(project.tracks.size());
                if (*insertion < 0) return unavailable();
            }
            auto clone = *track;
            const auto loaded = PluginRuntime::cloneTrackPlugins(clone, session.sampleRate());
            const auto height = timeline.targetTrackHeight(edit.track);
            std::vector<juce::Uuid> copies;
            if (auto error = session.duplicateTracks({std::move(clone)}, edit.settingsOnly, project.revision,
                                                     copies, {}, insertion); error.isNotEmpty()) return error;
            selectInsertedTracks(copies, {height});
            if (!loaded) setStatus("Some VST3 inserts need to be loaded in Track Settings.");
            return completed(true);
        }
        case Type::splitAudio:
        {
            if (!track) return unavailable();
            const auto right = session.split(edit.command, edit.time);
            if (right < 0) return "That clip or a linked clip could not be split at the captured playhead.";
            timeline.select(right, edit.track);
            return completed(true);
        }
        case Type::splitMidi:
        {
            if (!track || !juce::isPositiveAndBelow(edit.command, static_cast<int>(project.midiClips.size()))) return unavailable();
            const auto right = session.splitMidiClip(project.midiClips[static_cast<size_t>(edit.command)].id, edit.time);
            if (!right) return "That MIDI clip could not be split at the captured playhead.";
            timeline.selectMidi(*right, edit.track);
            return completed(true);
        }
        case Type::renameTrack:
            if (!track) return unavailable();
            session.renameTrack(edit.track, edit.text, id);
            return completed(true);
        case Type::routeTrack:
            if (!track || (edit.command != -1 && !juce::isPositiveAndBelow(edit.command, static_cast<int>(project.tracks.size()))))
                return unavailable();
            if (const auto bus = edit.command < 0 ? juce::Uuid::null() : project.tracks[static_cast<size_t>(edit.command)].id;
                track->outputGroup != bus) return completed(session.setTrackOutput(id, bus));
            return {};
        case Type::placeTrack:
            if (!track) return unavailable();
            if (edit.anchor && *edit.anchor == id) return {};
            if (const auto ok = session.moveTrackBlock({id}, edit.anchor))
            {
                fitTimeline();
                timeline.select(-1, trackIndex(id));
                return completed(true);
            }
            return "That move is blocked by a lock or the track is already at the requested position.";
        case Type::lockTrack:
            if (!track) return unavailable();
            if (const auto lock = static_cast<EditLock>(edit.command); track->editLock != lock)
                return completed(session.setTrackEditLocks({id}, lock));
            return {};
        case Type::createTrack:
        {
            const auto choice = edit.command;
            if (choice == 5)
                addSequencerTrack(ModularSynth::description(), TrackBadge::synth, "Modular sequence", 36, 4, edit.time, edit.text);
            else
            {
                const auto input = choice == 0 ? newAudioTrackInput() : RecordingInput{juce::String{}};
                const auto index = choice == 4 ? session.addSynthTrack(edit.time, edit.text) :
                    session.addTrack(input.device, choice == 1 || choice == 2, choice == 3, choice == 2,
                                     input.channel, input.stereo, input.duplicate, edit.text);
                if (index < 0) return unavailable();
                midiEdited();
                timeline.select(-1, index);
                scrollTrackIntoView(index);
            }
            return completed(session.revision() != project.revision);
        }
        case Type::selectTrack:
        case Type::showTrack:
            if (!track) return unavailable();
            if (edit.type == Type::showTrack)
            {
                timeline.showTrack(id);
                if (const auto* folder = timeline.folderAt(edit.track); folder && folder->collapsed)
                    toggleTrackFolder(folder->id);
                fitTimeline();
            }
            selectTrack(edit.track);
            scrollTrackIntoView(edit.track);
            return {};
        case Type::addMarker:
            session.setMarker({edit.text, edit.time, std::nullopt});
            return completed(session.revision() != project.revision);
        case Type::renameMarker:
        case Type::removeMarker:
        {
            if (!juce::isPositiveAndBelow(edit.command, static_cast<int>(project.markers.size()))) return unavailable();
            if (edit.type == Type::removeMarker) session.removeMarker(edit.command);
            else
            {
                auto marker = project.markers[static_cast<size_t>(edit.command)];
                marker.name = edit.text;
                session.setMarker(std::move(marker), edit.command);
            }
            return completed(true);
        }
        case Type::meter:
        {
            const TimeSignature meter{edit.command, static_cast<int>(edit.time)};
            if (project.signature == meter) return {};
            session.setTimeSignature(meter);
            return completed(session.revision() != project.revision);
        }
        case Type::rulerRange:
            changeRange(edit.range);
            return completed(true);
        case Type::timeEdit:
        {
            juce::String error;
            if (edit.command == 4) error = session.insertGap(edit.range);
            else if (edit.command == 5)
            {
                if (!timeClipboard) return "Copy or cut timeline time before pasting it.";
                error = session.pasteTime(*timeClipboard, edit.time);
            }
            else error = session.editTime(edit.range, static_cast<Session::TimeEdit>(edit.command), timeClipboard);
            if (error.isNotEmpty()) return error;
            if (edit.command != 0) timeline.select(-1, timeline.selectedTrack);
            return completed(true);
        }
        case Type::trackRange:
        {
            if (!track) return unavailable();
            if (edit.command < 0)
            {
                timeline.select(-1, edit.track);
                timeline.editRange = edit.range;
                timeline.rangeTracks = {id};
                timeline.repaint();
                return {};
            }
            Session::RangeClipboard copied;
            const auto action = static_cast<Session::RangeEdit>(edit.command);
            if (const auto error = session.editTrackRange(edit.range, {id}, action, &copied, edit.time);
                error.isNotEmpty()) return error;
            if (!copied.empty())
            {
                trackClipboard = {};
                ++trackClipboardRevision;
                rangeClipboard = std::move(copied);
                clipboard.clear();
                midiClipboard.reset();
            }
            if (action != Session::RangeEdit::copy) timeline.clearEditRange();
            return completed(true);
        }
        case Type::section:
            session.setMarker({edit.text, edit.range.start, edit.range.end});
            return completed(session.revision() != project.revision);
        case Type::setSend:
        case Type::removeSend:
        {
            if (!track || track->isGroup || track->editLock != EditLock::none ||
                !juce::isPositiveAndBelow(edit.command, static_cast<int>(project.tracks.size()))) return unavailable();
            const auto& destination = project.tracks[static_cast<size_t>(edit.command)];
            if (!destination.isGroup) return unavailable();
            auto edited = project.tracks;
            auto& sends = edited[static_cast<size_t>(edit.track)].sends;
            auto send = std::find_if(sends.begin(), sends.end(), [&](const auto& item) { return item.bus == destination.id; });
            if (edit.type == Type::removeSend)
            {
                if (send == sends.end()) return "That track has no send to the requested bus.";
                *send = {};
            }
            else
            {
                if (send == sends.end()) send = std::find_if(sends.begin(), sends.end(), [](const auto& item) { return item.bus.isNull(); });
                if (send == sends.end()) return "The track has no free send slots.";
                send->bus = destination.id;
                send->gain = static_cast<float>(edit.time);
                if (edit.text == "postPan") send->point = BusSend::Point::postPan;
                if (edit.text == "preFader") send->point = BusSend::Point::preFader;
                if (edit.text == "postFader") send->point = BusSend::Point::postFader;
            }
            return completed(session.applyRoutingMatrix(edited, project.revision));
        }
        case Type::seek:
            seekPlayhead(edit.time, true);
            return {};
        case Type::metronome:
            clickButton.setToggleState(edit.command != 0, juce::dontSendNotification);
            session.setClick(edit.command != 0);
            return {};
        case Type::countIn:
            countInButton.setToggleState(edit.command != 0, juce::dontSendNotification);
            return {};
        case Type::snap:
            snapButton.setToggleState(edit.command != 0, juce::dontSendNotification);
            updateSnap();
            return {};
        case Type::follow:
            followButton.setToggleState(edit.command != 0, juce::dontSendNotification);
            if (edit.command) followPlayhead();
            return {};
        case Type::loop:
            session.setLoopEnabled(edit.command != 0);
            return {};
        case Type::punch:
            session.setPunchEnabled(edit.command != 0);
            return {};
        case Type::lowLatency:
            if ((session.getMonitorDelayBudget() >= 0) != (edit.command != 0)) runCommand(transportLowLatency);
            return {};
        case Type::instrument:
        {
            if (!track || !canChangeTrackInstrument(*track) || track->editLock != EditLock::none ||
                (edit.instrument && !insertAvailable(*edit.instrument))) return unavailable();
            auto updated = *track;
            updated.instrument = std::move(edit.instrument);
            updated.synth = edit.command == 4 ? std::optional{updated.synth.value_or(SynthSettings::preset(0))} : std::nullopt;
            updated.drumKit = edit.command == 5;
            updated.sampleInstrument.reset();
            return completed(session.setTrackSettings(edit.track, updated));
        }
        case Type::editInstrument:
        case Type::selectInstrument:
            if (!track || !canChangeTrackInstrument(*track) || track->editLock != EditLock::none) return unavailable();
            if (edit.type == Type::editInstrument)
            {
                if (!hasInstrumentEditor(*track)) return unavailable();
                editTrackInstrument(edit.track);
            }
            else chooseTrackInstrument(edit.track);
            return {};
    }
    return unavailable();
}

void Editor::applyAssistantEdit(const juce::File& projectsFolder)
{
    const auto fromChat = assistant.hasKeyboardFocus(true);
    auto plan = std::exchange(assistantPlan, {});
    if (!activeAssistant || !plan || session.hasRecording() || projectOpenJob ||
        session.revision() != plan->edits.revision ||
        (activeAssistant->mixRevision &&
         *activeAssistant->mixRevision != ai::QueuedCommand::MixRevision{session.pluginChanges(), session.sampleRate()}))
    {
        finishAssistantTurn("The edit could not be applied. Send the command again.", ai::ConversationOutcome::failed);
        return;
    }
    if (plan->editorAction && plan->editorAction->type == ai::EditorActionType::newProject)
        return createAssistantProject(plan->editorAction->text,
            projectsFolder == juce::File{} ? userWorkspace::folder(userWorkspace::projects) : projectsFolder);

    for (auto& edit : plan->edits.arrangementGains)
        edit.visible = timeline.automationVisibility(edit.track);
    bool changed = plan->edits.changesProject();
    const auto error = plan->editorAction ? applyAssistantEditorAction(*plan->editorAction, plan->clipboardRevision, changed) :
        session.applyProjectEdits(plan->edits) ? juce::String{} : "The edit could not be applied. Send the command again.";
    if (error.isNotEmpty()) return finishAssistantTurn(tr(error), ai::ConversationOutcome::failed);
    auto message = changed ? trf("Edits applied. Use {0} to revert.", {shortcutTooltip("Undo", editUndo)}) + "\n" : juce::String{};
    if (!plan->edits.trackRemovals.empty())
    {
        clearAudition();
        if (!masterSelected)
            timeline.select(-1, std::min(timeline.selectedTrack, static_cast<int>(session.arrangement().tracks.size()) - 1));
    }
    if (changed) midiEdited();
    switch (plan->edits.transport)
    {
        case AssistantTransport::play:
            if (!session.isPlaying()) togglePlayback();
            if (!session.isPlaying()) message += "Playback could not start. Check the playback device.\n";
            break;
        case AssistantTransport::pause:
            if (session.isPlaying()) togglePlayback();
            break;
        case AssistantTransport::stop:
            runCommand(transportStop);
            break;
        case AssistantTransport::none: break;
    }
    const auto outcome = plan->edits.transport == AssistantTransport::play && !session.isPlaying()
        ? ai::ConversationOutcome::failed : ai::ConversationOutcome::applied;
    finishAssistantTurn(message + plan->summary, outcome);
    updateControls();
    if (fromChat && assistant.isShowing()) assistant.focusPrompt();
}

void Editor::createAssistantProject(const juce::String& name, const juce::File& folder)
{
    if (!enabledCommand(fileNewProject) || writingProject)
        return finishAssistantTurn("New Project is unavailable right now.", ai::ConversationOutcome::failed);

    NewProjectDraft draft{.name = name, .parent = folder, .metadata = appPreferences.defaultMetadata};
    const auto error = name.length() > 100 ? juce::String("Use a project name of 100 characters or fewer.") : draft.validate();
    if (error.isNotEmpty())
    {
        assistantAwaitingProjectName = true;
        return finishAssistantTurn(error + " " + tr("Reply with another name or Cancel."));
    }

    const auto id = activeAssistant->id;
    confirmBeforeReplacing([draft = std::move(draft), id](Editor& editor) {
        if (const auto failure = editor.createAndOpenProject(draft); failure.isNotEmpty())
        {
            if (editor.activeAssistant && editor.activeAssistant->id == id)
                editor.finishAssistantTurn(failure, ai::ConversationOutcome::failed);
            else
                editor.assistant.finish(id, failure);
        }
    });
    if (activeAssistant && activeAssistant->id == id)
        finishAssistantTurn("Respond to the unsaved changes dialog to continue creating the new project.");
}
}
