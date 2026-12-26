#include "Editor.h"

namespace studio::app
{
void Editor::updateTrackSpectra(bool analyse)
{
    std::map<juce::Uuid, std::vector<EqualizerView*>> views;
    mixerView.forEachVisibleTrackSpectrum([&](const juce::Uuid& id, EqualizerView& view) { views[id].push_back(&view); });
    juce::Uuid consoleId = juce::Uuid::null();
    if (auto* eq = consoleSpectrum(consoleId); eq && !consoleId.isNull()) views[consoleId].push_back(eq);
    if (equalizerTrack && equalizerWindow && equalizerWindow->isShowing())
        if (auto* view = dynamic_cast<EqualizerView*>(equalizerWindow->getContentComponent()); view && view->wantsSpectrum())
            views[*equalizerTrack].push_back(view);

    std::set<juce::Uuid> targets;
    for (const auto& entry : views) targets.insert(entry.first);
    if (targets != trackSpectrumTargets)
    {
        session.setTrackSpectrumTargets(targets);
        trackSpectrumTargets = std::move(targets);
    }
    if (!analyse) return;
    for (const auto& [id, panels] : views)
    {
        const auto snapshot = session.trackSpectrum(id);
        const auto trace = snapshot.rate > 0 ? std::optional{MasterSpectrum::analyse(snapshot)} : std::nullopt;
        for (auto* view : panels) view->setSpectrum(trace);
    }
}

juce::Uuid Editor::mixerAnalyzerChannel() const
{
    return !masterSelected && juce::isPositiveAndBelow(timeline.selectedTrack, timeline.trackCount())
        ? timeline.trackId(timeline.selectedTrack) : juce::Uuid::null();
}

juce::String Editor::analysisTrackName(const juce::Uuid& id) const
{
    const auto index = trackIndex(id);
    return juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size()))
        ? trackHeaders[static_cast<size_t>(index)]->getTitle() : juce::String{};
}

std::optional<juce::Uuid> Editor::analyzerReference(const juce::Uuid& channel) const
{
    if (const auto ref = analyzerReferences.find(channel); ref != analyzerReferences.end() &&
        (ref->second.isNull() || trackIndex(ref->second) >= 0)) return ref->second;
    return {};
}

void Editor::bindAnalyzer(MasterVisualizer& panel, std::optional<juce::Uuid> fixedChannel)
{
    const auto channel = [this, fixedChannel] { return fixedChannel.value_or(mixerAnalyzerChannel()); };
    if (fixedChannel)
    {
        panel.selectOwner = [this, id = *fixedChannel] {
            if (id.isNull()) selectMixerChannel(-1);
            else if (const auto row = trackIndex(id); row >= 0) selectTrack(row);
            if (const auto laneIt = analysisLanes.find(id); laneIt != analysisLanes.end())
                focusChildLane(&laneIt->second->header);
        };
        panel.openMenu = [this, id = *fixedChannel] { showAnalysisMenu(id); };
    }
    panel.chooseReference = [this, channel](juce::Component& anchor) { showAnalyzerReferences(channel(), anchor); };
    panel.auditionBand = [this, channel](double frequency) {
        const auto time = session.position();
        previewAnalyzer(channel(), analyzerReference(channel()), {time, time + 3.0}, frequency);
    };
    panel.auditionAttack = [this, channel](double time) {
        if (session.hasRecording()) return;
        seekPlayhead(time);
        previewAnalyzer(channel(), {}, {std::max(0.0, time - 0.025), time + 0.48}, 0);
    };
    panel.auditionSection = [this, channel](const TimelineMarker& marker) {
        if (session.hasRecording() || !marker.end) return;
        jumpToMarker(marker);
        if (const auto id = channel(); !id.isNull())
            return previewAnalyzer(id, {}, {marker.time, std::min(*marker.end, marker.time + 20.0)}, 0);
        if (session.isPlaying()) session.stop();
        session.launchScene({marker.time, *marker.end}, Session::SceneQuantize::immediate, false);
    };
}

void Editor::showAnalyzerReferences(const juce::Uuid& channel, juce::Component& anchor)
{
    DawMenu menu{appPreferences.keyBindings};
    std::vector<juce::Uuid> choices;
    const auto reference = analyzerReference(channel);
    const auto add = [&](const juce::Uuid& id, const juce::String& name) {
        if (id == channel) return;
        choices.push_back(id);
        menu.addItem(static_cast<int>(choices.size()), name, true, reference && *reference == id);
    };
    constexpr int clearReference = 10000;
    if (reference) menu.addItem(clearReference, tr("Clear comparison"));
    add(juce::Uuid::null(), tr("Master"));
    for (const auto& track : session.arrangement().tracks) add(track.id, track.name);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&anchor),
        [safe = juce::Component::SafePointer<Editor>(this), channel, choices = std::move(choices)](int result) {
            if (safe && result == clearReference)
            {
                safe->analyzerReferences.erase(channel);
                safe->updateAnalysisLanes(true);
                safe->rememberProjectPanels();
                return;
            }
            if (!safe || !juce::isPositiveAndBelow(result - 1, static_cast<int>(choices.size()))) return;
            const auto id = choices[static_cast<size_t>(result - 1)];
            if ((!channel.isNull() && safe->trackIndex(channel) < 0) || (!id.isNull() && safe->trackIndex(id) < 0)) return;
            safe->analyzerReferences.insert_or_assign(channel, id);
            safe->updateAnalysisLanes(true);
            safe->rememberProjectPanels();
        });
}

void Editor::previewAnalyzer(const juce::Uuid& channel, std::optional<juce::Uuid> reference, TimeRange range, double frequency)
{
    if (session.hasRecording()) return;
    range.end = std::min(range.end, session.songLength());
    if (!range.valid()) return setStatus("No audio in this passage");
    const auto index = channel.isNull() ? -1 : trackIndex(channel);
    if (!channel.isNull() && index < 0) return;
    const auto ref = reference && *reference != channel ? (reference->isNull() ? -1 : trackIndex(*reference)) : -2;
    Session::ExportRequest request;
    const auto revision = session.revision(), plugins = session.pluginChanges();
    if (auto error = session.prepareExport(request, {}, 0, 32, ExportFormat::wav, false, {}, range); error.isNotEmpty())
        return setStatus(error);
    if (session.isPlaying()) session.stop();
    session.seek(range.start);
    stopSoundPreview();
    const auto ticket = soundPreviewRequest;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    if (analysisPreviewCancel) analysisPreviewCancel->store(true);
    analysisPreviewCancel = cancelled;
    setStatus("Preparing analyzer preview…");
    previewWorker.addJob([safe = juce::Component::SafePointer<Editor>(this), ticket, revision, plugins, index,
                          ref, range, frequency, cancelled, request = std::move(request)] {
        auto audio = std::make_shared<AudioSource>();
        juce::String error;
        try
        {
            error = AnalyzerRender::preview(request, index, range, frequency, *cancelled, *audio);
            if (error.isEmpty() && ref >= -1 && !cancelled->load())
            {
                AudioSource other;
                error = AnalyzerRender::preview(request, ref, range, frequency, *cancelled, other);
                if (error.isEmpty())
                {
                    // A/B excerpts use the same time and filter. Leave a short gap between them.
                    auto first = std::move(audio->samples);
                    const auto gap = static_cast<int>(audio->rate * 0.30);
                    const auto half = first.getNumSamples();
                    audio->samples.setSize(2, 2 * half + gap);
                    audio->samples.clear();
                    for (int side = 0; side < 2; ++side)
                    {
                        audio->samples.copyFrom(side, 0, first, side, 0, half);
                        audio->samples.copyFrom(side, half + gap, other.samples, side, 0, half);
                    }
                }
            }
        }
        catch (const std::exception&) { error = "Could not render the analyzer preview."; }
        if (cancelled->load()) return;
        juce::MessageManager::callAsync([safe, audio, error, ticket, revision, plugins, frequency, ref] {
            if (!safe || safe->soundPreviewRequest != ticket || safe->session.revision() != revision ||
                safe->session.pluginChanges() != plugins || safe->session.hasRecording() || safe->session.isPlaying()) return;
            if (error.isNotEmpty()) return safe->setStatus(error);
            if (!safe->session.previewAudio(audio)) return safe->setStatus("Could not play the audio preview.");
            safe->setStatus(frequency > 0 && ref >= -1 ? "Playing the selected band, first source then comparison." :
                            frequency > 0 ? "Playing the selected frequency band." : "Playing analyzer preview.");
        });
    });
}

void Editor::updateAnalyzerRender(const juce::Uuid& id, int modes, TimeRange passage, TimeRange visible,
                          uint64_t revision, uint64_t plugins, double time,
                          const std::shared_ptr<const std::vector<double>>& beats, std::span<MasterVisualizer* const> panels)
{
    auto& job = analyzerJobs[id];
    if ((job.running && !job.cancelled) || job.revision != revision || job.plugins != plugins || (job.modes & modes) != modes ||
        ((modes & MasterVisualizer::passageMask) != 0 && job.passage != passage))
    {
        if (job.cancelled) job.cancelled->store(true);
        job = {};
        job.revision = revision;
        job.plugins = plugins;
        job.modes = modes;
        job.passage = passage;
        const auto index = id.isNull() ? -1 : trackIndex(id);
        if (!session.hasRecording() && (id.isNull() || index >= 0))
        {
            // Wait for the single worker before cloning. Subsequent UI ticks
            // replace the pending range without queueing a project per scroll.
            if (analyzerWorker.getNumJobs() != 0)
            {
                job.running = true;
                for (auto* panel : panels)
                    panel->setRendered({}, visible, time, true, {}, beats);
                return;
            }
            if (!analyzerMix)
            {
                auto snapshot = std::make_shared<Session::ExportRequest>();
                job.error = session.prepareExport(*snapshot, {}, 0, 32);
                if (job.error.isEmpty())
                {
                    analyzerMix = std::move(snapshot);
                    analyzerMixPlugins = plugins;
                }
            }
            if (analyzerMix)
            {
                job.running = true;
                job.cancelled = std::make_shared<std::atomic<bool>>(false);
                analyzerWorker.addJob([safe = juce::Component::SafePointer<Editor>(this), id, index, passage, modes,
                                       cancelled = job.cancelled, request = analyzerMix] {
                    if (cancelled->load()) return;
                    auto result = std::make_shared<AnalyzerRender>();
                    juce::String error;
                    try { error = AnalyzerRender::measure(*request, index, passage,
                        (modes & MasterVisualizer::passageMask) != 0, (modes & MasterVisualizer::sectionMask) != 0, *cancelled, *result); }
                    catch (...) { error = "Could not analyze the audio."; }
                    if (cancelled->load()) return;
                    juce::MessageManager::callAsync([safe, result, cancelled, error, id] {
                        if (!safe) return;
                        const auto found = safe->analyzerJobs.find(id);
                        if (found == safe->analyzerJobs.end() || found->second.cancelled != cancelled || cancelled->load()) return;
                        auto& finished = found->second;
                        finished.running = false;
                        finished.error = error;
                        if (error.isEmpty()) finished.result = result;
                    });
                });
            }
        }
    }
    for (auto* panel : panels)
        panel->setRendered(job.result, visible, time, job.running, tr(job.error), beats);
}

namespace
{
std::shared_ptr<const std::vector<double>> analyzerGrid(TimeRange view, const TempoMap& timing)
{
    auto beats = std::make_shared<std::vector<double>>();
    const auto begin = static_cast<int>(std::ceil(timing.quarterAtTime(view.start)));
    const auto stop = static_cast<int>(std::floor(timing.quarterAtTime(view.end)));
    const auto step = std::max(1, (stop - begin) / 160);
    for (auto i = begin; i <= stop; i += step) beats->push_back(timing.timeAtQuarter(i));
    return beats;
}

void showLiveTransients(MasterVisualizer& panel, const TrackAnalysisSnapshot& signal, const TempoMap& timing)
{
    // Keep a little space ahead of the cursor so the newest onset is visible.
    const auto time = signal.analysisTime;
    const auto start = std::max(0.0, time - TrackAnalysisSnapshot::historySeconds + 0.25);
    const TimeRange view {start, start + TrackAnalysisSnapshot::historySeconds};
    auto result = std::make_shared<AnalyzerRender>();
    result->passage = view;
    const auto end = signal.attacks.begin() + signal.attackCount;
    const auto first = std::lower_bound(signal.attacks.begin(), end, start,
        [](const auto& attack, double t) { return attack.time < t; });
    result->attacks.assign(first, end);
    panel.setRendered(std::move(result), view, time, false, {}, analyzerGrid(view, timing));
}
}

void Editor::updateOfflineAnalyzers(const std::map<juce::Uuid, std::vector<MasterVisualizer*>>& panels,
                            juce::Rectangle<int> viewportArea)
{
    const auto taking = session.hasRecording();
    const auto revision = session.revision(), plugins = session.pluginChanges();
    // The worker resets its private processors before rendering each target.
    if (panels.empty() || taking || (analyzerMix &&
        (analyzerMix->project.revision != revision || analyzerMixPlugins != plugins)))
        analyzerMix.reset();
    std::erase_if(analyzerJobs, [&](const auto& item) {
        if (!taking && item.second.revision == revision && item.second.plugins == plugins &&
            (panels.contains(item.first) || (!item.second.running && item.second.error.isEmpty() && (item.first.isNull() || trackIndex(item.first) >= 0))))
            return false;
        if (item.second.cancelled) item.second.cancelled->store(true);
        return true;
    });
    // Avoid cloning a complete export graph for each intermediate fader
    // position. Live analysis and meter capture are independent of this pass.
    if (panels.empty() || juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) return;
    if (taking)
    {
        for (const auto& [id, group] : panels)
            for (auto* panel : group)
                panel->setRendered({}, {}, 0, false, tr("Analysis available after recording"));
        return;
    }
    const auto length = session.songLength();
    const auto time = session.position();
    auto start = std::clamp(timeline.timeAt(viewportArea.getX()), 0.0, Session::maxTime);
    auto end = std::clamp(timeline.timeAt(viewportArea.getRight()), start, Session::maxTime);
    if (end - start > AnalyzerRender::passageLimit) end = start + AnalyzerRender::passageLimit;
    const auto view = TimeRange{start, end};
    // Render beyond the visible edges so scrolling does not restart the job on every pixel.
    const auto bucket = AnalyzerRender::passageLimit * 0.25;
    const auto first = std::floor(start / bucket) * bucket;
    const auto last = std::min({length, Session::maxTime, std::max(first + bucket, std::ceil(end / bucket) * bucket)});
    const auto passage = TimeRange{first, std::max(first, last)};
    if (!analyzerBeats || analyzerBeatView != view || analyzerBeatRevision != revision)
    {
        analyzerBeatView = view;
        analyzerBeatRevision = revision;
        analyzerBeats = analyzerGrid(view, bar.timing());
    }
    for (const auto& [id, group] : panels)
    {
        int modes = 0;
        for (const auto* panel : group) modes |= panel->modeMask();
        if ((modes & MasterVisualizer::passageMask) != 0) modes |= MasterVisualizer::passageMask;
        updateAnalyzerRender(id, modes, passage, view, revision, plugins, time, analyzerBeats, group);
    }
}

void Editor::updateAnalysisLanes(bool analyse)
{
    std::set<juce::Uuid> targets;
    bool master = false;
    const auto visible = viewport.getViewArea();
    const auto capture = [&](const juce::Uuid& id) {
        if (id.isNull()) master = true;
        else targets.insert(id);
    };
    std::map<juce::Uuid, std::vector<MasterVisualizer*>> renderPanels;
    const auto collect = [&](const juce::Uuid& id, MasterVisualizer* panel) {
        if (panel == nullptr || !panel->wantsSignal()) return;
        if (panel->currentMode() == AnalyzerMode::compare || panel->phaseScope())
            if (const auto ref = analyzerReference(id)) capture(*ref);
        if ((panel->modeMask() & (MasterVisualizer::passageMask | MasterVisualizer::sectionMask)) != 0)
            renderPanels[id].push_back(panel);
    };
    // Loudness needs the pre-device Master analysis tap. The output spectrum
    // has no LUFS windows, and the selected strip may be silent during playback.
    const auto mixerChannel = masterVisualizer.currentMode() == AnalyzerMode::loudness
        ? juce::Uuid::null() : mixerAnalyzerChannel();
    const auto enhancedMixer = masterVisualizer.wantsSignal() && !MasterVisualizer::usesMasterOutput(masterVisualizer.currentMode());
    // The mixer follows the live tap while playing. Fixed lanes and the stopped
    // mixer still analyze the visible passage, even when off the playhead.
    const bool liveTransients = enhancedMixer && masterVisualizer.currentMode() == AnalyzerMode::transients &&
                                session.isPlaying() && !session.hasRecording();
    if (enhancedMixer)
    {
        capture(mixerChannel);
        if (!liveTransients) collect(mixerChannel, &masterVisualizer);
    }
    for (const auto& [id, lane] : analysisLanes)
    {
        const auto shown = lane->plot.hasPanels() && lane->plot.isShowing() &&
            (lane->plot.getParentComponent() != &timeline || lane->plot.getBounds().intersects(visible));
        if (!shown) continue;
        capture(id);
        for (const auto mode : {AnalyzerMode::scope, AnalyzerMode::compare, AnalyzerMode::transients, AnalyzerMode::harmony, AnalyzerMode::sectionLoudness})
            collect(id, lane->plot.panel(mode));
    }
    if (targets != analysisCaptureTargets || master != captureMasterAnalysis)
    {
        session.setAnalysisTargets(targets, master);
        analysisCaptureTargets = std::move(targets);
        captureMasterAnalysis = master;
    }
    // Check the short time-domain history on every UI tick, independently of FFT cadence.
    for (const auto& [id, lane] : analysisLanes)
    {
        auto* panel = lane->plot.panel(AnalyzerMode::scope);
        if (!panel || !panel->wantsSignal() || !(id.isNull() ? master : analysisCaptureTargets.contains(id))) continue;
        const auto ref = analyzerReference(id);
        if (!ref && !panel->phaseScope()->comparing()) continue;
        const auto name = !ref ? juce::String{} : ref->isNull() ? tr("Master") : analysisTrackName(*ref);
        const auto other = ref ? session.analysis(*ref) : TrackAnalysisSnapshot{};
        panel->phaseScope()->update(session.analysis(id), ref ? &other : nullptr, name, bar.timing());
        panel->repaint();
    }
    if (!analyse) return;
    const auto running = session.isPlaying() || session.hasRecording();
    std::map<juce::Uuid, MasterSpectrum::Trace> traces;
    const auto traceFor = [&](const juce::Uuid& id, const MasterSpectrum::Snapshot& signal) -> const MasterSpectrum::Trace& {
        if (const auto found = traces.find(id); found != traces.end()) return found->second;
        return traces.emplace(id, MasterSpectrum::analyse(signal)).first->second;
    };
    const auto updateComparison = [&](const juce::Uuid& id, MasterVisualizer& panel) {
        const auto ref = analyzerReference(id);
        juce::String name;
        std::optional<MasterSpectrum::Trace> compared;
        if (ref)
        {
            name = ref->isNull() ? tr("Master") : analysisTrackName(*ref);
            const auto sample = session.analysis(*ref);
            if (sample.rate > 0) compared = traceFor(*ref, sample);
        }
        panel.setComparison(compared, name, id.isNull() ? tr("Master") : analysisTrackName(id));
    };
    for (const auto& [id, lane] : analysisLanes)
    {
        if (id.isNull() ? master : analysisCaptureTargets.contains(id))
        {
            const auto signal = session.analysis(id);
            MasterSpectrum::Detail detail;
            auto* stereo = lane->plot.panel(AnalyzerMode::stereoMap);
            auto* compare = lane->plot.panel(AnalyzerMode::compare);
            const MasterSpectrum::Trace* fft = nullptr;
            if (stereo && running)
            {
                auto trace = MasterSpectrum::analyse(signal, &detail);
                fft = &traces.insert_or_assign(id, std::move(trace)).first->second;
            }
            else if (compare && running) fft = &traceFor(id, signal);
            lane->plot.update(signal, running, fft, stereo ? &detail : nullptr);
            if (compare) updateComparison(id, *compare);
        }
    }
    if (enhancedMixer)
    {
        if (lastMixerAnalyzerChannel != mixerChannel)
        {
            lastMixerAnalyzerChannel = mixerChannel;
            masterVisualizer.resetReadings();
        }
        const auto signal = session.analysis(mixerChannel);
        MasterSpectrum::Detail detail;
        const auto* fft = masterVisualizer.currentMode() == AnalyzerMode::stereoMap
            ? &traces.insert_or_assign(mixerChannel, MasterSpectrum::analyse(signal, &detail)).first->second
            : masterVisualizer.currentMode() == AnalyzerMode::compare ? &traceFor(mixerChannel, signal) : nullptr;
        if (liveTransients) showLiveTransients(masterVisualizer, signal, bar.timing());
        else masterVisualizer.update(signal, fft, &detail);
        if (masterVisualizer.currentMode() == AnalyzerMode::compare) updateComparison(mixerChannel, masterVisualizer);
    }
    updateOfflineAnalyzers(renderPanels, visible);
}

int Editor::analysisMask(const juce::Uuid& id) const
{
    const auto found = analysisPanelMasks.find(id);
    return found != analysisPanelMasks.end() ? found->second : AnalysisPanelLayout::defaultPanels;
}

Editor::AnalysisRow& Editor::ensureAnalysisLane(const juce::Uuid& id)
{
    auto& lane = analysisLanes[id];
    if (!lane)
    {
        lane = std::make_unique<AnalysisRow>();
        lane->plot.configurePanel = [this, id](MasterVisualizer& panel) { bindAnalyzer(panel, id); };
        lane->plot.setPanels(pausedAnalysis.contains(id) ? 0 : analysisMask(id));
        lane->header.off.onClick = [this, id] {
            if (!pausedAnalysis.erase(id)) pausedAnalysis.insert(id);
            analysisLanes.at(id)->plot.setPanels(pausedAnalysis.contains(id) ? 0 : analysisMask(id));
            layoutHeaders();
            updateAnalysisLanes(false);
            rememberProjectPanels();
        };
        lane->header.changed = [this, id](int mode) {
            const auto mask = analysisMask(id) ^ (1 << mode);
            analysisPanelMasks[id] = mask;
            auto& row = *analysisLanes.at(id);
            row.plot.setPanels(pausedAnalysis.contains(id) ? 0 : mask);
            layoutHeaders();
            updateAnalysisLanes(false);
            rememberProjectPanels();
        };
        lane->header.selectOwner = [this, id] {
            if (id.isNull()) selectMixerChannel(-1);
            else if (const auto row = trackIndex(id); row >= 0) selectTrack(row);
            if (const auto laneIt = analysisLanes.find(id); laneIt != analysisLanes.end())
                focusChildLane(&laneIt->second->header);
        };
        lane->header.menuRequested = [this, id] { showAnalysisMenu(id); };
        lane->plot.selectOwner = lane->header.selectOwner;
        lane->plot.menuRequested = lane->header.menuRequested;
        lane->header.scroll = [this](const auto& wheel) {
            viewport.setViewPosition(viewport.getViewPositionX(),
                viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
        };
        lane->header.reset.onClick = [this, id] {
            session.resetAnalysis(id);
            if (const auto found = analysisLanes.find(id); found != analysisLanes.end())
                found->second->plot.clear();
        };
        lane->header.hide.onClick = [safe = juce::Component::SafePointer<Editor>(this), id] {
            juce::MessageManager::callAsync([safe, id] { if (safe) safe->toggleAnalysis(id); });
        };
        lane->header.grip.begin = [row = lane.get()] {
            row->initialHeight = row->header.getHeight();
            row->resizeChanged = false;
        };
        lane->header.grip.resize = [this, id, row = lane.get()](int delta) {
            if (delta != 0 || row->resizeChanged)
                row->resizeChanged |= resizeAnalysis(id, row->initialHeight + (id.isNull() && !masterIsInline() ? -delta : delta));
        };
        lane->header.grip.finished = [this, row = lane.get()] {
            if (row->resizeChanged) rememberProjectPanels();
        };
        lane->header.grip.doubleClicked = [this, id] {
            if (resizeAnalysis(id, AnalysisPanelLayout::defaultHeight)) rememberProjectPanels();
        };
        if (!id.isNull())
        {
            headers.addAndMakeVisible(lane->header);
            timeline.addAndMakeVisible(lane->plot);
        }
    }
    return *lane;
}

bool Editor::resizeAnalysis(const juce::Uuid& id, int requested)
{
    using Layout = AnalysisPanelLayout;
    const auto height = std::clamp(requested, Layout::minimumHeight, Layout::maximumHeight);
    if (id.isNull())
    {
        if (masterAnalysisHeight == height) return false;
        masterAnalysisHeight = height;
        resized();
    }
    else
    {
        if (trackIndex(id) < 0 || timeline.analysisHeight(id) == height) return false;
        timeline.setAnalysisHeight(id, height);
        fitTimeline();
    }
    return true;
}

void Editor::toggleAnalysis(const juce::Uuid& id, bool remember)
{
    if (id.isNull()) showMasterAnalysis = !showMasterAnalysis;
    else
    {
        if (trackIndex(id) < 0) return;
        auto tracks = timeline.shownAnalysis();
        if (!tracks.erase(id)) tracks.insert(id);
        timeline.setAnalysisRows(std::move(tracks));
    }
    resized();
    updateControls();
    if (id.isNull() && showMasterAnalysis && masterIsInline())
        scrollTimelineRowsIntoView(timeline.masterRowTop(), timeline.masterRowTop() + masterHeader.getHeight() + shownMasterAnalysisHeight);
    if (const auto track = trackIndex(id); track >= 0)
        if (const auto lane = timeline.analysisBounds(track); !lane.isEmpty())
            scrollTimelineRowsIntoView(timeline.trackTop(track), lane.getBottom());
    updateAnalysisLanes(false);
    if (remember) rememberProjectPanels();
}

void Editor::restoreAnalysisLanes(const ProjectView& view)
{
    for (auto& [id, job] : analyzerJobs)
        if (job.cancelled) job.cancelled->store(true);
    analyzerJobs.clear();
    analyzerMix.reset();
    analyzerBeats.reset();
    analyzerReferences.clear();
    for (const auto& [source, reference] : view.analysisPanels.references)
    {
        const juce::Uuid from(source), to(reference);
        if (from != to && (from.isNull() || trackIndex(from) >= 0) && (to.isNull() || trackIndex(to) >= 0))
            analyzerReferences.emplace(from, to);
    }
    std::set<juce::Uuid> tracks;
    analysisLanes.clear();
    analysisPanelMasks.clear();
    pausedAnalysis.clear();
    if (view.analysisPanels.masterPaused) pausedAnalysis.insert(juce::Uuid::null());
    for (const auto& track : view.analysisPanels.pausedTracks)
        if (const juce::Uuid id(track); trackIndex(id) >= 0) pausedAnalysis.insert(id);
    analysisPanelMasks.emplace(juce::Uuid::null(), view.analysisPanels.master);
    for (const auto& [track, mask] : view.analysisPanels.tracks)
        if (const juce::Uuid id(track); trackIndex(id) >= 0)
            analysisPanelMasks.emplace(id, mask);
    for (const auto& saved : view.trackAnalysis)
        if (const juce::Uuid id(saved); trackIndex(id) >= 0) tracks.insert(id);
    std::map<juce::Uuid, int> heights;
    for (const auto& [track, height] : view.analysisPanels.trackHeights)
        if (const juce::Uuid id(track); trackIndex(id) >= 0)
            heights.emplace(id, height);
    timeline.restoreAnalysisHeights(std::move(heights));
    timeline.setAnalysisRows(std::move(tracks));
    masterAnalysisHeight = view.analysisPanels.masterHeight;
    showMasterAnalysis = view.showMasterAnalysis;
}
}
