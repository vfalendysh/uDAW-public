#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../TrackSettings.h"
#include "../AutoLooperView.h"
#include "../ProjectFiles.h"

namespace studio::app
{
AutoLooperView& Editor::autoLooper() const
{
    return *static_cast<AutoLooperView*>(autoLooperWindow->getContentComponent());
}

void Editor::releaseAutoLooperInput()
{
    looperSession.setMonitoring({});
    looperRoutes.clear();
    looperCapture.close();
}

bool Editor::configureAutoLooperInput()
{
    releaseAutoLooperInput();
    looperGeneration = looperSession.playbackGeneration();
    const auto setup = looperSession.arrangement();
    const auto& track = setup.tracks.front();
    const auto unset = track.inputDevice.isEmpty();
    auto label = unset ? tr("No input selected") : recordingRouteLabel(track.inputDevice);
    if (!unset)
    {
        label += "   /   " + tr("Ch") + " " + juce::String(track.inputChannel + 1);
        if (track.usesInputPair()) label += " + " + juce::String(track.inputChannel + 2);
        if (track.duplicateInput) label += " (" + tr("L + R") + ")";
    }
    auto error = devices.getCurrentAudioDevice() ? juce::String{} : juce::String("Choose an available playback device.");
    if (!unset && error.isEmpty())
        error = looperCapture.open(setup, {0}, appPreferences.enabledInputs, looperRoutes,
                                   looperSession.audioRates().recording, devices.getCurrentAudioDevice(), looperGeneration);
    const auto ready = error.isEmpty() && looperRoutes.size() == 1;
    autoLooper().setInput(!unset && !ready ? label + " (" + tr("unavailable") + ")" : label, !unset, ready);
    if (ready)
        looperSession.setMonitoring(looperRoutes);
    else if (error.isNotEmpty())
        autoLooper().showMessage(error);
    return ready;
}

void Editor::showRecoveredAudio(const Session::RecordingReport& report)
{
    if (report.recoveredAudio.isEmpty()) return;
    ++recordingRecoveryDialogs;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
        tr("Recovered recording audio"), report.recoveredAudio.joinIntoString("\n"), {}, this,
        juce::ModalCallbackFunction::create([safe](int) {
            if (safe && !safe->editorClosing && --safe->recordingRecoveryDialogs == 0 &&
                std::exchange(safe->quitAfterRecordingRecovery, false))
                safe->requestQuit();
        }));
}

void Editor::applyFinishedLooperTake(const FinishedTake& take)
{
    const auto& error = take.error;
    const auto& report = take.report;
    juce::String completion, missedFrames;
    autoLooper().setMetronomeEnabled(looperSession.clickEnabled());
    autoLooper().update(looperSession.autoLooperProgress(), false);
    if (report.missingFrames > 0)
        missedFrames = tr("Missed audio frames") + "  " + juce::String(report.missingFrames);
    if (error.isNotEmpty()) completion = error;
    else if (report.end == Session::RecordingEnd::deviceLost)
        completion = "Recording stopped because an audio device became unavailable.";
    else if (report.end == Session::RecordingEnd::diskSlow)
        completion = "Recording stopped because disk writing could not keep up.";
    else if (report.end == Session::RecordingEnd::capacity)
        completion = "Recording reached its time, disk space, or memory limit.";
    else if (report.dryAudioOmitted)
        completion = "Kept the recorded audio.";
    else if (report.autoLooperCleanup != Session::AutoLooperEdits{})
    {
        autoLooper().setCleanupBusy(true);
        autoLooper().showMessage("Preparing loop preview...", missedFrames);
        if (looperEditThread.joinable())
            pendingLooperCleanup = std::pair{report.autoLooperCleanup, std::exchange(missedFrames, {})};
        else
            startLooperCleanup(report.autoLooperCleanup, {}, false, std::exchange(missedFrames, {}));
    }
    else if (missedFrames.isNotEmpty()) completion = "Play, overdub, or save these takes.";
    if (report.dryAudioOmitted)
        missedFrames = tr("The dry input could not be saved.") +
            (missedFrames.isEmpty() ? juce::String{} : "   /   " + missedFrames);
    if (!autoLooperWindow->isVisible()) releaseAutoLooperInput();
    showRecoveredAudio(report);
    if (completion.isNotEmpty()) autoLooper().showMessage(completion, missedFrames);
}

void Editor::updateAutoLooper()
{
    const auto taking = looperSession.hasRecording();
    if (!looperFinishThread.joinable() && taking && !looperSession.isRecording())
        finishTakeInBackground(looperFinishThread, looperSession,
            [safe = juce::Component::SafePointer<Editor>(this)](FinishedTake take) {
                if (!safe || safe->editorClosing) return;
                if (safe->looperFinishThread.joinable()) safe->looperFinishThread.join();
                safe->applyFinishedLooperTake(take);
            });
    else if (taking && !looperEditThread.joinable() && looperSession.needsLiveAutoLooperCleanup())
        startLooperCleanup({}, {}, true);
    if (autoLooperWindow->isVisible())
    {
        autoLooper().setMetronomeEnabled(looperSession.clickEnabled());
        if (!looperFinishThread.joinable() && !looperSession.hasRecording() && (looperCapture.takeDeviceChange() ||
            looperGeneration != looperSession.playbackGeneration()))
        {
            configureAutoLooperInput();
            refreshAutoLooperMetronome();
        }
        autoLooper().update(looperSession.autoLooperProgress(), looperFinishThread.joinable() || looperSession.hasRecording());
    }
    if (looperSettingsWindow && looperSettingsWindow->isVisible())
        if (auto* settings = dynamic_cast<TrackSettings*>(looperSettingsWindow->getContentComponent()))
            settings->updateMeter(looperSession.publishedMeterLevels());
    if (!looperFinishThread.joinable() && !looperSession.hasRecording() && std::exchange(quitAfterLooperTake, false))
        requestQuit();
}

Editor::LooperSaveState Editor::looperSaveState() const
{
    const auto revision = looperSession.autoLooperSaveRevision();
    if (!autoLooperWindow) return {revision};
    const auto settings = autoLooper().transportSettings(looperUsesProjectTempo);
    return {revision, settings.countInEnabled ? settings.countInBars : 0, settings.passes};
}

bool Editor::hasUnsavedAutoLooperTakes() const
{
    const auto progress = looperSession.autoLooperProgress();
    return (progress.hasLoop || progress.hasPerformance) && looperSaveState() != savedLooperTakeState;
}

void Editor::showAutoLooperSettings()
{
    if (looperSession.hasRecording()) return;
    if (looperSettingsWindow && looperSettingsWindow->isVisible())
    {
        looperSettingsWindow->toFront(true);
        return;
    }
    const auto setup = looperSession.arrangement();
    const auto& track = setup.tracks.front();
    auto inputs = audioInputOptions(track, looperSession.audioRates().recording, false);
    auto form = std::make_unique<TrackSettings>(pluginCatalog, 0, track, true, std::move(inputs), looperSession.sampleRate(),
                                                mixerView.channelStripHeight(), true);
    const auto openingOptions = looperSession.getAutoLooperOptions();
    form->setLooperOptions(openingOptions);
    const auto looperProgress = looperSession.autoLooperProgress();
    looperSession.beginAutoLooperEditPreview();
    form->setLooperCleanupState(looperSession.getAutoLooperEdits(), looperProgress.hasLoop, looperEditThread.joinable(),
                               looperProgress.phase == Session::AutoLooperPhase::auditioning);
    const auto safeForm = juce::Component::SafePointer<TrackSettings>(form.get());
    form->onLooperCleanup = [this, safeForm](Session::AutoLooperEdits edits) { startLooperCleanup(edits, safeForm); };
    form->onLooperPreview = [this, safeForm] {
        if (!safeForm) return;
        if (looperSession.autoLooperProgress().phase == Session::AutoLooperPhase::auditioning)
        {
            looperSession.stopAutoLooperPlayback();
            safeForm->setLooperPreviewPlaying(false);
        }
        else if (!devices.getCurrentAudioDevice())
            safeForm->showLooperCleanupMessage("Choose an available playback device.");
        else
            safeForm->setLooperPreviewPlaying(looperSession.playAutoLooper());
    };
    form->closeLooperEditPreview = [this](bool keep) {
        if (!keep) looperEditCancelled.store(true, std::memory_order_relaxed);
        looperSession.finishAutoLooperEditPreview(keep);
    };
    const auto previewLooper = [safe = juce::Component::SafePointer<Editor>(this), id = track.id]
        (const Track& edited, Session::AutoLooperOptions options) -> bool {
        auto* owner = safe.getComponent();
        if (!owner || owner->editorClosing) return false;
        const auto setup = owner->looperSession.arrangement();
        if (setup.tracks.empty() || setup.tracks.front().id != id ||
            !owner->looperSession.setTrackSettings(0, edited, true))
            return false;
        const auto& previous = setup.tracks.front();
        owner->looperSession.setAutoLooperOptions(options);
        owner->autoLooper().setPerformanceCountIn(options.countInPerformance, options.performanceCountInBars > 0
            ? options.performanceCountInBars : owner->autoLooper().loopCountInBars());
        if (owner->autoLooperWindow->isVisible() && (edited.inputDevice != previous.inputDevice ||
            edited.inputChannel != previous.inputChannel || edited.stereoInput != previous.stereoInput ||
            edited.duplicateInput != previous.duplicateInput))
            owner->configureAutoLooperInput();
        return true;
    };
    form->editSettings = [safe = juce::Component::SafePointer<Editor>(this), previewLooper]
        (const Track& edited, bool, Session::AutoLooperOptions options, bool keep, std::span<const PluginHistoryEdit>) -> juce::String {
        auto* owner = safe.getComponent();
        if (!owner || !previewLooper(edited, options)) return "This track is no longer available for editing.";
        if (keep) return owner->looperSession.saveAutoLooperSettings(owner->looperSettingsFile, edited, options);
        return {};
    };
    form->cancelSettings = [previewLooper, opening = track, openingOptions] { previewLooper(opening, openingOptions); };
    looperSettingsWindow = launchSettingsDialog(std::move(form), *autoLooperWindow, tr("Looper Settings"));
    looperSettingsWindow->setAlwaysOnTop(false);
}

void Editor::startLooperCleanup(Session::AutoLooperEdits edits, juce::Component::SafePointer<TrackSettings> origin,
                        bool live, juce::String missedFrames)
{
    if (looperEditThread.joinable() || editorClosing) return;
    const auto manual = origin != nullptr;
    if (origin)
    {
        const auto progress = looperSession.autoLooperProgress();
        origin->setLooperCleanupState(looperSession.getAutoLooperEdits(), progress.hasLoop, true,
                                      progress.phase == Session::AutoLooperPhase::auditioning);
        origin->showLooperCleanupMessage("Preparing loop preview...");
    }
    looperEditCancelled.store(false, std::memory_order_relaxed);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    try
    {
        looperEditThread = std::thread([this, safe, origin, edits, manual, live, missedFrames] {
            const auto error = live ? looperSession.editLiveAutoLooperTake(&looperEditCancelled)
                                    : looperSession.editAutoLooperTake(edits, &looperEditCancelled, !manual);
            juce::MessageManager::callAsync([safe, origin, error, manual, live, missedFrames] {
                if (!safe || safe->editorClosing) return;
                safe->looperEditThread.join();
                if (live)
                {
                    if (auto pending = std::exchange(safe->pendingLooperCleanup, std::nullopt))
                        safe->startLooperCleanup(pending->first, {}, false, std::move(pending->second));
                    return;
                }
                if (!manual)
                {
                    safe->autoLooper().setCleanupBusy(false);
                    safe->autoLooper().showMessage(error.isEmpty() ? "Loop cleanup applied." : error, missedFrames);
                    return;
                }
                if (auto* window = safe->looperSettingsWindow.getComponent(); window && window->isVisible())
                    if (auto* settings = dynamic_cast<TrackSettings*>(window->getContentComponent()))
                    {
                        const auto current = safe->looperSession.autoLooperProgress();
                        settings->setLooperCleanupState(safe->looperSession.getAutoLooperEdits(), current.hasLoop, false,
                                                        current.phase == Session::AutoLooperPhase::auditioning);
                        if (settings == origin.getComponent()) settings->showLooperCleanupMessage(error);
                    }
            });
        });
    }
    catch (const std::system_error&)
    {
        if (origin)
        {
            const auto progress = looperSession.autoLooperProgress();
            origin->setLooperCleanupState(looperSession.getAutoLooperEdits(), progress.hasLoop, false,
                                          progress.phase == Session::AutoLooperPhase::auditioning);
            origin->showLooperCleanupMessage("Could not start the loop preview.");
        }
        else if (!live)
        {
            autoLooper().setCleanupBusy(false);
            autoLooper().showMessage("Could not start the loop preview.", missedFrames);
        }
    }
}

void Editor::showAutoLooper()
{
    if (autoLooperWindow && autoLooperWindow->isVisible())
    {
        autoLooperWindow->closeButtonPressed();
        return;
    }
    if (!autoLooperWindow)
    {
        looperSession.addTrack();
        auto track = looperSession.arrangement().tracks.front();
        track.name = "Auto Looper";
        track.monitor = true;
        looperSession.setTrackSettings(0, track);
        const auto restoreError = looperSettingsFile.existsAsFile() ? looperSession.loadAutoLooperSettings(looperSettingsFile) : juce::String{};
        auto content = std::make_unique<AutoLooperView>();
        const auto transport = preferences.read().looperTransport;
        looperSession.setTimeSignature(transport.meter);
        looperSession.setClick(transport.metronome);
        looperSession.setClickSettings(transport.click);
        content->setTransport(transport);
        const auto options = looperSession.getAutoLooperOptions();
        content->setPerformanceCountIn(options.countInPerformance,
            options.performanceCountInBars > 0 ? options.performanceCountInBars : transport.countInBars);
        const auto startTake = [this](bool overdub, int bars, int passes, int countIn) {
            if (looperSettingsWindow) looperSettingsWindow->setVisible(false);
            auto* output = devices.getCurrentAudioDevice();
            const auto channels = output ? output->getActiveInputChannels().countNumberOfSetBits() : 0;
            if (looperRoutes.empty() || !looperRoutes.front().available(channels, looperSession.playbackGeneration()))
                if (!configureAutoLooperInput()) return;
            const auto error = overdub ? looperSession.queueAutoLooperOverdub(looperRoutes.front())
                                       : looperSession.startAutoLooper(looperRoutes.front(), countIn, bars, passes);
            autoLooper().update(looperSession.autoLooperProgress(), looperSession.hasRecording());
            if (error.isNotEmpty()) autoLooper().showMessage(error);
        };
        content->onStart = [startTake](int bars, int passes, int countIn) { startTake(false, bars, passes, countIn); };
        content->onOverdub = [startTake] { startTake(true, 0, 0, 0); };
        content->onGain = [this](int bus, float gain) { looperSession.setAutoLooperGain(bus, gain); };
        content->onStop = [this] {
            if (looperSession.hasRecording()) looperSession.requestRecordingStop();
            else looperSession.stopAutoLooperPlayback();
            updateAutoLooper();
        };
        content->onPlay = [this] {
            if (devices.getCurrentAudioDevice() == nullptr)
                autoLooper().showMessage("Choose an available playback device.");
            else if (looperSession.playAutoLooper())
                autoLooper().update(looperSession.autoLooperProgress(), false);
        };
        content->onClear = [this] {
            looperSession.clearAutoLooper();
            autoLooper().update(looperSession.autoLooperProgress(), false);
            if (looperUsesProjectTempo) syncAutoLooperTempo();
            autoLooper().showMessage("Cleared the Auto Looper takes.");
        };
        content->onAdd = [this](juce::Component& anchor) { showAutoLooperAddMenu(anchor); };
        content->onSettings = [this] { showAutoLooperSettings(); };
        content->onTempo = [this](double bpm) {
            looperUsesProjectTempo = false;
            looperSession.setTempo(bpm);
        };
        content->onProjectTempo = [this] { syncAutoLooperTempo(); };
        content->onMeter = [this](TimeSignature meter) { looperSession.setTimeSignature(meter); };
        content->onClick = [this](bool enabled) { looperSession.setClick(enabled); };
        content->onPerformanceCountIn = [this](bool enabled, int bars) {
            auto settings = looperSession.getAutoLooperOptions();
            const auto project = looperSession.arrangement();
            if (project.tracks.empty()) return;
            settings.countInPerformance = enabled;
            settings.performanceCountInBars = bars;
            looperSession.setAutoLooperOptions(settings);
            if (const auto error = looperSession.saveAutoLooperSettings(looperSettingsFile, project.tracks.front(), settings); error.isNotEmpty())
                autoLooper().showMessage(error);
        };
        content->onClickSettings = [this](ClickSettings profile) { looperSession.setClickSettings(profile); };
        content->onTransportChange = [this] {
            if (!preferences.saveLooperTransport(autoLooper().transportSettings(looperUsesProjectTempo)))
                autoLooper().showMessage("Could not save the Auto Looper transport settings.");
        };
        content->onSave = [this](int countIn, int passes) { saveAutoLooper(countIn, passes); };
        content->onOpen = [this](juce::Component& anchor) { showSavedAutoLoops(anchor); };
        autoLooperWindow = std::make_unique<AudioToolWindow>("Auto Looper", *this, std::move(content));
        if (restoreError.isNotEmpty()) setStatus(tr(restoreError));
        autoLooperWindow->onClose = [this] {
            if (looperSettingsWindow) looperSettingsWindow->setVisible(false);
            looperSession.stopAutoLooperPlayback();
            if (looperSession.hasRecording()) looperSession.requestRecordingStop();
            else releaseAutoLooperInput();
            session.setClickOutputSuppressed(false);
            getTopLevelComponent()->toFront(true);
        };
    }
    autoLooper().setTransportWidths(stop.getWidth(), meterMenu.getWidth(), stop.getWidth());
    refreshAutoLooperMetronome();
    autoLooper().setMetronomeEnabled(looperSession.clickEnabled());
    autoLooper().setOutputLevels(looperSession.getAutoLooperGains());
    // A manual tempo belongs to the current loop, not the next project.
    syncAutoLooperTempo();
    session.setClickOutputSuppressed(true);
    autoLooperWindow->openCentredOn(*this);
    autoLooper().refreshStatusMessage();
    if (!looperSession.hasRecording()) configureAutoLooperInput();
    autoLooper().update(looperSession.autoLooperProgress(), looperSession.hasRecording());
}

void Editor::syncAutoLooperTempo()
{
    const auto progress = looperSession.autoLooperProgress();
    if (looperSession.hasRecording() || progress.hasLoop || progress.hasPerformance) return;
    looperUsesProjectTempo = true;
    const auto bpm = bar.timing().bpmAtTime(session.position());
    looperSession.setTempo(bpm);
    autoLooper().setTempo(bpm);
}

void Editor::refreshAutoLooperMetronome()
{
    const auto* output = devices.getCurrentAudioDevice();
    const auto secondPair = output != nullptr && output->getActiveOutputChannels().countNumberOfSetBits() >= 4;
    autoLooper().setMetronomeOptions(looperSession.getClickSettings(), secondPair);
}

void Editor::showAutoLooperAddMenu(juce::Component& anchor)
{
    if (session.hasRecording())
    {
        autoLooper().showMessage("Finish the current take first.");
        return;
    }
    if (confirming || chooser || projectOpenJob) return;
    const auto staged = looperSession.autoLooperProgress();
    juce::PopupMenu menu;
    if (staged.hasLoop) menu.addItem(1, tr("Loop takes"));
    if (staged.hasPerformance) menu.addItem(2, tr("Performance"));
    if (staged.hasLoop && staged.hasPerformance) menu.addItem(3, tr("Loop takes and performance"));
    const juce::Component::SafePointer<Editor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(anchor), [safe](int choice) {
        if (!safe || choice == 0 || safe->confirming || safe->chooser || safe->projectOpenJob) return;
        const auto projectTempo = safe->session.arrangement().bpm;
        const auto loopTempo = safe->looperSession.arrangement().bpm;
        if (juce::approximatelyEqual(projectTempo, loopTempo))
            safe->addAutoLooperTakes(choice, false);
        else
        {
            safe->confirming = true;
            juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon, tr("Update project tempo?"),
                trf("The project tempo is {0} BPM. The loop was recorded at {1} BPM.",
                    {juce::String(projectTempo), juce::String(loopTempo)}),
                tr("Use loop tempo"), tr("Keep project tempo"), tr("Cancel"), safe->autoLooperWindow.get(),
                juce::ModalCallbackFunction::create([safe, choice](int result) {
                    if (!safe) return;
                    safe->confirming = false;
                    if (result > 0) safe->addAutoLooperTakes(choice, result == 1);
                }));
        }
    });
}

void Editor::addAutoLooperTakes(int choice, bool updateProjectTempo)
{
    if (!autoLooperWindow->isVisible() || confirming || chooser || projectOpenJob) return;
    std::vector<int> tracks;
    bool unloaded = false;
    const auto error = looperSession.addAutoLooperToTracks((choice & 1) != 0, (choice & 2) != 0,
                                                          tracks, &session, &unloaded, updateProjectTempo);
    if (error.isNotEmpty())
    {
        autoLooper().showMessage(error);
        return;
    }
    timeline.select(static_cast<int>(session.arrangement().clips.size()) - 1, tracks.back());
    fitTimeline();
    refreshDirty();
    updateControls();
    const auto message = unloaded ? "Added Auto Looper takes. Some VST3 inserts need to be loaded in Track Settings."
                                  : "Added Auto Looper takes to tracks.";
    setStatus(message);
    autoLooper().showMessage(message);
}

juce::File Editor::personalLoopsFolder() const
{
    return userWorkspace::folder(userWorkspace::loops);
}

juce::File Editor::autoLoopsFolder() const
{
    return projectFile == juce::File{} ? personalLoopsFolder() : projectFile.getSiblingFile("Loops");
}

void Editor::saveAutoLooper(int countIn, int passes)
{
    const auto title = juce::File::createLegalFileName(looperSession.arrangement().tracks.front().name);
    const auto name = title + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    const auto folder = autoLoopsFolder().getNonexistentChildFile(name, {}, false);
    std::pair<uint64_t, uint64_t> saved;
    const auto error = looperSession.saveAutoLooper(folder.getChildFile(projectFiles::manifest), countIn, passes, &saved);
    if (error.isEmpty())
    {
        savedLooperTakeState = {saved, countIn, passes};
        autoLooper().showMessage("Saved to Loops", folder.getFileName());
    }
    else autoLooper().showMessage(error);
}

void Editor::showSavedAutoLoops(juce::Component& anchor)
{
    juce::PopupMenu menu;
    std::vector<juce::File> files;
    const auto addFolder = [&](const juce::File& folder, const char* title) {
        auto entries = folder.findChildFiles(juce::File::findDirectories, false);
        entries.sort();
        if (!entries.isEmpty()) menu.addSectionHeader(tr(title));
        for (const auto& entry : entries)
            if (auto file = entry.getChildFile(projectFiles::manifest); file.existsAsFile())
            {
                files.push_back(file);
                menu.addItem(static_cast<int>(files.size()), entry.getFileName());
            }
    };
    addFolder(autoLoopsFolder(), projectFile == juce::File{} ? "My loops" : "Project loops");
    if (projectFile != juce::File{}) addFolder(personalLoopsFolder(), "My loops");
    const auto legacy = userWorkspace::documents().getChildFile(userWorkspace::loops);
    if (legacy != personalLoopsFolder() && legacy != autoLoopsFolder()) addFolder(legacy, "Previous loops folder");
    if (files.empty()) menu.addItem(1, tr("No saved loops"), false);
    const juce::Component::SafePointer<Editor> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(anchor), [safe, files = std::move(files)](int choice) {
        if (!safe || !juce::isPositiveAndBelow(choice - 1, static_cast<int>(files.size()))) return;
        const auto file = files[static_cast<size_t>(choice - 1)];
        const auto take = safe->looperSession.autoLooperProgress();
        if (!take.hasLoop && !take.hasPerformance)
            safe->openSavedAutoLoop(file);
        else
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, tr("Open a saved loop?"),
                tr("Opening a saved loop replaces the takes currently held in the looper."), tr("Open"), tr("Cancel"),
                safe->autoLooperWindow.get(), juce::ModalCallbackFunction::create([safe, file](int result) {
                    if (safe && result != 0) safe->openSavedAutoLoop(file);
                }));
    });
}

void Editor::openSavedAutoLoop(const juce::File& file)
{
    int countIn = 1, passes = 1;
    const auto error = looperSession.loadAutoLooper(file, countIn, passes);
    if (error.isNotEmpty())
    {
        autoLooper().showMessage(error);
        return;
    }
    if (looperSettingsWindow) looperSettingsWindow->setVisible(false);
    const auto setup = looperSession.arrangement();
    const auto take = looperSession.autoLooperProgress();
    looperUsesProjectTempo = false;
    autoLooper().setTiming(setup.bpm, setup.signature, looperSession.clickEnabled(), take.recordedBars, countIn, passes);
    savedLooperTakeState = looperSaveState();
    autoLooper().setOutputLevels(looperSession.getAutoLooperGains());
    refreshAutoLooperMetronome();
    autoLooper().update(take, false);
    if (configureAutoLooperInput())
        autoLooper().showMessage("Opened loop", file.getParentDirectory().getFileName());
}
}
