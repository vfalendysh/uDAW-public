#include "Editor.h"
#include "../GuitarPatches.h"
#include "../OutputControlView.h"
#include "../RoutingMatrixView.h"
#include "../SignalPathView.h"

namespace studio::app
{
void Editor::updateSignalPath()
{
    const auto snapshot = session.inspectSignalPath();
    if (!snapshot) return;
    SignalPath::Devices endpoints;
    endpoints.volume = appPreferences.outputVolume;
    if (auto* output = devices.getCurrentAudioDevice())
    {
        endpoints.output = currentPlaybackOutput();
        const auto names = output->getOutputChannelNames();
        const auto active = output->getActiveOutputChannels();
        juce::StringArray main;
        for (auto channel = active.findNextSetBit(0); channel >= 0 && main.size() < 2;
             channel = active.findNextSetBit(channel + 1))
            if (juce::isPositiveAndBelow(channel, names.size())) main.add(names[channel]);
        endpoints.channels = main.joinIntoString("  /  ");
    }
    for (size_t i = 0; i < snapshot->project.tracks.size(); ++i)
    {
        const auto& track = snapshot->project.tracks[i];
        endpoints.armed.set(i, armed.contains(track.id));
        if (!track.isGroup) endpoints.inputProblems[i] = assignedInputProblem(track);
    }
    static_cast<SignalPathView*>(signalPathWindow->getContentComponent())->update(SignalPath::build(*snapshot, endpoints));
}

void Editor::showRecordReady()
{
    if (!enabledCommand(transportRecordReady)) return;
    if (recordReadyWindow)
    {
        recordReadyWindow->toFront(true);
        return;
    }
    const auto project = session.arrangement();
    const auto opening = selectedTrackData().value_or(Track{});
    auto inputs = audioInputOptions(opening, session.audioRates().recording);
    const auto preferred = appPreferences.useDefaultRecordingInput ? std::optional{appPreferences.defaultRecordingInput} : std::nullopt;
    if (preferred && std::none_of(inputs.begin(), inputs.end(), [&](const auto& input) { return input.key == preferred->device; }))
        inputs.push_back({preferred->device, recordingRouteLabel(preferred->device), {},
                          inputProblem(preferred->device, preferred->channel, preferred->usesInputPair()), {}});
    for (const auto& track : project.tracks)
        if (track.acceptsAudio() && track.inputDevice.isNotEmpty() &&
            std::none_of(inputs.begin(), inputs.end(), [&](const auto& input) { return input.key == track.inputDevice; }))
            inputs.push_back({track.inputDevice, recordingRouteLabel(track.inputDevice), {}, assignedInputProblem(track), {}});
    const auto* output = devices.getCurrentAudioDevice();
    pluginCatalog->ensureLoaded();
    auto form = std::make_unique<RecordReadyView>(project, opening.id, std::move(inputs),
                                                  cueOutputPairs(session.monitorSnapshot().advanced),
        output ? output->getName() : tr("Unavailable"),
        juce::File::getSpecialLocation(juce::File::tempDirectory).getBytesFreeOnVolume(), output != nullptr, preferred, pluginCatalog->enabledEntries());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), view = form.get()]
        (RecordReadyView::Choice choice, bool start) {
            if (auto* editor = safe.getComponent())
                editor->applyRecordReady(*view, std::move(choice), start);
        };
    recordReadyWindow = launchSettingsDialog(std::move(form), *this, tr("Record Ready"));
}

void Editor::applyRecordReady(RecordReadyView& view, RecordReadyView::Choice choice, bool start)
{
    const auto project = session.arrangement();
    const auto existing = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const auto& track) { return track.id == choice.track; });
    const auto create = choice.track.isNull();
    if ((!create && existing == project.tracks.end()) || session.hasRecording())
        return view.showMessage("The track is no longer available.");
    if (!create && existing->editLock != EditLock::none)
        return view.showMessage("Unlock this track to record.");
    if (auto problem = inputProblem(choice.input, choice.channel, choice.stereo && !choice.duplicate); problem.isNotEmpty())
        return view.showMessage(trf("Input unavailable. {0}", {tr(problem)}));
    auto draft = create ? Track{} : *existing;
    if (create) draft.name = tr("Audio") + " " + juce::String(project.tracks.size() + 1);
    draft.inputDevice = choice.input;
    draft.internalInputSource = juce::Uuid::null();
    draft.inputChannel = choice.channel;
    draft.stereoInput = choice.stereo;
    draft.duplicateInput = choice.duplicate;
    draft.monitor = choice.monitor && !RecordingDevices::isLoopback(choice.input);
    if (choice.patch >= guitarPatchPresetBase)
    {
        pluginCatalog->ensureLoaded();
        if (!guitarPatchAvailable(choice.patch, pluginCatalog->enabledEntries()))
            return view.showMessage("A plug-in required by this patch is unavailable.");
        auto patch = buildFactoryTrackPatch(choice.patch);
        PluginRuntime::loadStockInserts(patch, session.sampleRate(), true);
        if (patch.plugins.empty() || std::any_of(patch.plugins.begin(), patch.plugins.end(), [](const auto& slot) { return !slot.live; }))
            return view.showMessage("Could not load the patch.");
        draft.plugins = std::move(patch.plugins);
        draft.guitarRig.reset();
        draft.mix.effectsEnabled = true;
        draft.printInputEffect = false;
        if (create)
        {
            draft.badge = patch.badge;
            draft.name = patch.name;
        }
    }
    if (juce::isPositiveAndBelow(choice.cue, static_cast<int>(CueSend::pairCount)))
        draft.cueSends[static_cast<size_t>(choice.cue)].level = choice.cueLevel;
    const auto id = draft.id;
    const auto track = session.applyRecordingSetup(std::move(draft), create, project.revision);
    if (track < 0) return view.showMessage("Could not apply the recording setup.");
    armed.insert(id);
    monitorPlan.clear();
    midiEdited();
    timeline.select(-1, track);
    scrollTrackIntoView(track);
    view.setTracks(session.arrangement(), id);
    const auto available = std::any_of(openCaptureRoutes.begin(), openCaptureRoutes.end(),
        [track](const RecordRoute& route) { return route.track == track; });
    if (available)
    {
        const auto latency = session.monitorLatency(track);
        view.showChecked(track, latency ? latency->total() : -1, static_cast<int>(armed.size()));
    }
    else
        view.showMessage("Input monitoring unavailable.");
    if (start)
    {
        toggleRecording();
        if (session.hasRecording() && recordReadyWindow) recordReadyWindow->exitModalState(0);
        else if (!session.hasRecording()) view.showMessage(toast.lastMessage());
    }
}

void Editor::showOutputControl()
{
    if (!enabledCommand(viewOutputControl)) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<OutputControlView>(project, devices.getCurrentAudioDevice());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision](OutputControl control) {
        auto* editor = safe.getComponent();
        if (!editor) return tr("Could not save output settings.");
        const auto* device = editor->devices.getCurrentAudioDevice();
        if (control.enabled && (!device || HardwareOutputLayout::key(*device) != control.device))
            return tr("The playback device changed. Reopen Output Control.");
        if (!editor->session.setOutputControl(std::move(control), revision))
            return tr("The project changed. Reopen Output Control.");
        editor->midiEdited();
        return juce::String{};
    };
    launchRecordingEdit("Output Control", std::move(form));
}

void Editor::showRoutingMatrix()
{
    if (!enabledCommand(viewRoutingMatrix)) return;
    auto project = session.arrangement();
    auto form = std::make_unique<RoutingMatrixView>(std::move(project.tracks));
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision](std::span<const Track> edited) {
        auto* editor = safe.getComponent();
        if (!editor || !editor->session.applyRoutingMatrix(edited, revision)) return false;
        editor->midiEdited();
        return true;
    };
    launchRecordingEdit("Routing matrix", std::move(form));
}

void Editor::showSignalPath(std::optional<juce::Uuid> focus)
{
    if (!focus && signalPathWindow && signalPathWindow->isVisible())
    {
        signalPathWindow->setVisible(false);
        return;
    }
    if (!signalPathWindow)
    {
        constexpr int frameAllowance = 4 * SettingsPanel::padding;
        const auto display = getParentMonitorArea() / juce::Component::getApproximateScaleFactorForComponent(this);
        const auto width = display.isEmpty() ? 1000 : std::clamp(display.getWidth() - frameAllowance, 460, 1000);
        signalPathWindow.reset(createSettingsDialog(std::make_unique<SignalPathView>(width), *this, tr("Signal Path")));
    }
    updateSignalPath();
    static_cast<SignalPathView*>(signalPathWindow->getContentComponent())->focusTrack(focus.value_or(juce::Uuid::null()));
    signalPathWindow->setVisible(true);
    signalPathWindow->toFront(true);
}
}
