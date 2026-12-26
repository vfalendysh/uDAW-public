#include "../../Editor/Editor.h"
#include "../../GuitarTabLane.h"

namespace studio::app
{
#if JUCE_WINDOWS
bool Editor::testInlineOrder(int row)
{
    const auto failed = [](int line) {
        std::fprintf(stderr, "Inline lane order failed at InlineOrderTests.cpp:%d\n", line);
        return false;
    };
    const auto revision = session.revision();
    const auto id = timeline.trackId(row);
    const auto found = guitarTabLanes.find(id);
    if (found == guitarTabLanes.end() || !guitarTabsVisible(row) || !musicScoreVisible(row)) return failed(__LINE__);
    const auto lane = found->second;
    auto& tabs = lane->header;
    auto& score = lane->scoreHeader;
    const auto original = timeline.inlineLanes(row);
    if (original.size() < 2 || original[0].first != "score" || original[1].first != "tabs") return failed(__LINE__);
    const auto previousOrders = timeline.inlineOrders();
    const auto previousScroll = viewport.getViewPosition();
    const auto restore = juce::ScopeGuard{[&] {
        timeline.setInlineOrders(previousOrders);
        viewport.setViewPosition(previousScroll);
    }};
    const auto dragTabs = [&](bool after) {
        const auto target = timeline.musicScoreBounds(row);
        const auto source = timeline.guitarTabBounds(row);
        scrollTimelineRowsIntoView(std::min(source.getY(), target.getY()), std::max(source.getBottom(), target.getBottom()));
        const auto start = trackLaneBadgeBounds(laneBadgeCentre, appPreferences.smallTrackIcons).getCentre();
        const auto drop = tabs.getLocalPoint(&score, juce::Point<int>{start.x, score.getHeight() * (after ? 3 : 1) / 4});
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent drag(juce::Desktop::getInstance().getMainMouseSource(), drop.toFloat(),
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &tabs, &tabs, now, start.toFloat(), now, 1, true);
        mouseDrag(drag);
        mouseUp(drag);

        const auto lanes = timeline.inlineLanes(row);
        if (lanes.size() != original.size() || lanes[after ? 1 : 0].first != "tabs" ||
            lanes[after ? 0 : 1].first != "score" || lanes[0].second.getY() != original[0].second.getY() ||
            lanes[0].second.getBottom() != lanes[1].second.getY() || lanes[1].second.getBottom() != original[1].second.getBottom() ||
            timeline.guitarTabBounds(row) != lanes[after ? 1 : 0].second ||
            timeline.musicScoreBounds(row) != lanes[after ? 0 : 1].second ||
            tabs.getY() + viewport.getViewPositionY() != timeline.guitarTabBounds(row).getY() ||
            score.getY() + viewport.getViewPositionY() != timeline.musicScoreBounds(row).getY()) return false;
        const auto saved = projectView(false);
        const auto order = saved.inlineLaneOrders.find(id);
        if (order == saved.inlineLaneOrders.end()) return false;
        int last = -1;
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            const auto index = order->second.indexOf(lanes[i].first);
            if (index <= last || (i >= 2 && lanes[i] != original[i])) return false;
            last = index;
        }
        return session.revision() == revision;
    };
    if (!dragTabs(false)) return failed(__LINE__);
    if (!dragTabs(true) || timeline.inlineLanes(row) != original) return failed(__LINE__);

    // Removed inserts must not crowd valid lanes out of a saved project.
    const auto current = projectView(false).inlineLaneOrders;
    auto stale = timeline.inlineOrders();
    for (int i = 0; i < 256; ++i)
        stale[id].add("plugin:0123456789abcdef0123456789abcdef:removed:" + juce::String(i));
    timeline.setInlineOrders(std::move(stale));
    if (projectView(false).inlineLaneOrders != current) return failed(__LINE__);

    // A separate layout exercises automation without changing the editor's session.
    Arrangement fixture;
    fixture.tracks.resize(2);
    auto& track = fixture.tracks.front();
    track.isMidi = true;
    track.automationVisibility = automationLaneBit(AutomationParameter::gain);
    Timeline layout(session);
    layout.setSize(640, 900);
    layout.syncRows(fixture);
    layout.setNotationTracks({track.id}, {track.id});
    layout.setPianoRollTrack(track.id);
    const auto otherTop = layout.trackTop(1);
    if (!layout.moveInlineLane(0, "automation:0", "score", true) ||
        !layout.moveInlineLane(0, "roll", "tabs", false)) return failed(__LINE__);
    const auto moved = layout.inlineLanes(0);
    if (moved.size() != 4 || moved[0].first != "score" || moved[1].first != "automation:0" ||
        moved[2].first != "roll" || moved[3].first != "tabs" || layout.trackTop(1) != otherTop ||
        moved[1].second != layout.automationBounds(0, AutomationParameter::gain) ||
        moved[2].second.getY() != layout.pianoRollTop(0) || moved[3].second != layout.guitarTabBounds(0))
        return failed(__LINE__);
    layout.setNotationTracks({track.id}, {});
    if (layout.moveInlineLane(0, "roll", "score", false) || layout.moveInlineLane(1, "roll", "tabs", false) ||
        layout.moveInlineLane(0, "tabs", "tabs", true)) return failed(__LINE__);
    layout.setNotationTracks({track.id}, {track.id});
    if (layout.inlineLanes(0) != moved || session.revision() != revision) return failed(__LINE__);
    return true;
}
#endif
}
