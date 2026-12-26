#include "MidiPattern.h"
#include <algorithm>

int DrumSteps::columnAt(size_t row, int position) const
{
    const auto& lane = lanes[row];
    const auto length = lane.count == 0 ? columns : lane.count;
    if (length <= 1) return 0;
    const auto offset = position + lane.phase;
    if (lane.direction == DrumLane::reverse) return length - 1 - offset % length;
    if (lane.direction != DrumLane::pingPong) return offset % length;
    const auto period = 2 * (length - 1);
    const auto step = offset % period;
    return std::min(step, period - step);
}

namespace
{
// Existing projects use row * 32 + column + 1 as their deterministic chance seed.
// Allocate later pages after that range, independent of cycle phase or playback order.
int chanceGroup(size_t row, int column)
{
    constexpr int page = 32;
    return (column / page) * static_cast<int>(drumNotes.size()) * page +
           static_cast<int>(row) * page + column % page + 1;
}
}

MidiPattern patternFromSteps(const DrumSteps& steps)
{
    MidiPattern result;
    result.beats = steps.beats;
    if (!steps.valid()) return result;
    const auto interval = steps.beats / steps.columns;
    for (size_t row = 0; row < drumNotes.size(); ++row)
        for (int index = 0; index < steps.columns; ++index)
        {
            const auto column = steps.columnAt(row, index);
            const auto& cell = steps.rows[row][static_cast<size_t>(column)];
            if (cell.velocity == 0) continue;
            const auto repeat = interval / cell.repeats;
            const auto gate = cell.gate == 0 ? std::min(0.1, repeat * 0.75) : repeat * cell.gate * 0.01;
            const auto first = index * interval + interval * cell.shift * 0.01;
            for (int i = 0; i < cell.repeats; ++i)
            {
                const auto at = first + i * repeat;
                // Bound shifted rolls to this region. Never wrap a late hit to the start.
                if (at >= steps.beats) break;
                if (at < 0 && i + 1 < cell.repeats && at + repeat <= 0) continue;
                const auto start = std::clamp(at, 0.0, steps.beats - MidiPattern::minimumLength);
                const auto duration = std::max(MidiPattern::minimumLength, std::min(gate, steps.beats - start));
                result.notes.push_back({start, duration, drumNotes[row], cell.velocity, 10,
                                        cell.chance, chanceGroup(row, column)});
            }
        }
    std::stable_sort(result.notes.begin(), result.notes.end(),
                     [](const MidiNote& a, const MidiNote& b) { return a.beat < b.beat; });
    return result;
}
