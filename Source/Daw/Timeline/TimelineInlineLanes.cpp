#include "Timeline.h"
#include "../AutoScoreLane.h"
#include <algorithm>
#include <limits>

namespace studio::app
{
bool Timeline::setNotationTracks(std::set<juce::Uuid> tabs, std::set<juce::Uuid> scores)
{
    if (guitarTabTracks == tabs && musicScoreTracks == scores) return false;
    guitarTabTracks = std::move(tabs);
    musicScoreTracks = std::move(scores);
    resizeRows();
    return true;
}

void Timeline::setInlineOrders(std::map<juce::Uuid, juce::StringArray> orders)
{
    if (orders == laneOrders) return;
    laneOrders = std::move(orders);
    resizeRows();
}

bool Timeline::moveInlineLane(int row, const juce::String& source, const juce::String& target, bool after)
{
    if (source == target || !juce::isPositiveAndBelow(row, trackCount()) || trackHidden(row)) return false;
    const auto& lanes = inlineLayouts[static_cast<size_t>(row)].visible;
    const auto findLane = [&](const juce::String& name) {
        return std::find_if(lanes.begin(), lanes.end(), [&](const auto& lane) { return lane.first == name; });
    };
    const auto from = findLane(source), to = findLane(target);
    if (from == lanes.end() || to == lanes.end() || (after ? to + 1 == from : from + 1 == to)) return false;

    // Include only visible lanes as drag targets. Retain saved places for
    // closed lanes so reopening one restores its position under this owner.
    auto& order = laneOrders[trackId(row)];
    for (const auto& lane : lanes) order.addIfNotAlreadyThere(lane.first);
    order.removeString(from->first);
    order.insert(order.indexOf(to->first) + (after ? 1 : 0), from->first);
    resizeRows();
    repaint();
    return true;
}

std::vector<std::pair<juce::String, juce::Rectangle<int>>> Timeline::inlineLanes(int row) const
{
    if (!juce::isPositiveAndBelow(row, trackCount()) || trackHidden(row)) return {};
    auto lanes = inlineLayouts[static_cast<size_t>(row)].visible;
    // fit() can change the timeline width after laying out the rows.
    for (auto& lane : lanes) lane.second.setWidth(getWidth());
    return lanes;
}

void Timeline::layoutInlineLanes(int track)
{
    const auto row = static_cast<size_t>(track);
    const auto& id = trackId(track);
    auto& layout = inlineLayouts[row];
    layout.score = layout.tabs = layout.roll = layout.autoScore = -1;
    layout.bottom = trackTop(track) + trackHeight(track);
    layout.visible.clear();

    // Resolve stable IDs only when laying out a row. Painting, automation
    // editing and pointer hit tests subsequently use the same cached y values.
    const auto custom = laneOrders.find(id);
    struct Pending
    {
        juce::String key;
        int height, rank;
        int* top;
    };
    std::vector<Pending> pending;
    const auto place = [&](const juce::String& key, int height, int& top) {
        top = layout.bottom;
        layout.visible.emplace_back(key, juce::Rectangle<int>(0, top, 0, height));
        layout.bottom += height;
    };
    const auto add = [&](const juce::String& key, int height, int& top) {
        if (custom == laneOrders.end()) return place(key, height, top);
        const int rank = custom->second.indexOf(key);
        pending.push_back({key, height, rank < 0 ? std::numeric_limits<int>::max() : rank, &top});
    };
    if (musicScoreTracks.contains(id)) add("score", musicScoreHeight, layout.score);
    if (guitarTabTracks.contains(id)) add("tabs", guitarTabHeight, layout.tabs);
    if (pianoRollTrack == id) add("roll", midiEditorHeight, layout.roll);
    if (visibleScores[row]) add("auto-score", scoreLane::height, layout.autoScore);
    for (const auto parameter : automationLaneOrder)
    {
        if ((automationMasks[row] & automationLaneBit(parameter)) == 0) continue;
        const auto index = static_cast<size_t>(parameter);
        const auto& settings = automationLayouts[row][index];
        add("automation:" + juce::String(static_cast<int>(parameter)),
            settings.compact ? compactAutomationHeight : settings.height, layout.automation[index]);
    }
    for (auto& lane : pluginLaneLayouts[row])
    {
        const auto slot = lane.slot.isNull() ? juce::String(lane.insert) : lane.slot.toString();
        add("plugin:" + slot + ":" + lane.parameter, lane.height(), lane.top);
    }
    // New lanes follow the user's saved order in their usual relative order.
    if (!pending.empty())
    {
        std::stable_sort(pending.begin(), pending.end(),
                         [](const Pending& a, const Pending& b) { return a.rank < b.rank; });
        for (const auto& lane : pending) place(lane.key, lane.height, *lane.top);
    }
}

juce::Rectangle<int> Timeline::guitarTabBounds(int track) const
{
    if (guitarTabTracks.empty() || !juce::isPositiveAndBelow(track, trackCount()) || trackHidden(track)) return {};
    const int y = inlineLayouts[static_cast<size_t>(track)].tabs;
    return y < 0 ? juce::Rectangle<int>{} : juce::Rectangle<int>{0, y, getWidth(), guitarTabHeight};
}

juce::Rectangle<int> Timeline::musicScoreBounds(int track) const
{
    if (musicScoreTracks.empty() || !juce::isPositiveAndBelow(track, trackCount()) || trackHidden(track)) return {};
    const int y = inlineLayouts[static_cast<size_t>(track)].score;
    return y < 0 ? juce::Rectangle<int>{} : juce::Rectangle<int>{0, y, getWidth(), musicScoreHeight};
}

juce::Rectangle<int> Timeline::autoScoreBounds(int track) const
{
    if (!juce::isPositiveAndBelow(track, trackCount()) || !visibleScores[static_cast<size_t>(track)] || trackHidden(track))
        return {};
    return {0, inlineLayouts[static_cast<size_t>(track)].autoScore, getWidth(), scoreLane::height};
}

int Timeline::pianoRollTop(int track) const
{
    if (!juce::isPositiveAndBelow(track, trackCount()) || trackHidden(track)) return trackTop(track);
    const auto& layout = inlineLayouts[static_cast<size_t>(track)];
    if (layout.roll >= 0) return layout.roll;
    return trackTop(track) + trackHeight(track) + musicScoreBounds(track).getHeight() + guitarTabBounds(track).getHeight();
}

bool Timeline::notationAt(int track, juce::Point<int> point) const
{
    return guitarTabBounds(track).contains(point) || musicScoreBounds(track).contains(point) ||
           autoScoreBounds(track).contains(point);
}
}
