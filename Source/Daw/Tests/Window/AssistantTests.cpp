#include "../../Editor/Editor.h"
#include "../../ProjectFiles.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testAssistantNewProject(const juce::File& folder)
{
    if (folder.createDirectory().failed()) return false;
    const auto revision = session.revision();
    appPreferences.assistant.provider = ai::Provider::openai;
    const auto begin = [&](const juce::String& response) {
        const auto id = ++assistantSequence;
        activeAssistant = ai::QueuedCommand{id, "New project", {}};
        assistant.queue(id, activeAssistant->command);
        presentAssistantPlan(ai::preview(session.arrangement(), response));
    };
    const auto unnamed = R"({"actions":[{"op":"newProject","target":"project"}]})";
    begin(unnamed);
    if (!assistantAwaitingProjectName || activeAssistant || assistantPlan || newProjectWindow)
        return false;
    if (!requestAssistantEdit("Cancel") || assistantAwaitingProjectName || activeAssistant || assistantPlan ||
        session.revision() != revision) return false;

    begin(unnamed);
    if (!requestAssistantEdit("CON") || assistantAwaitingProjectName ||
        !activeAssistant || !assistantPlan || !assistantPlan->editorAction ||
        assistantPlan->editorAction->text != "CON") return false;

    applyAssistantEdit(folder);
    if (!assistantAwaitingProjectName || activeAssistant || assistantPlan || session.revision() != revision)
        return false;
    if (!requestAssistantEdit(R"("Chat Session")") || !activeAssistant || !assistantPlan ||
        !assistantPlan->editorAction || assistantPlan->editorAction->text != "Chat Session") return false;
    const auto file = folder.getChildFile("Chat Session").getChildFile(projectFiles::manifest);
    if (file.exists() || newProjectWindow) return false;
    applyAssistantEdit(folder);
    if (projectFile != file || !assistantHistory.messages().empty()) return false;
    const auto turn = ++assistantSequence;
    assistant.queue(turn, "Keep the lead dry");
    assistant.setDebugMode(true);
    assistant.recordApiTrace(turn, ai::ApiTrace{"private payload", "private response", 200});
    recordAssistantTurn(turn, "Keep the lead dry", "Lead unchanged", ai::ConversationOutcome::applied);
    if (!openProject(file) || assistantHistory.messages().size() != 1 || activeAssistant || assistantPlan ||
        assistant.autoApplyEnabled() || !assistantQueue.empty()) return false;
    auto* restored = findSettingsControl<juce::Button>(assistant, "Lead unchanged");
    if (!restored || restored->onClick || assistantHistory.messages().front().request != "Keep the lead dry") return false;
    const auto project = session.arrangement();
    return !assistantAwaitingProjectName && !activeAssistant && !assistantPlan && !newProjectWindow &&
        file.existsAsFile() && projectFile == file && project.tracks.empty() && project.bpm == 120 &&
        project.signature == TimeSignature{4, 4} &&
        session.audioRates() == ProjectAudioRates{} && snapButton.getToggleState();
}

bool Editor::testAssistantChat()
{
    const auto original = appPreferences.assistant;
    const auto originalWidth = viewport.getWidth();
    appPreferences.assistant.provider = ai::Provider::openai;
    showAssistant();
    const auto project = session.arrangement();
    const auto first = ++assistantSequence;
    activeAssistant = ai::QueuedCommand{first, "First command", {}};
    assistant.queue(first, activeAssistant->command);
    assistant.waiting(first);
    if (assistant.getWidth() != sidePanelWidth || assistant.getRight() != getWidth() ||
        viewport.getWidth() != originalWidth - assistant.getWidth() ||
        assistantButton.getX() <= followButton.getX() || !assistant.testSubmit() ||
        !requestAssistantEdit("Lower the vocal") || assistantQueue.size() != 2 ||
        assistantQueue.front().command != "Mute guitar" || assistantQueue.back().command != "Lower the vocal")
        return false;
    assistantDivider.resizeChat(getWidth() - 320 - AiChatDivider::width / 2);
    if (assistant.getWidth() != 320 || !assistantDivider.isVisible()) return false;
    setAssistantFloating(true);
    if (!assistantWindow || assistantWindow->getContentComponent() != &assistant ||
        !assistantWindow->isVisible() || assistantDivider.isVisible() || viewport.getWidth() != originalWidth) return false;
    setAssistantFloating(false);
    if (assistant.getParentComponent() != this || assistant.getWidth() != 320 || !assistantDivider.isVisible()) return false;
    auto* arrangeButton = findSettingsControl<juce::TextButton>(assistant, "Arrange");
    if (!arrangeButton || !arrangeButton->isEnabled()) return false;
    arrangeButton->onClick();
    if (assistantQueue.size() != 3 || !assistantQueue.back().arrange || assistantQueue.back().autoApply) return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_AI_CHAT_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto output = juce::File(path).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(assistant.createComponentSnapshot(assistant.getLocalBounds()), *output))
            return false;
    }
    assistantPlan.emplace();
    assistantPlan->edits.revision = project.revision;
    assistant.showPreview(first, "Review first command");
    startNextAssistantEdit();
    if (!activeAssistant || activeAssistant->id != first || assistantQueue.size() != 3)
        return false;
    appPreferences.assistant.provider = ai::Provider::none;
    finishAssistantTurn("Edit canceled.", ai::ConversationOutcome::canceled);
    if (activeAssistant || !assistantQueue.empty() || assistantPlan) return false;
    resetAssistant();
    auto* check = findSettingsControl<juce::ToggleButton>(assistant, "Auto apply changes");
    const auto* input = findSettingsControl<juce::TextEditor>(assistant, "AI edit request");
    if (!check || !input || check->getToggleState() || check->getHeight() != SettingsGrid::rowHeight ||
        arrangeButton->getRight() != assistant.getWidth() - SettingsGrid::padding ||
        arrangeButton->getY() != check->getY() || arrangeButton->getHeight() != check->getHeight() ||
        arrangeButton->getX() - check->getRight() != SettingsGrid::padding ||
        check->getX() != input->getX() || check->getY() - input->getBottom() != SettingsGrid::padding) return false;
    const auto reply = R"json({"actions":[{"op":"addAudioTrack","target":"project","value":"AI review test"}]})json";
    const auto beginTurn = [&](const juce::String& command = "Add an audio track") {
        activeAssistant = ai::QueuedCommand{++assistantSequence, command, {}, assistant.autoApplyEnabled()};
        assistant.queue(activeAssistant->id, activeAssistant->command);
    };
    beginTurn("Please remove Audio 1");
    finishAssistantTurn("Could not reach the provider.", ai::ConversationOutcome::failed);
    beginTurn("Can you try again?");
    presentAssistantPlan(ai::preview(session.arrangement(), R"({"actions":[],"message":"Which take?"})"));
    beginTurn("Move all clips on Loop and Performance two bars left");
    presentAssistantPlan(ai::preview(session.arrangement(), R"({"actions":[],"message":"Which track first?"})"));
    const auto& history = assistantHistory.messages();
    if (history.size() != 3 || history[0].request != "Please remove Audio 1" ||
        history[0].outcome != ai::ConversationOutcome::failed || history[1].request != "Can you try again?" ||
        history[2].response != "Which track first?" || history[2].outcome != ai::ConversationOutcome::replied)
        return false;
    const auto revision = session.revision();
    beginTurn("Change the pan");
    presentAssistantPlan(ai::preview(session.arrangement(), R"({"actions":[{"op":"pan","target":"t0","value":100}]})"));
    if (activeAssistant || assistantPlan || session.revision() != revision ||
        history.back().outcome != ai::ConversationOutcome::failed || history.back().response.isEmpty())
        return false;

    const auto count = session.arrangement().tracks.size();
    beginTurn();
    check->setToggleState(true, juce::dontSendNotification);
    presentAssistantPlan(ai::preview(session.arrangement(), reply));
    if (!assistantPlan || !activeAssistant || session.arrangement().tracks.size() != count) return false;
    applyAssistantEdit();
    if (activeAssistant || assistantPlan || session.arrangement().tracks.size() != count + 1 ||
        !session.undo() || session.arrangement().tracks.size() != count) return false;

    beginTurn();
    check->setToggleState(false, juce::dontSendNotification);
    presentAssistantPlan(ai::preview(session.arrangement(), reply));
    if (!assistantPlan || !activeAssistant || session.arrangement().tracks.size() != count) return false;
    finishAssistantTurn("Edit canceled.", ai::ConversationOutcome::canceled);

    check->setToggleState(true, juce::dontSendNotification);
    beginTurn();
    presentAssistantPlan(ai::preview(session.arrangement(), reply));
    const auto completed = !activeAssistant && !assistantPlan && session.arrangement().tracks.size() == count + 1 &&
                           session.undo() && session.arrangement().tracks.size() == count;
    const auto failAt = [](int step) { std::fprintf(stderr, "AI editor test failed at step %d.\n", step); return false; };
    if (!completed) return failAt(1);
    midiEdited();
    check->setToggleState(true, juce::dontSendNotification);
    const auto send = [&](const char* response, ai::EditorContext context = {}) {
        beginTurn();
        context.clipboardTracks = trackClipboard.content.tracks.size();
        context.clipboardRevision = trackClipboardRevision;
        presentAssistantPlan(ai::preview(session.arrangement(), response, {}, session.sampleRate(), context));
        return !activeAssistant && !assistantPlan;
    };
    const auto lead = session.addTrack({}, true, false, false, 0, false, false, "AI Lead");
    const auto bus = session.addTrack({}, false, true, false, 0, false, false, "AI Bus");
    if (lead < 0 || bus != lead + 1) return failAt(13);
    midiEdited();
    const auto leadId = session.arrangement().tracks[static_cast<size_t>(lead)].id;
    const auto busId = session.arrangement().tracks[static_cast<size_t>(bus)].id;
    const auto request = [](const juce::String& op, int row, const juce::String& value = {}) {
        return "{\"actions\":[{\"op\":\"" + op + "\",\"target\":\"t" + juce::String(row + 1) +
               "\"" + (value.isEmpty() ? juce::String{} : ",\"value\":" + value) + "}]}";
    };
    if (!send(request("copyTrack", lead).toRawUTF8()) || trackClipboard.content.tracks.size() != 1 ||
        !send(R"json({"actions":[{"op":"pasteTrack","target":"project"}]})json") ||
        session.arrangement().tracks.back().name != "AI Lead" || !session.undo()) return failAt(23);
    midiEdited();
    const auto placement = "{\"after\":\"t" + juce::String(bus + 1) + "\"}";
    if (!send(request("copyTrack", lead, placement).toRawUTF8()) || session.arrangement().tracks.back().id == leadId ||
        session.arrangement().tracks.back().name != "AI Lead" || !session.undo()) return failAt(27);
    midiEdited();
    if (!send(request("duplicateTrack", lead, placement).toRawUTF8()) ||
        session.arrangement().tracks.back().name != "AI Lead Copy" || !session.undo()) return failAt(30);
    midiEdited();
    if (!send(request("renameTrack", lead, "\"AI Melody\"").toRawUTF8()) ||
        session.arrangement().tracks[static_cast<size_t>(lead)].name != "AI Melody" ||
        !send(request("routeTrack", lead, "\"t" + juce::String(bus + 1) + "\"").toRawUTF8()) ||
        session.arrangement().tracks[static_cast<size_t>(lead)].outputGroup != busId) return failAt(35);

    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 4;
    pattern->notes.push_back({0, 4, 60, 100, 1});
    MidiClip midi{juce::Uuid{}, leadId, "AI split pattern", 0, 4, std::move(pattern)};
    if (!session.putMidiClip(midi)) return failAt(41);
    ai::EditorContext split;
    split.playhead = session.arrangement().timing().timeAtQuarter(2);
    session.seek(0);
    if (!send(request("splitAtPlayhead", lead).toRawUTF8(), split) ||
        session.arrangement().midiClips.size() != 2 || session.arrangement().midiClips.back().beat != 2 ||
        !session.undo() || session.arrangement().midiClips.size() != 1) return failAt(47);
    if (!session.undo() || !session.undo() || !session.undo() || !session.undo() || !session.undo() ||
        session.arrangement().tracks.size() != count) return failAt(49);
    trackClipboard = {};
    ++trackClipboardRevision;
    midiEdited();
    appPreferences.assistant.debugMode = true;
    assistant.setDebugMode(true);
    const auto debugTurn = ++assistantSequence;
    assistant.queue(debugTurn, "Debug fixture");
    assistant.recordApiTrace(debugTurn, ai::ApiTrace{R"({"input":"fixture request"})", R"({"output":"fixture response"})", 200});
    assistant.finish(debugTurn, "Debug reply");
    auto* inspect = findSettingsControl<juce::Button>(assistant, "Debug reply");
    if (!inspect || !inspect->onClick) return failAt(60);
    inspect->onClick();
    auto* inspector = assistant.apiInspector();
    auto* content = inspector ? inspector->getContentComponent() : nullptr;
    auto* tabs = content ? findSettingsControl<juce::TabbedComponent>(*content) : nullptr;
    auto* close = content ? findSettingsControl<juce::TextButton>(*content, "Close") : nullptr;
    if (!tabs || tabs->getNumTabs() != 2 || !close || !close->onClick ||
        tabs->getX() != SettingsPanel::padding || close->getY() - tabs->getBottom() != SettingsPanel::padding ||
        content->getHeight() - close->getBottom() != SettingsPanel::padding ||
        close->getRight() != tabs->getRight() || close->getWidth() != settingsButtonWidth ||
        close->getHeight() != settingsFooterHeight) return failAt(64);
    auto* requestJson = findSettingsControl<juce::TextEditor>(*tabs->getTabContentComponent(0), "Request JSON");
    auto* responseJson = findSettingsControl<juce::TextEditor>(*tabs->getTabContentComponent(1), "Response JSON");
    if (!requestJson || !responseJson || !requestJson->getText().contains("fixture request") ||
        !requestJson->getText().containsChar('\n') || !responseJson->getText().contains("fixture response"))
        return failAt(68);
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_AI_DEBUG_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto output = juce::File(path).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(content->getLocalBounds()), *output)) return failAt(74);
    }
    close->onClick();
    if (assistant.apiInspector()) return failAt(75);
    resetAssistant();

    const auto originalRates = session.audioRates();
    auto alternateRates = originalRates;
    alternateRates.working = originalRates.working == 96000 ? 48000 : 96000;
    const auto mixProject = session.arrangement();
    const auto beginMix = [&] {
        beginTurn("Refine mix");
        activeAssistant->mixRevision = ai::QueuedCommand::MixRevision{session.pluginChanges(), session.sampleRate()};
    };
    beginMix();
    const auto mixTurn = activeAssistant->id;
    if (!checkMixRevision(mixTurn, mixProject.revision) || !session.setAudioRates(alternateRates)) return failAt(76);
    activeAssistant->mixRevision->plugins = session.pluginChanges();
    if (checkMixRevision(mixTurn, mixProject.revision) || activeAssistant || !session.setAudioRates(originalRates))
        return failAt(77);

    beginMix();
    presentAssistantPlan(ai::preview(mixProject, reply));
    if (!assistantPlan || !activeAssistant || !session.setAudioRates(alternateRates)) return failAt(78);
    activeAssistant->mixRevision->plugins = session.pluginChanges();
    applyAssistantEdit();
    if (activeAssistant || assistantPlan || session.revision() != mixProject.revision ||
        session.arrangement().tracks.size() != mixProject.tracks.size() || !session.setAudioRates(originalRates))
        return failAt(79);

    resetAssistant();
    appPreferences.assistant = original;
    assistant.setDebugMode(original.debugMode);
    showAssistant();
    return viewport.getWidth() == originalWidth;
}
}
