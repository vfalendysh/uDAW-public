#include "Editor.h"
#include "../TrackSettings.h"
#include "../InternalRecording.h"

namespace studio::app
{
PluginSidechainView::Sources Editor::pluginKeySources(const Arrangement& project, const juce::Uuid& destination)
{
    PluginSidechainView::Sources sources;
    for (const auto& track : project.tracks)
        if ((track.acceptsAudio() || track.isGroup) && track.id != destination)
            sources.emplace_back(track.id, track.name);
    return sources;
}

void Editor::showTrackSettings(int index)
{
    const auto project = session.arrangement();
    const auto isMaster = index == -1;
    if (settingsWindow != nullptr || session.hasRecording() ||
        (!isMaster && !juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size()))))
        return;
    const auto& track = isMaster ? project.master : project.tracks[static_cast<size_t>(index)];
    TrackInputOptions inputs;
    if (!isMaster)
    {
        if (track.isMidi)
        {
            midiCatalog = juce::MidiInput::getAvailableDevices();
            for (const auto& device : midiCatalog)
                inputs.push_back({device.identifier, device.name, {}, {}, {}});
            if (midiInputProblem(track).isNotEmpty())
                inputs.push_back({track.midiInput, track.midiInputName, {}, "unavailable", {}});
        }
        else if (!track.isGroup)
        {
            inputs = audioInputOptions(track, session.audioRates().recording);
            for (const auto& candidate : project.tracks)
            {
                if (candidate.id == track.id) continue;
                auto draft = track;
                draft.internalInputSource = candidate.id;
                const auto* problem = studio::internalInputProblem(project.tracks, draft);
                const auto kind = candidate.isGroup ? "Internal bus" : "Internal track";
                inputs.push_back({{}, tr(kind) + ": " + candidate.name, {}, problem ? tr(problem) : juce::String{},
                                  tr("Post-pan. Listen through the source mix."), candidate.id});
            }
            if (track.hasInternalInput() && studio::internalInputTrack(project.tracks, track.internalInputSource) < 0)
                inputs.push_back({{}, tr("Internal input"), {}, tr("Internal source unavailable"), {}, track.internalInputSource});
        }
        selectTrack(index);
        updateControls();
    }
    auto form = std::make_unique<TrackSettings>(pluginCatalog, index, track, armed.contains(track.id), std::move(inputs),
                                                session.sampleRate(), mixerView.channelStripHeight());
    form->enableArrangementInserts([safe = juce::Component::SafePointer<Editor>(this)] {
        if (auto* editor = safe.getComponent()) return std::pair{editor->session.position(), editor->session.songLength()};
        return std::pair{0.0, 1.0};
    }, pluginKeySources(project, track.id));
    if (!isMaster)
        form->addDynamicsSources(pluginKeySources(project, track.id));
    if (!isMaster && !track.isGroup)
    {
        std::vector<std::pair<juce::Uuid, juce::String>> buses;
        for (const auto& bus : project.tracks)
            if (bus.isGroup) buses.emplace_back(bus.id, bus.name);
        form->addBusSends(std::move(buses));
    }
    if (track.isMidi)
    {
        const auto safe = juce::Component::SafePointer<Editor>(this);
        form->previewSynth = [safe, id = track.id](std::optional<SynthSettings> patch) {
            if (auto* editor = safe.getComponent()) editor->session.setSynthPreview(id, std::move(patch));
        };
        form->synthPresetsOpen = analogPresetsOpen(track.id);
        form->synthPlaying = [safe] {
            if (auto* editor = safe.getComponent()) return editor->session.isPlaying();
            return false;
        };
        form->toggleSynthPlayback = [safe] {
            if (auto* editor = safe.getComponent())
            {
                editor->togglePlayback();
                return editor->session.isPlaying();
            }
            return false;
        };
    }
    const auto wasArmed = armed.contains(track.id);
    const auto previewChannel = [safe = juce::Component::SafePointer<Editor>(this), index, id = track.id]
        (const Track& edited, bool arm) {
        auto* owner = safe.getComponent();
        if (!owner)
            return false;
        const auto state = owner->session.arrangement();
        if (index < 0)
        {
            if (state.master.id != id || !owner->session.setMasterSettings(edited, true))
                return false;
        }
        else
        {
            if (!juce::isPositiveAndBelow(index, state.tracks.size()) ||
                state.tracks[static_cast<size_t>(index)].id != id ||
                !owner->session.setTrackSettings(index, edited, true))
                return false;
            if (arm && !edited.isGroup) owner->armed.insert(id);
            else owner->armed.erase(id);
        }
        owner->updateControls();
        owner->timeline.repaint();
        return true;
    };
    form->editSettings = [safe = juce::Component::SafePointer<Editor>(this), previewChannel, index, opening = track]
        (const Track& edited, bool arm, Session::AutoLooperOptions, bool keep, std::span<const PluginHistoryEdit> plugIns) -> juce::String {
        auto* owner = safe.getComponent();
        if (!owner || !previewChannel(edited, arm) || (keep && !owner->session.keepChannelSettingsPreview(index, opening, plugIns)))
            return "This track is no longer available for editing.";
        if (keep)
        {
            owner->refreshDirty();
            owner->updateControls();
        }
        return {};
    };
    form->cancelSettings = [safe = juce::Component::SafePointer<Editor>(this), previewChannel, opening = track, wasArmed] {
        if (auto* owner = safe.getComponent(); owner && !owner->editorClosing && previewChannel(opening, wasArmed))
            owner->refreshDirty();
    };
    effectsRack.setDeviceEditorsSuspended(true);
    settingsWindow = launchSettingsDialog(std::move(form), *this, tr(isMaster ? "Master Settings" : "Track Settings"));
}

TrackInputOptions Editor::audioInputOptions(const Track& track, int rate, bool includeLoopback)
{
    TrackInputOptions inputs;
    inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
    captureDevices.inspectAsioInputs(inputCatalog, appPreferences.enabledInputs, devices.getCurrentAudioDevice());
    const auto addInput = [&](const juce::String& key, juce::String label) {
        if (!includeLoopback && RecordingDevices::isLoopback(key)) return;
        const auto* endpoint = inputCatalog.find(key);
        const auto problem = inputProblem(key, 0);
        const auto failedAsio = endpoint && endpoint->asioDriver.isNotEmpty() &&
            endpoint->isEnabled(appPreferences.enabledInputs) && endpoint->unavailableReason.isNotEmpty();
        if (problem.isEmpty() || track.inputDevice == key || failedAsio)
            inputs.push_back({key, std::move(label), problem.isEmpty() && endpoint ? endpoint->channels : juce::StringArray{},
                problem, endpoint ? captureDevices.rateDescription(*endpoint, rate) : juce::String{}});
    };
    const auto defaultRoute = juce::String(RecordingDevices::defaultInput);
    addInput(defaultRoute, recordingRouteLabel(defaultRoute) +
              (inputCatalog.systemDefault.isEmpty() ? juce::String{} : " - " + inputCatalog.systemDefault));
    for (const auto& input : inputCatalog.devices)
        addInput(input.name, RecordingDevices::routeName(input.name));
    if (track.inputDevice.isNotEmpty() && track.inputDevice != defaultRoute && inputCatalog.find(track.inputDevice) == nullptr)
        addInput(track.inputDevice, track.inputDevice);
    return inputs;
}
}
