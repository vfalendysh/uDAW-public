#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"
#include "../../ClipOverridesView.h"
#include "../../ClipTimingView.h"
#include "../../LinkedTracksView.h"
#include "../../RecordingEditDialog.h"
#include "../../RemoveSilenceView.h"
#include "../../SelectionEffectsView.h"
#include "../../WarpMarkersView.h"
#include "../../WaveformEditorView.h"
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
bool Editor::testWaveformEditorWindow()
{
   #if JUCE_WINDOWS
    const auto failed = [](const char* check) { std::fprintf(stderr, "Waveform Editor window: %s\n", check); return false; };
    const auto revision = session.revision();
    const auto original = session.snapshot().front();
    timeline.select(0, original.track);
    runCommand(editWaveformEditor);
    auto* dialog = waveformEditorWindow.getComponent();
    auto* view = dialog ? dynamic_cast<WaveformEditorView*>(dialog->getContentComponent()) : nullptr;
    if (!dialog) return failed("the dialog was not created");
    if (!view) return failed("the window has the wrong view");
    if (!dialog->isCurrentlyModal()) return failed("the dialog did not enter modal state");
    if (!view->isShowing()) return failed("the modal view is hidden");
    if (dialog->getName() != tr("Waveform Editor")) return failed("unexpected dialog title");
    const auto control = [view](const char* id) -> juce::Component* {
        const auto find = [](auto&& self, juce::Component& item, const char* wanted) -> juce::Component* {
            if (item.getComponentID() == wanted) return &item;
            for (auto* child : item.getChildren())
                if (auto* match = self(self, *child, wanted)) return match;
            return nullptr;
        };
        return find(find, *view, id);
    };
    auto* stage = dynamic_cast<WaveformGlyph*>(control("wave-editor-stage"));
    auto* apply = dynamic_cast<juce::TextButton*>(control("wave-editor-apply"));
    auto* cancel = dynamic_cast<juce::TextButton*>(control("wave-editor-cancel"));
    if (!stage || !apply || !cancel || stage->getTooltip().isEmpty() || apply->isEnabled() ||
        apply->getWidth() != settingsButtonWidth || cancel->getHeight() != settingsFooterHeight ||
        apply->getX() - cancel->getRight() != SettingsPanel::padding) return failed("footer layout or initial button state");
    for (const auto* id : {"wave-editor-play", "wave-editor-stop", "wave-editor-zoom-in", "wave-editor-zoom-out"})
    {
        auto* button = dynamic_cast<TransportButton*>(control(id));
        if (!button || button->getWidth() != trackBadgeSize || button->getHeight() != TransportLayout::buttonHeight)
            return failed("transport button style or size");
    }
    const auto* amount = dynamic_cast<ValueHintSlider*>(control("wave-editor-amount"));
    if (!amount || dynamic_cast<FaderLook*>(&amount->getLookAndFeel()) == nullptr ||
        amount->getTextBoxPosition() != juce::Slider::TextBoxRight)
        return failed("parameter slider style");
    const auto ctrl = juce::ModifierKeys::ctrlModifier;
    {
        auto originalPreview = std::exchange(view->preview, {});
        auto originalStop = std::exchange(view->stopPreview, {});
        auto originalPlaying = std::exchange(view->isPreviewPlaying, {});
        const juce::ScopeGuard restore{[&] {
            view->preview = std::move(originalPreview);
            view->stopPreview = std::move(originalStop);
            view->isPreviewPlaying = std::move(originalPlaying);
        }};
        int starts = 0, stops = 0;
        view->preview = [&](WaveDraft, juce::Range<int>, int64_t) { ++starts; };
        view->stopPreview = [&] { ++stops; };
        view->isPreviewPlaying = [] { return false; };
        auto* stop = control("wave-editor-stop");
        if (stop->isEnabled() || !view->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) ||
            !stop->isEnabled() || !view->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) ||
            starts != 1 || stops != 1 || stop->isEnabled())
            return failed("preview cancellation while audio is being prepared");
    }
    if (!view->keyPressed(juce::KeyPress('A', ctrl, 0)) || !stage->isEnabled()) return failed("select all did not enable the edit");
    stage->onClick();
    const auto viewSafe = juce::Component::SafePointer<WaveformEditorView>(view);
    if (!dispatchWindowMessagesUntil([&] { return viewSafe && viewSafe->undoDepth() == 1; })) return failed("the staged edit did not complete");
    if (!view->keyPressed(juce::KeyPress('Z', ctrl, 0)) || view->undoDepth() != 0 || apply->isEnabled() ||
        !view->keyPressed(juce::KeyPress('R', ctrl, 0)) || view->undoDepth() != 1 || !apply->isEnabled() ||
        session.revision() != revision || session.snapshot().front() != original) return failed("draft undo, redo, or cancel changed the project");
    apply->onClick();
    cancel->onClick();
    if ((viewSafe && viewSafe->isShowing()) ||
        session.revision() != revision || session.snapshot().front() != original) return failed("draft undo, redo, or cancel changed the project");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_WAVEFORM_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(folder))
    {
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto sample = waveAudio(2, 192000, 48000);
        sample->name = "Guitar phrase";
        for (int i = 0; i < sample->samples.getNumSamples(); ++i)
        {
            const auto time = i / 48000.0;
            const auto phrase = std::fmod(time + 0.12, 0.72);
            const auto level = (0.25 + 0.45 * std::abs(std::sin(time * 1.4))) * std::min(1.0, phrase * 170) * std::exp(-phrase * 5);
            const auto phase = juce::MathConstants<double>::twoPi * time * (time < 2 ? 152 : 182);
            sample->samples.setSample(0, i, static_cast<float>(level * (std::sin(phase) + 0.22 * std::sin(phase * 3))));
            sample->samples.setSample(1, i, static_cast<float>(level * (0.78 * std::sin(phase + 0.45) + 0.13 * std::sin(phase * 2))));
        }
        Session::buildPeaks(*sample);
        Clip demonstration {sample, 0, 0, 4};
        auto screenshotView = std::make_unique<WaveformEditorView>(demonstration, juce::Range<int>{72000, 109000}, 0);
        auto stream = output.getChildFile("waveform-editor.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
            !juce::PNGImageFormat().writeImageToStream(
                screenshotView->createComponentSnapshot(screenshotView->getLocalBounds()), *stream)) return false;
    }
   #endif
    return true;
}

bool Editor::testBatchSampleWindow()
{
    const auto fail = [](const char* check) { std::fprintf(stderr, "Batch sample window: %s\n", check); return false; };
    const auto initial = session.snapshot().front();
    auto second = initial;
    second.start = initial.end() + 0.15;
    second.in = 0.12;
    second.out = 0.46;
    second.name = "Rim hit";
    auto third = second;
    third.start += 0.52;
    third.in = 0.21;
    third.out = 0.88;
    third.name = "Accent hit";
    std::vector<int> pasted;
    if (session.pasteClips({second, third}, initial.track, second.start, pasted).isNotEmpty() ||
        pasted != std::vector<int>{1, 2})
        return fail("the demo clips could not be staged");

    timeline.selectMany({0, 2}, initial.track);
    if (!enabledCommand(editBatchSample)) return fail("the batch command was disabled");
    const auto project = session.arrangement();
    const auto sample = initial.source->backingFile;
    auto window = showBatchSample(sample, project, 0, timeline.selection());
    auto* view = window ? window->getContentComponent() : nullptr;
    if (!view || !window->isCurrentlyModal() || !view->isShowing())
        return fail("the preview dialog was not visible");
    const auto find = [](auto&& self, juce::Component& item, const char* id) -> juce::Component* {
        if (item.getComponentID() == id) return &item;
        for (auto* child : item.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    auto* scope = dynamic_cast<juce::ComboBox*>(find(find, *view, "batch-sample-scope"));
    auto* action = dynamic_cast<juce::ComboBox*>(find(find, *view, "batch-sample-action"));
    auto* status = dynamic_cast<juce::Label*>(find(find, *view, "batch-sample-status"));
    auto* cancel = dynamic_cast<juce::TextButton*>(find(find, *view, "batch-sample-cancel"));
    auto* apply = dynamic_cast<juce::TextButton*>(find(find, *view, "batch-sample-apply"));
    if (!scope || !action || !status || !cancel || !apply || scope->getSelectedId() != 1 || action->getSelectedId() != 1 ||
        status->getText() != trf("{0} matching clips", {"2"}) || !apply->isEnabled())
        return fail("unexpected default scope, action, or count");
    const auto applyBounds = apply->getScreenBounds();
    const auto cancelBounds = cancel->getScreenBounds();
    const auto contentBounds = view->getScreenBounds();
    if (applyBounds.getWidth() != settingsButtonWidth || cancelBounds.getWidth() != settingsButtonWidth ||
        applyBounds.getHeight() != settingsFooterHeight || cancelBounds.getHeight() != settingsFooterHeight ||
        applyBounds.getY() != cancelBounds.getY() ||
        applyBounds.getX() - cancelBounds.getRight() != SettingsPanel::padding ||
        contentBounds.getRight() - applyBounds.getRight() != SettingsPanel::padding ||
        contentBounds.getBottom() - applyBounds.getBottom() != SettingsPanel::padding)
        return fail("unexpected footer button bounds or dialog gutters");
    scope->setSelectedId(2, juce::sendNotificationSync);
    action->setSelectedId(2, juce::sendNotificationSync);
    if (status->getText() != trf("{0} matching clips", {"3"}) || !apply->isEnabled())
        return fail("same-source scope did not preview all three clips");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_SAMPLE_BATCH_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(folder))
    {
        const juce::File output(folder);
        if (output.createDirectory().failed()) return fail("could not create the screenshot folder");
        auto image = view->createComponentSnapshot(view->getLocalBounds());
        auto stream = output.getChildFile("sample-batch-preview.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
            !juce::PNGImageFormat().writeImageToStream(image, *stream))
            return fail("could not capture the rendered batch preview");
    }
    cancel->onClick();
    if ((window && window->isCurrentlyModal()) || session.revision() != project.revision || session.snapshot() != project.clips)
        return fail("cancel did not leave the arrangement untouched");
    window = showBatchSample(sample, project, 0, timeline.selection());
    view = window ? window->getContentComponent() : nullptr;
    apply = view ? dynamic_cast<juce::TextButton*>(find(find, *view, "batch-sample-apply")) : nullptr;
    if (!apply || !apply->isEnabled()) return fail("could not confirm the batch");
    apply->onClick();
    const auto layer = session.arrangement();
    if ((window && window->isCurrentlyModal()) || layer.tracks.size() != project.tracks.size() + 1 ||
        layer.clips.size() != project.clips.size() + 2 ||
        !std::equal(project.clips.begin(), project.clips.end(), layer.clips.begin()) ||
        layer.clips[3].start != project.clips[0].start || layer.clips[4].start != project.clips[2].start)
        return fail("the selected clips were not layered from Apply");
    runCommand(editUndo);
    if (session.snapshot() != project.clips || session.arrangement().tracks.size() != project.tracks.size() ||
        !session.undo() || session.snapshot() != std::vector<Clip>{initial})
        return fail("Apply did not create exactly one undo step or Cancel added a step");
    timeline.select(0, initial.track);
    midiEdited();
    return true;
}

bool Editor::testClipMute()
{
    // Exercise free clip edits first, then enable snapping for the grid-specific checks below.
    snapButton.setToggleState(false, juce::dontSendNotification);
    updateSnap();
    const juce::TemporaryFile audio(".wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = audio.getFile().createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                            .withNumChannels(2).withBitsPerSample(24));
        juce::AudioBuffer<float> samples(2, 48000);
        juce::FloatVectorOperations::fill(samples.getWritePointer(0), 0.25f, samples.getNumSamples());
        juce::FloatVectorOperations::fill(samples.getWritePointer(1), -0.5f, samples.getNumSamples());
        if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples()) || !writer->flush())
            return false;
    }
    importFile(audio.getFile());
    if (session.snapshot().size() != 1 || !session.meters().tracks.front().stereo ||
        !testWaveformEditorWindow() || !testBatchSampleWindow() || !testReverseReverbWindow() ||
        !testNewTrackClipDropWindow() || !testZeroCrossingSnapWindow() || !testSamplerRootWindow() ||
        !testSamplerKeyboardWindow() || !testSamplerPadWindow() || !testStemSeparationWindow() || !testNotePitchWindow() ||
        !testClipPitchEnvelopeWindow())
        return false;
    {
        const auto initial = session.snapshot().front();
        if (session.duplicate(0) != 1 || session.addTrack({}, true) != 1) return false;
        const auto instrument = session.arrangement().tracks[1].id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0.125, 0.125}, {1, 0.25}};
        pattern->controls = {{1.5, 0xb0, 1, 64}};
        const MidiClip midi {juce::Uuid{}, instrument, "Selection test", 0, 2, std::move(pattern)};
        if (!session.putMidiClip(midi)) return false;
        midiEdited();
        const auto time = juce::Time::getCurrentTime();
        constexpr auto left = juce::ModifierKeys::leftButtonModifier;
        constexpr auto ctrl = juce::ModifierKeys::ctrlModifier;
        constexpr auto shift = juce::ModifierKeys::shiftModifier;
        const auto draw = [&](juce::Point<int> begin, juce::Point<int> end, int modifiers) {
            const auto event = [&](juce::Point<int> point, bool dragged) {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
                    left | modifiers, 0, 0, 0, 0, 0, &timeline, &timeline, time, begin.toFloat(), time, 1, dragged);
            };
            timeline.mouseDown(event(begin, false));
            timeline.mouseDrag(event(end, true));
            timeline.mouseUp(event(end, true));
        };
        const auto audioY = timeline.trackTop(0) + timeline.trackHeight(0) / 2;
        const auto midiY = timeline.trackTop(1) + timeline.trackHeight(1) / 2;
        const auto hover = [&](juce::Point<int> point) {
            timeline.mouseMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(), {},
                0, 0, 0, 0, 0, &timeline, &timeline, time, point.toFloat(), time, 0, false));
            return timeline.getMouseCursor();
        };
        const auto leftEdge = juce::Point<int>{timeline.xAt(0), midiY};
        const auto end = session.arrangement().timing().timeAtQuarter(midi.end());
        const auto rightEdge = juce::Point<int>{timeline.xAt(end) - 1, midiY};
        if (hover({timeline.xAt(initial.start), audioY}) != juce::MouseCursor::LeftRightResizeCursor ||
            hover(leftEdge) != juce::MouseCursor::LeftRightResizeCursor ||
            hover(rightEdge) != juce::MouseCursor::LeftRightResizeCursor ||
            hover({timeline.xAt(end * 0.5), midiY}) != juce::MouseCursor::NormalCursor)
            return false;
        const auto snap = timeline.snapDivision;
        timeline.snapDivision.reset();
        draw(leftEdge, {timeline.xAt(end * 0.25), midiY}, 0);
        const auto trimmed = findMidiClip(midi.id);
        if (!trimmed || trimmed->beat <= 0 || std::abs(trimmed->end() - midi.end()) > 1.0e-8 ||
            trimmed->pattern->notes.size() != 1 ||
            std::abs(trimmed->beat + trimmed->pattern->notes.front().beat - 1) > 1.0e-8)
            return false;
        const auto trimmedStart = session.arrangement().timing().timeAtQuarter(trimmed->beat);
        draw({timeline.xAt(trimmedStart), midiY}, leftEdge, 0);
        const auto prefixed = findMidiClip(midi.id);
        if (!prefixed || prefixed->beat >= trimmed->beat || std::abs(prefixed->end() - midi.end()) > 1.0e-8 ||
            prefixed->pattern->notes.size() != 1 || prefixed->pattern->controls.size() != 1 ||
            std::abs(prefixed->beat + prefixed->pattern->notes.front().beat - 1) > 1.0e-8 ||
            std::abs(prefixed->beat + prefixed->pattern->controls.front().beat - 1.5) > 1.0e-8 ||
            !session.undo() || !session.undo() || session.arrangement().midiClips != std::vector{midi})
            return false;
        draw(rightEdge, {timeline.xAt(end * 1.25), midiY}, 0);
        const auto extended = findMidiClip(midi.id);
        if (!extended || extended->beat != midi.beat || extended->end() <= midi.end() ||
            extended->pattern != midi.pattern || !session.undo())
            return false;
        timeline.snapDivision = snap;
        timeline.select(-1, -1);
        draw({timeline.xAt(0), audioY - 8}, {timeline.xAt(0.8), midiY + 5}, shift);
        if (timeline.selection() != std::vector{0} || timeline.midiSelection() != std::vector{midi.id})
            return false;
        draw({timeline.xAt(1.1), audioY - 6}, {timeline.xAt(1.8), audioY + 6}, ctrl);
        if (timeline.selection() != std::vector{0, 1} || timeline.midiSelection() != std::vector{midi.id})
            return false;
        const auto start = timeline.xAt(0.65);
        draw({start, audioY + 10}, {start + timeline.xAt(2.25), audioY + 10}, 0);
        const auto moved = session.arrangement();
        const auto seconds = moved.clips.front().start - initial.start;
        if (seconds <= 0 || std::abs(moved.clips.back().start - initial.end() - seconds) > 1.0e-8 ||
            std::abs(moved.timing().timeAtQuarter(moved.midiClips.front().beat) - seconds) > 1.0e-8 ||
            !keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) ||
            !session.snapshot().empty() || !session.arrangement().midiClips.empty())
            return false;
        runCommand(editUndo);
        if (session.snapshot() != moved.clips || session.arrangement().midiClips != moved.midiClips) return false;
        selectTrack(0);
        if (!keyPressed(juce::KeyPress('A', ctrl, 0)) || timeline.selection() != std::vector{0, 1} ||
            !timeline.midiSelection().empty())
            return false;
        selectTrack(1);
        if (!keyPressed(juce::KeyPress('A', ctrl, 0)) || !timeline.selection().empty() ||
            timeline.midiSelection() != std::vector{midi.id})
            return false;
        if (!session.undo() || !session.undo() || !session.undo() || !session.undo() ||
            session.snapshot() != std::vector{initial} || !session.arrangement().midiClips.empty())
            return false;
        midiEdited();
        timeline.select(0, 0);
    }
    const auto beforeTiming = session.snapshot().front();
    session.seek(beforeTiming.start + 0.25);
    runCommand(editSetClipSync);
    if (session.snapshot().front().visibleSyncOffset() != std::optional{0.25}) return false;
    runCommand(editNudgeSample);
    runCommand(editNudgeRight);
    if (std::abs(session.snapshot().front().start - beforeTiming.start - 1.0 / session.sampleRate()) > 1.0e-10)
        return false;
    showClipTiming();
    auto* timingDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!timingDialog || dynamic_cast<ClipTimingView*>(timingDialog->getContentComponent()) == nullptr)
        return false;
    timingDialog->exitModalState(0);
    if (!session.undo() || !session.undo() || session.snapshot().front() != beforeTiming)
        return false;
    const auto splitAt = beforeTiming.start + 0.5;
    if (session.split(0, splitAt) != 1) return false;
    fitTimeline();
    runCommand(editTrimRoll);
    const auto snapBeforeRoll = timeline.snapDivision;
    timeline.snapDivision.reset();
    const juce::Point<float> edge(static_cast<float>(timeline.xAt(splitAt) - 1),
                                 static_cast<float>(timeline.trackTop(0) + timeline.trackHeight(0) / 2));
    const auto rollTime = juce::Time::getCurrentTime();
    const auto rollEvent = [&](float dx, bool moved) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), edge.translated(dx, 0),
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &timeline, &timeline, rollTime, edge, rollTime, 1, moved);
    };
    timeline.mouseDown(rollEvent(0, false));
    timeline.mouseDrag(rollEvent(13, true));
    timeline.mouseUp(rollEvent(13, true));
    timeline.snapDivision = snapBeforeRoll;
    runCommand(editTrimSelect);
    const auto rolled = session.snapshot();
    if (rolled.size() != 2 || rolled.front().end() <= splitAt || std::abs(rolled.front().end() - rolled.back().start) > 1.0e-8 ||
        !session.undo() || !session.undo() || session.snapshot().front() != beforeTiming)
        return false;
    nudgeAmount = 2;
    session.seek(beforeTiming.start);
    timerCallback();
    const auto& controls = trackHeaders.front()->getChildren();
    if (std::none_of(controls.begin(), controls.end(), [](juce::Component* control) {
            const auto* slider = dynamic_cast<juce::Slider*>(control);
            return slider != nullptr && slider->getTitle() == "Balance";
        }))
        return false;
    timeline.setRowHeight(0, compactTrackHeight);
    fitTimeline();
    const auto details = timeline.tooltipAt({15, 15});
    if (!details.containsIgnoreCase("WAV") || !details.contains("48 kHz") ||
        !details.contains("24-bit") || !details.contains("Stereo") ||
        !details.contains(audio.getFile().getFullPathName()))
        return false;

    const juce::Rectangle<int> gridArea(0, 0, 170, 80);
    const auto under = timeline.createComponentSnapshot(gridArea);
    // Sample inside the positive left and negative right waveforms at any row height.
    auto bottom = gridArea.withY(timeline.trackTop(0)).withHeight(timeline.trackHeight(0)).reduced(0, 6);
    const auto top = bottom.removeFromTop(bottom.getHeight() / 2);
    const int leftPeak = top.getCentreY() - 1, rightPeak = bottom.getCentreY() + 1;
    // The caption can cover the area immediately below the left waveform.
    // Compare the empty channel edges below it, outside the title and buttons.
    const auto leftFill = under.getPixelAt(92, top.getBottom() - 1);
    const auto rightFill = under.getPixelAt(92, bottom.getCentreY() - 2);
    const auto leftInk = under.getPixelAt(96, leftPeak);
    const auto rightInk = under.getPixelAt(96, rightPeak);
    if (leftInk != rightInk || leftFill != rightFill || leftInk == leftFill)
    {
        std::fprintf(stderr, "Stereo peaks at %d/%d: %08x/%08x, backgrounds %08x/%08x.\n",
                     leftPeak, rightPeak, leftInk.getARGB(), rightInk.getARGB(), leftFill.getARGB(), rightFill.getARGB());
        return false;
    }
    timeline.gridOverTracks = true;
    const auto over = timeline.createComponentSnapshot(gridArea);
    timeline.gridOverTracks = appPreferences.gridOverTracks;
    if (under.getPixelAt(50, rightPeak) == over.getPixelAt(50, rightPeak) ||
        under.getPixelAt(150, 36) != over.getPixelAt(150, 36) ||
        under.getPixelAt(150, 36) == under.getPixelAt(149, 36))
        return false;

    const juce::Point<float> button(7, static_cast<float>(timeline.trackTop(0) + 40));
    const auto now = juce::Time::getCurrentTime();
    const auto event = [&](juce::Point<float> at, juce::ModifierKeys mods, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, mods,
            0, 0, 0, 0, 0, &timeline, &timeline, now, button, now, 1, dragged);
    };
    const auto press = event(button, juce::ModifierKeys::leftButtonModifier, false);
    const auto release = event(button, {}, false);
    const auto initial = session.snapshot().front();
    session.seek(0.25);
    const auto playhead = session.position();
    timeline.mouseDown(press);
    timeline.mouseUp(release);
    auto muted = initial;
    muted.muted = true;
    if (session.snapshot().front() != muted || session.arrangement().tracks.front().mix.muted || session.position() != playhead)
        return false;
    runCommand(editUndo);
    if (session.snapshot().front() != initial)
        return false;

    timeline.mouseDown(press);
    const auto away = button.translated(23, 0);
    timeline.mouseDrag(event(away, juce::ModifierKeys::leftButtonModifier, true));
    timeline.mouseUp(event(away, {}, true));
    if (session.snapshot().front() != initial)
        return false;
    runCommand(editRedo);
    if (session.snapshot().front() != muted)
        return false;
    timeline.mouseDown(press);
    timeline.mouseUp(release);
    if (session.snapshot().front() != initial || timeline.audioPath(initial) != audio.getFile().getFullPathName())
        return false;

    const juce::Point<float> gear(34, button.y);
    if (timeline.tooltipAt(gear.toInt()) != "Clip overrides")
        return false;
    timeline.mouseDown(event(gear, juce::ModifierKeys::leftButtonModifier, false));
    timeline.mouseUp(event(gear, {}, false));
    auto* callout = dynamic_cast<juce::CallOutBox*>(juce::Component::getCurrentlyModalComponent());
    if (!callout)
        return false;
    {
        const juce::ScopeGuard close{[&] { callout->exitModalState(0); callout->setVisible(false); }};
        auto* form = dynamic_cast<ClipOverridesView*>(callout->getChildComponent(0));
        if (!form || !viewport.getBounds().contains(getLocalArea(form, form->getLocalBounds())) ||
            getIndexOfChildComponent(callout) <= getIndexOfChildComponent(&arrangementOverlay))
            return false;
        const auto sample = getLocalPoint(form, juce::Point<int>{form->getWidth() - 4, form->getHeight() / 2});
        if (createComponentSnapshot({sample.x, sample.y, 1, 1}).getPixelAt(0, 0) != panel)
            return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CLIP_OVERRIDES_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            const auto area = callout->getBounds().expanded(48, 32).getIntersection(getLocalBounds());
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(area), *stream))
                return false;
        }
        const auto control = [&](const juce::String& title) -> juce::Component* {
            for (auto* child : form->getChildren())
                if (child->getTitle() == title)
                    return child;
            return nullptr;
        };
        auto* gain = dynamic_cast<juce::Slider*>(control("Gain (dB)"));
        const std::array fadeButtons {control("Fade-in shape / Linear"), control("Fade-in shape / Smooth"),
                                      control("Fade-in shape / Slow start"), control("Fade-in shape / Fast start")};
        auto* fade = dynamic_cast<juce::Button*>(fadeButtons[1]);
        auto* polarity = dynamic_cast<juce::Button*>(control("Invert polarity"));
        if (!gain || !gain->isHorizontal() || !fade || !polarity ||
            std::any_of(fadeButtons.begin(), fadeButtons.end(), [](const auto* button) { return button == nullptr; }))
            return false;
        const auto rail = gain->getLookAndFeel().getSliderLayout(*gain).sliderBounds.translated(gain->getX(), gain->getY());
        if (rail.getX() != fadeButtons.front()->getX() || rail.getRight() != fadeButtons.back()->getRight())
            return false;
        for (size_t i = 1; i < fadeButtons.size(); ++i)
            if (fadeButtons[i]->getX() - fadeButtons[i - 1]->getRight() != channelButtonGap)
                return false;
        gain->onDragStart();
        gain->setValue(2.0, juce::sendNotificationSync);
        gain->setValue(24.0, juce::sendNotificationSync);
        gain->onDragEnd();
        auto expected = initial;
        expected.gain = juce::Decibels::decibelsToGain(24.0f);
        if (session.snapshot().front() != expected)
            return false;
        static_cast<juce::Component*>(gain)->mouseDoubleClick(event(gear, juce::ModifierKeys::leftButtonModifier, false));
        if (session.snapshot().front() != initial)
            return false;
        fade->onClick();
        polarity->onClick();
        expected = initial;
        expected.fadeInShape = FadeShape::smooth;
        expected.invertedPolarity = true;
        if (session.snapshot().front() != expected || !fade->getToggleState() || !polarity->getToggleState())
            return false;
    }
    runCommand(editUndo);
    if (session.snapshot().front().invertedPolarity)
        return false;
    runCommand(editUndo);
    if (session.snapshot().front() != initial)
        return false;
    runCommand(editUndo);
    if (session.snapshot().front().gain != juce::Decibels::decibelsToGain(24.0f))
        return false;
    runCommand(editUndo);
    if (session.snapshot().front() != initial || timeline.trackHeight(0) != compactTrackHeight)
        return false;

    timeline.select(0, 0);
    runCommand(editRenameRegion);
    auto* renameWindow = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* renameForm = renameWindow ? dynamic_cast<RecordingEditDialog*>(renameWindow->getContentComponent()) : nullptr;
    if (!renameForm)
        return false;
    const auto findControl = [](const auto& search, juce::Component& parent, const auto& matches) -> juce::Component* {
        for (auto* child : parent.getChildren())
        {
            if (matches(*child)) return child;
            if (auto* nested = search(search, *child, matches)) return nested;
        }
        return nullptr;
    };
    auto* nameField = dynamic_cast<juce::TextEditor*>(findControl(findControl, *renameForm, [](const juce::Component& item) {
        return item.getTitle() == "Clip name";
    }));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(findControl, *renameForm, [](const juce::Component& item) {
        const auto* control = dynamic_cast<const juce::TextButton*>(&item);
        return control && control->getButtonText() == "Apply";
    }));
    if (!nameField || !apply)
        return false;
    nameField->setText("Recording test region", false);
    apply->onClick();
    if (session.snapshot().front().name != "Recording test region")
        return false;
    runCommand(editUndo);
    if (session.snapshot().front() != initial)
        return false;
    timeline.select(0, 0);
    runCommand(editWarpMarkers);
    auto* warpWindow = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!warpWindow || dynamic_cast<WarpMarkersView*>(warpWindow->getContentComponent()) == nullptr)
        return false;
    const auto pointMenuWorks = [&](juce::DialogWindow& dialog, const char* id) {
        auto* graph = findControl(findControl, *dialog.getContentComponent(), [id](const juce::Component& item) {
            return item.getComponentID() == id;
        });
        const auto fail = [id](const char* step) {
            std::fprintf(stderr, "Point menu check failed for %s at %s\n", id, step);
            return false;
        };
        if (!graph || graph->getLocalBounds().isEmpty()) return fail("graph layout");
        const auto revision = session.revision();
        const auto at = graph->getLocalBounds().toFloat().getCentre();
        const auto click = [&](int modifiers) {
            const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), at,
                juce::ModifierKeys(modifiers), 0, 0, 0, 0, 0, graph, graph, now, at, now, 1, false);
            graph->mouseDown(e);
            graph->mouseUp(e);
        };
        const auto dismiss = [&] {
            juce::Component::SafePointer<juce::Component> popup(juce::Component::getCurrentlyModalComponent());
            return popup && popup.getComponent() != &dialog && juce::PopupMenu::dismissAllActiveMenus() &&
                   dispatchWindowMessagesUntil([&] { return !popup && juce::Component::getCurrentlyModalComponent() == &dialog; });
        };
        click(juce::ModifierKeys::leftButtonModifier);
        click(juce::ModifierKeys::rightButtonModifier);
        if (!dismiss()) return fail("right-click");
        if (!graph->keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)) ||
            !dismiss()) return fail("keyboard");
        if (!graph->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey))) return fail("Delete");
        click(juce::ModifierKeys::rightButtonModifier);
        if (juce::PopupMenu::dismissAllActiveMenus() || session.revision() != revision) return fail("draft isolation");
        return true;
    };
    if (!pointMenuWorks(*warpWindow, "warp-graph")) return false;
    warpWindow->exitModalState(0);
    warpWindow->setVisible(false);

    runCommand(editPerformanceTempo);
    auto* tempoWindow = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!tempoWindow) std::fprintf(stderr, "Performance tempo dialog did not open.\n");
    if (!tempoWindow || !pointMenuWorks(*tempoWindow, "downbeat-graph")) return false;
    tempoWindow->exitModalState(0);
    tempoWindow->setVisible(false);

    for (const auto command : {editQuantizeAudio, editRemoveSilence, editSelectionEffects, trackLinkedEditing, transportLowLatencySettings})
    {
        runCommand(command);
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!dialog) return false;
        auto* content = dialog->getContentComponent();
        const auto shown = command == editRemoveSilence ? dynamic_cast<RemoveSilenceView*>(content) != nullptr :
            command == editSelectionEffects ? dynamic_cast<SelectionEffectsView*>(content) != nullptr :
            command == trackLinkedEditing ? dynamic_cast<LinkedTracksView*>(content) != nullptr :
            dynamic_cast<RecordingEditDialog*>(content) != nullptr;
        dialog->exitModalState(0);
        dialog->setVisible(false);
        if (!shown) return false;
    }
    runCommand(transportLowLatency);
    if (!checkedCommand(transportLowLatency)) return false;
    runCommand(transportLowLatency);
    if (checkedCommand(transportLowLatency)) return false;

    snapNote = 4;
    snapButton.setToggleState(true, juce::dontSendNotification);
    updateSnap();
    const juce::Point<float> from(50, button.y - 18), to(78, from.y);
    const auto drag = [&](juce::Point<float> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
            0, 0, 0, 0, 0, &timeline, &timeline, now, from, now, 1, dragged);
    };
    timeline.mouseDown(drag(from, false));
    timeline.mouseDrag(drag(to, true));
    timeline.mouseUp(drag(to, true));
    if (session.snapshot().front().start != 0.5 || TempoMap{120, {3, 8}, {}}.timeAtBar(2) != 0.75)
        return false;
    snapButton.setToggleState(false, juce::dontSendNotification);
    updateSnap();
    const auto moved = session.snapshot().front();
    if (enabledCommand(editAttachClip) || enabledCommand(editAttachTrack) || !enabledCommand(editAttachStart))
        return false;
    runCommand(editAttachStart);
    if (session.snapshot().front() != initial || session.position() != playhead || enabledCommand(editAttachStart))
        return false;
    runCommand(editUndo);
    if (session.snapshot().front() != moved)
        return false;
    runCommand(editUndo);

    if (session.appendAudio(audio.getFile(), 0).isNotEmpty())
        return false;
    auto appended = session.snapshot().back();
    if (appended.start != initial.end() || appended.track != 0 || session.arrangement().tracks.size() != 1)
        return false;
    appended.start += 0.3;
    appended.in = 0.25;
    appended.out = 0.75;
    appended.gain = 0.5f;
    appended.muted = true;
    session.edit(1, appended);
    timeline.select(1, 0);
    if (!enabledCommand(editAttachClip) || enabledCommand(editAttachStart))
        return false;
    runCommand(editAttachClip);
    appended.start = initial.end();
    if (session.snapshot().back() != appended || session.replaceClipAudio(audio.getFile(), 1).isNotEmpty())
        return false;
    const auto replaced = session.snapshot().back();
    if (replaced.source == appended.source)
        return false;
    appended.source = replaced.source;
    if (replaced != appended || session.snapshot().front() != initial)
        return false;

    timeline.select(0, 0);
    runCommand(editCopyClip);
    session.seek(2);
    runCommand(editPaste);
    auto pasted = initial;
    pasted.start = 2;
    if (session.snapshot().size() != 3 || session.snapshot().back() != pasted)
        return false;
    runCommand(trackDuplicate);
    const auto duplicated = session.arrangement();
    if (duplicated.tracks.size() != 2 || duplicated.tracks[0].id == duplicated.tracks[1].id ||
        duplicated.clips.size() != 6 || duplicated.clips[5].track != 1 || duplicated.clips[5].start != 2 ||
        duplicated.clips[5].source != initial.source)
        return false;
    timeline.select(3, 1);
    if (enabledCommand(editAttachClip) || !enabledCommand(editAttachTrack) || enabledCommand(editAttachStart))
        return false;

    auto offGrid = duplicated.clips.front();
    offGrid.start = 0.125;
    session.edit(0, offGrid);
    const auto destination = session.addTrack();
    if (destination != 2)
        return false;
    snapButton.setToggleState(true, juce::dontSendNotification);
    updateSnap();
    updateControls();
    fitTimeline();
    const juce::Point<float> begin(static_cast<float>(timeline.xAt(offGrid.start) + 50), 18);
    const auto end = begin.withY(static_cast<float>(timeline.trackTop(destination) + 32));
    const auto verticalDrag = [&](juce::Point<float> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
            0, 0, 0, 0, 0, &timeline, &timeline, now, begin, now, 1, dragged);
    };
    timeline.mouseDown(verticalDrag(begin, false));
    timeline.mouseDrag(verticalDrag(end, true));
    if (session.snapshot().front() != offGrid)
        return false;
    timeline.mouseUp(verticalDrag(end, true));
    auto dropped = offGrid;
    dropped.track = destination;
    if (session.snapshot().front() != dropped || timeline.selectedTrack != destination)
        return false;
    runCommand(editUndo);
    return session.snapshot().front() == offGrid;
}
}
