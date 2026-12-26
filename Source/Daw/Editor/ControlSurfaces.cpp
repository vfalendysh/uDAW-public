#include "Editor.h"
#include "../InternalRecording.h"
#include "../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../MidiSurfaceView.h"

namespace studio::app
{
void Editor::handleIncomingMidiMessage(juce::MidiInput* input, const juce::MidiMessage& message)
{
    if (input == nullptr) return;
    const auto receivedAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto device = input->getIdentifier();
    const auto eventTime = midiInputClock.toHostTime(device, message.getTimeStamp(), receivedAt);
    if (!surfaceQueue.receive(device, message))
        session.receiveMidi(device, message.withTimeStamp(eventTime));
}

juce::String Editor::midiInputProblem(const Track& track) const
{
    if (track.midiInput.isEmpty())
        return {};
    return std::any_of(midiCatalog.begin(), midiCatalog.end(), [&](const juce::MidiDeviceInfo& device) {
        return device.identifier == track.midiInput;
    }) ? juce::String{} : juce::String("unavailable");
}

juce::String Editor::assignedInputProblem(const Track& track) const
{
    if (track.hasInternalInput())
        if (const auto* problem = studio::internalInputProblem(session.arrangement().tracks, track))
            return tr(problem);
    return track.isMidi ? midiInputProblem(track) : inputProblem(track.inputDevice, track.inputChannel, track.usesInputPair());
}

juce::String Editor::recordingProblem(const Arrangement& project) const
{
    bool hasArmedTrack = false;
    for (const auto& track : project.tracks)
    {
        if (!armed.contains(track.id) || track.isGroup) continue;
        hasArmedTrack = true;
        const auto computerMidi = usesComputerMidi(project.tracks, track);
        if (track.hasInternalInput())
            if (const auto* problem = studio::internalInputProblem(project.tracks, track))
                return track.name + "\n" + tr(problem);
        if (const auto* problem = trackRecordingProblem(track, assignedInputProblem(track), computerMidi))
            return track.name + "\n" + tr(problem);
        if (track.isMidi && !computerMidi && !track.hasOnScreenMidiInput() && !devices.isMidiInputDeviceEnabled(track.midiInput))
            return track.name + "\n" + tr("Choose an available recording input in Track Settings.");
    }
    if (!hasArmedTrack) return tr("Arm a track with an available input to record.");
    if (devices.getCurrentAudioDevice() == nullptr) return tr("The default playback device is unavailable.");
    return {};
}

void Editor::updateMidiRouting(const Arrangement& project)
{
    std::set<juce::String> wanted;
    if (appPreferences.surface.input.isNotEmpty())
        wanted.insert(appPreferences.surface.input);
    if (surfaceLearningDevice.isNotEmpty())
        wanted.insert(surfaceLearningDevice);
    std::set<juce::Uuid> monitorTracks;
    auto selected = juce::Uuid::null();
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (const auto& track = project.tracks[i]; track.isMidi)
        {
            if (track.midiInput.isNotEmpty())
                wanted.insert(track.midiInput);
            if (armed.contains(track.id) || static_cast<int>(i) == timeline.selectedTrack)
                monitorTracks.insert(track.id);
            if (static_cast<int>(i) == timeline.selectedTrack)
                selected = track.id;
        }
    updateComputerKeyboard(project);
    session.setMidiMonitorTracks(std::move(monitorTracks), selected);
    for (const auto& id : midiEnabled)
        if (!wanted.contains(id))
            devices.setMidiInputDeviceEnabled(id, false);
    for (const auto& id : wanted)
        if (!devices.isMidiInputDeviceEnabled(id))
        {
            const auto available = std::any_of(midiCatalog.begin(), midiCatalog.end(), [&](const juce::MidiDeviceInfo& device) {
                return device.identifier == id;
            });
            if (available)
                devices.setMidiInputDeviceEnabled(id, true);
        }
    midiEnabled = std::move(wanted);
}

void Editor::configureMidiSurface()
{
    surfaceQueue.configure(appPreferences.surface);
    surfaceBindings = activeSurfaceBindings(appPreferences.surface);
    surfacePrevious.assign(surfaceBindings.size(), 0);
    surfaceSent.assign(surfaceBindings.size(), -1);
    surfaceBank = 0;
    surfaceGestureBinding = -1;
    surfaceOutput.reset();
    refreshSurfaceOutput();
}

void Editor::refreshSurfaceOutput()
{
    const auto& id = appPreferences.surface.output;
    if (id.isEmpty())
        return;
    const auto outputs = juce::MidiOutput::getAvailableDevices();
    const auto present = std::any_of(outputs.begin(), outputs.end(), [&](const auto& endpoint) { return endpoint.identifier == id; });
    if (!present)
        surfaceOutput.reset();
    else if (!surfaceOutput)
    {
        surfaceOutput = juce::MidiOutput::openDevice(id);
        std::fill(surfaceSent.begin(), surfaceSent.end(), -1);
    }
}

void Editor::learnSurfaceInput(const juce::String& input)
{
    surfaceLearningDevice = input;
    surfaceQueue.learn(input);
    if (input.isNotEmpty())
        midiCatalog = juce::MidiInput::getAvailableDevices();
    updateMidiRouting(session.arrangement());
}

void Editor::showMidiSurface()
{
    if (!enabledCommand(appMidiControl))
        return;
    auto form = std::make_unique<MidiSurfaceView>(appPreferences.surface, juce::MidiInput::getAvailableDevices(),
                                                 juce::MidiOutput::getAvailableDevices());
    form->learningChanged = [safe = juce::Component::SafePointer<Editor>(this)](const juce::String& input) {
        if (auto* editor = safe.getComponent()) editor->learnSurfaceInput(input);
    };
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this)](const MidiSurfaceSettings& surface) {
        auto* editor = safe.getComponent();
        if (!editor)
            return false;
        auto settings = editor->preferences.read().settings;
        settings.surface = surface;
        if (!editor->preferences.saveSettings(settings))
            return false;
        editor->appPreferences.surface = surface;
        editor->configureMidiSurface();
        editor->updateControls();
        editor->setStatus("MIDI control settings saved.");
        return true;
    };
    if (hostMacroWindow) hostMacroWindow.reset();
    surfaceWindow = launchSettingsDialog(std::move(form), *this, tr("MIDI Control"));
}

int Editor::surfaceTrack(const SurfaceBinding& binding, const Arrangement& project) const
{
    const auto index = binding.slot < 0 ? timeline.selectedTrack : std::min(surfaceBank, lastSurfaceBank(project)) + binding.slot;
    return juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ? index : -1;
}

int Editor::lastSurfaceBank(const Arrangement& project)
{
    return std::max(0, static_cast<int>(project.tracks.size()) - 1) / 8 * 8;
}

void Editor::processOscControl()
{
    size_t dropped = 0;
    const auto commands = oscControl.take(&dropped);
    const auto report = juce::ScopeGuard{[&] {
        if (dropped != 0) setStatus(tr("Some OSC control events were dropped during a burst."));
    }};
    if (commands.empty() || chooser || confirming || juce::Component::getCurrentlyModalComponent() != nullptr)
        return;
    bool changed = false;
    for (const auto& command : commands)
    {
        if (command.action <= OscControlCommand::forward)
        {
            constexpr std::array transport {transportPlay, transportStop, transportRecord, transportBack, transportForward};
            const auto action = transport[static_cast<size_t>(command.action)];
            if (!(action == transportPlay && session.isPlaying()) && enabledCommand(action))
                runCommand(action);
            continue;
        }
        const auto project = session.arrangement();
        if (session.hasRecording() || !juce::isPositiveAndBelow(command.track, static_cast<int>(project.tracks.size())))
            continue;
        const auto& channel = project.tracks[static_cast<size_t>(command.track)];
        auto mix = channel.mix;
        switch (command.action)
        {
            case OscControlCommand::arm:
                if (!channel.frozen && !channel.isGroup)
                {
                    if (command.value == 0) changed |= armed.erase(channel.id) != 0;
                    else changed |= armed.insert(channel.id).second;
                }
                break;
            case OscControlCommand::mute: mix.muted = command.value != 0; break;
            case OscControlCommand::solo: mix.solo = command.value != 0; break;
            case OscControlCommand::gain:
                TrackHeader::setMixValue(mix, TrackHeader::Fader::gain, command.value);
                break;
            case OscControlCommand::pan:
                if (channel.activeAutomation(AutomationParameter::balance).empty())
                    mix.pan = command.value;
                break;
            default: break;
        }
        if (mix != channel.mix)
        {
            session.setTrackMix(command.track, mix);
            changed = true;
        }
    }
    if (changed)
    {
        refreshDirty();
        updateControls();
        timeline.repaint();
    }
}

void Editor::processSurfaceEvents()
{
    refreshHostMacroMidi();
    const auto open = surfaceWindow != nullptr && surfaceWindow->isCurrentlyModal();
    if (!open && surfaceLearningDevice.isNotEmpty())
        learnSurfaceInput({});
    bool mixChanged = false;
    size_t dropped = 0;
    for (const auto& signal : surfaceQueue.take(&dropped))
    {
        if (signal.hostMacro)
        {
            mixChanged |= processHostMacroMidi(signal);
            continue;
        }
        if (signal.learned)
        {
            if (open)
                static_cast<MidiSurfaceView*>(surfaceWindow->getContentComponent())->accept(signal);
            continue;
        }
        mixChanged |= processSurfaceSignal(signal);
    }
    if (mixChanged)
    {
        refreshDirty();
        updateControls();
        timeline.repaint();
    }
    if (dropped != 0) setStatus(tr("Some MIDI control events were dropped during a burst."));
}

bool Editor::processSurfaceSignal(const SurfaceSignal& signal)
{
    const auto& mappings = surfaceBindings;
    const auto found = std::find_if(mappings.begin(), mappings.end(), [&](const auto& binding) { return binding.key == signal.control; });
    if (found == mappings.end())
        return false;
    const auto index = static_cast<size_t>(found - mappings.begin());
    const auto previous = std::exchange(surfacePrevious[index], signal.value);
    if (chooser || confirming || juce::Component::getCurrentlyModalComponent() != nullptr)
        return false;
    const auto threshold = signal.control.note ? 1 : 64;
    const auto action = found->action;
    if (!isSurfaceFader(action) && (signal.value < threshold || previous >= threshold))
        return false;

    if (action == SurfaceAction::jogBack || action == SurfaceAction::jogForward)
    {
        constexpr double jogSeconds = 0.1;
        seekPlayhead(session.position() + (action == SurfaceAction::jogBack ? -jogSeconds : jogSeconds), true);
        return false;
    }

    if (action <= SurfaceAction::forward)
    {
        if (appPreferences.surface.mackie && action == SurfaceAction::play && session.isPlaying())
            return false;
        constexpr std::array commands {transportPlay, transportStop, transportRecord, transportLooper, transportBack, transportForward};
        const auto command = commands[static_cast<size_t>(action)];
        if (enabledCommand(command)) runCommand(command);
        return false;
    }
    const auto project = session.arrangement();
    if (action == SurfaceAction::previousBank || action == SurfaceAction::nextBank)
    {
        surfaceBank = juce::jlimit(0, lastSurfaceBank(project), surfaceBank + (action == SurfaceAction::nextBank ? 8 : -8));
        if (!project.tracks.empty())
            selectMixerChannel(surfaceBank);
        setStatus(trf("MIDI control bank starting at track {0}.", {juce::String(surfaceBank + 1)}));
        return false;
    }
    const auto track = surfaceTrack(*found, project);
    if (action == SurfaceAction::pedalboardExpression)
    {
        if (track >= 0)
            for (const auto& slot : project.tracks[static_cast<size_t>(track)].plugins)
                if (!slot.bypassed && slot.live)
                    slot.live->queuePedalboardExpression(signal.value / (signal.control.pitch ? 16383.0f : 127.0f));
        return false;
    }
    if (isPedalboardCommand(action))
    {
        constexpr std::array commands {std::pair{GuitarPedalboard::sceneController, GuitarPedalboard::sceneCount},
            std::pair{GuitarPedalboard::sceneController, GuitarPedalboard::sceneCount + 1}, std::pair{GuitarPedalboard::tapController, 127},
            std::pair{GuitarPedalboard::looperController, 127}, std::pair{GuitarPedalboard::looperStopController, 127}};
        const auto [controller, value] = commands[static_cast<size_t>(action) - static_cast<size_t>(SurfaceAction::pedalboardNextScene)];
        if (track >= 0)
            for (const auto& slot : project.tracks[static_cast<size_t>(track)].plugins)
                if (!slot.bypassed && slot.live) slot.live->queuePedalboardCommand(controller, value);
        return false;
    }
    if (action == SurfaceAction::liveLoopCapture || action == SurfaceAction::echoChamberFreeze)
    {
        if (track >= 0)
            for (const auto& slot : project.tracks[static_cast<size_t>(track)].plugins)
                if (!slot.bypassed && slot.live && (action == SurfaceAction::liveLoopCapture
                    ? slot.live->toggleLiveLoop() : slot.live->toggleEchoChamberFreeze()))
                    break;
        return false;
    }
    const bool master = action == SurfaceAction::masterGain;
    if ((!master && track < 0) || session.hasRecording())
        return false;
    const auto& channel = master ? project.master : project.tracks[static_cast<size_t>(track)];
    if (action == SurfaceAction::arm)
    {
        if (channel.frozen || channel.isGroup)
            return false;
        if (armed.erase(channel.id) == 0)
            armed.insert(channel.id);
        return true;
    }
    if (action == SurfaceAction::select)
    {
        selectMixerChannel(track);
        return false;
    }
    auto mix = channel.mix;
    bool undoable = true;
    if (isSurfaceFader(action))
    {
        const auto gain = action != SurfaceAction::pan;
        if (!gain && !channel.activeAutomation(AutomationParameter::balance).empty())
            return false;
        const auto normalized = signal.value / (signal.control.pitch ? 16383.0f : 127.0f);
        const auto relativeSteps = (signal.value & 0x3f) * ((signal.value & 0x40) != 0 ? -1 : 1);
        const auto pan = appPreferences.surface.mackie
            ? std::clamp(mix.pan * 100.0f + relativeSteps * 2.0f, -100.0f, 100.0f)
            : std::round(juce::jmap(normalized, -100.0f, 100.0f));
        const auto db = juce::jmap(normalized, -36.0f, 6.0f);
        TrackHeader::setMixValue(mix, gain ? TrackHeader::Fader::gain : TrackHeader::Fader::balance,
                                 gain ? (signal.control.pitch ? db : std::round(db * 2) / 2) : pan);
        if (mix == channel.mix)
            return false;
        const auto now = juce::Time::getMillisecondCounter();
        undoable = surfaceGestureBinding != static_cast<int>(index) || surfaceGestureTrack != track || now - surfaceGestureAt > 330;
        surfaceGestureTrack = track;
        surfaceGestureBinding = static_cast<int>(index);
        surfaceGestureAt = now;
    }
    else if (action == SurfaceAction::mute)
        mix.muted = !mix.muted;
    else if (action == SurfaceAction::solo)
        mix.solo = !mix.solo;
    if (mix == channel.mix)
        return false;
    if (master) session.setMasterMix(mix, undoable);
    else session.setTrackMix(track, mix, undoable);
    return true;
}

void Editor::updateSurfaceFeedback()
{
    if (!surfaceOutput || surfaceBindings.empty() || surfaceLearningDevice.isNotEmpty())
        return;
    const auto feedback = session.surfaceFeedback(surfaceBank, timeline.selectedTrack);
    surfaceBank = feedback.firstTrack;
    const auto gainFeedback = [](float gain, bool pitch) {
        const auto maximum = pitch ? 16383 : 127;
        return juce::jlimit(0, maximum,
            juce::roundToInt((juce::Decibels::gainToDecibels(gain, -36.0f) + 36) * maximum / 42));
    };
    for (size_t i = 0; i < surfaceBindings.size(); ++i)
    {
        const auto& binding = surfaceBindings[i];
        auto key = binding.key;
        int value = 0;
        switch (binding.action)
        {
            case SurfaceAction::play: value = feedback.playing && !feedback.taking ? 127 : 0; break;
            case SurfaceAction::stop: value = !feedback.playing && !feedback.taking ? 127 : 0; break;
            case SurfaceAction::record: value = feedback.taking ? 127 : 0; break;
            case SurfaceAction::looper: value = feedback.looping ? 127 : 0; break;
            case SurfaceAction::previousBank: value = surfaceBank > 0 ? 127 : 0; break;
            case SurfaceAction::nextBank: value = surfaceBank < feedback.lastBank ? 127 : 0; break;
            case SurfaceAction::back: case SurfaceAction::forward: break;
            case SurfaceAction::jogBack: case SurfaceAction::jogForward: case SurfaceAction::liveLoopCapture:
            case SurfaceAction::echoChamberFreeze: case SurfaceAction::pedalboardExpression:
            case SurfaceAction::pedalboardNextScene: case SurfaceAction::pedalboardPreviousScene: case SurfaceAction::pedalboardTap:
            case SurfaceAction::pedalboardLooper: case SurfaceAction::pedalboardLooperStop: continue;
            case SurfaceAction::masterGain: value = gainFeedback(feedback.masterGain, key.pitch); break;
            default:
            {
                const auto& channel = binding.slot < 0 ? feedback.selected : feedback.bank[static_cast<size_t>(binding.slot)];
                if (!channel) break;
                if (binding.action == SurfaceAction::gain)
                    value = gainFeedback(channel->gain, key.pitch);
                else if (binding.action == SurfaceAction::pan)
                    value = appPreferences.surface.mackie
                        ? 0x10 + juce::jlimit(1, 11, 1 + juce::roundToInt((channel->pan + 1) * 5))
                        : juce::jlimit(0, 127, juce::roundToInt((channel->pan + 1) * 63.5f));
                else if (binding.action == SurfaceAction::arm)
                    value = armed.contains(channel->id) ? 127 : 0;
                else if (binding.action == SurfaceAction::select)
                    value = binding.slot < 0 || timeline.selectedTrack == surfaceBank + binding.slot ? 127 : 0;
                else
                    value = (binding.action == SurfaceAction::mute ? channel->muted : channel->solo) ? 127 : 0;
                break;
            }
        }
        if (appPreferences.surface.mackie && binding.action == SurfaceAction::pan)
            key.number += 0x20;
        if (std::exchange(surfaceSent[i], value) != value)
        {
            surfaceQueue.sent(key, value);
            surfaceOutput->sendMessageNow(key.message(value));
        }
    }
}
}
