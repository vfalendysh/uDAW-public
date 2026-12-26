#include "../../Editor/Editor.h"
#include "../../ProjectFiles.h"

namespace studio::app
{
bool Editor::testSmoothAnimation()
{
    if (appPreferences.smoothAnimation || !mixerOpen || timeline.trackCount() == 0)
        return false;
    const auto oldTrackHeight = timeline.trackHeight(0);
    const auto oldMixerHeight = mixerView.getHeight();
    appPreferences.smoothAnimation = true;
    setTrackViewHeight(0, collapsedTrackHeight);
    setMixerVisible(false, true);
    if (!trackMotions.contains(timeline.trackId(0)) || !mixerMotion)
        return false;
    animateLayout(mixerMotion->started + LayoutMotion::durationMs / 2.0);
    if (timeline.trackHeight(0) <= oldTrackHeight || timeline.trackHeight(0) >= collapsedTrackHeight ||
        !mixerView.isVisible() || mixerView.getHeight() <= 0 || mixerView.getHeight() >= oldMixerHeight || checkedCommand(viewMixer))
        return false;
    finishLayoutAnimation();
    if (timeline.trackHeight(0) != collapsedTrackHeight || mixerView.isVisible())
        return false;
    appPreferences.smoothAnimation = false;
    setTrackViewHeight(0, oldTrackHeight);
    setMixerVisible(true);
    resized();
    return mixerView.isVisible() && mixerView.getHeight() == oldMixerHeight && mixerView.hasAlignedButtons();
}

bool Editor::testProjectHistory(const juce::File& file)
{
    if (session.saveProject(file).isNotEmpty() || !openProject(file)) return false;
    runCommand(viewProjectHistory);
    if (!checkedCommand(viewProjectHistory) || projectHistory.getRight() != getWidth()) return false;
    juce::ListBox* milestones = nullptr;
    juce::TextButton* restore = nullptr;
    juce::TextButton* editTab = nullptr;
    for (auto* control : projectHistory.getChildren())
    {
        if (auto* list = dynamic_cast<juce::ListBox*>(control)) milestones = list;
        if (auto* button = dynamic_cast<juce::TextButton*>(control); button && button->getButtonText() == "Restore") restore = button;
        if (auto* button = dynamic_cast<juce::TextButton*>(control); button && button->getButtonText() == "Edit History") editTab = button;
    }
    if (!milestones || !restore || !editTab || restore->isEnabled()) return false;
    if (!saveNamedMilestone("Base mix", "Fixture")) return false;
    const auto original = milestoneBase;
    const auto oldTempo = session.arrangement().bpm;
    const auto newTempo = oldTempo == 121 ? 122 : 121;
    session.setTempo(newTempo);
    if (!restore->isEnabled() || milestones->getSelectedRow() != 0) return false;
    const auto revision = session.revision();
    const auto historySettings = session.projectSettingsRevision();
    const auto editHistory = session.editHistorySince(std::numeric_limits<uint64_t>::max(), historySettings);
    if (!editHistory || editHistory->current == 0 || session.snapshotAtEdit(editHistory->current, revision + 1, historySettings))
        return false;
    auto historical = session.snapshotAtEdit(editHistory->current - 1, revision, historySettings);
    const auto separate = file.getParentDirectory().getSiblingFile("History copy").getChildFile(projectFiles::manifest);
    PreparedProject milestone;
    if (!historical || historical->project.bpm != oldTempo ||
        Session::savePreparedProject(*historical, separate, true, {}, nullptr, ProjectSaveMode::portable, {}).isNotEmpty() ||
        Session::prepareMilestone(file, original, milestone).isNotEmpty() || milestone.arrangement.bpm != oldTempo ||
        session.revision() != revision || session.arrangement().bpm != newTempo || projectFile != file)
        return false;
    restore->onClick();
    const auto entries = Session::projectMilestones(file);
    const auto checkpoint = std::find_if(entries.begin(), entries.end(), [&](const auto& item) { return item.id != original; });
    if (entries.size() != 2 || checkpoint == entries.end() || checkpoint->parent != original ||
        checkpoint->name != "Before restoring Base mix" || session.arrangement().bpm != oldTempo ||
        projectFile != file || !saveButton.getToggleState() || milestoneBase != original)
        return false;
    Session recovered;
    if (recovered.openMilestone(file, checkpoint->id).isNotEmpty() || recovered.arrangement().bpm != newTempo) return false;
    const auto track = session.addTrack();
    if (track < 0) return false;
    session.renameTrack(track, "Rhythm guitar");
    auto mix = session.arrangement().tracks[static_cast<size_t>(track)].mix;
    mix.gain = 0.5f;
    mix.pan = -0.25f;
    session.setTrackMix(track, mix);
    editTab->onClick();
    const auto row = milestones->getSelectedRow();
    const auto tooltip = milestones->getModel()->getTooltipForRow(row);
    if (!tooltip.contains("Changed track settings") || !tooltip.contains("Rhythm guitar") ||
        !tooltip.contains("Gain") || !tooltip.contains("-6.0 dB") || !tooltip.contains("Pan / Balance"))
        return false;
    if (session.saveProject(file).isNotEmpty() || recovered.openProject(file).isNotEmpty()) return false;
    const auto history = recovered.editHistorySince(std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max());
    if (!history) return false;
    const auto& current = history->entries[static_cast<size_t>(history->current)];
    return juce::String(current.label) == "Changed track settings" && current.target == "Rhythm guitar" && current.fields.size() == 2;
}

bool Editor::testSongTimeBarSeeking()
{
    const auto source = std::make_shared<AudioSource>();
    source->rate = 48000;
    source->samples.setSize(1, 48000);
    source->samples.clear();
    int inserted = -1;
    if (session.pasteClip({source, 0, 0, 1}, session.addTrack(), 0, inserted).isNotEmpty()) return false;
    devices.removeAudioCallback(&session);
    const auto previousVisibility = std::exchange(appPreferences.showTransportTimeBar, true);
    const auto previousSnap = snapButton.getToggleState();
    const auto previousDivision = snapNote;
    const juce::ScopeGuard restore{[&] {
        session.stop();
        appPreferences.showTransportTimeBar = previousVisibility;
        snapButton.setToggleState(previousSnap, juce::dontSendNotification);
        snapNote = previousDivision;
        updateSnap();
        devices.addAudioCallback(&session);
        resized();
    }};
    session.stop();
    resized();
    const auto length = session.songLength();
    const auto seekEvent = [&](float fraction, bool drag = false) {
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> point(0.5f + fraction * (songTimeBar.getWidth() - 1), 3.0f);
        const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &songTimeBar, &songTimeBar, now, point, now, 1, drag);
        if (drag) songTimeBar.mouseDrag(event);
        else songTimeBar.mouseDown(event);
    };
    const auto tolerance = 1.0 / session.sampleRate();
    seekEvent(0.25f);
    if (session.isPlaying() || std::abs(session.position() - length * 0.25) > tolerance) return false;
    session.togglePlayback();
    seekEvent(0.75f, true);
    if (!session.isPlaying() || std::abs(session.position() - length * 0.75) > tolerance) return false;

    session.stop();
    bar.seek(length * 0.5);
    if (bar.position != session.position() ||
        songTimeBar.getTooltip() != elapsedTimeText(session.position()) + " / " + elapsedTimeText(length))
        return false;

    const juce::Point<float> start(static_cast<float>(bar.xAt(bar.position)), 3.0f);
    const juce::Point<float> end(static_cast<float>(bar.xAt(length + 1.0)), 3.0f);
    const auto moveOnRuler = [&](juce::Point<float> point, bool drag) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &bar, &bar, now, start, now, 1, drag);
    };
    const auto oldRange = bar.range;
    snapButton.setToggleState(false, juce::dontSendNotification);
    updateSnap();
    bar.mouseDown(moveOnRuler(start, false));
    bar.mouseDrag(moveOnRuler(end, true));
    bar.mouseUp(moveOnRuler(end, true));
    if (bar.position != session.position() || bar.position <= length ||
        songTimeBar.getTooltip().upToFirstOccurrenceOf(" / ", false, false) != elapsedTimeText(bar.position) ||
        bar.range.start != oldRange.start || bar.range.end != oldRange.end)
        return false;
    seekEvent(0.99f);
    if (bar.position <= length || bar.position != session.position()) return false;

    session.setTempo(108);
    snapButton.setToggleState(true, juce::dontSendNotification);
    snapNote = 0;
    updateControls();
    const auto timing = bar.timing();
    const auto fifthBar = timing.timeAtBar(5);
    const auto sixthBar = timing.timeAtBar(6);
    const auto isAtBar = [&](double expected) {
        return std::abs(session.position() - expected) <= tolerance * 0.5 + 1.0e-9 &&
               bar.xAt(bar.position) == bar.xAt(expected);
    };
    const juce::Point<float> nearFifth(static_cast<float>(bar.xAt(fifthBar) + 3), 3);
    bar.mouseDown(moveOnRuler(nearFifth, false));
    if (!isAtBar(fifthBar)) return false;

    const juce::Point<float> fifth(static_cast<float>(bar.xAt(fifthBar)), 3);
    const juce::Point<float> nearSixth(static_cast<float>(bar.xAt(sixthBar) + 3), 3);
    bar.mouseDown(moveOnRuler(fifth, false));
    bar.mouseDrag(moveOnRuler(nearSixth, true));
    bar.mouseUp(moveOnRuler(nearSixth, true));
    if (!isAtBar(sixthBar)) return false;

    const auto canvasPoint = juce::Point<float>(static_cast<float>(timeline.xAt(fifthBar) + 3), 16.0f);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent canvasPress(juce::Desktop::getInstance().getMainMouseSource(), canvasPoint,
        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &timeline, &timeline, now, canvasPoint, now, 1, false);
    timeline.mouseDown(canvasPress);
    if (!isAtBar(fifthBar)) return false;
    seekEvent(0.25f);
    return std::abs(session.position() - bar.position) <= tolerance &&
           std::abs(bar.position - timing.snap(bar.position, 0)) > tolerance && testRulerRangeResize();
}

bool Editor::testRulerRangeResize()
{
    const auto project = std::make_unique<Session>();
    BarRuler ruler;
    ruler.setSize(1000, 32);
    ruler.range = {2, 6};
    ruler.snapDivision = 0;
    project->setRange(ruler.range);
    project->setLoopEnabled(true);
    int commits = 0;
    ruler.rangeChanged = [&](TimeRange range) {
        ++commits;
        project->setRange(range);
        ruler.range = project->arrangement().range;
    };
    const auto mouse = [&](int x, int y, int pressedX, bool moved) {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
            {static_cast<float>(x), static_cast<float>(y)}, juce::ModifierKeys::leftButtonModifier,
            0, 0, 0, 0, 0, &ruler, &ruler, now, {static_cast<float>(pressedX), static_cast<float>(y)}, now, 1, moved);
    };
    const auto dragEdge = [&](int from, int to) {
        constexpr int y = 12;
        const auto before = ruler.range;
        const auto press = mouse(from, y, from, false);
        ruler.mouseMove(press);
        if (ruler.getMouseCursor() != juce::MouseCursor::LeftRightResizeCursor) return false;
        ruler.mouseDown(press);
        ruler.mouseDrag(mouse(to, y, from, true));
        if (project->arrangement().range != before) return false;
        ruler.mouseUp(mouse(to, y, from, true));
        return project->loopEnabled();
    };
    if (!dragEdge(197, 0) || ruler.range != TimeRange{0, 6} ||
        !dragEdge(2, 201) || ruler.range != TimeRange{2, 6} ||
        !dragEdge(603, 801) || ruler.range != TimeRange{2, 8} ||
        !dragEdge(797, 401) || ruler.range != TimeRange{2, 4} ||
        !dragEdge(400, 0) || ruler.range != TimeRange{2, 4} || commits != 4 ||
        !project->undo() || project->arrangement().range != TimeRange{2, 8}) return false;

    ruler.range = project->arrangement().range;
    ruler.snapDivision.reset();
    ruler.offset = 100;
    if (!dragEdge(698, 501) || std::abs(ruler.range.end - 6.03) > 1.0e-9 || ruler.range.start != 2) return false;
    if (!dragEdge(ruler.xAt(ruler.range.end), 0) || !ruler.range.valid() ||
        ruler.range.length() > 0.002 || ruler.range.start != 2) return false;

    ruler.position = ruler.range.start;
    ruler.mouseMove(mouse(ruler.xAt(ruler.position), 3, ruler.xAt(ruler.position), false));
    if (ruler.getMouseCursor() != juce::MouseCursor::NormalCursor) return false;
    ruler.editRuler = false;
    ruler.mouseMove(mouse(ruler.xAt(ruler.range.end), 12, ruler.xAt(ruler.range.end), false));
    return ruler.getMouseCursor() == juce::MouseCursor::NormalCursor;
}

bool Editor::testWorkspaceRestore(const juce::File& file)
{
    const auto modified = file.getLastModificationTime();
    snapNote = 8;
    snapButton.setToggleState(true, juce::dontSendNotification);
    snapMenu.setButtonText(snapLabel(snapNote));
    followButton.setToggleState(false, juce::dontSendNotification);
    timeline.setRowHeight(0, compactTrackHeight);
    timeline.setPianoRollHeight(380);
    mixerView.setMasterSpectrumEnabled(true);
    updateSnap();
    rememberProjectPanels();
    openProject(file);
    return file.getLastModificationTime() == modified && !saveButton.getToggleState() &&
        snapButton.getToggleState() && snapNote == 8 && snapMenu.getButtonText() == "1/8" &&
        timeline.snapDivision && !followButton.getToggleState() &&
        timeline.trackHeight(0) == compactTrackHeight && timeline.pianoRollHeight() == 380 &&
        testMasterEqualizerVisibility() && mixerView.isMasterSpectrumEnabled();
}
}
