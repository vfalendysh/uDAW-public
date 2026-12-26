#include "../../Editor/Editor.h"

namespace studio::app
{
bool Editor::testNewTrackClipDropWindow()
{
    const auto fail = [](const char* check) { std::fprintf(stderr, "New track clip drop: %s\n", check); return false; };
    const auto project = session.arrangement();
    if (project.tracks.size() != 1 || project.clips.size() != 1) return fail("expected a single track and clip");
    const auto& clip = project.clips.front();
    const auto start = juce::Point<int>{timeline.xAt(clip.start + clip.duration() * 0.5),
                                       timeline.trackTop(clip.track) + timeline.trackHeight(clip.track) / 2};
    auto target = timeline.newTrackDropBounds();
    if (target.getHeight() < 44) return fail("the empty-track target was unavailable");
    const auto end = juce::Point<int>{start.x + timeline.xAt(0.45), target.getY() + 12};
    const auto time = juce::Time::getCurrentTime();
    constexpr auto left = juce::ModifierKeys::leftButtonModifier;
    constexpr auto ctrl = juce::ModifierKeys::ctrlModifier;
    const auto dragEvent = [&](juce::Point<int> origin, juce::Point<int> point, bool dragged, int modifier = 0) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(), left | modifier,
                                0, 0, 0, 0, 0, &timeline, &timeline, time, origin.toFloat(), time, 1, dragged);
    };
    const auto event = [&](juce::Point<int> point, bool dragged, int modifier = 0) {
        return dragEvent(start, point, dragged, modifier);
    };
    const auto begin = [&] {
        timeline.select(0, clip.track);
        timeline.mouseDown(event(start, false));
    };

    begin();
    timeline.mouseDrag(event(end, true));
    if (!keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))) return fail("Escape did not cancel the drop");
    timeline.mouseUp(event(end, true));
    if (session.revision() != project.revision || session.snapshot() != project.clips)
        return fail("cancelling changed the arrangement");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_NEW_TRACK_DROP_SCREENSHOTS", {});
    for (const bool copy : {false, true})
    {
        begin();
        const auto moving = event(end, true, copy ? ctrl : 0);
        timeline.mouseDrag(moving);
        if (juce::File::isAbsolutePath(folder))
        {
            const juce::File output(folder);
            if (output.createDirectory().failed()) return fail("could not create the screenshot folder");
            const auto capture = viewport.getViewArea().getIntersection(timeline.getLocalBounds());
            auto stream = output.getChildFile(copy ? "new-track-copy.png" : "new-track-move.png").createOutputStream();
            if (!stream || !stream->setPosition(0) || !stream->truncate().wasOk() ||
                !juce::PNGImageFormat().writeImageToStream(timeline.createComponentSnapshot(capture), *stream))
                return fail("could not capture the empty-track target");
        }
        timeline.mouseUp(moving);
        const auto edited = session.arrangement();
        if (edited.tracks.size() != 2 || edited.clips.size() != (copy ? 2 : 1) || edited.clips.back().track != 1 ||
            edited.clips.back().source != clip.source || (copy && edited.clips.front() != clip))
            return fail(copy ? "Ctrl drop did not copy the clip" : "drop did not move the clip");
        runCommand(editUndo);
        if (session.snapshot() != project.clips || session.arrangement().tracks.size() != 1)
            return fail("Undo did not restore the source and remove the matching track");
    }
    const auto midiRow = session.addTrack({}, true);
    if (midiRow != 1) return fail("could not create the MIDI fixture track");
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.0, 0.5, 60, 100, 1}};
    pattern->beats = 2;
    const auto midiTrack = session.arrangement().tracks[static_cast<size_t>(midiRow)].id;
    const MidiClip midi {juce::Uuid{}, midiTrack, "MIDI clip", 1, 2, pattern};
    if (!session.putMidiClip(midi)) return fail("could not create the MIDI fixture");
    midiEdited();
    const auto fixture = session.arrangement();
    const auto timing = fixture.timing();
    const auto midiStart = juce::Point<int>{timeline.xAt(timing.timeAtQuarter(midi.beat + 1)),
                                            timeline.trackTop(midiRow) + timeline.trackHeight(midiRow) / 2};
    const auto midiEnd = juce::Point<int>{midiStart.x + timeline.xAt(0.45), timeline.newTrackDropBounds().getY() + 12};
    timeline.selectMidi(midi.id, midiRow);
    timeline.mouseDown(dragEvent(midiStart, midiStart, false));
    timeline.mouseDrag(dragEvent(midiStart, midiEnd, true));
    timeline.mouseUp(dragEvent(midiStart, midiEnd, true));

    const auto moved = session.arrangement();
    if (moved.tracks.size() != 3 || !moved.tracks.back().isMidi || moved.midiClips.size() != 1 ||
        moved.midiClips.front().track != moved.tracks.back().id || moved.midiClips.front().id != midi.id ||
        moved.midiClips.front().beat <= midi.beat || moved.midiClips.front().pattern != midi.pattern)
        return fail("dragging the MIDI clip did not create a matching instrument track");
    runCommand(editUndo);
    if (session.arrangement().midiClips != fixture.midiClips || session.arrangement().tracks.size() != 2)
        return fail("Undo did not restore the MIDI clip and remove its matching track");

    const auto revision = session.revision();
    timeline.select(-1, clip.track);
    if (!enabledCommand(editSelectAll)) return fail("Select all unavailable for mixed clips");
    runCommand(editSelectAll);
    if (timeline.selection() != std::vector{0} || timeline.midiSelection() != std::vector{midi.id} ||
        midiSelection(fixture) != fixture.midiClips || contextualEditCommand(editDeleteSelection) != editDelete)
        return fail("Select all did not target both clips for editing");
    timeline.mouseDown(event(start, false));
    timeline.mouseDrag(event(midiEnd, true));
    timeline.mouseUp(event(midiEnd, true));
    if (session.revision() != revision || session.arrangement().midiClips != fixture.midiClips ||
        session.snapshot() != fixture.clips || toast.lastMessage() != tr("Drop audio and MIDI clips separately."))
        return fail("mixed audio and MIDI drops did not provide rejection feedback");
    if (!session.undo() || !session.undo() || session.arrangement().tracks.size() != 1)
        return fail("the mixed drop added a history step");
    midiEdited();
    timeline.select(0, clip.track);
    return true;
}
}
