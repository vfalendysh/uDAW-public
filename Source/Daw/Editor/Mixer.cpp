#include "Editor.h"
#include "ConsoleHost.h"
#include "../AudioFileFormats.h"
#include "../LevelMetersView.h"
#include "../ReferenceComparison.h"

namespace studio::app
{
void Editor::setEqualizer(const std::optional<juce::Uuid>& id, const GraphicEq& eq, bool undoable)
{
    const auto project = session.arrangement();
    if (id)
    {
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
                                        [&](const Track& value) { return value.id == *id; });
        if (track == project.tracks.end() || track->frozen)
            return;
        auto mix = track->mix;
        mix.graphicEq = eq;
        session.setTrackMix(static_cast<int>(track - project.tracks.begin()), mix, undoable);
    }
    else
    {
        auto mix = project.master.mix;
        mix.graphicEq = eq;
        session.setMasterMix(mix, undoable);
    }
    refreshDirty();
    updateControls();
}

void Editor::showMixerEqualizer(int index)
{
    if (index < 0)
    {
        showEqualizer(index);
        return;
    }
    if (session.hasRecording()) return;
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size()))) return;
    selectMixerChannel(index);
    mixerView.toggleTrackEqualizer(index, project.tracks[static_cast<size_t>(index)]);
    rememberProjectPanels();
}

void Editor::showEqualizer(int index)
{
    if (session.hasRecording() ||
        (equalizerWindow != nullptr && equalizerWindow->isCurrentlyModal()))
        return;
    if (index < 0)
    {
        const auto open = !mixerOpen || !mixerView.isMasterEqualizerOpen();
        setMixerVisible(true, true);
        selectMixerChannel(-1);
        resized();
        mixerView.setMasterEqualizerOpen(open);
        updateMixer(session.arrangement(), false);
        rememberProjectPanels();
        return;
    }
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())))
        return;
    const auto& track = project.tracks[static_cast<size_t>(index)];
    selectTrack(index);
    const auto panelHeight = mixerView.channelStripHeight();
    auto form = std::make_unique<EqualizerView>();
    form->setSize(EqualizerView::preferredWidth, panelHeight);
    form->update(track.name + " EQ", track.mix, !track.frozen);
    form->changed = [safe = juce::Component::SafePointer<Editor>(this), id = track.id](const GraphicEq& eq, bool undoable) {
        if (auto* editor = safe.getComponent())
            editor->setEqualizer(id, eq, undoable);
    };
    equalizerTrack = track.id;
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Track EQ");
    options.dialogBackgroundColour = panel;
    options.content.setOwned(form.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.escapeKeyTriggersCloseButton = true;
    options.resizable = false;
    equalizerWindow = options.launchAsync();
    equalizerWindow->setContentComponentSize(EqualizerView::preferredWidth, panelHeight);
}

void Editor::showMixer()
{
    setMixerVisible(!mixerOpen, true);
    resized();
    repaint();
    updateMixer(session.arrangement(), session.hasRecording());
    mixerView.revealMasterEqualizer();
    rememberProjectPanels();
}

void Editor::showReferenceComparison()
{
    auto form = std::make_unique<ReferenceComparisonView>();
    const juce::Component::SafePointer<ReferenceComparisonView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto request = std::make_shared<uint64_t>(0);
    const auto revision = session.revision(), pluginRevision = session.pluginChanges();
    form->stopPlayback = [safe, request] {
        if (safe && *request != 0 && *request == safe->soundPreviewRequest) safe->stopSoundPreview();
    };
    form->play = [safe, request, revision, pluginRevision, view](std::shared_ptr<const AudioSource> audio) {
        if (!safe || !view || !audio || safe->session.hasRecording()) return;
        if (safe->session.revision() != revision || safe->session.pluginChanges() != pluginRevision || safe->session.sampleRate() != audio->rate)
        {
            view->setStatus("The mix changed. Reopen the comparison to render it again.");
            return;
        }
        const auto offset = *request == safe->soundPreviewRequest && *request != 0
            ? safe->session.audioPreviewPosition().value_or(0) : 0.0;
        if (safe->session.isPlaying())
        {
            const auto cursor = safe->session.position();
            safe->session.stop();
            safe->session.seek(cursor);
        }
        safe->stopSoundPreview();
        *request = safe->soundPreviewRequest;
        if (!safe->devices.getCurrentAudioDevice() || !safe->session.previewAudio(std::move(audio), false, true, offset))
            view->setStatus("Could not play the audio preview.");
    };
    form->chooseFile = [safe, revision, pluginRevision, view] {
        if (!safe || !view) return;
        safe->choosePath("Choose reference...", {}, AudioFileFormats::fileFilter(),
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [revision, pluginRevision, view](Editor& editor, const juce::File& file) {
                if (!view || !view->isShowing()) return;
                if (editor.session.revision() != revision || editor.session.pluginChanges() != pluginRevision)
                {
                    view->setStatus("The mix changed. Reopen the comparison to render it again.");
                    return;
                }
                view->cancelled->store(true, std::memory_order_relaxed);
                auto cancelled = std::make_shared<std::atomic<bool>>(false);
                view->cancelled = cancelled;
                view->stopPlayback();
                view->clear();
                const auto safeEditor = juce::Component::SafePointer<Editor>(&editor);
                const auto rate = editor.session.sampleRate();
                Session::ExportRequest request;
                const auto temporary = std::make_shared<juce::TemporaryFile>(".wav");
                auto range = editor.timeline.hasEditRange() ? editor.timeline.editRange : TimeRange{};
                if (!range.valid())
                {
                    const auto duration = editor.session.songLength();
                    const auto start = std::min(editor.session.position(), std::max(0.0, duration - 0.5));
                    range = {start, std::min(duration, start + 20)};
                }
                range.end = std::min(range.end, range.start + 20);
                if (const auto error = editor.session.prepareExport(request, temporary->getFile(),
                        juce::roundToInt(rate), 32, ExportFormat::wav, false, {}, range); error.isNotEmpty())
                {
                    view->setStatus(error);
                    return;
                }
                view->setStatus("Rendering mix for comparison...");
                editor.previewWorker.addJob([safeEditor, view, revision, pluginRevision, file, temporary, cancelled, request = std::move(request)]() mutable {
                    ReferenceComparison result;
                    juce::String error;
                    try { error = prepareReferenceComparison(std::move(request), file, *cancelled, result); }
                    catch (const std::exception&) { error = "Could not prepare the reference comparison."; }
                    if (cancelled->load(std::memory_order_relaxed)) return;
                    juce::MessageManager::callAsync([safeEditor, view, revision, pluginRevision, file, cancelled, error, result = std::move(result)]() mutable {
                        if (!safeEditor || !view || !view->isShowing() || view->cancelled != cancelled) return;
                        if (safeEditor->session.revision() != revision || safeEditor->session.pluginChanges() != pluginRevision)
                        {
                            view->setStatus("The mix changed. Reopen the comparison to render it again.");
                            return;
                        }
                        view->setStatus(error);
                        if (error.isEmpty()) view->ready(std::move(result), file);
                    });
                });
            });
    };
    launchRecordingEdit("Reference track comparison", std::move(form));
}

void Editor::showLevelMeters()
{
    if (levelMeterWindow && levelMeterWindow->isVisible())
    {
        levelMeterWindow->setVisible(false);
        return;
    }
    if (!levelMeterWindow)
    {
        auto view = std::make_unique<LevelMetersView>();
        view->clearClipping = [this] { session.clearPeak(); };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = tr("Level Meters");
        options.dialogBackgroundColour = panel;
        options.content.setOwned(view.release());
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.escapeKeyTriggersCloseButton = true;
        options.resizable = true;
        levelMeterWindow.reset(options.create());
        levelMeterWindow->setResizeLimits(300, 180, 800, 1200);
    }
    auto& view = *static_cast<LevelMetersView*>(levelMeterWindow->getContentComponent());
    view.updateTracks(session.arrangement());
    view.updateLevels(session.publishedMeterLevels());
    levelMeterWindow->setVisible(true);
    levelMeterWindow->toFront(true);
}

void Editor::setMixerVisible(bool visible, bool animate)
{
    mixerOpen = visible;
    mixerButton.setToggleState(visible, juce::dontSendNotification);
    setUiTooltip(mixerButton, visible ? "Hide mixer" : "Show mixer");
    if (animate && appPreferences.smoothAnimation && mixerProgress != (visible ? 1.0 : 0.0))
    {
        mixerMotion = LayoutMotion{mixerProgress, visible ? 1.0 : 0.0, juce::Time::getMillisecondCounterHiRes()};
        setMixerComponentsVisible(true);
        layoutTimer.start();
        return;
    }
    mixerMotion.reset();
    mixerProgress = visible ? 1.0 : 0.0;
    setMixerComponentsVisible(visible);
}

void Editor::setMixerComponentsVisible(bool visible)
{
    mixerBackdrop.setVisible(visible);
    mixerBadge.setVisible(visible);
    mixerTitle.setVisible(visible);
    mixerClose.setVisible(visible);
    mixerView.setVisible(visible);
    masterVisualizer.setVisible(visible);
    mixerMix.setVisible(visible);
    mixerReference.setVisible(visible);
}

int Editor::referenceMonitorIndex(const Track& master) const
{
    for (size_t i = master.plugins.size(); i > 0; --i)
        if (const auto& slot = master.plugins[i - 1]; slot.live && slot.live->isReferenceMonitor())
            return static_cast<int>(i - 1);
    return -1;
}

void Editor::selectMixerReference(std::optional<bool> listenToReference)
{
    if (session.hasRecording() || projectOpenJob || settingsWindow) return;
    const auto project = session.arrangement();
    const auto& master = project.master;
    const auto index = referenceMonitorIndex(master);
    if (index >= 0)
    {
        const auto& slot = master.plugins[static_cast<size_t>(index)];
        const auto listening = slot.live->referenceListening();
        if (listening && listenToReference && !slot.bypassed && master.mix.effectsEnabled)
        {
            if (!session.setMonitorReference(*listenToReference))
                setStatus("Select an available pair in Monitor and cue mixes.");
            updateMixerReference();
            return;
        }
        if (listenToReference == false) return;
        if (slot.bypassed || !master.mix.effectsEnabled)
            setStatus("Enable the Reference A/B insert on Master.");
        editTrackInsert(-1, index, InsertAction::edit);
        return;
    }
    if (listenToReference == false) return;
    if (master.plugins.size() >= PluginRuntime::maxSlots)
        return setStatus("The track has no free insert slots.");
    const auto effects = PluginRuntime::stockEffects();
    const auto description = std::find_if(effects.begin(), effects.end(), [](const auto& item) {
        return item.fileOrIdentifier == "udaw.reference-ab";
    });
    if (description == effects.end()) return;
    juce::String error;
    auto slot = loadNewPlugin(*description, session.sampleRate(), false, error);
    if (error.isNotEmpty()) return setStatus(error);
    auto next = master;
    next.plugins.push_back(std::move(slot));
    const auto inserted = static_cast<int>(next.plugins.size()) - 1;
    if (applyTrackInserts(-1, next, project.revision, inserted, PluginRuntime::chainLatency(master)))
        editTrackInsert(-1, inserted, InsertAction::edit);
}

void Editor::updateMixerReference()
{
    const auto listening = session.monitorReference();
    mixerMix.setToggleState(!listening.value_or(false), juce::dontSendNotification);
    mixerReference.setToggleState(listening.value_or(false), juce::dontSendNotification);
    const auto* referenceAction = listening ? "Listen to the reference" : "Set up Reference A/B";
    setUiTitle(mixerReference, referenceAction);
    setUiTooltip(mixerReference, referenceAction);
    const auto enabled = !session.hasRecording() && !projectOpenJob;
    mixerMix.setEnabled(enabled);
    mixerReference.setEnabled(enabled);
}

void Editor::updateMixer(const Arrangement& project, bool taking)
{
    if (mixerView.isVisible() || consoleIsOpen(consoleWindow))
    {
        if (mixerView.isVisible()) updateMixerReference();
        std::optional<int> selection;
        if (masterSelected)
            selection = -1;
        else if (juce::isPositiveAndBelow(timeline.selectedTrack, static_cast<int>(project.tracks.size())))
            selection = timeline.selectedTrack;
        if (mixerView.isVisible()) mixerView.update(project, taking, selection, session.faderWriteEnabled());
        if (consoleIsOpen(consoleWindow)) refreshConsole(project, taking, selection);
    }
}

void Editor::adjustChannelFader(int index, MixSettings::Fader field, float value, bool first)
{
    const auto mix = session.adjustFader(index, field, value, first);
    if (!mix) return;
    // Keep the other representations live without rebuilding unrelated panels,
    // scanning inputs or reconfiguring routing for each mouse event.
    if (index == -1) masterHeader.showFaders(*mix);
    else if (juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size())))
        trackHeaders[static_cast<size_t>(index)]->showFaders(*mix);
    mixerView.showFaders(index, *mix);
    syncConsoleFaders(index, *mix);
    if (first || !saveButton.getToggleState()) refreshDirty();
    refreshEditHistory();
}

bool Editor::recordGain(int index, float gain, bool first)
{
    if (index < 0 || !session.faderWriteEnabled()) return false;
    constexpr auto bit = automationLaneBit(AutomationParameter::gain);
    const auto visible = timeline.automationVisibility(index);
    const auto reveal = (visible & bit) == 0 ? std::optional{visible | bit} : std::nullopt;
    if (!session.writeFader(index, gain, first, reveal))
        return false;
    if (reveal)
    {
        fitTimeline();
        updateControls();
    }
    timeline.repaint();
    refreshDirty();
    return true;
}

void Editor::selectMixerChannel(int index)
{
    focusChildLane(nullptr);
    if (index >= 0)
    {
        if (index != timeline.selectedTrack || timeline.hasMultipleTracksSelected())
        {
            timeline.select(-1, index);
            scrollTrackIntoView(index);
        }
    }
    else
    {
        if (!masterSelected)
        {
            if (timeline.selectedTrack >= 0) timeline.select(-1, -1);
            masterSelected = true;
            updateControls();
        }
        if (masterIsInline())
        {
            const auto top = timeline.masterRowTop();
            scrollTimelineRowsIntoView(top, top + masterHeader.getHeight());
        }
    }
}
}
