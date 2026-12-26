#include "../../Editor/Editor.h"
#include "../../GuitarTabLane.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
#if JUCE_WINDOWS
bool Editor::testGuitarTabLane(int row, int other, std::optional<juce::Uuid> midi, int audio)
{
    const auto failed = [](int line) {
        std::fprintf(stderr, "Inline Guitar tabs failed at GuitarTabLaneTests.cpp:%d\n", line);
        return false;
    };
    const auto revision = session.revision();
    if (midi)
    {
        timeline.selectMidi(*midi, row);
        showMidiMenu(row, midi, 0);
    }
    else
    {
        timeline.select(audio, row);
        showClipMenu(juce::Desktop::getMousePosition());
    }
    juce::Component::SafePointer<juce::Component> popup(juce::Component::getCurrentlyModalComponent());
    if (!popup) return failed(__LINE__);
    popup->exitModalState(trackGuitarTabs);
    if (!dispatchWindowMessagesUntil([&] { return !popup && guitarTabsVisible(row); })) return failed(__LINE__);
    const auto id = timeline.trackId(row);
    auto* lane = guitarTabLanes.at(id).get();
    const auto ready = [&] { return guitarTabsVisible(row) && lane->ready(); };
    if (!dispatchWindowMessagesUntil(ready) || !checkedCommand(trackGuitarTabs) ||
        juce::Component::getCurrentlyModalComponent() || revision != session.revision()) return failed(__LINE__);

    const auto area = timeline.guitarTabBounds(row);
    auto& strip = lane->header;
    if (area.getY() != timeline.trackTop(row) + timeline.trackHeight(row) || area.getHeight() != 175 ||
        !strip.isVisible() || strip.getY() + viewport.getViewPositionY() != area.getY() ||
        strip.getHeight() != area.getHeight()) return failed(__LINE__);
    auto* sheet = dynamic_cast<juce::Button*>(strip.findChildWithID("guitar-tab-sheet"));
    auto* refresh = dynamic_cast<juce::Button*>(strip.findChildWithID("guitar-tab-refresh"));
    auto* hide = dynamic_cast<juce::Button*>(strip.findChildWithID("guitar-tab-hide"));
    auto* mode = strip.findChildWithID("guitar-tab-mode");
    if (!sheet || !sheet->isEnabled() || !refresh || !hide || !mode || mode->isVisible() == midi.has_value() ||
        sheet->getRight() + 1 != refresh->getX() || refresh->getRight() + 1 != hide->getX()) return failed(__LINE__);
    for (auto* action : {sheet, refresh, hide})
        if (action->getWidth() != 20 || action->getHeight() != 20 || action->getY() != 13) return failed(__LINE__);

    if (midi)
    {
        selectTrack(other);
        if (checkedCommand(trackGuitarTabs)) return failed(__LINE__);
        strip.select();
        if (timeline.selectedTrack != row || hasIndividualLaneFocus()) return failed(__LINE__);
        const auto link = [&] {
            const int x = trackLaneBadgeBounds(laneBadgeCentre, appPreferences.smallTrackIcons).getCentreX();
            return strip.createComponentSnapshot(strip.getLocalBounds()).getPixelAt(x, strip.getHeight() - 5);
        };
        const auto before = link();
        toggleTrackPianoRoll(row);
        if (timeline.pianoRollRow() != row || timeline.pianoRollTop(row) != area.getBottom() || link() == before)
            return failed(__LINE__);
        closePianoRoll();
        if (link() != before) return failed(__LINE__);
    }
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_GUITAR_TABS_IMAGES", {});
    if (juce::File::isAbsolutePath(directory))
    {
        // A short workspace with Mixer visible can only fit part of the
        // parent and the lane. Capture both together, then restore the fixture.
        const auto original = getBounds();
        const auto restore = juce::ScopeGuard{[&] { setBounds(original); }};
        if (viewport.getViewHeight() < area.getHeight() + timeline.trackHeight(row))
            setSize(getWidth(), getHeight() + area.getHeight() + timeline.trackHeight(row));
        viewport.setViewPosition(0, viewport.getViewPositionY());
        scrollTimelineRowsIntoView(timeline.trackTop(row), area.getBottom());
        const auto region = getLocalArea(&headers, strip.getBounds()).withX(0).withWidth(getWidth())
                                .expanded(0, timeline.trackHeight(row)).withTrimmedBottom(timeline.trackHeight(row));
        auto stream = juce::File(directory).getChildFile(midi ? "inline-midi.png" : "inline-audio.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(region), *stream)) return failed(__LINE__);
    }

    {
        const auto original = getBounds();
        const auto restore = juce::ScopeGuard{[&] { setBounds(original); }};
        setSize(getWidth(), getHeight() + 560);
        if (!strip.findChildWithID("guitar-tab-position")) return failed(__LINE__);
        strip.changePosition(5);
        if (!dispatchWindowMessagesUntil(ready)) return failed(__LINE__);
        strip.select();
        runCommand(trackMusicScore);
        if (!musicScoreVisible(row) || !checkedCommand(trackMusicScore) || !lane->scoreReady() ||
            !lane->scoreHeader.isVisible() || timeline.musicScoreBounds(row).getBottom() !=
                timeline.guitarTabBounds(row).getY()) return failed(__LINE__);
        if (midi) toggleTrackPianoRoll(row);
        if (!testInlineOrder(row)) return failed(__LINE__);
        if (juce::File::isAbsolutePath(directory))
        {
            viewport.setViewPosition(0, viewport.getViewPositionY());
            scrollTimelineRowsIntoView(timeline.trackTop(row), timeline.guitarTabBounds(row).getBottom());
            const auto region = getLocalArea(&headers, lane->scoreHeader.getBounds()).withX(0).withWidth(getWidth())
                                    .withHeight(lane->scoreHeader.getHeight() + strip.getHeight());
            auto stream = juce::File(directory).getChildFile(midi ? "score-midi.png" : "score-audio.png").createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(region), *stream)) return failed(__LINE__);
        }
        if (midi) closePianoRoll();
        toggleGuitarTabs(row);
        if (guitarTabsVisible(row) || !musicScoreVisible(row) || !lane->scoreReady()) return failed(__LINE__);
        toggleGuitarTabs(row);
        toggleMusicScore(row);
        if (musicScoreVisible(row) || !dispatchWindowMessagesUntil(ready)) return failed(__LINE__);
    }
    if (midi)
    {
        strip.change(1, 2, false);
        if (lane->ready() || !dispatchWindowMessagesUntil(ready)) return failed(__LINE__);
        sheet->onClick();
        auto* window = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!window || !window->getContentComponent() || window->getContentComponent()->getComponentID() != "guitar-tabs")
            return failed(__LINE__);
        juce::Component::SafePointer<juce::DialogWindow> showing(window);
        auto* copy = window->getContentComponent()->findChildWithID("guitar-tab-copy");
        if (!copy || !dispatchWindowMessagesUntil([&] { return showing && copy->isEnabled(); })) return failed(__LINE__);
        window->exitModalState(0);
        if (!dispatchWindowMessagesUntil([&] { return !showing; })) return failed(__LINE__);
    }
    refresh->onClick();
    if (!dispatchWindowMessagesUntil(ready)) return failed(__LINE__);
    hide->triggerClick();
    if (!dispatchWindowMessagesUntil([&] { return !guitarTabsVisible(row); }) ||
        !timeline.guitarTabBounds(row).isEmpty() || checkedCommand(trackGuitarTabs)) return failed(__LINE__);
    runCommand(trackMusicScore);
    if (!dispatchWindowMessagesUntil([&] {
            return musicScoreVisible(row) && guitarTabLanes.at(id)->scoreReady();
        }) || guitarTabsVisible(row)) return failed(__LINE__);
    runCommand(trackMusicScore);
    if (musicScoreVisible(row)) return failed(__LINE__);
    runCommand(trackGuitarTabs);
    if (!guitarTabsVisible(row)) return failed(__LINE__);
    runCommand(trackGuitarTabs); // Close with a worker still queued.
    timeline.select(-1, row);
    if (guitarTabsVisible(row) || revision != session.revision()) return failed(__LINE__);
    return true;
}
#endif
}
