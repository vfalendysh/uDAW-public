#include "../../Editor/Editor.h"
#include "../../WaveformEdit.h"

namespace studio::app
{
bool Editor::testZeroCrossingSnapWindow()
{
    const auto fail = [](const char* check) { std::fprintf(stderr, "Zero crossing window: %s\n", check); return false; };
    const auto project = session.arrangement();
    const auto beforeView = projectView();
    const auto beforeScroll = viewport.getViewPosition();
    const auto rate = session.sampleRate();
    const auto trim = juce::roundToInt(rate * 0.1);
    const auto requested = juce::roundToInt(rate * 0.25);
    const auto adjust = juce::roundToInt(rate * 0.00175);
    const auto boundary = trim + requested + adjust;
    auto source = waveAudio(2, juce::roundToInt(rate), rate);
    source->name = "Stereo crossing";
    for (int i = 0; i < source->frameCount(); ++i)
    {
        const auto slope = std::clamp(static_cast<float>(i - boundary + 0.5) / 20.f, -1.f, 1.f);
        source->samples.setSample(0, i, slope * 0.45f);
        source->samples.setSample(1, i, -slope * 0.32f);
    }
    Session::buildPeaks(*source);
    Clip draft {source, 0, trim / rate, 0.9};
    draft.fadeIn = 0.004;
    draft.fadeOut = 0.003;
    int selected = -1;
    if (session.pasteClip(draft, 1, 0, selected).isNotEmpty()) return fail("could not stage the stereo fixture");
    const auto clips = session.snapshot();
    const auto fixture = clips[static_cast<size_t>(selected)];
    const auto track = session.arrangement().tracks[static_cast<size_t>(fixture.track)].id;

    timeline.pixelsPerSecond = Timeline::maximumPixelsPerSecond;
    bar.scale = timeline.pixelsPerSecond;
    timeline.zeroCrossingSnap = false;
    snapNote = 8;
    snapButton.setToggleState(true, juce::dontSendNotification);
    updateSnap();
    midiEdited();
    viewport.setViewPosition(0, 0);

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_ZERO_CROSSING_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File directory(folder);
        if (directory.createDirectory().failed()) return false;
        const auto visible = viewport.getViewArea().getIntersection(timeline.getLocalBounds());
        auto stream = directory.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(timeline.createComponentSnapshot(visible), *stream);
    };
    const auto selectFixture = [&] { timeline.select(selected, fixture.track); };
    const auto split = [&](int target) {
        selectFixture();
        session.seek(requested / rate);
        runCommand(editSplit);
        const auto parts = session.snapshot();
        if (parts.size() != clips.size() + 1)
        {
            std::fprintf(stderr, "Zero crossing window: expected %zu clips after splitting, got %zu (%s)\n",
                         clips.size() + 1, parts.size(), toast.lastMessage().toRawUTF8());
            return false;
        }
        const auto leftEnd = std::llround(parts[static_cast<size_t>(selected)].end() * rate);
        const auto rightStart = std::llround(parts[static_cast<size_t>(selected + 1)].start * rate);
        if (leftEnd != target || rightStart != target)
        {
            std::fprintf(stderr, "Zero crossing window: expected frame %d, left ends at %lld, right starts at %lld (%s)\n",
                         target, leftEnd, rightStart, toast.lastMessage().toRawUTF8());
            return false;
        }
        return true;
    };

    if (checkedCommand(editZeroCrossingSnap) || !split(requested) || !capture("zero-crossing-off.png"))
        return fail("the off state did not split at the original playhead");
    runCommand(editUndo);
    const auto gridBefore = timeline.snapTime(requested / rate);
    runCommand(editZeroCrossingSnap);
    if (!checkedCommand(editZeroCrossingSnap)) return fail("the zero-crossing menu command is unchecked after toggling");
    if (!timeline.snapAudioCuts()) return fail("audio cut snapping is inactive with both options on");
    if (timeline.snapTime(requested / rate) != gridBefore) return fail("the toggle changed the normal grid");
    if (!split(requested + adjust)) return false;
    const auto splitState = session.snapshot();
    const auto snapped = splitState[static_cast<size_t>(selected + 1)].start;
    if (toast.lastMessage() != trf("Split at zero crossing at {0} s.", {juce::String(snapped, 4)}))
    {
        std::fprintf(stderr, "Zero crossing window: unexpected feedback for %.12f s (%s)\n",
                     snapped, toast.lastMessage().toRawUTF8());
        return false;
    }
    if (!capture("zero-crossing-split.png")) return fail("could not capture the split guide");
    runCommand(editUndo);
    if (session.snapshot() != clips) return fail("Undo did not restore the original clip");
    runCommand(editRedo);
    if (session.snapshot() != splitState) return fail("Redo did not restore the snapped split");
    runCommand(editUndo);

    snapButton.setToggleState(false, juce::dontSendNotification);
    updateSnap();
    if (!checkedCommand(editZeroCrossingSnap) || timeline.snapAudioCuts() || !split(requested))
        return fail("turning main Snap off did not preserve the playhead split");
    runCommand(editUndo);
    snapButton.setToggleState(true, juce::dontSendNotification);
    updateSnap();

    selectFixture();
    const auto y = timeline.trackTop(fixture.track) + timeline.trackHeight(fixture.track) / 2;
    const auto origin = juce::Point<int>{timeline.xAt(fixture.start) + 3, y};
    const auto end = juce::Point<int>{origin.x + timeline.xAt(requested / rate), y};
    const auto time = juce::Time::getCurrentTime();
    const auto event = [&](juce::Point<int> point, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
                                juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &timeline, &timeline,
                                time, origin.toFloat(), time, 1, dragged);
    };
    timeline.mouseDown(event(origin, false));
    timeline.mouseDrag(event(end, true));
    if (!capture("zero-crossing-trim.png")) return fail("could not capture the trim guide");
    timeline.mouseUp(event(end, true));
    const auto trimmed = session.snapshot()[static_cast<size_t>(selected)];
    if (std::llround(trimmed.start * rate) != requested + adjust || std::llround(trimmed.in * rate) != boundary ||
        std::llround(trimmed.end() * rate) != std::llround(fixture.end() * rate) || trimmed.fadeOut != fixture.fadeOut)
        return fail("edge trim did not preserve the other edge and fade");
    runCommand(editUndo);
    if (session.snapshot() != clips) return fail("Undo did not restore the edge trim");
    runCommand(editRedo);
    if (session.snapshot()[static_cast<size_t>(selected)] != trimmed) return fail("Redo did not restore the edge trim");
    runCommand(editUndo);

    selectFixture();
    timeline.editRange = {requested / rate, 0.375};
    timeline.rangeTracks = {track};
    runCommand(editSplit);
    const auto rangeSplit = session.snapshot();
    if (rangeSplit.size() != clips.size() + 2 ||
        std::llround(rangeSplit[static_cast<size_t>(selected)].end() * rate) != requested)
        return fail("zero crossing changed a time-range cut");
    runCommand(editUndo);
    timeline.clearEditRange();

    const auto midiRow = session.addTrack({}, true);
    if (midiRow != 2) return fail("could not stage the unaffected MIDI track");
    auto midiPattern = std::make_shared<MidiPattern>();
    midiPattern->notes = {{0, 0.25, 60, 100, 1}, {0.75, 0.25, 62, 100, 1}};
    midiPattern->beats = 2;
    const auto midiTrack = session.arrangement().tracks[static_cast<size_t>(midiRow)].id;
    const MidiClip midi {juce::Uuid(), midiTrack, "Unchanged MIDI timing", 0, 2, midiPattern};
    if (!session.putMidiClip(midi)) return fail("could not add the MIDI part");
    midiEdited();
    timeline.selectMidi(midi.id, midiRow);
    session.seek(requested / rate);
    runCommand(editSplit);
    const auto splitMidi = session.arrangement().midiClips;
    if (splitMidi.size() != 2 || std::abs(splitMidi.back().beat - session.arrangement().timing().quarterAtTime(requested / rate)) > 1.e-9)
        return fail("zero crossing changed a MIDI split");
    runCommand(editUndo);
    if (!session.undo() || !session.undo() || !session.undo() || session.snapshot() != project.clips)
        return fail("the UI checks did not restore the original fixture");

    timeline.zeroCrossingSnap = beforeView.zeroCrossingSnap;
    snapButton.setToggleState(beforeView.snap, juce::dontSendNotification);
    snapNote = beforeView.snapDivision;
    timeline.pixelsPerSecond = beforeView.zoom;
    bar.scale = timeline.pixelsPerSecond;
    session.seek(beforeView.playhead);
    updateSnap();
    timeline.select(0, 0);
    midiEdited();
    viewport.setViewPosition(beforeScroll);
    return true;
}
}
