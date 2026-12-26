#include "../../Editor/Editor.h"
#include "../../MidiEventListView.h"
#include "../../RecordingEditDialog.h"
#include "../../SceneLauncherView.h"
#include "../../SongSectionsView.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testMidiEditor()
{
    if (!testEditingDialogLayouts() || !testMidiTimingTransformWindow() ||
        !testMidiProcessingSettings() || !testMidiScaleLockWindow() || !testDrumCycles()) return false;
    {
        auto testSession = std::make_unique<Session>();
        if (testSession->addTrack("Melody", true) != 0) return false;
        const auto trackId = testSession->arrangement().tracks.front().id;
        auto phrase = std::make_shared<MidiPattern>();
        phrase->notes = {{0.25, 0.5, 60}, {1.25, 0.5, 66}, {2.25, 0.5, 62}};
        MidiClip item{juce::Uuid{}, trackId, "Performance (MIDI)", 0, 4, phrase};
        if (!testSession->putMidiClip(item)) return false;
        Timeline lane(*testSession);
        lane.fit(640, 160, 0);
        lane.setRowHeight(0, superCompactTrackHeight);
        const auto capture = [&] {
            return lane.createComponentSnapshot({0, lane.trackTop(0), 300, lane.trackHeight(0)});
        };
        const auto original = capture();
        item.name = "X";
        if (!testSession->putMidiClip(item)) return false;
        const auto renamed = capture();
        if (renamed.getHeight() != superCompactTrackHeight) return false;
        for (int x = 0; x < original.getWidth(); ++x)
            for (int y = 0; y < original.getHeight(); ++y)
                if (original.getPixelAt(x, y) != renamed.getPixelAt(x, y)) return false;
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MINI_MIDI", {});
        if (juce::File::isAbsolutePath(path))
        {
            auto output = juce::File(path).createOutputStream();
            if (!output || !juce::PNGImageFormat().writeImageToStream(original, *output)) return false;
        }
    }
    TrackHeader inputHeader(0);
    Track drumInput;
    drumInput.name = "Drums";
    drumInput.isMidi = drumInput.drumKit = true;
    const auto hasInputColour = [&](const juce::String& route, juce::Colour colour) {
        auto matching = 0;
        for (const auto* child : inputHeader.getChildren())
            if (const auto* label = dynamic_cast<const juce::Label*>(child);
                label && (label->getText() == "MIDI" || label->getText() == route) &&
                label->findColour(juce::Label::textColourId) == colour)
                ++matching;
        return matching == 2;
    };
    inputHeader.update(drumInput, false, false, false);
    if (!hasInputColour("None", inputStatusColour(false, false)))
        return false;
    drumInput.midiInput = "test-midi-id";
    drumInput.midiInputName = "Test MIDI controller";
    inputHeader.update(drumInput, false, false, false);
    if (!hasInputColour(drumInput.midiInputName, inputStatusColour(true, false)))
        return false;

    addTrack(true);
    const auto project = session.arrangement();
    const auto index = static_cast<int>(project.tracks.size()) - 1;
    toggleTrackPianoRoll(index);
    if (!pianoRoll.isVisible() || pianoRollOwner != project.tracks.back().id ||
        !session.arrangement().midiClips.empty()) return false;
    toggleTrackPianoRoll(index);
    if (pianoRoll.isVisible() || pianoRollOwner) return false;
    openPianoRoll(index, {}, 32);
    if (!pianoRoll.isVisible() || !pianoRollClip || !timeline.selectedMidi ||
        session.arrangement().midiClips.size() != 1)
        return false;
    auto clip = session.arrangement().midiClips.front();
    toggleTrackPianoRoll(index);
    toggleTrackPianoRoll(index);
    if (!pianoRoll.isVisible() || pianoRollClip != clip.id || session.arrangement().midiClips.size() != 1)
        return false;
    clip.name = "Auto Bass";
    clip.length *= 2;
    if (!session.putMidiClip(clip))
        return false;
    addTrack(true);
    const auto following = session.arrangement().tracks.back().id;
    zoom(1);
    const auto noteBeat = clip.beat + clip.pattern->beats + 0.25;
    const auto expectedX = timeline.xAt(noteBeat * 60 / project.bpm);
    viewport.setViewPosition(expectedX - 100, pianoRoll.getY());
    auto& keys = pianoRoll.noteNames();
    const auto childWithTitle = [](const juce::Component& parent, const juce::String& title) -> juce::Component* {
        for (auto* child : parent.getChildren())
            if (child->getTitle() == title)
                return child;
        return nullptr;
    };
    const auto* pitches = dynamic_cast<juce::Viewport*>(childWithTitle(keys, "MIDI note names"));
    const auto* patternName = dynamic_cast<juce::Label*>(childWithTitle(keys, "Pattern name"));
    const auto* velocity = dynamic_cast<juce::Slider*>(childWithTitle(keys, "Selected note velocity"));
    auto* close = dynamic_cast<TrackIcon*>(childWithTitle(keys, "Close MIDI editor"));
    auto* snap = dynamic_cast<TrackIcon*>(childWithTitle(keys, "Note grid"));
    if (!pitches || !patternName || !velocity || !close || !snap ||
        pitches->getRight() != keys.getWidth() || pitches->getWidth() >= keys.getWidth() / 3 ||
        pitches->getY() != 0 || pitches->getHeight() != pianoRoll.getHeight() ||
        patternName->getText() != project.tracks[static_cast<size_t>(index)].name ||
        patternName->getX() != 1 + 12 + 36 + 12 || patternName->getY() != 13 ||
        snap->getX() != patternName->getX() || snap->getY() - patternName->getBottom() != 12 ||
        close->getWidth() != 20 || close->getHeight() != 20 || pitches->getX() - close->getRight() != 12 ||
        close->getY() != patternName->getY() || !close->isVisible() || close->getTooltip().isEmpty() ||
        velocity->getTextBoxPosition() != juce::Slider::NoTextBox ||
        dynamic_cast<FaderLook*>(&velocity->getLookAndFeel()) == nullptr)
        return false;
    {
        auto* keyboard = pitches->getViewedComponent();
        if (!keyboard || !keyboard->getWantsKeyboardFocus()) return false;
        const auto sharp = pitches->getViewArea().getCentreY() - 18;
        const auto now = juce::Time::getCurrentTime();
        const auto audition = [&](int x, int y) {
            const juce::Point<float> point(static_cast<float>(x), static_cast<float>(y));
            const auto event = [&](juce::ModifierKeys mods) {
                return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods,
                    0, 0, 0, 0, 0, keyboard, keyboard, now, point, now, 1, false);
            };
            keyboard->mouseDown(event(juce::ModifierKeys::leftButtonModifier));
            keyboard->mouseUp(event({}));
        };
        auto preview = std::move(pianoRoll.preview);
        const juce::ScopeGuard restore{[&] { pianoRoll.preview = std::move(preview); }};
        std::vector<std::pair<int, bool>> played;
        pianoRoll.preview = [&](int key, bool on) { played.emplace_back(key, on); };
        audition(keyboard->getWidth() - 6, sharp);
        audition(4, sharp + 2);
        if (played != std::vector<std::pair<int, bool>>{{61, true}, {61, false}, {60, true}, {60, false}})
            return false;
    }
    if (pianoRoll.getParentComponent() != &timeline || keys.getParentComponent() != &headers ||
        pianoRoll.getY() != timeline.trackTop(index) + timeline.trackHeight(index) ||
        timeline.trackTop(index + 1) != pianoRoll.getBottom() ||
        keys.getY() != pianoRoll.getY() - viewport.getViewPositionY() ||
        viewport.getViewPositionX() <= 0 || pianoRoll.xAtBeat(noteBeat) != expectedX ||
        pianoRoll.localPointToGlobal(juce::Point<int>{expectedX, 0}).x !=
            bar.localPointToGlobal(juce::Point<int>{expectedX - viewport.getViewPositionX(), 0}).x)
        return false;
    const auto tint = trackColour(project.tracks[static_cast<size_t>(index)]);
    const auto linkColour = tint.brighter(0.38f);
    auto& ownerHeader = *trackHeaders[static_cast<size_t>(index)];
    {
        const auto scroll = viewport.getViewPosition();
        viewport.setViewPosition(scroll.x, timeline.trackTop(index));
        const auto paired = [&] {
            if (masterSelected || hasIndividualLaneFocus() || !isHeaderSelected(index) ||
                isHeaderSelected(index + 1) || timeline.selectedTrack != index || pianoRollClip != clip.id)
                return false;
            const auto join = getLocalPoint(&keys, juce::Point<int>{}).y;
            const auto rail = createComponentSnapshot({0, join - 4, 6, 8});
            if (!rail.isValid()) return false;
            for (int y = 0; y < rail.getHeight(); ++y)
                for (int x = 0; x < rail.getWidth(); ++x)
                    if (rail.getPixelAt(x, y) != ownerHeader.childLaneTint()) return false;
            return true;
        };
        selectTrack(index);
        if (!paired()) return false;
        const auto press = [&](juce::Component& source, juce::Point<float> point) {
            const auto time = juce::Time::getCurrentTime();
            mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &source, &source, time, point, time, 1, false));
            return paired() && timeline.selectedMidi == clip.id;
        };
        timeline.select(-1, index + 1);
        if (!press(keys, {22.0f, 24.0f})) return false;
        timeline.select(-1, index + 1);
        if (!press(pianoRoll, {static_cast<float>(expectedX), 24.0f})) return false;
        timeline.select(-1, index + 1);
        if (!press(*pitches->getViewedComponent(), pitches->getViewArea().getCentre().toFloat())) return false;
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_ROLL_PAIR_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(path))
        {
            auto output = juce::File(path).createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *output))
                return false;
        }
        viewport.setViewPosition(scroll);
    }
    const auto connectorAt = [](juce::Component& component, int y) {
        return component.createComponentSnapshot({trackBadgeCentreX, y, 1, 1}).getPixelAt(0, 0);
    };
    if (connectorAt(ownerHeader, ownerHeader.getHeight() - 3) != linkColour ||
        connectorAt(keys, 1) != linkColour || connectorAt(keys, keys.getHeight() - 3) == linkColour)
        return false;
    if (keys.createComponentSnapshot({48, 4, 1, 1}).getPixelAt(0, 0) != trackLaneHeaderColour(tint) ||
        pianoRoll.createComponentSnapshot({9, 0, 1, 1}).getPixelAt(0, 0) != trackLaneBorderColour(tint)) return false;
    const auto lane = AutomationParameter::gain;
    if (!session.addAutomationLane(index, lane)) return false;
    midiEdited();
    const auto found = automationHeaders.find({project.tracks[static_cast<size_t>(index)].id, lane});
    if (found == automationHeaders.end() || connectorAt(keys, keys.getHeight() - 3) != linkColour ||
        connectorAt(*found->second, 1) != linkColour || !session.undo())
        return false;
    midiEdited();
    const juce::Point<float> note(static_cast<float>(expectedX + 2), static_cast<float>(pitches->getBounds().getCentreY()));
    const auto now = juce::Time::getCurrentTime();
    const auto noteEvent = [&](juce::ModifierKeys mods) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), note, mods,
            0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, note, now, 1, false);
    };
    pianoRoll.mouseDown(noteEvent(juce::ModifierKeys::leftButtonModifier));
    pianoRoll.mouseUp(noteEvent({}));
    const std::vector<MidiNote> notes {{0.25, 0.25, 60, 100, 1}};
    if (session.arrangement().midiClips.front().pattern->notes != notes)
        return false;
    const auto loop = session.arrangement().midiClips.front();
    const auto resizeNote = [&](double destination, bool capture) {
        const auto originalEnd = loop.beat + notes.front().beat + notes.front().length;
        const auto grip = juce::Point<int>(pianoRoll.xAtBeat(originalEnd) - 3, static_cast<int>(note.y));
        if (pianoRoll.tooltipAt(grip) != "Drag to change note length" ||
            pianoRoll.tooltipAt(grip.translated(-12, 0)).isNotEmpty()) return false;
        const auto target = grip.withX(pianoRoll.xAtBeat(destination) - 3);
        const auto event = [&](juce::Point<int> point, bool held, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
                held ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys::noModifiers,
                0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, grip.toFloat(), now, 1, dragged);
        };
        pianoRoll.mouseDown(event(grip, true, false));
        pianoRoll.mouseDrag(event(target, true, true));
        const auto capturePath = juce::SystemStats::getEnvironmentVariable("UDAW_MIDI_LENGTH_GRIP_SCREENSHOT", {});
        if (capture && juce::File::isAbsolutePath(capturePath))
        {
            const auto file = juce::File(capturePath);
            if (file.getParentDirectory().createDirectory().failed()) return false;
            auto stream = file.createOutputStream();
            const auto area = getLocalArea(&headers, keys.getBounds()).withX(0).withWidth(getWidth());
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(area), *stream))
                return false;
        }
        pianoRoll.mouseUp(event(target, false, true));
        return true;
    };
    if (!resizeNote(loop.beat + 16, false)) return false;
    const auto resizedLoop = findMidiClip(loop.id);
    if (!resizedLoop || resizedLoop->length != loop.length || resizedLoop->pattern->beats != loop.pattern->beats ||
        resizedLoop->pattern->notes.front().length != loop.pattern->beats - notes.front().beat || !session.undo())
        return false;

    auto single = loop;
    single.length = single.pattern->beats;
    const MidiClip next {juce::Uuid{}, single.track, "Next pattern", single.beat + 12, 4,
                         std::make_shared<const MidiPattern>()};
    auto otherTake = loop;
    otherTake.id = juce::Uuid{};
    otherTake.takeLane = 1;
    if (!session.editMidiClips({otherTake}, {loop.id}) || !session.putMidiClip(single) || !session.putMidiClip(next))
        return false;
    midiEdited();
    const auto clipRevision = session.arrangement().revision;
    const auto stalePattern = std::make_shared<const MidiPattern>(*single.pattern);
    if (pianoRoll.edited(single.id, stalePattern, *stalePattern) || session.arrangement().revision != clipRevision ||
        !resizeNote(single.beat + 16, true))
        return false;
    const auto extended = findMidiClip(single.id);
    if (!extended || extended->end() != next.beat || extended->pattern->beats != 12 ||
        extended->pattern->notes.size() != 1 || extended->pattern->notes.front().length != 12 - notes.front().beat ||
        findMidiClip(next.id) != next || findMidiClip(otherTake.id) != otherTake ||
        !session.undo() || findMidiClip(single.id) != single ||
        !session.undo() || !session.undo() || !session.undo() || findMidiClip(loop.id) != loop || findMidiClip(otherTake.id))
        return false;
    midiEdited();

    auto pair = session.arrangement().midiClips.front();
    auto pattern = std::make_shared<MidiPattern>(*pair.pattern);
    pattern->notes.push_back({0.75, 0.25, 60, 95, 1});
    pair.pattern = std::move(pattern);
    if (!session.putMidiClip(pair)) return false;
    midiEdited();
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_PIANO_ROLL_SCREENSHOT", {});
    if (screenshot.isNotEmpty() && juce::File::isAbsolutePath(screenshot))
    {
        const auto file = juce::File(screenshot);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto stream = file.createOutputStream();
        const auto area = getLocalArea(&headers, keys.getBounds()).withX(0).withWidth(getWidth());
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(area), *stream))
            return false;
    }
    const juce::Point<float> boxBegin(note.x, note.y - 3.0f),
        boxEnd(static_cast<float>(pianoRoll.xAtBeat(noteBeat + 0.7)), note.y + 4.0f);
    const auto boxEvent = [&](juce::Point<float> point, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0,
            &pianoRoll, &pianoRoll, now, boxBegin, now, 1, dragged);
    };
    pianoRoll.mouseDown(boxEvent(boxBegin, false));
    pianoRoll.mouseDrag(boxEvent(boxEnd, true));
    pianoRoll.mouseUp(boxEvent(boxEnd, true));
    constexpr auto ctrl = juce::ModifierKeys::ctrlModifier;
    if (!pianoRoll.keyPressed(juce::KeyPress('X', ctrl, 0)) || !session.arrangement().midiClips.front().pattern->notes.empty() ||
        !pianoRoll.keyPressed(juce::KeyPress('V', ctrl, 0)) || session.arrangement().midiClips.front().pattern->notes != pair.pattern->notes ||
        !session.undo() || !session.undo() || !session.undo() || session.arrangement().midiClips.front().pattern->notes != notes)
        return false;
    midiEdited();
    timeline.selectMidi(clip.id, index);
    copyClip();
    session.seek(45);
    paste();
    auto twoClips = session.arrangement().midiClips;
    if (twoClips.size() != 2)
        return false;
    const auto& extra = twoClips.back();
    const auto extraX = static_cast<float>(timeline.xAt(extra.beat * 60 / project.bpm) + 18);
    const auto headerY = static_cast<float>(timeline.trackTop(index) + timeline.trackHeight(index) / 2);
    const juce::Point<float> groupClick(extraX, headerY);
    const auto controlClick = juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), groupClick,
        juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0,
        &timeline, &timeline, now, groupClick, now, 1, false);
    timeline.selectMidi(clip.id, index);
    timeline.mouseDown(controlClick);
    timeline.mouseUp(controlClick);
    if (timeline.midiSelection().size() != 2 || !enabledCommand(editCutClips)) return false;
    runCommand(editCutClips);
    if (!session.arrangement().midiClips.empty()) return false;
    session.seek(50);
    paste();
    const auto pastedGroup = session.arrangement().midiClips;
    if (pastedGroup.size() != 2 || pastedGroup.front().beat != session.arrangement().timing().quarterAtTime(50) ||
        pastedGroup.back().beat - pastedGroup.front().beat != extra.beat - clip.beat ||
        !session.undo() || !session.undo() || session.arrangement().midiClips != twoClips)
        return false;
    midiEdited();
    const auto other = std::find_if(twoClips.begin(), twoClips.end(), [&](const MidiClip& part) { return part.id != clip.id; });
    if (other == twoClips.end())
        return false;
    timeline.selectMidi(clip.id, index);
    const auto secondX = pianoRoll.xAtBeat(other->beat + 0.75);
    const juce::Point<float> secondNote(static_cast<float>(secondX + 2), note.y);
    const auto secondEvent = [&](juce::ModifierKeys mods) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), secondNote, mods,
            0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, secondNote, now, 1, false);
    };
    pianoRoll.mouseDown(secondEvent(juce::ModifierKeys::leftButtonModifier));
    pianoRoll.mouseUp(secondEvent({}));
    if (pianoRollClip != other->id || !findMidiClip(other->id) || findMidiClip(other->id)->pattern->notes.size() != 2 ||
        findMidiClip(clip.id)->pattern->notes != notes || !session.undo() || !session.undo() ||
        session.arrangement().midiClips.size() != 1)
        return false;
    pianoRoll.resizeHeight(370);
    if (pianoRoll.getHeight() != 370 || pitches->getHeight() != 370 || pianoRoll.getBottom() != timeline.trackTop(index + 1))
        return false;
    timeline.setRowHeight(index, compactTrackHeight);
    fitTimeline();
    const juce::Point<int> speaker(timeline.xAt(clip.beat * 60 / project.bpm) + 7, timeline.trackTop(index) + 40);
    const auto muteEvent = [&](juce::Point<int> at, juce::ModifierKeys mods, bool dragged = false) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), mods,
            0, 0, 0, 0, 0, &timeline, &timeline, now, speaker.toFloat(), now, 1, dragged);
    };
    const auto press = muteEvent(speaker, juce::ModifierKeys::leftButtonModifier);
    const auto release = muteEvent(speaker, {});
    if (timeline.tooltipAt(speaker) != "Mute Pattern")
        return false;
    timeline.mouseDown(press);
    timeline.mouseUp(release);
    const auto muted = session.arrangement().midiClips.front();
    if (!muted.muted || muted.beat != clip.beat || muted.pattern->notes != notes ||
        timeline.tooltipAt(speaker) != "Unmute Pattern")
        return false;
    timeline.mouseDown(press);
    const auto away = speaker.translated(24, 0);
    timeline.mouseDrag(muteEvent(away, juce::ModifierKeys::leftButtonModifier, true));
    timeline.mouseUp(muteEvent(away, {}, true));
    if (!session.arrangement().midiClips.front().muted || !session.undo() ||
        session.arrangement().midiClips.front().muted)
        return false;
    closePianoRoll();
    timeline.mouseDoubleClick(press);
    if (keys.isVisible() || timeline.trackTop(index + 1) != timeline.pianoRollTop(index) ||
        connectorAt(ownerHeader, ownerHeader.getHeight() - 3) == linkColour)
        return false;
    const auto clickClip = muteEvent(speaker.translated(24, 0), juce::ModifierKeys::leftButtonModifier);
    timeline.mouseDoubleClick(clickClip);
    if (!keys.isVisible() || pianoRollClip != clip.id) return false;
    timeline.mouseDoubleClick(clickClip);
    if (keys.isVisible() || timeline.trackTop(index + 1) != timeline.pianoRollTop(index) ||
        !findMidiClip(clip.id)) return false;
    timeline.selectMidi(clip.id, index);
    if (!keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) || findMidiClip(clip.id) ||
        !session.undo() || !findMidiClip(clip.id))
        return false;
    constexpr auto gapMods = juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier;
    const juce::KeyPress gapShortcut('G', gapMods, 0);
    if (keyPressed(gapShortcut))
        return false;
    changeRange({1, 2});
    if (!keyPressed(gapShortcut) || !findMidiClip(clip.id) || findMidiClip(clip.id)->beat != clip.beat + 2 ||
        !session.undo() || !findMidiClip(clip.id) || findMidiClip(clip.id)->beat != clip.beat)
        return false;
    const auto snapBefore = timeline.snapDivision;
    timeline.snapDivision.reset();
    const auto from = juce::Point<int>{timeline.xAt(0.75), timeline.trackTop(index) + 12};
    const auto to = juce::Point<int>{timeline.xAt(1.25), timeline.trackTop(index + 1) + 12};
    const auto rangeEvent = [&](juce::Point<int> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
            juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier,
            0, 0, 0, 0, 0, &timeline, &timeline, now, from.toFloat(), now, 1, dragged);
    };
    timeline.mouseDown(rangeEvent(from, false));
    timeline.mouseDrag(rangeEvent(to, true));
    timeline.mouseUp(rangeEvent(to, true));
    timeline.snapDivision = snapBefore;
    if (!timeline.hasEditRange() || timeline.rangeTracks.size() != 2 || session.arrangement().range != TimeRange{1, 2} ||
        !keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) || timeline.hasEditRange())
        return false;
    showMidiEventList(clip.id);
    auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* events = dialog ? dynamic_cast<MidiEventListView*>(dialog->getContentComponent()) : nullptr;
    if (!events) return false;
    auto* type = findSettingsControl<juce::ComboBox>(*events, "Event type");
    auto* beatField = findSettingsControl<juce::TextEditor>(*events, "Beat in pattern");
    auto* addEvent = findSettingsControl<juce::TextButton>(*events, "Add");
    auto* applyEvents = findSettingsControl<juce::TextButton>(*events, "Apply");
    if (!type || !beatField || !addEvent || !applyEvents) return false;
    type->setSelectedId(3, juce::sendNotificationSync);
    auto* pedalValue = findSettingsControl<juce::TextEditor>(*events, "Pedal value");
    if (!pedalValue) return false;
    beatField->setText("0.125", false);
    pedalValue->setText("127", false);
    addEvent->onClick();
    type->setSelectedId(4, juce::sendNotificationSync);
    auto* bendValue = findSettingsControl<juce::TextEditor>(*events, "Pitch bend value");
    if (!bendValue) return false;
    beatField->setText("0.25", false);
    bendValue->setText("256", false);
    addEvent->onClick();
    type->setSelectedId(5, juce::sendNotificationSync);
    auto* programNumber = findSettingsControl<juce::TextEditor>(*events, "Program number (0-127)");
    auto* eventChannel = findSettingsControl<juce::TextEditor>(*events, "MIDI channel");
    if (!programNumber || !eventChannel) return false;
    beatField->setText("0.375", false);
    eventChannel->setText("10", false);
    programNumber->setText("64", false);
    addEvent->onClick();
    const auto previewFolder = juce::SystemStats::getEnvironmentVariable("UDAW_MIDI_PROCESSING_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(previewFolder))
    {
        const juce::File folder(previewFolder);
        if (folder.createDirectory().failed()) return false;
        auto stream = folder.getChildFile("program-change.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(events->createComponentSnapshot(events->getLocalBounds()), *stream))
            return false;
    }
    applyEvents->onClick();
    const auto eventEdit = findMidiClip(clip.id);
    const std::vector<MidiControl> expectedControls {{0.125, 0xb0, 64, 127}, {0.25, 0xe0, 0, 66}, {0.375, 0xc9, 64}};
    if (!eventEdit || eventEdit->pattern->controls != expectedControls ||
        !session.undo() || !findMidiClip(clip.id)->pattern->controls.empty()) return false;
    changeRange({});
    const auto existingMarkers = session.arrangement().markers;
    const auto markerCount = existingMarkers.size();
    double sectionStart = 1.0;
    for (const auto& marker : existingMarkers)
        sectionStart = std::max(sectionStart, marker.end.value_or(marker.time) + 1.0);
    editMarker({{}, sectionStart, sectionStart + 0.25});
    auto* namingWindow = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* namingForm = namingWindow ? dynamic_cast<RecordingEditDialog*>(namingWindow->getContentComponent()) : nullptr;
    if (!namingForm) return false;
    auto* sectionName = findSettingsControl<SettingsTextEditor>(*namingForm, "Name");
    auto* saveName = findSettingsControl<juce::TextButton>(*namingForm, "Save");
    if (!sectionName || !saveName) return false;
    saveName->onClick();
    if (!namingWindow->isCurrentlyModal() || session.arrangement().markers.size() != markerCount) return false;
    sectionName->setText("Section list A", false);
    saveName->onClick();
    if (session.arrangement().markers.size() != markerCount + 1) return false;
    session.setMarker({"Section list B", sectionStart + 0.5, sectionStart + 0.75});
    showSongSections();
    auto* sections = sectionsWindow ? dynamic_cast<SongSectionsView*>(sectionsWindow->getContentComponent()) : nullptr;
    if (!sections || !sectionsWindow->isVisible() || sectionsWindow->isCurrentlyModal()) return false;
    auto* moveLater = findSettingsControl<juce::TextButton>(*sections, "Move later");
    auto* goTo = findSettingsControl<juce::TextButton>(*sections, "Go to section");
    auto* sectionList = findSettingsControl<juce::ListBox>(*sections);
    if (!moveLater || !goTo || !sectionList) return false;
    const auto firstSection = static_cast<int>(std::count_if(existingMarkers.begin(), existingMarkers.end(),
        [](const auto& marker) { return marker.end.has_value(); }));
    sectionList->selectRow(firstSection);
    if (!moveLater->isEnabled()) return false;
    moveLater->onClick();
    const auto markers = session.arrangement().markers;
    const auto originalSection = std::find_if(markers.begin(), markers.end(), [](const auto& marker) { return marker.name == "Section list A"; });
    if (originalSection == markers.end() || std::abs(originalSection->time - sectionStart - 0.5) > 1e-6) return false;
    auto* openScene = findSettingsControl<juce::TextButton>(*sections, "Open as scene");
    if (!openScene || !openScene->isEnabled()) return false;
    openScene->onClick();
    const auto* launcher = sceneWindow ? dynamic_cast<SceneLauncherView*>(sceneWindow->getContentComponent()) : nullptr;
    if (!launcher || !sceneWindow->isVisible() || launcher->selectedRange() != TimeRange{originalSection->time, *originalSection->end}) return false;
    sceneWindow->setVisible(false);
    goTo->onClick();
    if (std::abs(session.position() - originalSection->time) > 1e-4 || !session.undo() || !session.undo() || !session.undo() ||
        session.arrangement().markers.size() != markerCount) return false;
    sectionsWindow->closeButtonPressed();
    auto moved = findMidiClip(clip.id);
    if (!moved) return false;
    auto second = *moved;
    second.id = juce::Uuid{};
    second.beat = moved->end();
    if (!session.putMidiClip(second)) return false;
    moved->track = following;
    if (!session.editMidiClips({*moved}, {})) return false;
    const std::vector<juce::Uuid> selected {second.id, moved->id};
    timeline.selectMidiMany(selected, index + 1);
    stepHistory(false);
    if (timeline.selectedTrack != index || timeline.midiSelection() != selected) return false;
    stepHistory(true);
    if (timeline.selectedTrack != index + 1 || timeline.midiSelection() != selected) return false;
    removeTrackById(following);
    removeTrackById(project.tracks.back().id);
    if (pianoRoll.isVisible() || !session.arrangement().midiClips.empty()) return false;

    addTrack(true);
    const auto instrument = session.arrangement().tracks.back();
    const auto instrumentIndex = trackIndex(instrument.id);
    const auto sound = studio::buildFactoryTrackPatch(0);
    if (!session.applyTrackPatch(instrument.id, sound, session.revision())) return false;
    openPianoRoll(instrumentIndex, {}, 2.0);
    auto* instrumentViewButton = dynamic_cast<TrackIcon*>(childWithTitle(keys, "Drum grid"));
    if (!instrumentViewButton || pianoRoll.isDrumGrid()) return false;
    instrumentViewButton->onClick();
    const auto savedDrumView = decodeProjectView(encodeProjectView(projectView()));
    if (savedDrumView.pianoDrumGrid != true) return false;
    instrumentViewButton->onClick();
    const auto savedKeysView = decodeProjectView(encodeProjectView(projectView()));
    if (savedKeysView.pianoDrumGrid != false || pianoRoll.isDrumGrid()) return false;
    pianoRoll.restoreView(savedDrumView.pianoDivision, savedDrumView.pianoScroll, savedDrumView.pianoDrumGrid);
    if (!pianoRoll.isDrumGrid()) return false;
    const auto trackCount = session.arrangement().tracks.size();
    DrumSteps design;
    design.rows[0][0].velocity = 94;
    if (!placeDrumDesign(design, {}, instrument.id, session.revision())) return false;
    const auto withGroove = session.arrangement();
    if (withGroove.tracks.size() != trackCount || withGroove.tracks.back().drumKit ||
        withGroove.tracks.back().synth != sound.synth || withGroove.midiClips.back().track != instrument.id ||
        withGroove.midiClips.back().pattern->notes.size() != 1 ||
        withGroove.midiClips.back().pattern->notes.front().key != 36) return false;
    removeTrackById(instrument.id);

    runCommand(trackAddDrums);
    const auto drums = session.arrangement().tracks.back();
    const auto drumIndex = trackIndex(drums.id);
    auto* viewButton = dynamic_cast<TrackIcon*>(childWithTitle(keys, "Piano roll"));
    auto* toolsButton = dynamic_cast<TrackIcon*>(childWithTitle(keys, "Drum tools"));
    if (!drums.isMidi || !drums.drumKit || drumIndex < 0 || pianoRollOwner != drums.id ||
        !pianoRoll.isVisible() || pianoRollClip || !viewButton || !viewButton->isVisible() ||
        !toolsButton || !toolsButton->isVisible() || !session.arrangement().midiClips.empty()) return false;
    {
        int x = patternName->getX();
        for (const auto* label : {"Note grid", "Quantize", "MIDI note tools", "Delete note", "Piano roll", "Drum tools"})
        {
            const auto* icon = dynamic_cast<TrackIcon*>(childWithTitle(keys, label));
            if (!icon || icon->getBounds() != juce::Rectangle<int>(x, snap->getY(), 20, 20)) return false;
            x += 21;
        }
        if (toolsButton->getRight() > pitches->getX() - 12 || snap->getTooltip().isEmpty()) return false;
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_ROLL_ICONS", {});
        if (path.isNotEmpty())
        {
            juce::FileOutputStream stream{juce::File(path)};
            if (!juce::PNGImageFormat().writeImageToStream(keys.createComponentSnapshot(keys.getLocalBounds()), stream)) return false;
        }
    }
    openPianoRoll(drumIndex, {}, 2.0);
    if (!pianoRollClip) return false;
    auto groove = findMidiClip(*pianoRollClip);
    if (!groove || groove->track != drums.id || groove->name != "Drum pattern") return false;
    const auto drumX = static_cast<float>(pianoRoll.xAtBeat(groove->beat + 0.25) + 2);
    const auto rowHeight = static_cast<float>(pitches->getViewedComponent()->getHeight() / drumNotes.size());
    if (rowHeight <= 18.0f) return false;
    const juce::Point<float> kick(drumX, rowHeight * 0.5f), snare(drumX, rowHeight * 1.5f);
    const auto drumEvent = [&](juce::Point<float> point, juce::ModifierKeys mods, bool dragged = false) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, mods,
            0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, kick, now, 1, dragged);
    };
    pianoRoll.mouseDown(drumEvent(kick, juce::ModifierKeys::leftButtonModifier));
    pianoRoll.mouseUp(drumEvent(kick, {}));
    groove = findMidiClip(groove->id);
    if (!groove || groove->pattern->notes != std::vector<MidiNote>{{0.25, 0.25, 36, 100, 10}}) return false;
    pianoRoll.mouseDown(drumEvent(kick, juce::ModifierKeys::leftButtonModifier));
    pianoRoll.mouseDrag(drumEvent(snare, juce::ModifierKeys::leftButtonModifier, true));
    pianoRoll.mouseUp(drumEvent(snare, {}, true));
    groove = findMidiClip(groove->id);
    if (!groove || groove->pattern->notes != std::vector<MidiNote>{{0.25, 0.25, 38, 100, 10}}) return false;
    auto offGrid = std::make_shared<MidiPattern>(*groove->pattern);
    offGrid->notes.push_back({0.61, 0.09, 57, 73, 10});
    groove->pattern = offGrid;
    if (!session.putMidiClip(*groove)) return false;
    midiEdited();
    const auto revision = session.revision();
    const auto drumRowsHeight = pitches->getViewedComponent()->getHeight();
    viewButton->onClick();
    if (pitches->getViewedComponent()->getHeight() <= drumRowsHeight) return false;
    viewButton->onClick();
    if (pitches->getViewedComponent()->getHeight() != drumRowsHeight ||
        findMidiClip(groove->id)->pattern->notes != offGrid->notes || session.revision() != revision) return false;
    pianoRoll.mouseDown(drumEvent(snare, juce::ModifierKeys::rightButtonModifier));
    if (!juce::PopupMenu::dismissAllActiveMenus() || session.revision() != revision) return false;
    close->onClick();
    if (pianoRoll.isVisible() || pianoRollOwner || findMidiClip(groove->id)->pattern->notes != offGrid->notes) return false;
    openDrumEditor(drumIndex);
    if (!pianoRoll.isVisible() || !pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) || pianoRoll.isVisible()) return false;
    removeTrackById(drums.id);
    return !pianoRoll.isVisible() && session.arrangement().midiClips.empty();
}

bool Editor::testAutoScoreLane()
{
    const auto row = session.addTrack();
    if (row < 0) return false;
    const auto id = session.arrangement().tracks[static_cast<size_t>(row)].id;
    auto notes = std::make_shared<const AutoScore>(AutoScore{
        {0.125, 0.375, 40}, {0.5, 1.0, 45}, {1.0, 1.125, 54}, {1.25, 1.5, 53}, {1.75, 2.5, 64}
    });
    if (!session.setAutoScore(id, notes, session.revision())) return false;
    midiEdited();
    selectTrack(row);
    const auto found = autoScoreHeaders.find(id);
    const auto bounds = timeline.autoScoreBounds(row);
    if (found == autoScoreHeaders.end() || !found->second->isVisible() || bounds.getHeight() != scoreLane::height ||
        bounds.getY() != timeline.trackTop(row) + timeline.trackHeight(row)) return false;
    auto& header = *found->second;
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_AUTO_SCORE_SCREENSHOT", {});
    if (capture.isNotEmpty() && juce::File::isAbsolutePath(capture))
    {
        viewport.setViewPosition(0, viewport.getViewPositionY());
        scrollTimelineRowsIntoView(bounds.getY(), bounds.getBottom());
        const auto region = getLocalArea(&headers, header.getBounds()).withX(0).withWidth(getWidth());
        auto stream = juce::File(capture).createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(region), *stream)) return false;
    }
    header.close.onClick();
    if (header.isVisible() || !timeline.autoScoreBounds(row).isEmpty() || !enabledCommand(trackShowAutoScore)) return false;
    runCommand(trackShowAutoScore);
    if (!header.isVisible() || timeline.autoScoreBounds(row).isEmpty()) return false;
    runCommand(trackRemoveAutoScore);
    if (autoScoreHeaders.contains(id) || !timeline.autoScoreBounds(row).isEmpty()) return false;
   #if JUCE_WINDOWS
    auto tone = std::make_shared<AudioSource>();
    tone->name = "Track to MIDI fixture";
    tone->rate = 48000;
    tone->samples.setSize(1, 24000);
    for (int i = 0; i < 24000; ++i)
        tone->samples.setSample(0, i, .3f * std::sin(juce::MathConstants<double>::twoPi * 220 * i / tone->rate));
    Session::buildPeaks(*tone);
    int added = -1;
    if (session.pasteClip({tone, 0, 0, .5}, row, .5, added).isNotEmpty() ||
        session.pasteClip({tone, 0, 0, .5}, row, 2, added).isNotEmpty()) return false;
    midiEdited();
    if (!testGuitarTabLane(row, -1, {}, added)) return false;
    const auto before = session.arrangement();
    {
        const auto restoreLanguage = juce::ScopeGuard{[&] { setUiLanguage(appPreferences.language); }};
        const auto fits = [](auto&& self, const juce::Component& view, const juce::String& text) -> bool {
            if (const auto* label = dynamic_cast<const juce::Label*>(&view); label && label->getText() == text)
                return juce::GlyphArrangement::getStringWidthInt(label->getFont(), text) <=
                       label->getWidth() - label->getBorderSize().getLeftAndRight();
            for (auto* child : view.getChildren())
                if (self(self, *child, text)) return true;
            return false;
        };
        for (const auto* language : {"de", "es", "fr", "it", "uk"})
        {
            setUiLanguage(language);
            selectTrack(row);
            runCommand(editTrackToMidi);
            auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
            auto* form = dialog ? dialog->getContentComponent() : nullptr;
            const auto title = tr("Track to MIDI");
            const auto detail = tr("Convert unmuted audio on this track to a new instrument track.");
            if (!form || dialog->getName() != title || !fits(fits, *form, title) || !fits(fits, *form, detail))
            {
                std::fprintf(stderr, "Track to MIDI: %s dialog heading or description did not fit.\n", language);
                return false;
            }
            auto* cancel = findSettingsControl<juce::Button>(*form, tr("Cancel"));
            if (!cancel || !cancel->onClick) return false;
            cancel->onClick();
            if (!dispatchWindowMessagesUntil([] { return !juce::Component::getCurrentlyModalComponent(); })) return false;
        }
    }
    const auto menuAudit = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_MENUS_AUDIT", {});
    if (juce::File::isAbsolutePath(menuAudit))
    {
        const juce::File output(menuAudit);
        if (output.createDirectory().failed()) return false;
        const auto scheme = appPreferences.colourScheme;
        const auto mixerWasOpen = mixerOpen;
        const auto compact = mixerView.isStripCompact(row);
        const juce::ScopeGuard restore{[&] {
            juce::PopupMenu::dismissAllActiveMenus();
            setUiLanguage(appPreferences.language);
            useColourScheme(scheme);
            mixerView.setStripWidth(row, compact);
            setMixerVisible(mixerWasOpen, false);
            resized();
            selectTrack(row);
        }};
        const auto dismiss = [] {
            auto* popup = juce::Component::getCurrentlyModalComponent();
            if (!popup) return false;
            popup->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            return dispatchWindowMessagesUntil([] { return !juce::Component::getCurrentlyModalComponent(); });
        };
        setMixerVisible(true, false);
        resized();
        updateControls();
        mixerView.setStripWidth(row, true);
        auto* pane = dynamic_cast<juce::Viewport*>(mixerView.getChildComponent(0));
        auto* strips = pane ? pane->getViewedComponent() : nullptr;
        juce::Component::SafePointer<juce::Component> strip = strips ? strips->getChildComponent(row) : nullptr;
        if (!strip || !strip->isShowing() || !strip->getWantsKeyboardFocus()) return false;
        strip->grabKeyboardFocus();
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            if (!strip || !strip->hasKeyboardFocus(false)) return false;
            if (attempt % 2 == 0)
                SendMessageW(static_cast<HWND>(getPeer()->getNativeHandle()), WM_KEYDOWN, VK_APPS, 1);
            else if (!keyPressed(juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)))
                return false;
            if (!dismiss() || !dispatchWindowMessagesUntil([&] { return strip && strip->hasKeyboardFocus(false); }))
            {
                std::fprintf(stderr, "Mixer lost keyboard focus on invocation %d.\n", attempt);
                return false;
            }
        }
        using Scheme = AppPreferences::ColourScheme;
        for (const auto theme : {Scheme::oceanBlue, Scheme::windowsLight})
        {
            useColourScheme(theme);
            for (const auto* language : {"en", "de", "es", "fr", "it", "uk"})
            {
                setUiLanguage(language);
                const auto prefix = juce::String(language) + (theme == Scheme::oceanBlue ? "-dark-" : "-light-");
                const auto captureMenu = [&](int owner, bool mixer, const char* suffix) {
                    showTrackMenu(owner, mixer);
                    auto* popup = juce::Component::getCurrentlyModalComponent();
                    if (!popup || popup->getLocalBounds().isEmpty()) return false;
                    auto file = output.getChildFile(prefix + suffix).createOutputStream();
                    return file && file->setPosition(0) && file->truncate().wasOk() &&
                        juce::PNGImageFormat().writeImageToStream(popup->createComponentSnapshot(popup->getLocalBounds()), *file) &&
                        dismiss();
                };
                if (!captureMenu(row, false, "track.png") || !captureMenu(row, true, "mixer.png") ||
                    !captureMenu(-1, false, "master.png") || !captureMenu(MixerView::backgroundChannel, false, "add.png"))
                    return false;
            }
        }
        if (session.revision() != before.revision) return false;
    }
    const auto capturePath = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_MIDI_SCREENSHOTS", {});
    auto snapshot = [&](juce::Component& component, const char* name) {
        if (!juce::File::isAbsolutePath(capturePath)) return true;
        auto stream = juce::File(capturePath).getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
               juce::PNGImageFormat().writeImageToStream(component.createComponentSnapshot(component.getLocalBounds()), *stream);
    };
    if (capturePath.isNotEmpty())
    {
        const auto captureTrack = [&](int owner, bool mixerStrip, const char* file) {
            showTrackMenu(owner, mixerStrip);
            auto* popup = juce::Component::getCurrentlyModalComponent();
            if (!popup || !snapshot(*popup, file)) return false;
            juce::PopupMenu::dismissAllActiveMenus();
            return dispatchWindowMessagesUntil([] { return !juce::Component::getCurrentlyModalComponent(); });
        };
        if (!captureTrack(row, false, "Track-menu.png") || !captureTrack(row, true, "Mixer-menu.png") ||
            !captureTrack(-1, false, "Master-menu.png")) return false;
        selectTrack(row);
    }
    for (bool cancel : {true, false})
    {
        selectTrack(row);
        if (!enabledCommand(editTrackToMidi)) return false;
        runCommand(editTrackToMidi);
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!dialog || dialog->getName() != tr("Track to MIDI")) return false;
        auto* form = dialog->getContentComponent();
        if (!form || !snapshot(*form, "Track-to-MIDI.png")) return false;
        auto* action = findSettingsControl<juce::Button>(*form, cancel ? "Cancel" : "Convert");
        if (!action || !action->isEnabled() || !action->onClick) return false;
        action->onClick();
        if (!dispatchWindowMessagesUntil([this] { return !stretchBusy && !juce::Component::getCurrentlyModalComponent(); }))
            return false;
        if (cancel && session.revision() != before.revision) return false;
    }
    const auto converted = session.arrangement();
    if (converted.tracks.size() != before.tracks.size() + 1 || converted.clips.size() != before.clips.size() ||
        converted.midiClips.size() != before.midiClips.size() + 2 || !converted.tracks[row + 1].isMidi) return false;
    const auto destination = converted.tracks[row + 1].id;
    for (const auto& clip : converted.midiClips)
        if (clip.track == destination && (!clip.pattern || clip.pattern->notes.size() != 1 ||
            clip.pattern->notes.front().key != 57)) return false;
    if (!session.undo() || session.arrangement().tracks.size() != before.tracks.size() ||
        !session.redo() || session.arrangement().midiClips.size() != converted.midiClips.size()) return false;
    midiEdited();
    removeTrackById(destination);
    std::puts("Track to MIDI: cancel, conversion, two timed phrases, Undo and Redo passed.");
   #endif
    removeTrackById(id);
    return true;
}

bool Editor::testChordBeatClick()
{
    constexpr double scale = 100;
    constexpr double targetBeat = 4.5;
    const ChordEvent first {4, 0, 0};
    if (!session.setTempoChange(2, TempoChange{2, 124, {6, 8}}) || !session.setChord(first))
        return false;
    const auto project = session.arrangement();
    const auto gridPixel = juce::roundToInt(project.timing().timeAtQuarter(targetBeat) * scale);
    chordLane.update(project, scale, 0);
    const juce::Point<float> point(static_cast<float>(gridPixel), 10.0f);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &chordLane, &chordLane, now, point, now, 2, false);
    chordLane.mouseDoubleClick(click);
    auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* form = dialog ? dynamic_cast<ChordForm*>(dialog->getContentComponent()) : nullptr;
    if (!form)
        return false;
    juce::ComboBox* root = nullptr;
    juce::TextButton* apply = nullptr;
    for (auto* child : form->getChildren())
    {
        if (auto* combo = dynamic_cast<juce::ComboBox*>(child); combo && combo->getTitle() == "Chord root")
            root = combo;
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->getButtonText() == "Apply")
            apply = button;
    }
    if (!root || !apply)
    {
        dialog->exitModalState(0);
        return false;
    }
    root->setSelectedId(3, juce::dontSendNotification);
    apply->onClick();
    const std::vector<ChordEvent> expected {first, {targetBeat, 2, 0}};
    if (session.arrangement().chords != expected || !session.undo() || !session.undo() || !session.undo())
        return false;
    fitTimeline();
    return true;
}
}
