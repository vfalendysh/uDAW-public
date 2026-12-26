#include "Editor.h"
#include "../MixAnalysis.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app
{
ai::Selection Editor::assistantSelection(const Arrangement& project) const
{
    ai::Selection selection;
    selection.track = timeline.selectedTrack;
    selection.master = masterSelected;
    selection.clips = timeline.selection();
    if (timeline.selectedMidi)
    {
        const auto found = std::find_if(project.midiClips.begin(), project.midiClips.end(),
            [this](const MidiClip& clip) { return clip.id == *timeline.selectedMidi; });
        if (found != project.midiClips.end())
            selection.midiClip = static_cast<int>(found - project.midiClips.begin());
    }
    return selection;
}

void Editor::showAssistant()
{
    const auto open = !assistant.isVisible();
    setAssistantVisible(open);
    resized();
    if (open)
    {
        updateAssistant(session.arrangement(), session.hasRecording());
        assistant.focusPrompt();
    }
}

void Editor::setAssistantVisible(bool open)
{
    if (open && !assistantFloating)
    {
        projectHistory.setVisible(false);
        arrangementNavigator.setVisible(false);
    }
    assistant.setVisible(open);
    if (assistantWindow) assistantWindow->setVisible(open && assistantFloating);
    assistantButton.setToggleState(open, juce::dontSendNotification);
    setUiTooltip(assistantButton, open ? "Hide AI commands" : "Show AI commands");
}

void Editor::setAssistantFloating(bool floating)
{
    if (assistantFloating == floating) return;
    assistantFloating = floating;
    assistant.setFloating(floating);
    if (floating)
    {
        if (!assistantWindow)
        {
            assistantWindow = std::make_unique<AiChatWindow>();
            assistantWindow->onClose = [this] { setAssistantVisible(false); resized(); };
        }
        assistant.setSize(std::max(360, assistant.getWidth()), std::max(440, assistant.getHeight()));
        assistantWindow->setContentNonOwned(&assistant, true);
        if (assistantWindowPosition.isEmpty()) assistantWindow->centreAroundComponent(this, assistantWindow->getWidth(), assistantWindow->getHeight());
        else assistantWindow->setBounds(assistantWindowPosition);
        #if JUCE_WINDOWS
        attachNativePlugInOwner(*getTopLevelComponent(), *assistantWindow);
        #endif
    }
    else
    {
        assistantWindowPosition = assistantWindow->getBounds();
        assistantWindow->setVisible(false);
        assistantWindow->clearContentComponent();
        addAndMakeVisible(assistant);
    }
    setAssistantVisible(true);
    resized();
}

juce::Component* Editor::visibleSidePanel()
{
    if (projectHistory.isVisible()) return &projectHistory;
    return assistant.isVisible() && !assistantFloating ? &assistant : nullptr;
}

void Editor::updateAssistant(const Arrangement& project, bool taking)
{
    if (assistantPlan && (assistantPlan->edits.revision != project.revision ||
            (activeAssistant && activeAssistant->mixRevision &&
                *activeAssistant->mixRevision != ai::QueuedCommand::MixRevision{session.pluginChanges(), session.sampleRate()})))
        finishAssistantTurn("The project changed. Send the command again to review a new preview.", ai::ConversationOutcome::failed);
    assistant.setDebugMode(appPreferences.assistant.debugMode);
    if (assistant.isVisible())
        assistant.setContext(ai::selectionText(project, assistantSelection(project)),
                             appPreferences.assistant.provider != ai::Provider::none, taking,
                             !assistantAwaitingProjectName && assistantQueue.size() >= maxQueuedAssistantCommands,
                             assistantAwaitingProjectName);
}

void Editor::refineMix()
{
    if (!enabledCommand(viewRefineMix)) return;
    const auto config = appPreferences.assistant;
    const auto key = ai::readKey(config.provider);
    if (config.provider != ai::Provider::codexCli && !ai::validKey(key))
        return setStatus("Set an API key in Settings > AI.");
    const auto length = session.songLength();
    auto range = timeline.hasEditRange() ? timeline.editRange : TimeRange{session.position(), length};
    range.end = std::min({range.end, range.start + 20.0, length});
    if (range.end - range.start < 0.4)
    {
        if (timeline.hasEditRange()) return setStatus("Select at least 0.4 seconds of mix audio.");
        range = {std::max(0.0, length - 20.0), length};
    }
    Session::ExportRequest baseline;
    const auto rate = juce::roundToInt(session.sampleRate());
    if (const auto error = session.prepareExport(baseline, {}, rate, 32, ExportFormat::wav, false, {}, range);
        error.isNotEmpty()) return setStatus(error);

    if (!assistant.isVisible()) showAssistant();
    const auto id = ++assistantSequence;
    const auto command = tr("Refine mix");
    activeAssistant = ai::QueuedCommand{id, command, {}};
    activeAssistant->mixRevision = ai::QueuedCommand::MixRevision{session.pluginChanges(), static_cast<double>(baseline.working)};
    const auto revision = baseline.project.revision;
    assistant.queue(id, command);
    assistant.waiting(id);
    updateAssistant(baseline.project, false);
    setStatus("Measuring the selected mix excerpt...");
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    mixAnalysisCancel = cancelled;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    previewWorker.addJob([safe, id, revision, config, key, range, cancelled, baseline = std::move(baseline)] {
        MixAnalysis before;
        const auto failure = analyseMixSafely(baseline, *cancelled, before);
        if (cancelled->load(std::memory_order_relaxed)) return;
        juce::MessageManager::callAsync([safe, id, revision, config, key, range, cancelled, failure, before = std::move(before)] {
            if (!safe || !safe->checkMixRevision(id, revision)) return;
            if (failure.isNotEmpty() || !before.master.integrated)
                return safe->finishAssistantTurn(failure.isNotEmpty() ? tr(failure) : tr("Choose an excerpt with audible audio."),
                    ai::ConversationOutcome::failed);
            const auto project = std::make_shared<const Arrangement>(safe->session.arrangement());
            auto prompt = ai::projectPrompt(*project, {}, "Refine this mix using the offline measurements below. "
                "Only propose gainDb, gainDeltaDb and pan. Keep changes small and preserve the balance where possible. "
                "Avoid adjusting locked, frozen, muted, or automated tracks. Identify the evidence behind your changes. "
                "If the excerpt is already balanced, explain why and return empty actions.");
            prompt += "\n\n" + describeMixAnalysis(before, range);
            if (prompt.getNumBytesAsUTF8() > 256 * 1024)
                return safe->finishAssistantTurn("This project has too many track and clip details for a single command.",
                    ai::ConversationOutcome::failed);
            safe->setStatus("Waiting for a mix refinement proposal...");
            ai::request(config, key, std::move(prompt), [safe, id, revision, range, cancelled, project, before](ai::Reply reply) {
                if (!safe || !safe->checkMixRevision(id, revision)) return;
                safe->assistant.recordApiTrace(id, std::move(reply.trace));
                if (reply.error.isNotEmpty())
                    return safe->finishAssistantTurn(tr(reply.error), ai::ConversationOutcome::failed);
                auto plan = previewMixBalance(*project, std::move(reply.text));
                if (!plan.canApply())
                {
                    plan.summary += "\n\n" + mixBalanceReadings(before, before, false);
                    return safe->presentAssistantPlan(std::move(plan));
                }
                Session::ExportRequest candidate;
                if (const auto error = safe->session.prepareExport(candidate, {}, juce::roundToInt(safe->session.sampleRate()),
                        32, ExportFormat::wav, false, {}, range); error.isNotEmpty())
                    return safe->finishAssistantTurn(tr(error), ai::ConversationOutcome::failed);
                applyMixBalance(candidate.project, plan.edits);
                safe->setStatus("Measuring the proposed mix...");
                safe->previewWorker.addJob([safe, id, revision, before, cancelled, candidate = std::move(candidate), plan = std::move(plan)]() mutable {
                    MixAnalysis after;
                    const auto error = analyseMixSafely(candidate, *cancelled, after);
                    if (cancelled->load(std::memory_order_relaxed)) return;
                    juce::MessageManager::callAsync([safe, id, revision, error, before, after = std::move(after), plan = std::move(plan)]() mutable {
                        if (!safe || !safe->checkMixRevision(id, revision)) return;
                        if (error.isNotEmpty() || !after.master.integrated)
                            return safe->finishAssistantTurn(error.isNotEmpty() ? tr(error) : tr("The proposed mix was silent."),
                                ai::ConversationOutcome::failed);
                        plan.summary += "\n\n" + mixBalanceReadings(before, after);
                        if (after.master.truePeak > 0)
                            plan.summary += "\n" + tr("The proposed mix exceeds 0 dBTP in this excerpt.");
                        safe->setStatus("Mix refinement ready to review.");
                        safe->presentAssistantPlan(std::move(plan));
                    });
                });
            });
        });
    });
}

void Editor::cancelMixAnalysis()
{
    if (auto cancelled = std::exchange(mixAnalysisCancel, {}))
        cancelled->store(true, std::memory_order_relaxed);
}

bool Editor::checkMixRevision(uint64_t id, uint64_t revision)
{
    if (!activeAssistant || activeAssistant->id != id) return false;
    if (session.revision() == revision && !session.hasRecording() && !projectOpenJob &&
        activeAssistant->mixRevision == ai::QueuedCommand::MixRevision{session.pluginChanges(), session.sampleRate()}) return true;
    finishAssistantTurn("The mix changed. Run Refine mix again.", ai::ConversationOutcome::failed);
    return false;
}

bool Editor::requestAssistantEdit(const juce::String& command, bool arrange)
{
    if (session.hasRecording() || appPreferences.assistant.provider == ai::Provider::none || (arrange && assistantAwaitingProjectName) ||
        (!assistantAwaitingProjectName && assistantQueue.size() >= maxQueuedAssistantCommands))
        return false;
    const auto project = session.arrangement();
    const auto id = ++assistantSequence;
    if (assistantAwaitingProjectName)
    {
        if (activeAssistant) return false;
        assistantAwaitingProjectName = false;
        const auto name = command.trim().unquoted().trim();
        assistant.queue(id, command);
        if (command.trim().equalsIgnoreCase("Cancel") || command.trim().equalsIgnoreCase(tr("Cancel")))
        {
            recordAssistantTurn(id, command, "New project canceled.", ai::ConversationOutcome::canceled);
            updateAssistant(project, false);
            startNextAssistantEdit();
            return true;
        }
        activeAssistant = ai::QueuedCommand{id, command, {}, assistant.autoApplyEnabled()};
        presentAssistantPlan(ai::newProjectPlan(project, name));
        return true;
    }
    const auto request = arrange ? (command.isEmpty() ? tr("Arrange") : tr("Arrange") + " — " + command) : command;
    assistantQueue.push_back({id, request, arrange ? ai::QueuedSelection{} : ai::QueuedSelection::capture(project, assistantSelection(project)),
                              assistant.autoApplyEnabled(), session.position(), arrange});
    assistant.queue(id, request);
    updateAssistant(project, false);
    startNextAssistantEdit();
    return true;
}

void Editor::startNextAssistantEdit()
{
    if (activeAssistant || assistantQueue.empty() || assistantAwaitingProjectName ||
        session.hasRecording() || confirming || writingProject || chooser || projectOpenJob)
        return;
    const auto config = appPreferences.assistant;
    const auto key = ai::readKey(config.provider);
    while (!assistantQueue.empty())
    {
        auto command = std::move(assistantQueue.front());
        assistantQueue.pop_front();
        auto project = session.arrangement();
        updateAssistant(project, false);
        if (config.provider != ai::Provider::codexCli && !ai::validKey(key))
        {
            recordAssistantTurn(command.id, command.command, "Set an API key in Settings > AI.", ai::ConversationOutcome::failed);
            continue;
        }
        const auto selection = command.selection.resolve(project);
        if (!selection)
        {
            recordAssistantTurn(command.id, command.command, "The queued selection changed. Send the message again with the current selection.",
                                ai::ConversationOutcome::failed);
            continue;
        }
        const ai::EditorContext context{*selection, command.playhead, trackClipboard.content.tracks.size(), trackClipboardRevision};
        juce::Array<juce::PluginDescription> catalog;
        juce::String prompt;
        if (!command.arrange)
        {
            pluginCatalog->ensureLoaded();
            catalog = pluginCatalog->enabledEntries();
            prompt = ai::projectPrompt(project, *selection, command.command, assistantHistory, catalog, context);
        }
        if (prompt.getNumBytesAsUTF8() > 256 * 1024)
        {
            recordAssistantTurn(command.id, command.command, "This project has too many track and clip details for a single command.",
                                ai::ConversationOutcome::failed);
            continue;
        }
        const auto id = command.id;
        activeAssistant = std::move(command);
        assistant.waiting(id);
        const auto snapshot = std::make_shared<const Arrangement>(std::move(project));
        auto finished = [safe = juce::Component::SafePointer<Editor>(this), id, snapshot,
                         catalog = std::move(catalog), context, sampleRate = session.sampleRate()](ai::Reply reply) {
                auto* editor = safe.getComponent();
                if (!editor || !editor->activeAssistant || editor->activeAssistant->id != id)
                    return;
                editor->assistant.recordApiTrace(id, std::move(reply.trace));
                if (editor->session.revision() != snapshot->revision)
                {
                    editor->finishAssistantTurn("The project changed. Send the command again.", ai::ConversationOutcome::failed);
                    return;
                }
                if (reply.error.isNotEmpty())
                {
                    editor->finishAssistantTurn(tr(reply.error), ai::ConversationOutcome::failed);
                    return;
                }
                editor->presentAssistantPlan(editor->activeAssistant->arrange
                    ? ai::previewArrangement(*snapshot, std::move(reply.text))
                    : ai::preview(*snapshot, std::move(reply.text), catalog, sampleRate, context));
            };
        if (activeAssistant->arrange)
            ai::requestArrangement(config, key, snapshot, activeAssistant->command, assistantHistory, std::move(finished));
        else
            ai::request(config, key, std::move(prompt), std::move(finished));
        return;
    }
}

void Editor::presentAssistantPlan(ai::Plan plan)
{
    if (!activeAssistant) return;
    if (!plan.canApply())
        return finishAssistantTurn(plan.summary, plan.rejected ? ai::ConversationOutcome::failed : ai::ConversationOutcome::replied);

    if (plan.editorAction && plan.editorAction->type == ai::EditorActionType::newProject &&
        plan.editorAction->text.isEmpty())
    {
        assistantAwaitingProjectName = true;
        return finishAssistantTurn(plan.summary);
    }

    assistantPlan = std::move(plan);
    if (activeAssistant->autoApply && assistant.autoApplyEnabled() && !session.hasRecording())
        applyAssistantEdit();
    else
        assistant.showPreview(activeAssistant->id, assistantPlan->summary);
}

void Editor::recordAssistantTurn(uint64_t id, const juce::String& request, const juce::String& response,
                         ai::ConversationOutcome outcome)
{
    assistantHistory.add(request, response, outcome);
    assistant.finish(id, response);
    saveAssistantHistory();
}

void Editor::finishAssistantTurn(const juce::String& message, ai::ConversationOutcome outcome)
{
    cancelMixAnalysis();
    if (const auto command = std::exchange(activeAssistant, {}))
        recordAssistantTurn(command->id, command->command, message, outcome);
    assistantPlan.reset();
    updateAssistant(session.arrangement(), session.hasRecording());
    startNextAssistantEdit();
}

void Editor::saveAssistantHistory()
{
    if (projectFile != juce::File{} && !assistantHistory.save(assistantHistoryFolder, projectFile))
        setStatus(tr("Could not save this project’s AI history."));
}

void Editor::resetAssistant(bool keepHistory)
{
    cancelMixAnalysis();
    activeAssistant.reset();
    assistantPlan.reset();
    assistantAwaitingProjectName = false;
    assistantQueue.clear();
    if (!keepHistory) assistantHistory.clear();
    assistant.reset(assistantHistory);
}
}
