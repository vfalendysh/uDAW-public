#include "Session.h"

bool Session::sliceAudioAtOffsets(int index, std::span<const double> offsets, uint64_t revision, std::vector<int>& result)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || revision != state.revision || !editableClip(index, true) || offsets.empty() || offsets.size() >= 4096)
        return false;
    const auto linked = linkedAudioClips(state, index, true);
    if (linked.size() * offsets.size() >= 4096) return false;
    const auto& original = state.clips[static_cast<size_t>(index)];
    std::vector<double> boundaries;
    boundaries.reserve(offsets.size());
    for (const auto offset : offsets)
    {
        if (!std::isfinite(offset) || offset <= 0 || offset >= original.duration() ||
            (!boundaries.empty() && original.start + offset <= boundaries.back())) return false;
        boundaries.push_back(original.start + offset);
    }
    std::vector<Clip> updated;
    std::vector<int> selected;
    updated.reserve(state.clips.size() + boundaries.size() * linked.size());
    const auto timing = state.timing();
    for (size_t i = 0; i < state.clips.size(); ++i)
    {
        const auto at = static_cast<int>(i);
        const auto& clip = state.clips[i];
        if (std::find(linked.begin(), linked.end(), at) == linked.end())
        {
            updated.push_back(clip);
            continue;
        }
        if (!editableClip(at, true)) return false;
        auto start = clip.start;
        const auto minimum = 1.0 / clip.source->rate;
        for (const auto time : boundaries)
        {
            if (time - start < minimum || clip.end() - time < minimum) return false;
            if (at == index) selected.push_back(static_cast<int>(updated.size()));
            updated.push_back(clip.section(start, time, timing));
            start = time;
        }
        if (at == index) selected.push_back(static_cast<int>(updated.size()));
        updated.push_back(clip.section(start, clip.end(), timing));
    }
    if (selected.empty()) return false;
    checkpoint();
    state.clips.swap(updated);
    result = std::move(selected);
    return true;
}
