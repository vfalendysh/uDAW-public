#include "MidiNoteEdits.h"
#include <algorithm>
#include <utility>

namespace studio
{
void quantizeMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double step, double strength, MidiQuantize target)
{
    const auto snap = [&](double beat) { return juce::jmap(strength, beat, std::round(beat / step) * step); };
    for (size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (!selection.empty() && !selection.contains(static_cast<int>(i))) continue;
        auto& note = pattern.notes[i];
        const auto end = note.beat + note.length;
        if (target != MidiQuantize::ends)
            note.beat = std::clamp(snap(note.beat), 0.0, std::max(0.0, pattern.beats -
                (target == MidiQuantize::both ? MidiPattern::minimumLength : note.length)));
        if (target != MidiQuantize::starts)
            note.length = std::clamp(snap(end) - note.beat, MidiPattern::minimumLength, std::max(MidiPattern::minimumLength, pattern.beats - note.beat));
    }
}

void legatoMidiNotes(MidiPattern& pattern, const std::set<int>& selection)
{
    std::array<std::vector<double>, 16> starts;
    for (const auto& note : pattern.notes) starts[static_cast<size_t>(note.channel - 1)].push_back(note.beat);
    for (auto& channel : starts) std::sort(channel.begin(), channel.end());
    for (size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (!selection.empty() && !selection.contains(static_cast<int>(i))) continue;
        auto& note = pattern.notes[i];
        const auto& channel = starts[static_cast<size_t>(note.channel - 1)];
        const auto next = std::lower_bound(channel.begin(), channel.end(), note.beat + MidiPattern::minimumLength);
        if (next != channel.end()) note.length = *next - note.beat;
    }
}

void humanizeMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double time, int velocity, juce::Random& random)
{
    for (size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (!selection.empty() && !selection.contains(static_cast<int>(i))) continue;
        auto& note = pattern.notes[i];
        note.beat = std::clamp(note.beat + (2 * random.nextDouble() - 1) * time, 0.0, std::max(0.0, pattern.beats - note.length));
        note.velocity = std::clamp(note.velocity + random.nextInt(2 * velocity + 1) - velocity, 1, 127);
    }
}

void adjustMidiVelocity(MidiPattern& pattern, const std::set<int>& selection, double scale, int offset)
{
    for (size_t i = 0; i < pattern.notes.size(); ++i)
        if (selection.empty() || selection.contains(static_cast<int>(i)))
        {
            auto& velocity = pattern.notes[i].velocity;
            velocity = std::clamp(juce::roundToInt(velocity * scale) + offset, 1, 127);
        }
}

static double curvedMidiTiming(double fraction, double curve)
{
    const auto exponent = std::exp2(2 * std::abs(curve));
    return curve >= 0 ? std::pow(fraction, exponent) : 1 - std::pow(1 - fraction, exponent);
}

void strumMidiNotes(MidiPattern& pattern, const std::set<int>& selection, MidiStrum settings)
{
    if (settings.spread <= 0) return;
    std::vector<size_t> indices;
    auto& notes = pattern.notes;
    for (size_t i = 0; i < notes.size(); ++i)
        if (selection.empty() || selection.contains(static_cast<int>(i))) indices.push_back(i);
    std::stable_sort(indices.begin(), indices.end(), [&](size_t a, size_t b) {
        return std::pair{notes[a].channel, notes[a].beat} < std::pair{notes[b].channel, notes[b].beat};
    });
    for (size_t first = 0; first < indices.size();)
    {
        auto end = first + 1;
        const auto start = notes[indices[first]].beat;
        const auto channel = notes[indices[first]].channel;
        while (end < indices.size() && notes[indices[end]].channel == channel &&
               notes[indices[end]].beat - start < MidiPattern::minimumLength) ++end;
        const auto count = end - first;
        if (count > 1)
        {
            std::stable_sort(indices.begin() + first, indices.begin() + end, [&](size_t a, size_t b) {
                return settings.direction == MidiStrum::Direction::lowToHigh
                    ? notes[a].key < notes[b].key : notes[a].key > notes[b].key;
            });
            auto spread = std::min(settings.spread, pattern.beats - start - MidiPattern::minimumLength);
            if (end < indices.size() && notes[indices[end]].channel == channel)
                spread = std::min(spread, notes[indices[end]].beat - start - MidiPattern::minimumLength);
            const auto fraction = [&](size_t rank) {
                return curvedMidiTiming(static_cast<double>(rank) / (count - 1), settings.curve);
            };
            // Scale the entire chord to fit so a tight endpoint cannot reverse the pitch order.
            if (settings.ends == MidiStrum::Ends::fixed)
                for (size_t rank = 1; rank < count; ++rank)
                {
                    const auto& note = notes[indices[first + rank]];
                    const auto latest = note.beat + (note.length - MidiPattern::minimumLength);
                    spread = std::min(spread, (latest - start) / fraction(rank));
                }
            if (spread > 0)
                for (size_t rank = 0; rank < count; ++rank)
                {
                    auto& note = notes[indices[first + rank]];
                    const auto originalEnd = note.beat + note.length;
                    const auto beat = start + spread * fraction(rank);
                    if (beat == note.beat) continue;
                    note.beat = beat;
                    if (settings.ends == MidiStrum::Ends::fixed)
                        note.length = std::max(MidiPattern::minimumLength, originalEnd - beat);
                    else
                        note.length = std::min(note.length, std::max(MidiPattern::minimumLength, pattern.beats - beat));
                }
        }
        first = end;
    }
}

void rampMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double curve)
{
    if (curve == 0) return;
    auto first = pattern.beats, last = 0.0, lastEnd = 0.0;
    const auto included = [&](size_t i) { return selection.empty() || selection.contains(static_cast<int>(i)); };
    for (size_t i = 0; i < pattern.notes.size(); ++i)
    {
        if (!included(i)) continue;
        const auto& note = pattern.notes[i];
        first = std::min(first, note.beat);
        last = std::max(last, note.beat);
        lastEnd = std::max(lastEnd, note.beat + note.length);
    }
    if (last <= first) return;
    const auto span = last - first;
    for (size_t i = 0; i < pattern.notes.size(); ++i)
    {
        auto& note = pattern.notes[i];
        if (!included(i) || note.beat == first || note.beat == last) continue;
        const auto atEnd = note.beat + note.length == lastEnd;
        note.beat = first + span * curvedMidiTiming((note.beat - first) / span, curve);
        const auto available = std::max(MidiPattern::minimumLength, lastEnd - note.beat);
        note.length = atEnd ? available : std::min(note.length, available);
    }
}
}
