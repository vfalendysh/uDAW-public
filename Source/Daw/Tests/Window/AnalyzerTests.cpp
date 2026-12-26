#include "../../Editor/Editor.h"
#include "../../SidebarLayout.h"
#include "../../Application/SoftwareUpdates.h"
#include "FindSettingsControl.h"
#include "../../../Shared/Ui/VisualizationButton.h"

namespace studio::app
{
bool testSmallCompactHeader(int width);
bool testLargeTrackHeaders(int width);

namespace
{
constexpr bool correctFrameGap(int right, int left) { return left - right == 12; }
static_assert(correctFrameGap(388, 400) && !correctFrameGap(388, 399) && !correctFrameGap(388, 401));

bool checkAnalysisButtonAppearance(const juce::String& theme)
{
    struct State { const char* name; bool enabled, selected, focused; };
    constexpr std::array states {
        State{"Idle", true, false, false}, State{"Selected", true, true, false},
        State{"Focus", true, false, true}, State{"Selected + focus", true, true, true},
        State{"Disabled", false, false, false}, State{"Disabled + selected", false, true, true}
    };
    std::array<juce::Image, states.size()> faces;
    juce::TextButton button;
    button.setSize(20, 20);
    juce::Image sheet(juce::Image::RGB, 6 * 132, 64, true, juce::SoftwareImageType{});
    juce::Graphics output(sheet);
    output.fillAll(panel);
    for (size_t i = 0; i < states.size(); ++i)
    {
        const auto& state = states[i];
        // JUCE ignores setToggleState on a disabled button. Exercise both
        // disabled faces by setting the value before disabling the control.
        button.setEnabled(true);
        button.setToggleState(state.selected, juce::dontSendNotification);
        button.setEnabled(state.enabled);
        if (button.getToggleState() != state.selected || button.isEnabled() != state.enabled) return false;
        faces[i] = juce::Image(juce::Image::RGB, 20, 20, true, juce::SoftwareImageType{});
        juce::Graphics g(faces[i]);
        g.fillAll(panel);
        paintAnalysisVisualizationButton(g, button, accent, false, false, state.focused);
        g.fillRect(6, 7, 4, 2);
        const auto x = static_cast<int>(i) * 132;
        output.setColour(studio::text);
        output.drawText(tr(state.name), x, 0, 132, 26, juce::Justification::centred);
        output.drawImageAt(faces[i], x + 56, 32);
    }
    // Check the composed sheet too. Deferred drawing can leave an empty
    // export even when all the individual selector samples are correct.
    if (sheet.getPixelAt(0, 0) != panel || sheet.getPixelAt(66, 42) != faces[0].getPixelAt(10, 10))
        return false;
    const auto gap = [&](size_t first, size_t second, int x, int y) {
        return std::abs(faces[first].getPixelAt(x, y).getPerceivedBrightness() -
                        faces[second].getPixelAt(x, y).getPerceivedBrightness());
    };
    if (gap(0, 2, 10, 2) < 0.18f || gap(1, 3, 10, 2) < 0.18f ||
        faces[1].getPixelAt(10, 0) != faces[3].getPixelAt(10, 0) ||
        gap(4, 5, 10, 0) < 0.08f ||
        faces[4].getPixelAt(10, 2) != faces[5].getPixelAt(10, 2) ||
        gap(1, 5, 10, 10) < 0.12f)
    {
        std::fprintf(stderr, "Analysis selector focus or disabled contrast failed in %s.\n", theme.toRawUTF8());
        return false;
    }
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    auto stream = juce::File(path).getSiblingFile("analysis-controls-" + theme + ".png").createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(sheet, *stream);
}
}

// Run the frame checks offscreen without opening any device editors.
bool testMainWindowSpacing()
{
#if JUCE_WINDOWS
    if (!testSoftwareUpdatesLayout()) return false;
#endif
    const juce::TemporaryFile sandbox(".udaw-spacing");
    const auto root = sandbox.getFile();
    const juce::ScopeGuard cleanup{[&] {
        if (root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            root.deleteRecursively();
    }};
    const auto config = root.getChildFile("Preferences.json");
    AppPreferences preferences(config);
    AppPreferences::Settings settings;
    settings.showAnalyzerOverview = true;
    settings.showTransportTimeBar = true;
    settings.colourScheme = AppPreferences::ColourScheme::oceanBlue;
    settings.notificationPosition = AppPreferences::NotificationPosition::off;
    if (!preferences.saveSettings(settings)) return false;
    for (const int width : {AppPreferences::minimumTrackSidebarWidth, AppPreferences::defaultTrackSidebarWidth})
    {
        if (!preferences.saveTrackSidebarWidth(width)) return false;
        auto editor = std::make_unique<Editor>(config, false);
        // JUCE's isShowing() requires a peer for live capture. Keep the
        // test offscreen and unable to take keyboard or mouse input.
        editor->setBounds(-16000, -16000, 1440, 1140);
        editor->addToDesktop(juce::ComponentPeer::windowIsTemporary |
                             juce::ComponentPeer::windowIgnoresKeyPresses |
                             juce::ComponentPeer::windowIgnoresMouseClicks);
        editor->setVisible(true);
        editor->runCommand(viewMixer);
        if (!editor->testTransportDeck() || !editor->testMixerVisibility(true) || !editor->testAnalyzerOverview())
        {
            std::fprintf(stderr, "Main window frame check failed at sidebar width %d.\n", width);
            return false;
        }
        if (!testLargeTrackHeaders(width))
        {
            std::fprintf(stderr, "Large track header check failed at sidebar width %d.\n", width);
            return false;
        }
        if (!testSmallCompactHeader(width))
        {
            std::fprintf(stderr, "Compact track header check failed at sidebar width %d.\n", width);
            return false;
        }
        // The overview test removes its temporary track on exit.
        editor->runCommand(trackAdd);
        editor->runCommand(viewCompactTracks);
        editor->runCommand(viewSmallTrackIcons);
        const auto* timeline = findSettingsControl<Timeline>(*editor);
        auto* list = findSettingsControl<TrackListArea>(*editor);
        auto* row = list ? findSettingsControl<TrackHeader>(*list) : nullptr;
        // Negative control for the same CTest command, without changing production layout.
        if (row && juce::SystemStats::getEnvironmentVariable("UDAW_TEST_INJECT_SPACING_ERROR", {}) == "1")
        {
            const auto original = row->getHeight();
            row->setSize(row->getWidth(), original + 1);
            std::fprintf(stderr, "Spacing negative control: compact row %d -> %d px.\n", original, row->getHeight());
        }
        if (!timeline || !row || !timeline->trackCount() || timeline->targetTrackHeight(0) != compactTrackHeight ||
            timeline->trackHeight(0) != 70 || row->getHeight() != 70 ||
            row->trackIconBounds() != juce::Rectangle<int>(13, 13, 24, 24))
        {
            std::fprintf(stderr, "Compact display height check failed at sidebar width %d.\n", width);
            return false;
        }
        editor->runCommand(viewSmallTrackIcons);
        if (timeline->trackHeight(0) != compactTrackHeight || row->getHeight() != compactTrackHeight)
            return false;
        std::fprintf(stderr, "Main window frame check passed at sidebar width %d.\n", width);
    }
    return true;
}

bool Editor::testMixerVisibility(bool visible) const
{
    return mixerButton.getToggleState() == visible && mixerView.isVisible() == visible &&
           mixerTitle.isVisible() == visible && mixerBadge.isVisible() == visible && mixerClose.isVisible() == visible &&
           mixerMix.isVisible() == visible && mixerReference.isVisible() == visible;
}

bool Editor::testMixerReferenceControls()
{
    if (!mixerMix.getToggleState() || mixerReference.getToggleState() || !mixerMix.onClick || !mixerReference.onClick)
        return false;
    const auto original = session.arrangement().master;
    mixerMix.onClick();
    if (session.arrangement().master.plugins.size() != original.plugins.size()) return false;

    const juce::TemporaryFile referenceFile(".wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = referenceFile.getFile().createOutputStream();
        const auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
            .withNumChannels(1).withBitsPerSample(16));
        juce::AudioBuffer<float> samples(1, 64);
        samples.clear();
        if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples())) return false;
    }
    const auto effects = PluginRuntime::stockEffects();
    const auto description = std::find_if(effects.begin(), effects.end(),
        [](const auto& item) { return item.fileOrIdentifier == "udaw.reference-ab"; });
    if (description == effects.end()) return false;
    PluginSlot slot{description->name, description->createXml()->toString()};
    auto savedState = std::make_shared<juce::MemoryBlock>();
    {
        juce::MemoryOutputStream state(*savedState, false);
        state.writeInt(1);
        state.writeFloat(0.0f); // Listen to the mix.
        state.writeFloat(1.0f); // Level matching.
        state.writeFloat(2.0f / 3.0f); // 0 dB.
        state.writeString(referenceFile.getFile().getFullPathName());
    }
    slot.savedState = std::move(savedState);
    juce::String error;
    slot.live = PluginRuntime::load(slot, session.sampleRate(), false, error);
    if (!slot.live || slot.live->referenceListening() != false) return false;
    auto master = original;
    master.plugins.push_back(slot);
    if (!session.setMasterSettings(master, true)) return false;
    const juce::ScopeGuard restore{[&] {
        session.setMasterSettings(original, true);
        updateMixerReference();
    }};
    updateMixerReference();
    mixerReference.onClick();
    mixerReference.onClick();
    if (slot.live->referenceListening() != true || mixerMix.getToggleState() || !mixerReference.getToggleState())
        return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MIXER_AB_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).createOutputStream();
        const auto crop = masterVisualizer.getBounds().getUnion(mixerBadge.getBounds()).expanded(8);
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(crop), *stream)) return false;
    }
    mixerMix.onClick();
    mixerMix.onClick();
    return slot.live->referenceListening() == false && mixerMix.getToggleState() && !mixerReference.getToggleState();
}

bool Editor::testAnalyzerOverview()
{
    const int dividerLeft = bar.getX() - 1;
    int expectedButtonRight = dividerLeft - 6;
    for (auto it = trackQuickActions.rbegin(); it != trackQuickActions.rend(); ++it)
    {
        const auto bounds = it->getBounds();
        if (bounds.getWidth() != 20 || bounds.getHeight() != 20 || bounds.getRight() != expectedButtonRight ||
            bounds.getY() - bar.getY() != 6 || bar.getBottom() - bounds.getBottom() != 6 ||
            getComponentAt(expectedButtonRight - 1, bounds.getCentreY()) != &*it)
            return false;
        expectedButtonRight = bounds.getX() - 1;
    }
    if (getComponentAt(dividerLeft, bar.getBounds().getCentreY()) != &trackSidebarDivider) return false;

    auto& map = songOverview;
    const auto original = getLocalBounds();
    const auto originalPosition = session.position();
    const auto originalScroll = viewport.getViewPosition();
    const juce::ScopeGuard restore {[&] {
        setSize(original.getWidth(), original.getHeight());
        session.seek(originalPosition);
        viewport.setViewPosition(originalScroll);
        updateNavigator(session.arrangement());
    }};
    Arrangement song;
    song.revision = std::numeric_limits<uint64_t>::max();
    song.markers = {{"Intro", 0, {}}, {"Verse", 8, {}}, {"Chorus", 24, {}}, {"Bridge", 40, {}}, {"Outro", 56, 64}};
    for (int i = 0; i < 6; ++i)
    {
        auto& track = song.tracks.emplace_back();
        track.colourIndex = i;
        for (int j = 0; j < 8; ++j)
        {
            if ((i + 2 * j) % 5 == 0) continue;
            auto& clip = song.clips.emplace_back();
            clip.track = i;
            clip.start = j * 8;
            clip.out = 7.85;
        }
    }
    setSize(939, 650);
    if (map.getX() != 19 || map.getRight() != getWidth() - 12 || viewport.getHeight() < 80) return false;
    Arrangement emptySong;
    emptySong.revision = song.revision - 1;
    map.setProject(emptySong);
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_EMPTY_OVERVIEW_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(map.createComponentSnapshot(map.getLocalBounds()), *stream))
            return false;
    }
    map.setProject(song);
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_EMPTY_OVERVIEW_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto stream = juce::File(path).getSiblingFile("populated-overview.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(map.createComponentSnapshot(map.getLocalBounds()), *stream))
            return false;
    }
    const auto eventAt = [&](float fraction) {
        const juce::Point<float> point {4 + fraction * (map.getWidth() - 8), 12};
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &map, &map, now, point, now, 1, false);
    };
    map.mouseDown(eventAt(0.25f));
    if (std::abs(session.position() - 16) > 1e-4) return false;
    map.mouseDrag(eventAt(0.75f));
    if (std::abs(session.position() - 48) > 1e-4) return false;
    const auto addFixture = timeline.trackCount() == 0;
    if (addFixture)
    {
        if (session.addTrack("Audio track") < 0) return false;
        midiEdited();
    }
    const juce::ScopeGuard removeFixture {[&] {
        if (addFixture && session.undo()) midiEdited();
    }};
    const auto id = timeline.trackId(0);
    if (addFixture)
    {
        // Hold the single worker while the UI requests a succession of passages.
        // Pending views must replace one another without a project clone per tick.
        if (analyzerWorker.getNumJobs() || analyzerMix || analyzerJobs.contains(id)) return false;
        auto release = std::make_shared<juce::WaitableEvent>();
        analyzerWorker.addJob([release] { release->wait(5000); });
        const juce::ScopeGuard unblock {[&] {
            release->signal();
            analyzerJobs.erase(id);
        }};
        const auto revision = session.revision();
        const auto changes = session.pluginChanges();
        for (int i = 0; i != 64; ++i)
        {
            const TimeRange range {double(i), double(i + 1)};
            updateAnalyzerRender(id, MasterVisualizer::passageMask, range, range, revision, changes, 0, {}, {});
            const auto& pending = analyzerJobs.at(id);
            if (analyzerWorker.getNumJobs() != 1 || analyzerMix || !pending.running ||
                pending.cancelled || pending.result || pending.passage != range) return false;
        }
        std::fputs("Analyzer: 64 pending ranges, one busy worker, no queued clones.\n", stderr);
    }
    if (addFixture)
    {
        // Select the empty first track and play only the second one. A 250 ms
        // scene must wrap before either loudness window has filled.
        auto source = std::make_shared<AudioSource>();
        source->name = "Meter input";
        source->rate = 48000;
        source->samples.setSize(1, 12000);
        for (int i = 0; i < source->samples.getNumSamples(); ++i)
            source->samples.setSample(0, i, 0.25f * std::sin(juce::MathConstants<float>::twoPi * (i % 48) / 48));
        Session::buildPeaks(*source);
        int clip = -1;
        if (session.pasteClip({source, 0, 0, source->duration()}, 1, 0, clip).isNotEmpty()) return false;
        const auto opening = masterVisualizer.currentMode();
        const auto enabled = masterVisualizer.modeMask() != 0;
        const auto size = getLocalBounds();
        const auto originalScheme = appPreferences.colourScheme;
        const juce::ScopeGuard restoreMeter{[&] {
            session.stop();
            useColourScheme(originalScheme);
            masterVisualizer.configure(static_cast<int>(opening), enabled);
            if (session.undo()) midiEdited();
            updateAnalysisLanes(false);
            setSize(size.getWidth(), size.getHeight());
        }};
        midiEdited();
        setSize(1440, 1140);
        selectMixerChannel(0);
        masterVisualizer.configure(static_cast<int>(AnalyzerMode::loudness), true);
        updateAnalysisLanes(true);
        if (mixerAnalyzerChannel() != id || !captureMasterAnalysis || !analysisCaptureTargets.empty() ||
            !session.launchScene({0, source->duration()}, Session::SceneQuantize::immediate, true)) return false;
        juce::AudioBuffer<float> audio(2, 480);
        const auto play = [&](int blocks) {
            for (int i = 0; i < blocks; ++i)
                session.audioDeviceIOCallbackWithContext(nullptr, 0, audio.getArrayOfWritePointers(), 2, 480, {});
            updateAnalysisLanes(true);
            return masterVisualizer.loudnessReadings();
        };
        const auto early = play(50);
        const auto full = play(270);
        if (!early[0] || early[1] || !full[0] || !full[1] || !full[2] ||
            !std::isfinite(*full[0]) || !std::isfinite(*full[1]) || !std::isfinite(*full[2]))
        {
            std::fputs("Missing Master loudness during short-loop playback with a silent track selected.\n", stderr);
            return false;
        }
        const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(screenshot))
            for (size_t i = 0; i < colourPalettes.size(); ++i)
            {
                const juce::ScopedValueSetter palette(interfaceColours, colourPalettes[i]);
                const auto suffix = i == 0 ? juce::String{} :
                    i == static_cast<size_t>(AppPreferences::ColourScheme::windowsLight) ? juce::String("light-") :
                    juce::String(static_cast<int>(i)) + "-";
                const auto file = "mixer-loudness-" + suffix + juce::String(viewport.getX()) + ".png";
                auto stream = juce::File(screenshot).getSiblingFile(file).createOutputStream();
                if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(masterVisualizer.createComponentSnapshot(masterVisualizer.getLocalBounds()), *stream))
                    return false;
            }
        auto mix = session.arrangement().master.mix;
        mix.gain *= 0.5f;
        session.setMasterMix(mix, false);
        const auto quieter = play(60);
        if (!quieter[0] || !quieter[1] ||
            std::abs(*full[0] - *quieter[0] - 6.02) > 0.1) return false;
        session.seek(0);
        const auto restarted = play(10);
        if (restarted[0] || restarted[1]) return false;
        session.stop();

        // The Mixer must show the selected channel's onsets even when a separate
        // offline analysis owns the only render worker. Sample the display just
        // once after several seconds to catch losses between UI updates.
        auto pulses = std::make_shared<AudioSource>();
        pulses->name = "Transient input";
        pulses->rate = 48000;
        pulses->samples.setSize(1, 9 * 48000);
        pulses->samples.clear();
        for (int i = 0; i < 18; ++i)
            pulses->samples.setSample(0, 4800 + 24000 * i, 0.2f + 0.15f * (i % 5));
        Session::buildPeaks(*pulses);
        if (session.pasteClip({pulses, 0, 0, pulses->duration()}, 1, 39.0, clip).isNotEmpty()) return false;
        const juce::ScopeGuard removePulses {[&] {
            session.stop();
            if (session.undo()) midiEdited();
        }};
        midiEdited();
        const auto channel = timeline.trackId(1);
        selectMixerChannel(1);
        auto release = std::make_shared<juce::WaitableEvent>();
        analyzerWorker.addJob([release] { release->wait(10000); });
        const juce::ScopeGuard unblock {[&] { release->signal(); }};
        masterVisualizer.configure(static_cast<int>(AnalyzerMode::transients), true);
        updateAnalysisLanes(true);
        if (!session.launchScene({39, 48}, Session::SceneQuantize::immediate, true)) return false;
        updateAnalysisLanes(true);
        play(755);
        const auto* result = masterVisualizer.completedAnalysis();
        if (!result || analyzerJobs.contains(channel) || analyzerMix || result->attacks.size() != 15 ||
            std::abs(result->attacks.front().time - 39.1) > 0.001 ||
            std::abs(result->attacks.back().time - 46.1) > 0.001)
        {
            std::fprintf(stderr, "Mixer Transients at %.3f s: expected 15 attacks while busy, got %d.\n",
                         session.position(), result ? static_cast<int>(result->attacks.size()) : -1);
            return false;
        }
        if (juce::File::isAbsolutePath(screenshot))
        {
            const juce::ScopedValueSetter palette(interfaceColours,
                colourPalettes[static_cast<size_t>(AppPreferences::ColourScheme::studioSand)]);
            const auto file = "mixer-transients-sand-" + juce::String(viewport.getX()) + ".png";
            auto stream = juce::File(screenshot).getSiblingFile(file).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(masterVisualizer.createComponentSnapshot(masterVisualizer.getLocalBounds()), *stream))
                return false;
        }
        selectMixerChannel(0);
        updateAnalysisLanes(true);
        play(12);
        result = masterVisualizer.completedAnalysis();
        if (!result || !result->attacks.empty()) return false;
        selectMixerChannel(-1);
        updateAnalysisLanes(true);
        play(70);
        result = masterVisualizer.completedAnalysis();
        if (!result || result->attacks.empty() || std::abs(result->attacks.back().time - 47.1) > 0.001) return false;
        session.seek(40.25);
        play(14);
        result = masterVisualizer.completedAnalysis();
        if (!result || !result->attacks.empty()) return false;
        std::fputs("Mixer Transients: 15 track attacks, silent channel, Master and seek passed.\n", stderr);
        selectMixerChannel(0);
    }
    const auto checkMixerSidebar = [&] {
        const auto pane = juce::Rectangle<int>(0, mixerView.getY(), mixerView.getX(), mixerView.getHeight());
        if (!mixerBackdrop.isOpaque() || !mixerBackdrop.isVisible() || mixerBackdrop.getBounds() != pane) return false;
        const auto sidebarImage = createComponentSnapshot(pane);
        for (int y = 1; y < pane.getHeight(); ++y)
            if (sidebarImage.getPixelAt(10, y) != mixerBackgroundColour()) return false;
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MIXER_SURFACE", {});
        if (path.isNotEmpty())
        {
            juce::FileOutputStream out{juce::File(path)};
            if (!out.setPosition(0) || out.truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(sidebarImage, out)) return false;
        }
        const auto close = mixerClose.getBounds();
        if (close != juce::Rectangle<int>(mixerView.getX() - 33, mixerView.getY() + 13, 20, 20) ||
            mixerReference.getBounds() != close.translated(-42, 0) || mixerMix.getBounds() != close.translated(-63, 0) ||
            mixerBadge.getWidth() != (appPreferences.smallTrackIcons ? 24 : 36) ||
            mixerBadge.getHeight() != mixerBadge.getWidth() || mixerBadge.getY() != close.getY() ||
            mixerBadge.getX() != 19 || masterVisualizer.getX() != 19 ||
            mixerTitle.getX() - mixerBadge.getRight() != 12 ||
            masterVisualizer.getBottom() + 12 != mixerView.getBottom() ||
            masterVisualizer.getRight() + 13 != mixerView.getX()) return false;
        auto* off = findSettingsControl<juce::Button>(masterVisualizer, "Off");
        if (!off || off->getY() + masterVisualizer.getY() - close.getBottom() != 12 ||
            off->getWidth() != 20 || off->getHeight() != 20) return false;
        auto previous = off->getBounds();
        for (auto* mode : MasterVisualizer::modes)
        {
            auto* button = findSettingsControl<juce::Button>(masterVisualizer, mode);
            if (!button || button->getWidth() != 20 || button->getHeight() != 20) return false;
            if (button->getY() == previous.getY())
            {
                if (button->getX() - previous.getRight() != 1) return false;
            }
            else if (button->getY() - previous.getBottom() != 1 ||
                     previous.getRight() != masterVisualizer.getWidth() || button->getX() != off->getX()) return false;
            previous = button->getBounds();
        }
        return true;
    };
    if (!checkMixerSidebar()) return false;
    const auto editRevision = session.revision();
    const auto originalView = projectView();
    const auto originalMasterAnchor = masterBefore;
    const auto originalMasterMove = appPreferences.allowMasterLaneMove;
    const juce::ScopeGuard removeLanes {[&] {
        masterBefore = originalMasterAnchor;
        appPreferences.allowMasterLaneMove = originalMasterMove;
        restoreAnalysisLanes(originalView);
        resized();
        updateAnalysisLanes(false);
    }};
    setSize(1440, 1140);
    toggleAnalysis(id, false);
    toggleAnalysis(juce::Uuid::null(), false);
    auto& track = *analysisLanes.at(id);
    auto& master = *analysisLanes.at(juce::Uuid::null());
    const auto firstAnalysisMode = track.header.findChildWithID("analysis-mode-0");
    constexpr int expectedGap = 1;
    if (!firstAnalysisMode || firstAnalysisMode->getX() - track.header.off.getRight() != expectedGap)
        return false;
    auto* previousAnalysisMode = firstAnalysisMode;
    for (int i = 1; i < AnalysisLane::modeCount; ++i)
    {
        auto* next = track.header.findChildWithID("analysis-mode-" + juce::String(i));
        if (!next || next->getWidth() != 20 || next->getHeight() != 20) return false;
        if (next->getY() > previousAnalysisMode->getY())
        {
            if (next->getX() != track.header.off.getX() || next->getY() - previousAnalysisMode->getBottom() != 1)
                return false;
        }
        else if (next->getX() - previousAnalysisMode->getRight() != expectedGap) return false;
        previousAnalysisMode = next;
    }
    const auto dragGrip = [](AnalysisLaneHeader& header, int delta) {
        auto& grip = header.grip;
        const auto start = grip.localPointToGlobal(grip.getLocalBounds().getCentre());
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](int dy, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                grip.getLocalPoint(nullptr, start.translated(0, dy)).toFloat(), juce::ModifierKeys::leftButtonModifier,
                0, 0, 0, 0, 0, &grip, &grip, now, grip.getLocalPoint(nullptr, start).toFloat(), now, 1, dragged);
        };
        grip.mouseDown(event(0, false));
        grip.mouseDrag(event(delta, true));
        grip.mouseUp(event(delta, true));
    };
    const auto equalInsets = [](const AnalysisLaneHeader& header) {
        return header.hide.getY() == header.getWidth() - header.hide.getRight();
    };
    const auto checkScrollbar = [&] {
        if (viewport.getHorizontalScrollBar().isVisible()) return false;
        const auto span = timeline.getWidth() - viewport.getViewWidth();
        if (span <= 0) return !timelineScrollbar.isVisible();
        const auto bottom = masterIsInline() ? viewport.getBottom() : master.plot.getBottom();
        if (!timelineScrollbar.isVisible() || timelineScrollbar.getY() != bottom ||
            timelineScrollbar.getX() != viewport.getX() || timelineScrollbar.getRight() != viewport.getRight() ||
            timelineScrollbar.getCurrentRangeSize() != viewport.getViewWidth() ||
            timelineScrollbar.getMaximumRangeLimit() != timeline.getWidth()) return false;
        const auto originalViewPosition = viewport.getViewPosition();
        const auto gutter = createComponentSnapshot({0, timelineScrollbar.getBounds().getCentreY(), 14, 1});
        if (gutter.getPixelAt(5, 0) != juce::Colour(0xff303236) ||
            gutter.getPixelAt(10, 0) != (mixerView.isVisible() ? mixerBackgroundColour() : panel)) return false;
        timelineScrollbar.setCurrentRangeStart(span, juce::sendNotificationSync);
        const bool moved = viewport.getViewPositionX() == span && bar.offset == span;
        viewport.setViewPosition(0, originalViewPosition.y);
        const bool returned = timelineScrollbar.getCurrentRangeStart() == 0.0 && bar.offset == 0;
        viewport.setViewPosition(originalViewPosition);
        return moved && returned;
    };
    const auto dividerReachable = [&] {
        if (!checkScrollbar())
        {
            std::fputs("Arrangement scrollbar did not follow the full track area.\n", stderr);
            return false;
        }
        const auto centre = getLocalArea(&master.header, master.header.getLocalBounds()).getCentreY();
        for (int x = trackSidebarDivider.getX(); x < trackSidebarDivider.getRight(); ++x)
            if (getComponentAt(x, centre) != &trackSidebarDivider)
            {
                std::fprintf(stderr, "Master analysis blocked sidebar resizing at %d,%d.\n", x, centre);
                return false;
            }
        return true;
    };
    if (!dividerReachable()) return false;
    dragGrip(track.header, 48);
    dragGrip(master.header, masterIsInline() ? 16 : -16);
    const auto saved = decodeProjectView(encodeProjectView(projectView()));
    if (session.revision() != editRevision || saved.trackAnalysis != std::vector{ id.toString() } || !saved.showMasterAnalysis ||
        track.plot.getY() != timeline.analysisBounds(0).getY() || track.plot.getWidth() != viewport.getViewWidth() ||
        master.plot.getY() != masterOutput.getBottom() || master.plot.getX() != masterOutput.getX() ||
        track.plot.getHeight() != 196 || master.plot.getHeight() != 164 ||
        saved.analysisPanels.trackHeights != std::vector{std::pair{id.toString(), 196}} ||
        saved.analysisPanels.masterHeight != 164 || !equalInsets(track.header) || !equalInsets(master.header))
    {
        std::fputs("Analysis lanes did not follow their channels or restore their saved visibility.\n", stderr);
        return false;
    }
    appPreferences.allowMasterLaneMove = true;
    masterBefore = id;
    resized();
    if (!dividerReachable() || master.plot.getParentComponent() != &timeline || master.plot.getY() != masterOutput.getBottom() ||
        master.plot.getBottom() != timeline.trackTop(0))
    {
        std::fputs("The analysis lane did not move with Master.\n", stderr);
        return false;
    }
    masterBefore = originalMasterAnchor;
    appPreferences.allowMasterLaneMove = originalMasterMove;
    resized();
    if (!dividerReachable()) return false;
    using Mode = MasterVisualizer::Mode;
    const auto toggle = [&](AnalysisRow& row, Mode mode) {
        auto* button = dynamic_cast<juce::Button*>(row.header.findChildWithID("analysis-mode-" + juce::String(static_cast<int>(mode))));
        if (!button || !button->onClick) return false;
        button->onClick();
        return button->getToggleState();
    };
    const auto defaultWidth = track.plot.panelBounds(Mode::spectrum).getWidth();
    if (defaultWidth <= 0 || defaultWidth > track.plot.getWidth() / 4 ||
        !toggle(track, Mode::levels) || !toggle(track, Mode::spectrogram) ||
        std::abs(track.plot.panelBounds(Mode::spectrogram).getWidth() - defaultWidth) > 1 ||
        !toggle(track, Mode::loudness) ||
        track.plot.panelBounds(Mode::loudness).getRight() != track.plot.getWidth() - AnalysisLane::gap ||
        !toggle(track, Mode::correlation) || track.plot.panelBounds(Mode::spectrum).getWidth() >= defaultWidth ||
        !decodeProjectView(encodeProjectView(projectView())).analysisPanels.tracks.size())
    {
        std::fputs("Analyzer panel toggles, sizing or saved state failed.\n", stderr);
        return false;
    }
    if (!toggle(master, Mode::scope) || !toggle(master, Mode::loudness)) return false;
    const auto aligned = [](const AnalysisLane& lane, std::initializer_list<Mode> modes) {
        int right = 1; // Sidebar divider.
        for (const auto mode : modes)
        {
            const auto box = lane.panelBounds(mode);
            if (!correctFrameGap(right, box.getX()) || box.getY() != 13 || lane.getHeight() - box.getBottom() != 13)
                return false;
            right = box.getRight();
        }
        return true;
    };
    if (!aligned(track.plot, {Mode::levels, Mode::spectrum, Mode::spectrogram, Mode::correlation, Mode::loudness}) ||
        !aligned(master.plot, {Mode::spectrum, Mode::scope, Mode::loudness})) return false;
    dragGrip(track.header, -500);
    const auto minPlot = track.plot.panelBounds(Mode::levels);
    if (track.header.getHeight() != AnalysisPanelLayout::minimumHeight ||
        minPlot.getHeight() != AnalysisPanelLayout::minimumHeight - 2 - 2 * AnalysisLane::gap)
        return false;
    const auto checkPanel = [&](Mode mode) {
        auto* plot = track.plot.panel(mode);
        if (!plot) return false;
        const auto frame = plot->createComponentSnapshot(plot->getLocalBounds());
        // The outer decoration ends at x/y=2. The first 12 clear pixels
        // following the frame contain only its background.
        for (int y = 13; y < frame.getHeight() - 13; ++y)
            for (int x = 5; x < 13; ++x)
                if (frame.getPixelAt(x, y) != frame.getPixelAt(4, y) ||
                    frame.getPixelAt(frame.getWidth() - 1 - x, y) != frame.getPixelAt(4, y)) return false;
        return true;
    };
    if (!checkPanel(Mode::correlation) || !checkPanel(Mode::spectrum)) return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {}); path.isNotEmpty())
    {
        auto output = juce::File(path).getSiblingFile("analysis-inner-" + juce::String(viewport.getX()) + ".png").createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(track.plot.createComponentSnapshot(track.plot.getLocalBounds()), *output))
            return false;
    }
    dragGrip(track.header, 500);
    if (track.header.getHeight() != AnalysisPanelLayout::maximumHeight ||
        track.plot.panelBounds(Mode::levels).getHeight() != AnalysisPanelLayout::maximumHeight - 2 - 2 * AnalysisLane::gap)
        return false;
    track.header.grip.doubleClicked();
    if (track.plot.getHeight() != AnalysisPanelLayout::defaultHeight) return false;
    dragGrip(track.header, 48);
    constexpr std::array newModes {Mode::compare, Mode::stereoMap, Mode::transients, Mode::harmony, Mode::sectionLoudness};
    auto newModeMask = 0;
    for (const auto mode : newModes) newModeMask |= MasterVisualizer::bit(mode);
    const auto originalMask = analysisMask(id);
    const auto existingReference = analyzerReference(id);
    const juce::ScopeGuard restorePanels {[&] {
        analysisPanelMasks[id] = originalMask;
        track.plot.setPanels(originalMask);
        track.header.update(originalMask, trackHeaders.front()->childLaneTint());
        if (existingReference) analyzerReferences.insert_or_assign(id, *existingReference);
        else analyzerReferences.erase(id);
    }};
    analysisPanelMasks[id] = 0;
    track.plot.setPanels(0);
    analyzerReferences.insert_or_assign(id, juce::Uuid::null());
    for (const auto mode : newModes)
        if (!toggle(track, mode)) return false;
    track.header.off.onClick();
    const auto pausedLayout = decodeProjectView(encodeProjectView(projectView())).analysisPanels;
    if (!track.header.off.getToggleState() || track.plot.hasPanels() || analysisMask(id) != newModeMask ||
        pausedLayout.pausedTracks != std::vector{id.toString()}) return false;
    track.header.off.onClick();
    if (track.header.off.getToggleState() || !track.plot.hasPanels()) return false;
    const auto newLayout = decodeProjectView(encodeProjectView(projectView())).analysisPanels;
    if (std::find(newLayout.tracks.begin(), newLayout.tracks.end(), std::pair{id.toString(), newModeMask}) ==
            newLayout.tracks.end() ||
        newLayout.references != std::vector{std::pair{id.toString(), juce::Uuid::null().toString()}})
        return false;
    if (const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_PHASE_SCOPE_SCREENSHOTS", {});
        juce::File::isAbsolutePath(directory))
    {
        auto* scope = master.plot.panel(Mode::scope);
        if (!scope || !scope->phaseScope() || !scope->chooseReference || scope->getWidth() < 140) return false;
        const auto menuPoint = juce::Point<float>{20, 30};
        const auto menuTime = juce::Time::getCurrentTime();
        const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), menuPoint,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, scope, scope, menuTime, menuPoint, menuTime, 1, false);
        bool requested = false;
        auto originalChoice = scope->chooseReference;
        auto originalOwner = scope->selectOwner;
        scope->selectOwner = {};
        scope->chooseReference = [&](juce::Component& owner) { requested = &owner == scope; };
        scope->mouseDown(click);
        scope->chooseReference = std::move(originalChoice);
        scope->selectOwner = std::move(originalOwner);
        if (!requested) return false;
        auto a = std::make_unique<MasterSpectrum::Snapshot>();
        auto b = std::make_unique<MasterSpectrum::Snapshot>();
        a->rate = b->rate = 48000;
        a->endSample = b->endSample = 4096;
        for (auto i = 0; i < 760; ++i)
            for (auto ch : {0, 1})
            {
                const auto value = static_cast<float>(.9 * std::cos(i * .055) * std::exp(-i / 265.));
                a->channels[ch][2450 + i] = value;
                b->channels[ch][2514 + i] = -value;
            }
        scope->phaseScope()->update(*a, b.get(), "Drum bus", {120, {}, {}});
        if (scope->phaseScope()->sampleOffset() != 64 || !scope->phaseScope()->inverted()) return false;
        const juce::File dir(directory);
        if (dir.createDirectory().failed()) return false;
        auto output = dir.getChildFile("phase-comparison.png").createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(scope->createComponentSnapshot(scope->getLocalBounds()), *output))
            return false;
        scope->phaseScope()->update(*a, nullptr, {}, {120, {}, {}});
        if (scope->phaseScope()->comparing() || scope->phaseScope()->sampleOffset()) return false;
    }
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_OVERVIEW_SCREENSHOT", {});
    // Keep the pixel and selection checks in the normal gate without writing review artifacts.
    if (path.isNotEmpty() && !juce::File::isAbsolutePath(path)) return false;
    viewport.setViewPosition(0, 0);
    map.setProject(song);
    map.setView(8, 32, 18);
    track.header.selectOwner();
    const auto addAutomation = !timeline.showsAutomation(0, AutomationParameter::gain);
    const auto undoPreview = juce::ScopeGuard {[&] {
        if (addAutomation && session.undo()) midiEdited();
    }};
    if (addAutomation)
    {
        if (!session.addAutomationLane(0, AutomationParameter::gain, timeline.automationVisibility(0)))
            return false;
        midiEdited();
    }
    viewport.setViewPosition(0, 0);
    const auto automation = timeline.automationBounds(0, AutomationParameter::gain);
    const auto analysis = timeline.analysisBounds(0);
    if (automation.isEmpty() || automation.getBottom() != analysis.getY() ||
        timeline.trackFamilyBounds(0).getBottom() != analysis.getBottom())
        return false;
    map.setProject(song);
    map.setView(8, 32, 18);
    feedVisualizerExample(3, true);
    Meters preview;
    preview.tracks.resize(static_cast<size_t>(timeline.trackCount()), {{0.78f, 0.0f}, false});
    preview.master = {{0.92f, 0.68f}, true};
    mixerView.updateMeters(preview);
    for (auto& levels : preview.tracks) levels.peaks[0] *= 0.42f;
    for (auto& peak : preview.master.peaks) peak *= 0.47f;
    mixerView.updateMeters(preview);
    const auto imageFile = path.isEmpty() ? juce::File{} : juce::File(path);
    const auto analyzerFixture = AnalyzerRender::testFixture();
    if (!analyzerFixture) return false;
    auto beats = std::make_shared<std::vector<double>>();
    for (double time = 0; time < 8; time += 0.5) beats->push_back(time);
    for (const auto mode : newModes)
        track.plot.panel(mode)->setRendered(analyzerFixture, {0, 8}, 2.4, false, {}, beats);
    MasterSpectrum::Snapshot sample {};
    sample.rate = 48000;
    for (size_t i = 0; i < MasterSpectrum::frames; ++i)
    {
        const auto t = i / sample.rate;
        sample.channels[0][i] = 0.42f * std::sin(2 * std::numbers::pi * 110 * t) + 0.21f * std::sin(2 * std::numbers::pi * 960 * t);
        sample.channels[1][i] = 0.25f * std::sin(2 * std::numbers::pi * 110 * t) + 0.32f * std::sin(2 * std::numbers::pi * 4300 * t);
    }
    MasterSpectrum::Detail detail;
    const auto trace = MasterSpectrum::analyse(sample, &detail);
    for (auto& v : sample.channels[0]) v *= 0.58f;
    track.plot.panel(Mode::compare)->setComparison(MasterSpectrum::analyse(sample), "Master", "Audio 1");
    track.plot.update(sample, true, &trace, &detail);
    {
        auto sections = std::make_shared<AnalyzerRender>(*analyzerFixture);
        if (sections->sections.empty()) return false;
        auto& first = sections->sections.front();
        first.marker.name = "Evening Reprise with Strings and Room Percussion";
        first.loudness.integrated = -21.4;
        first.loudness.range = 4.2;
        first.loudness.truePeak = -1.7;
        MasterVisualizer sectionPanel(Mode::sectionLoudness), spectrumPanel(Mode::spectrum);
        sectionPanel.setRendered(sections, {0, 8}, 2.4, false, {});
        const auto visualizerImages = juce::SystemStats::getEnvironmentVariable("UDAW_VISUALIZER_SCREENSHOTS", {});
        const auto evidenceFolder = juce::File::isAbsolutePath(visualizerImages) ? juce::File(visualizerImages)
            : imageFile == juce::File{} ? juce::File{} : imageFile.getParentDirectory();
        const auto save = [&](const juce::String& stem, const juce::Image& image) {
            if (evidenceFolder == juce::File{}) return true;
            if (evidenceFolder.createDirectory().failed()) return false;
            auto output = evidenceFolder.getChildFile(stem + ".png").createOutputStream();
            return output && output->setPosition(0) && output->truncate().wasOk() &&
                   juce::PNGImageFormat().writeImageToStream(image, *output);
        };
        const auto differs = [](const juce::Image& original, const juce::Image& revised) {
            if (original.getBounds() != revised.getBounds()) return false;
            for (int y = 0; y < original.getHeight(); ++y)
                for (int x = 0; x < original.getWidth(); ++x)
                    if (original.getPixelAt(x, y) != revised.getPixelAt(x, y)) return true;
            return false;
        };
        const auto changedOutput = [&](const juce::Image& original, float scale, auto change) {
            auto revised = std::make_shared<AnalyzerRender>(*sections);
            change(revised->sections.front());
            sectionPanel.setRendered(revised, {0, 8}, 2.4, false, {});
            return differs(original, sectionPanel.createComponentSnapshot(sectionPanel.getLocalBounds(), true, scale));
        };
        // Fixed renderer bounds match the minimum and expanded lane heights, with
        // the same 12 px inset and 1 px stroke removed on each side.
        for (const auto [height, size] : {std::pair{AnalysisPanelLayout::minimumHeight, "minimum"},
                                          std::pair{AnalysisPanelLayout::maximumHeight, "expanded"}})
        {
            const auto plotHeight = height - 2 * (AnalysisLane::gap + 1);
            sectionPanel.setSize(360, plotHeight);
            spectrumPanel.setSize(360, plotHeight);
            for (const auto [scale, dpi] : {std::pair{1.f, "100"}, std::pair{1.5f, "150"}})
            {
                sectionPanel.setRendered(sections, {0, 8}, 2.4, false, {});
                const auto image = sectionPanel.createComponentSnapshot(sectionPanel.getLocalBounds(), true, scale);
                if (image.getWidth() != juce::roundToInt(360 * scale) ||
                    image.getHeight() != juce::roundToInt(plotHeight * scale) ||
                    !changedOutput(image, scale, [](auto& item) { item.marker.name = "Bridge"; }) ||
                    !changedOutput(image, scale, [](auto& item) { item.loudness.integrated = -15.8; }) ||
                    !changedOutput(image, scale, [](auto& item) { item.loudness.range = 8.3; }) ||
                    !changedOutput(image, scale, [](auto& item) { item.loudness.truePeak = -6.9; }))
                {
                    std::fprintf(stderr, "Section loudness: incomplete rendered readout at %d px and %s percent.\n", height, dpi);
                    return false;
                }
                const auto suffix = juce::String("-") + size + "-" + dpi;
                if (!save("section-loudness" + suffix, image) ||
                    !save("spectrum-axes" + suffix, spectrumPanel.createComponentSnapshot(spectrumPanel.getLocalBounds(), true, scale)))
                    return false;
            }
        }
    }
    const auto captureSidebar = [&](const char* prefix) {
        if (path.isEmpty()) return true;
        const auto file = imageFile.getSiblingFile(juce::String(prefix) + "-" + juce::String(viewport.getX()) + ".png");
        auto output = file.createOutputStream();
        const auto bounds = getLocalBounds().withWidth(viewport.getX() + 1).withTop(bar.getY()).withBottom(std::max(mixerView.getBottom(), map.getBottom() + 12));
        return output && output->setPosition(0) && output->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *output);
    };
    auto& automationHeader = *automationHeaders.at({id, AutomationParameter::gain});
    const auto sidebarSample = [&] { return createComponentSnapshot({0, 0, viewport.getX() + 24, getHeight()}); };
    selectTrack(0);
    const auto idleMaster = sidebarSample();
    selectMixerChannel(-1);
    auto idleTrack = sidebarSample();
    const auto checkSelection = [&](juce::Component& active) {
        const auto sample = sidebarSample();
        const auto top = [&](const juce::Component& c) { return getLocalPoint(&c, juce::Point<int>{}).y; };
        const bool single = &active == &automationHeader;
        const bool isMaster = &active == &masterHeader || &active == &master.header;
        const auto marker = isMaster ? masterHeader.childLaneTint() : trackHeaders.front()->childLaneTint();
        const auto first = single ? top(active) : isMaster ? top(masterHeader) : top(*trackHeaders.front());
        const auto last = single ? top(active) + active.getHeight() :
            isMaster ? top(master.header) + master.header.getHeight() : top(track.header) + track.header.getHeight();
        // Include both sides of every internal seam, excluding only the outer corners.
        for (int y = first + 5; y < last - 5; ++y)
            for (int x = 0; x < 6; ++x)
                if (sample.getPixelAt(x, y) != marker)
                {
                    std::fprintf(stderr, "Selection gap at x=%d, y=%d.\n", x, y);
                    return false;
                }
        for (int y : {mixerBadge.getBounds().getCentreY(), map.getBounds().getCentreY()})
        {
            for (int x = 0; x < 6; ++x)
                if (sample.getPixelAt(x, y) != juce::Colour(0xff303236)) return false;
            if (sample.getPixelAt(6, y) == sample.getPixelAt(7, y)) return false;
        }
        if (dynamic_cast<TrackHeader*>(&active))
        {
            const auto middle = top(active) + active.getHeight() / 2;
            const auto expectedFill = panel.overlaidWith(sidebar::selectionOverlay());
            if (sample.getPixelAt(10, middle) != expectedFill) return false;
            for (auto* child : active.getChildren())
            {
                if (!child->isVisible() || !(dynamic_cast<TrackBadgeButton*>(child) || dynamic_cast<TrackIcon*>(child))) continue;
                const auto corner = getLocalPoint(child, juce::Point<int>{});
                if (sample.getPixelAt(corner.x, corner.y) != sample.getPixelAt(9, corner.y)) return false;
            }
        }
        for (auto* target : std::array<juce::Component*, 5>{trackHeaders.front().get(),
                automationHeaders.at({id, AutomationParameter::gain}).get(), &track.header, &masterHeader, &master.header})
        {
            const int y = getLocalPoint(target, juce::Point<int>{}).y;
            if (y < 0 || y + target->getHeight() > sample.getHeight()) return false;
            const int middle = y + target->getHeight() / 2;
            const bool expected = middle >= first && middle < last;
            // Compare the two frame strokes to the unselected group on both sides of the divider.
            if (y > first && y < last)
            {
                const auto& idle = isMaster ? idleMaster : idleTrack;
                for (int x : {11, viewport.getX() + 8})
                    for (int edge : {y - 1, y})
                        if (sample.getPixelAt(x, edge) != idle.getPixelAt(x, edge))
                        {
                            std::fprintf(stderr, "Extra selection line at x=%d, y=%d.\n", x, edge);
                            return false;
                        }
            }
            // x=6 is the frame. The pixels just inside must remain plain fill.
            for (int x = 7; x < 9; ++x)
                if (sample.getPixelAt(x, middle) != sample.getPixelAt(9, middle)) return false;
            for (int x = 0; x < 6; ++x)
                if (sample.getPixelAt(x, middle) != (expected ? marker : juce::Colour(0xff303236)) ||
                    (y == first && sample.getPixelAt(x, y) == marker) ||
                    (y + target->getHeight() == last && sample.getPixelAt(x, last - 1) == marker))
                {
                    std::fprintf(stderr, "Selection leaked at lane y=%d, x=%d, expected selection=%d.\n",
                                 y, x, expected);
                    return false;
                }
        }
        return true;
    };
    automationHeader.selectOwner();
    if (!checkSelection(automationHeader)) return false;
    master.header.selectOwner();
    if (!checkSelection(master.header) || !captureSidebar("analysis-master")) return false;
    selectMixerChannel(-1);
    if (!checkSelection(masterHeader) || !captureSidebar("selected-master")) return false;
    selectTrack(0);
    if (!checkSelection(*trackHeaders.front()) || !captureSidebar("selected-track")) return false;
    {
        const auto originalScheme = appPreferences.colourScheme;
        const juce::ScopeGuard restoreScheme {[&] { useColourScheme(originalScheme); }};
        const auto sampleTrack = [&] {
            const auto middle = getLocalPoint(trackHeaders.front().get(), juce::Point<int>{}).y +
                                trackHeaders.front()->getHeight() / 2;
            return createComponentSnapshot({0, middle, 16, 1}).getPixelAt(12, 0);
        };
        using Scheme = AppPreferences::ColourScheme;
        useColourScheme(Scheme::oceanBlue);
        if (!checkAnalysisButtonAppearance("ocean-blue")) return false;
#if JUCE_WINDOWS
        const bool captureUpdates = juce::SystemStats::getEnvironmentVariable("UDAW_SOFTWARE_UPDATES_SCREENSHOT", {}).isNotEmpty();
        if (captureUpdates && !testSoftwareUpdatesLayout("ocean")) return false;
#endif
        for (auto scheme : {Scheme::windowsLight, Scheme::studioSand, Scheme::slateMist})
        {
            useColourScheme(scheme);
            if (scheme == Scheme::windowsLight && !checkAnalysisButtonAppearance("windows-light")) return false;
#if JUCE_WINDOWS
            if (captureUpdates && scheme == Scheme::windowsLight)
            {
                setUiLanguage("de");
                const juce::ScopeGuard restoreLanguage {[] { setUiLanguage("en"); }};
                if (!testSoftwareUpdatesLayout("light-de")) return false;
            }
#endif
            selectMixerChannel(-1);
            idleTrack = sidebarSample();
            if (idleTrack.getPixelAt(10, getLocalPoint(&masterHeader, juce::Point<int>{}).y + 10) !=
                panel.overlaidWith(sidebar::selectionOverlay())) return false;
            if (scheme == Scheme::windowsLight && !captureSidebar("selected-master-light")) return false;
            const auto idle = sampleTrack();
            selectTrack(0);
            const auto selected = sampleTrack();
            if (selected.getPerceivedBrightness() + 0.10f >= idle.getPerceivedBrightness() ||
                !checkSelection(*trackHeaders.front()) ||
                !captureSidebar(scheme == Scheme::windowsLight ? "windows-light" :
                               scheme == Scheme::studioSand ? "studio-sand" : "slate-mist"))
                return false;
        }
    }
    // The last comparison used Slate Mist. Refresh the reference after restoring the theme.
    selectMixerChannel(-1);
    idleTrack = sidebarSample();
    track.header.selectOwner();
    const auto alignedChild = [&] {
        const auto parent = trackHeaders.front()->trackIconBounds();
        const auto badge = trackLaneBadgeBounds(laneBadgeCentre, appPreferences.smallTrackIcons);
        const int parentX = trackHeaders.front()->getX() + parent.getCentreX();
        const auto automationImage = automationHeader.createComponentSnapshot(automationHeader.getLocalBounds());
        // Sample off the centre connector, excluding the top frame at y = 0.
        const auto analysisAligned = [](AnalysisLaneHeader& header, const TrackHeader& owner) {
            const int centre = owner.trackIconBounds().getCentreX();
            const auto image = header.createComponentSnapshot(header.getLocalBounds());
            const int x = centre - 4;
            const auto fill = image.getPixelAt(x, 1);
            for (int y = 1; y <= 12; ++y)
                if (image.getPixelAt(x, y) != fill) return false;
            return image.getPixelAt(x, 13) != fill && image.getPixelAt(x, 36) != fill &&
                   image.getPixelAt(x, 37) == fill && image.getPixelAt(centre - 12, 25) != fill &&
                   image.getPixelAt(centre + 11, 25) != fill;
        };
        return analysisAligned(track.header, *trackHeaders.front()) && analysisAligned(master.header, masterHeader) &&
               automationHeader.hasAlignedControls(trackHeaders.front()->automationControlStart()) &&
               parentX == automationHeader.getX() + badge.getCentreX() &&
               automationImage.getPixelAt(badge.getX(), badge.getCentreY()) !=
                   automationImage.getPixelAt(badge.getX() - 1, badge.getCentreY());
    };
    if (!checkSelection(track.header) || !alignedChild() || !captureSidebar("sidebar-large")) return false;
    runCommand(viewSmallTrackIcons);
    const juce::ScopeGuard restoreIcons{[&] { runCommand(viewSmallTrackIcons); }};
    selectMixerChannel(-1);
    idleTrack = sidebarSample();
    track.header.selectOwner();
    if (!checkMixerSidebar() || !checkSelection(track.header) || !alignedChild() || !captureSidebar("sidebar-small")) return false;
    // Count empty pixels between the actual painted frames, excluding the divider strokes.
    const auto* stripView = dynamic_cast<juce::Viewport*>(mixerView.getChildComponent(0));
    if (!stripView || stripView->getX() - 1 != 12 || stripView->getY() - 1 != 12 ||
        mixerView.getHeight() - stripView->getBottom() != 12 ||
        map.getX() != 19 || getWidth() - map.getRight() != 12 ||
        (appPreferences.transportAtBottom && (map.getY() - mixerView.getBottom() - 1 != 12 ||
            transportEdge - map.getBottom() != 12))) return false;
    const auto expectedBadge = juce::Rectangle<int>{13, 13, 24, 24};
    if (trackHeaders.front()->trackIconBounds() != expectedBadge || masterHeader.trackIconBounds() != expectedBadge ||
        mixerBadge.getBounds().translated(0, -mixerView.getY()) != juce::Rectangle<int>(19, 13, 24, 24) ||
        mixerTitle.getX() - mixerBadge.getRight() != 12 ||
        !automationHeaders.at({id, AutomationParameter::gain})->hasAlignedControls(trackHeaders.front()->automationControlStart()))
        return false;
    if (path.isEmpty()) return true;
    auto stream = imageFile.createOutputStream();
    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
        juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *stream);
}

void Editor::feedVisualizerExample(int mode, bool feedAnalysis)
{
    MasterSpectrum::Snapshot signal {};
    signal.rate = 48000;
    signal.momentaryLufs = -17.3;
    signal.shortTermLufs = -18.6;
    signal.truePeakDb = -4.3;
    auto leftPhase = 0.0f, rightPhase = 0.0f, overtonePhase = 0.0f, sparklePhase = 0.0f;
    constexpr auto tau = juce::MathConstants<float>::twoPi;
    const auto analog = mode == static_cast<int>(MasterVisualizer::Mode::vu);
    for (int tick = 0; tick < 128; ++tick)
    {
        const auto time = tick - 16;
        const auto envelope = 0.18f + 0.58f * std::pow(0.5f + 0.5f * std::sin(time * 0.173f + 1.0f), 2.0f);
        const auto leftStep = tau * (103.0f + 150.0f * std::sin(time * 0.024f)) / 48000.0f;
        const auto rightStep = leftStep * 1.51f;
        const auto overtoneStep = tau * (1850.0f + 780.0f * std::sin(time * 0.067f)) / 48000.0f;
        const auto sparkleStep = tau * (6650.0f + 1480.0f * std::cos(time * 0.043f)) / 48000.0f;
        signal.intervalPeaks = {};
        for (size_t i = 0; i < MasterSpectrum::frames; ++i)
        {
            const auto low = 0.46f * std::sin(leftPhase) + 0.12f * std::sin(leftPhase * 3.0f);
            const auto mid = 0.11f * std::sin(overtonePhase) + 0.08f * std::sin(overtonePhase * 0.37f);
            const auto high = 0.055f * std::sin(sparklePhase) + 0.028f * std::sin(sparklePhase * 1.42f);
            const auto left = (analog ? 0.42f : 1.0f) * envelope * (low + mid + high + 0.13f * std::sin(rightPhase));
            const auto right = (analog ? 0.26f : 1.0f) * envelope *
                (0.71f * low + 0.47f * mid - 0.78f * high - 0.22f * std::sin(rightPhase));
            signal.channels[0][i] = left;
            signal.channels[1][i] = right;
            signal.intervalPeaks[0] = std::max(signal.intervalPeaks[0], std::abs(left));
            signal.intervalPeaks[1] = std::max(signal.intervalPeaks[1], std::abs(right));
            leftPhase += leftStep;
            rightPhase += rightStep;
            overtonePhase += overtoneStep;
            sparklePhase += sparkleStep;
        }
        MasterSpectrum::Detail spatial;
        const auto spectrum = masterVisualizer.wantsSpectrum()
            ? std::optional{MasterSpectrum::analyse(signal, &spatial)} : std::nullopt;
        masterVisualizer.update(signal, spectrum ? &*spectrum : nullptr, &spatial);
        if (feedAnalysis)
            for (auto& entry : analysisLanes)
                entry.second->plot.update(signal, true);
    }
}

bool Editor::captureVisualizerExample(const juce::File& folder, int mode, bool animate)
{
    if (animate) feedVisualizerExample(mode);
    const auto name = juce::String(mode + 1).paddedLeft('0', 2) + " " +
        MasterVisualizer::modes[static_cast<size_t>(mode)] + ".png";
    auto file = folder.getChildFile(name).createOutputStream();
    if (!file || !file->setPosition(0) || file->truncate().failed()) return false;
    const auto capture = juce::Rectangle<int>(0, mixerView.getY(), mixerView.getRight(), mixerView.getHeight());
    return juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(capture), *file);
}

bool Editor::testMasterEqualizerVisibility() const { return mixerView.isVisible() && mixerView.isMasterEqualizerOpen(); }
}
