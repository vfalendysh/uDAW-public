#include "Session.h"

juce::String Session::unpackCompoundClip(int index, uint64_t revision, std::vector<int>& selected) try
{
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || revision != state.revision || !editableClip(index, true))
        return "The selected clip cannot be unpacked.";
    const auto& box = state.clips[static_cast<size_t>(index)];
    if (!box.compound || box.loop) return "Choose a compound clip with its audio loop turned off.";
    const auto lower = box.compound->origin + box.in;
    const auto upper = box.compound->origin + box.out;
    const auto timing = state.timing();
    std::map<juce::Uuid, juce::Uuid> groups;
    std::vector<Clip> events;
    events.reserve(box.compound->events.size());
    for (const auto& event : box.compound->events)
    {
        const auto begin = std::max(lower, event.start);
        const auto end = std::min(upper, event.end());
        if (end - begin < 1.0 / event.source->rate) continue;
        auto restored = event.section(begin, end, timing);
        restored.start = box.start + (begin - lower);
        restored.track = box.track;
        restored.lane = box.lane;
        if (!restored.clipGroup.isNull())
            restored.clipGroup = groups.try_emplace(restored.clipGroup).first->second;
        if (!restored.validSourceBounds() || restored.end() > maxTime + 1e-9)
            return "The selected clip cannot be unpacked.";
        events.push_back(std::move(restored));
    }
    if (events.empty()) return "There are no source events inside the trimmed clip.";
    auto updated = state.clips;
    auto at = updated.begin() + index;
    at = updated.erase(at);
    updated.insert(at, std::make_move_iterator(events.begin()), std::make_move_iterator(events.end()));
    std::vector<int> positions;
    positions.reserve(events.size());
    for (size_t i = 0; i < events.size(); ++i) positions.push_back(index + static_cast<int>(i));
    checkpoint();
    state.clips.swap(updated);
    selected = std::move(positions);
    return {};
}
catch (const std::bad_alloc&)
{
    return "Could not allocate audio for this edit.";
}
