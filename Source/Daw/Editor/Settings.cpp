#include "Editor.h"
#include "../ProjectSettingsView.h"
#include "../../Shared/Ui/InterfaceTheme.h"
#include "../GuitarHarmony.h"
#include "../RecordingEditDialog.h"
#include "../SceneLauncherView.h"
#include "../SignalPathView.h"

namespace studio::app
{
juce::String Editor::currentPlaybackOutput() const
{
    return devices.getCurrentAudioDevice() ? devices.getAudioDeviceSetup().outputDeviceName : juce::String{};
}

void Editor::saveOutputVolume()
{
    if (volumeChangeTime && !preferences.saveOutputVolume(appPreferences.outputVolume))
        setStatus("Could not save the output volume.");
    volumeChangeTime.reset();
}

void Editor::updateOutputLevel()
{
    outputSpeaker.setLevel(appPreferences.outputVolume);
    outputLevelLabel.setText(juce::String(appPreferences.outputVolume) + "%", juce::dontSendNotification);
}

void Editor::showOutputVolumeHint()
{
    const auto value = outputVolume.getValue();
    const auto x = outputVolume.getX() + juce::roundToInt(outputVolume.getPositionOfValue(value));
    juce::AttributedString level(outputVolume.getTextFromValue(value));
    level.setJustification(juce::Justification::centred);
    level.setColour(text);
    styleValueHint(outputVolumeHint);
    outputVolumeHint.showAt(outputFace.getBounds().withX(x - 2).withWidth(4), level, 850, false, false);
    outputVolumeHint.toFront(false);
}

void Editor::changeListenerCallback(juce::ChangeBroadcaster*) { updateOutputDeviceLabel(); }

void Editor::updateOutputDeviceLabel()
{
    const auto name = currentPlaybackOutput();
    outputDeviceLabel.setTitle(name.isEmpty() ? tr("None") : name);
    updateOutputRouteCaption();
    updateOutputTooltip();
}

juce::String Editor::outputRouteCaption(const juce::String& route, const juce::Font& font, int width)
{
    const auto fits = [&](const juce::String& caption) {
        return juce::GlyphArrangement::getStringWidthInt(font, caption) <= width;
    };
    if (fits(route)) return route;
    const auto ellipsis = juce::String::charToString(0x2026);
    for (int length = route.length() - 1; length > 1; --length)
    {
        const int suffix = length / 3;
        const auto caption = route.substring(0, length - suffix) + ellipsis + route.getLastCharacters(suffix);
        if (fits(caption)) return caption;
    }
    return fits(ellipsis) ? ellipsis : juce::String{};
}

void Editor::updateOutputRouteCaption()
{
    outputDeviceLabel.setText(outputRouteCaption(outputDeviceLabel.getTitle(), outputDeviceLabel.getFont(),
                                                outputDeviceLabel.getWidth()), juce::dontSendNotification);
}

void Editor::showLowLatencySettings()
{
    auto view = std::make_unique<RecordingEditDialog>("Low-latency monitoring", "Set the plug-in delay allowed while monitoring.",
        "Plug-in delay budget (ms)", juce::String(lowLatencyMs), 3, "0123456789");
    view->onApply = [safe = juce::Component::SafePointer<Editor>(this)](juce::String value, int, int) {
        if (auto* editor = safe.getComponent())
        {
            if (const auto budget = parseInteger(value, 0, 100))
            {
                editor->lowLatencyMs = *budget;
                editor->session.setMonitorDelayBudget(*budget);
                editor->updateOutputTooltip();
                editor->setStatus("Low-latency monitoring on.");
            }
            else editor->setStatus("Enter a delay budget from 0 to 100 ms.");
        }
    };
    launchRecordingEdit("Low-latency monitoring", std::move(view));
}

void Editor::updateOutputTooltip()
{
    auto hint = outputDeviceLabel.getTitle();
    if (auto* device = devices.getCurrentAudioDevice(); device && device->getCurrentSampleRate() > 0)
    {
        const auto frames = device->getCurrentBufferSizeSamples();
        const auto milliseconds = frames * 1000.0 / device->getCurrentSampleRate();
        hint += "\n" + device->getTypeName() + "  /  " + tr("Buffer") + "  " + juce::String(frames) +
            "  (" + juce::String(milliseconds, 1) + " ms)";
        hint += "\n" + tr("Device and timing overruns") + "  " + juce::String(devices.getXRunCount()) +
            "  /  " + tr("Engine callback conflicts") + "  " + juce::String(static_cast<juce::int64>(session.audioCallbackConflicts()));
    }
    if (const auto latency = session.monitorLatency(timeline.selectedTrack))
    {
        const auto ms = [](double seconds) { return juce::String(seconds * 1000, 1) + " ms"; };
        if (latency->sharedDevice)
            hint += "\n" + tr("Shared ASIO input and output");
        hint += "\n" + tr("Estimated monitoring delay") + "  " + ms(latency->total()) +
                "\n" + tr("Capture and queue") + "  " + ms(latency->input) +
                "  /  " + tr("Inserts") + "  " + ms(latency->inserts) +
                "\n" + tr("Plug-in alignment") + "  " + ms(latency->compensation) +
                "  /  " + tr("Playback device") + "  " + ms(latency->output);
    }
    if (const auto budget = session.getMonitorDelayBudget(); budget >= 0)
    {
        hint += "\n" + tr("Low-latency monitoring") + "  /  " + juce::String(budget) + " ms";
        const auto bypassed = session.bypassedMonitorInserts();
        if (!bypassed.isEmpty())
            hint += "\n" + tr("Temporarily bypassed inserts") + "\n" + bypassed.joinIntoString("\n", 0, 6) +
                (bypassed.size() > 6 ? "\n+" + juce::String(bypassed.size() - 6) : juce::String{});
    }
    outputDeviceLabel.setTooltip(hint);
    outputVolume.setTooltip(tr("Output volume") + "  /  " + hint);
}

juce::String Editor::playbackSetupXml() const
{
    const auto setup = devices.createStateXml();
    return setup ? setup->toString() : juce::String{};
}

void Editor::showAppSettings(AppSettingsView::Page page)
{
    if (preferencesWindow)
    {
        if (auto* view = dynamic_cast<AppSettingsView*>(preferencesWindow->getContentComponent()))
            view->showPage(page);
        preferencesWindow->toFront(true);
        return;
    }
    if (!enabledCommand(appSettings))
        return;
    captureDevices.refreshAsioDrivers();
    captureDevices.refreshApplications();
    inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
    updateControls();
    const auto openingPlaybackSetup = playbackSetupXml();
    auto current = preferences.read().settings;
    current.enabledInputs = appPreferences.enabledInputs;
    auto settings = std::make_unique<AppSettingsView>(current, inputCatalog, devices,
        [this] { stopMonitoring(); },
        [this] {
            const auto error = devices.configureCapture(appPreferences.enabledInputs);
            inputPlaybackGeneration = session.playbackGeneration();
            inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
            updateOutputDeviceLabel();
            updateControls();
            return error;
        }, [this](const juce::String& route) { return probeRecordingInput(route); });
    settings->onReconnect = [this](std::optional<RecordingDevices::Catalog>& updated) -> juce::String {
        const bool busy = session.isPlaying() || session.hasRecording() || takeFinishThread.joinable() ||
            looperSession.isPlaying() || looperSession.hasRecording() || looperFinishThread.joinable() ||
            looperSession.autoLooperProgress().phase == Session::AutoLooperPhase::auditioning;
        const auto outputError = devices.retry.reopen(devices, busy, [this] {
            stopMonitoring();
            releaseAutoLooperInput();
        });
        if (busy) return outputError;
        devices.sendChangeMessage();

        // The saved input set, not pending checkbox edits, owns the live routes.
        captureDevices.refreshAsioDrivers();
        const auto inputError = devices.configureCapture(appPreferences.enabledInputs);
        inputPlaybackGeneration = session.playbackGeneration();
        auto* playback = devices.getCurrentAudioDevice();
        inputCatalog = captureDevices.scan(playback);
        captureDevices.inspectAsioInputs(inputCatalog, appPreferences.enabledInputs, playback);
        updateOutputDeviceLabel();
        updateControls();
        if (autoLooperWindow && autoLooperWindow->isVisible()) configureAutoLooperInput();
        updated = inputCatalog;
        if (outputError.isNotEmpty()) return outputError;
        if (inputError.isNotEmpty()) return inputError;
        if (lastMonitoringError.isNotEmpty()) return lastMonitoringError;
        for (const auto& device : inputCatalog.devices)
            if (device.isEnabled(appPreferences.enabledInputs) && device.asioDriver.isNotEmpty() &&
                device.unavailableReason.isNotEmpty())
                return device.name + " - " + device.unavailableReason;
        for (const auto& track : session.arrangement().tracks)
            if (track.acceptsAudio() && !track.hasInternalInput() && track.inputDevice.isNotEmpty() &&
                appPreferences.enabledInputs && appPreferences.enabledInputs->contains(track.inputDevice))
                if (auto problem = assignedInputProblem(track); problem.isNotEmpty())
                    return track.inputDevice + " - " + tr(problem);
        return {};
    };
    settings->showPage(page);
    settings->onApply = [safe = juce::Component::SafePointer<Editor>(this), view = settings.get()](AppPreferences::Settings draft) -> juce::String {
        auto* editor = safe.getComponent();
        if (editor == nullptr)
            return tr("Could not save settings.");
        draft.playbackSetup = editor->appPreferences.playbackSetup;
        draft.outputVolume = editor->appPreferences.outputVolume;
        draft.showTimeInBars = editor->appPreferences.showTimeInBars;
        draft.showTransportTimeBar = editor->appPreferences.showTransportTimeBar;
        draft.gridOverTracks = editor->appPreferences.gridOverTracks;
        draft.smallTrackIcons = editor->appPreferences.smallTrackIcons;
        if (draft.useDefaultRecordingInput && (!editor->appPreferences.useDefaultRecordingInput ||
            draft.defaultRecordingInput != editor->appPreferences.defaultRecordingInput))
            enablePreferredInput(draft.enabledInputs, editor->inputCatalog, draft.defaultRecordingInput.device);
        const auto previousRemote = editor->appPreferences.remote;
        const bool remoteChanged = previousRemote != draft.remote;
        bool saved = false;
        const auto restoreRemote = juce::ScopeGuard{[&] {
            if (remoteChanged && !saved)
                editor->oscControl.configure(previousRemote);
        }};
        if (remoteChanged && !editor->oscControl.configure(draft.remote))
        {
            view->showPage(AppSettingsView::Page::remote);
            return tr("Could not open the OSC port.");
        }
        if (const auto error = view->saveAssistant(draft.assistant, [&] {
                saved = editor->preferences.saveSettings(draft);
                return saved;
            }); error.isNotEmpty())
        {
            view->showPage(AppSettingsView::Page::assistant);
            return tr(error);
        }
        if (editor->appPreferences.showPerformanceStats != draft.showPerformanceStats)
        {
            editor->lastPerformanceAt = 0;
            editor->lastCpuTicks = 0;
        }
        const auto colourChanged = editor->appPreferences.colourScheme != draft.colourScheme;
        const auto languageChanged = editor->appPreferences.language != draft.language;
        const auto shortcutsChanged = editor->appPreferences.keyBindings != draft.keyBindings;
        const auto surfaceChanged = editor->appPreferences.surface != draft.surface;
        const auto assistantChanged = editor->appPreferences.assistant.provider != draft.assistant.provider ||
                                      editor->appPreferences.assistant.models != draft.assistant.models;
        const auto inputsChanged = editor->appPreferences.enabledInputs != draft.enabledInputs;
        editor->appPreferences = draft;
        if (languageChanged)
        {
            setUiLanguage(draft.language);
            refreshUiTranslations(*editor);
            editor->fileToast.resized();
            editor->masterVisualizer.refreshLanguage();
            editor->assistant.localize();
            if (editor->assistantWindow) editor->assistantWindow->setName(tr("AI Commands"));
            if (editor->guitarHarmonyWindow)
            {
                editor->guitarHarmonyWindow->setName(tr("Guitar Harmony"));
                if (auto* harmony = dynamic_cast<GuitarHarmonyView*>(editor->guitarHarmonyWindow->getContentComponent()))
                    harmony->localize();
            }
            if (editor->sceneWindow)
            {
                editor->sceneWindow->setName(tr("Scene launcher"));
                if (auto* launcher = dynamic_cast<SceneLauncherView*>(editor->sceneWindow->getContentComponent()))
                    launcher->localize();
            }
            if (editor->signalPathWindow)
            {
                editor->signalPathWindow->setName(tr("Signal Path"));
                static_cast<SignalPathView*>(editor->signalPathWindow->getContentComponent())->localize();
                editor->updateSignalPath();
            }
            editor->refreshDirty();
        }
        if (languageChanged || shortcutsChanged)
        {
            editor->updateShortcutTooltips();
            editor->refreshDirty();
            if (editor->onMenuChanged) editor->onMenuChanged();
        }
        if (!draft.smoothAnimation)
            editor->finishLayoutAnimation();
        if (assistantChanged)
            editor->resetAssistant(true);
        editor->assistant.setDebugMode(draft.assistant.debugMode);
        if (colourChanged)
            editor->applyColourScheme();
        else if (meterAppearance != draft.meters)
        {
            meterAppearance = draft.meters;
            editor->repaint();
        }
        if (surfaceChanged)
            editor->configureMidiSurface();
        juce::String inputError;
        if (inputsChanged)
        {
            editor->stopMonitoring();
            inputError = editor->devices.configureCapture(draft.enabledInputs);
        }
        auto* playbackDevice = editor->devices.getCurrentAudioDevice();
        editor->inputPlaybackGeneration = editor->session.playbackGeneration();
        editor->inputCatalog = editor->captureDevices.scan(playbackDevice);
        const auto project = editor->session.arrangement();
        editor->captureDevices.inspectAsioInputs(editor->inputCatalog, draft.enabledInputs, playbackDevice, &project);
        editor->resized();
        editor->updateControls();
        editor->updatePerformance();
        editor->setStatus(inputError.isEmpty() ? tr("Settings saved.") :
                          trf("Could not enable input on the playback device. {0}", {tr(inputError)}));
        return {};
    };
    preferencesWindow = launchSettingsDialog(std::move(settings), *this, tr("uDAW Settings"));
    juce::ModalComponentManager::getInstance()->attachCallback(preferencesWindow,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), openingPlaybackSetup](int) {
        if (auto* editor = safe.getComponent())
        {
            const auto setup = editor->playbackSetupXml();
            if (setup == openingPlaybackSetup)
                return;
            auto settings = editor->preferences.read().settings;
            settings.playbackSetup = setup;
            if (editor->preferences.saveSettings(settings))
                editor->appPreferences.playbackSetup = setup;
            else
                editor->setStatus("Could not save the playback device settings.");
            editor->updateControls();
        }
    }));
}

void Editor::applyColourScheme()
{
    meterAppearance = appPreferences.meters;
    const auto previous = interfaceColours;
    interfaceColours = colourPalettes[static_cast<size_t>(appPreferences.colourScheme)];
    refreshThemeColours(*this, previous);
    auto& defaults = juce::LookAndFeel::getDefaultLookAndFeel();
    // Dialog content also uses JUCE-created children, including file lists,
    // combo arrows, tab buttons and tick boxes. Give them the same palette.
    if (auto* look = dynamic_cast<juce::LookAndFeel_V4*>(&defaults))
        look->setColourScheme({panel, background, panel, grid, studio::text, accent,
                               studio::text, interfaceColours.active, studio::text});
    defaults.setColour(juce::ToggleButton::tickDisabledColourId, secondary);
    defaults.setColour(juce::ToggleButton::tickColourId, accent);
    defaults.setColour(juce::TextEditor::highlightColourId, interfaceColours.active);
    defaults.setColour(juce::TextEditor::focusedOutlineColourId, accent);
    defaults.setColour(juce::ComboBox::arrowColourId, studio::text);
    defaults.setColour(juce::Slider::backgroundColourId, background.interpolatedWith(secondary, 0.70f));
    defaults.setColour(juce::Slider::trackColourId, accent);
    defaults.setColour(juce::Slider::thumbColourId, studio::text);
    defaults.setColour(juce::AlertWindow::backgroundColourId, panel);
    defaults.setColour(juce::AlertWindow::textColourId, text);
    defaults.setColour(juce::AlertWindow::outlineColourId, grid);
    defaults.setColour(juce::PopupMenu::backgroundColourId, panel);
    defaults.setColour(juce::PopupMenu::textColourId, text);
    defaults.setColour(juce::PopupMenu::highlightedBackgroundColourId, interfaceColours.active);
    defaults.setColour(juce::PopupMenu::highlightedTextColourId, text);
    defaults.setColour(juce::TooltipWindow::backgroundColourId, panel);
    defaults.setColour(juce::TooltipWindow::textColourId, text);
    defaults.setColour(juce::TooltipWindow::outlineColourId, grid);
    outputLevelLabel.setColour(juce::Label::textColourId, accent);
    outputDeviceLabel.setColour(juce::Label::textColourId, secondary);
    mixerBadge.update(BusBadge::mixer, interfaceColours.active);
    if (arrangementNavigator.isVisible() || songOverview.isVisible()) updateNavigator(session.arrangement());
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setBackgroundColour(background);
    sendLookAndFeelChange();
    // Rebuild the native menu so its bar, glyphs and the title bar follow the new scheme.
    if (onMenuChanged) onMenuChanged();
}

void Editor::showProjectSettings()
{
    if (!enabledCommand(fileProjectSettings))
        return;
    auto settings = std::make_unique<ProjectSettingsView>(session.projectMemo(), session.projectSongMetadata(),
        session.canUndo() || session.canRedo(),
        session.audioRates(), devices.getCurrentAudioDevice() ? session.playbackDeviceRate() : 0.0);
    settings->onApply = [safe = juce::Component::SafePointer<Editor>(this)](const juce::String& memo, bool clearHistory,
                                                                         ProjectAudioRates rates, SongMetadata metadata) {
        if (auto* editor = safe.getComponent())
        {
            const auto before = editor->session.audioRates();
            const auto audioChanged = editor->session.setAudioRates(rates);
            const auto settingsChanged = editor->session.updateProjectSettings(memo, clearHistory, std::move(metadata));
            if (audioChanged && (before.recording != rates.recording || before.working != rates.working))
                editor->stopMonitoring();
            if (audioChanged || settingsChanged)
            {
                editor->refreshDirty();
                editor->updateControls();
                editor->setStatus(clearHistory && settingsChanged ? "Edit history cleared. Save to update the project file."
                                                               : "Project settings updated.");
            }
        }
    };
    projectSettingsWindow = launchSettingsDialog(std::move(settings), *this, menuCaption("Project settings"));
}
}
