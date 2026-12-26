#pragma once

#include "GuitarHarmony.h"

namespace studio
{
struct MuseNote
{
    double from, to;
    int note;
    double weight = 1.0;
};

struct MuseStep
{
    int root = 0;
    unsigned tones = 0;
    double beats = 1.0;
};

using MuseSketch = std::vector<MuseStep>;
inline constexpr size_t museMaxSteps = 16;
inline constexpr int museDragType = 0x4d555345;
inline constexpr std::array museMoods {"Settled", "Darker", "Unresolved", "Open chorus", "Darker bridge"};
inline constexpr std::array museScopes {"Whole track", "Loop or range", "Two bars", "Four bars", "Current section"};

inline unsigned museChordTones(const ChordEvent& chord)
{
    unsigned mask = 0;
    if (!chord.valid()) return mask;
    for (const auto interval : ChordEvent::tones[static_cast<size_t>(chord.quality)])
        if (interval >= 0) mask |= 1u << ((chord.root + interval) % 12);
    return mask;
}

inline int museChordQuality(int root, unsigned tones)
{
    for (size_t quality = 0; quality < ChordEvent::tones.size(); ++quality)
        if (quality != ChordEvent::noChord && museChordTones({0, root, static_cast<int>(quality)}) == tones)
            return static_cast<int>(quality);
    return -1;
}

inline bool validMuseStep(const MuseStep& step)
{
    return step.root >= 0 && step.root < 12 && std::isfinite(step.beats) &&
           step.beats >= 0.125 && step.beats <= 64.0 && step.tones > 0 && step.tones < (1u << 12) &&
           museChordQuality(step.root, step.tones) >= 0;
}

inline MuseStep museStep(const GuitarChord& chord, double beats = 1.0) { return {chord.root, chord.tones, beats}; }

inline juce::String museChordName(const MuseStep& step)
{
    const auto quality = museChordQuality(step.root, step.tones);
    return quality >= 0 ? ChordEvent{0, step.root, quality}.label() : juce::String{};
}

inline juce::var encodeMuseSketch(const MuseSketch& sketch)
{
    juce::Array<juce::var> items;
    for (const auto& step : sketch)
        items.add(juce::Array<juce::var>{step.root, static_cast<int>(step.tones), step.beats});
    return {std::move(items)};
}

inline MuseSketch decodeMuseSketch(const juce::var& value)
{
    MuseSketch sketch;
    const auto* items = value.getArray();
    if (!items || items->size() > static_cast<int>(museMaxSteps)) return sketch;
    for (const auto& item : *items)
    {
        const auto* fields = item.getArray();
        if (!fields || fields->size() != 3 || !(*fields)[0].isInt() || !(*fields)[1].isInt() ||
            !((*fields)[2].isDouble() || (*fields)[2].isInt())) return {};
        MuseStep step {static_cast<int>((*fields)[0]), static_cast<unsigned>(static_cast<int>((*fields)[1])), static_cast<double>((*fields)[2])};
        if (!validMuseStep(step)) return {};
        sketch.push_back(step);
    }
    return sketch;
}

inline juce::var museDragPayload(const MuseSketch& sketch)
{
    return juce::Array<juce::var>{museDragType, encodeMuseSketch(sketch)};
}

inline MuseSketch museDraggedSketch(const juce::var& payload)
{
    const auto* fields = payload.getArray();
    if (fields && fields->size() == 2 && (*fields)[0].isInt() && static_cast<int>((*fields)[0]) == museDragType)
        return decodeMuseSketch((*fields)[1]);
    return {};
}

inline double museDuration(const MuseSketch& sketch)
{
    double beats = 0;
    for (const auto& step : sketch) beats += step.beats;
    return beats;
}

inline std::vector<ChordEvent> museChordEvents(const MuseSketch& sketch, double start)
{
    std::vector<ChordEvent> events;
    for (const auto& step : sketch)
    {
        if (!validMuseStep(step)) return {};
        events.push_back({start, step.root, museChordQuality(step.root, step.tones)});
        start += step.beats;
    }
    return events;
}

inline MidiPattern museMidiPattern(const MuseSketch& sketch, bool arpeggio)
{
    MidiPattern pattern;
    pattern.beats = 0;
    for (const auto& step : sketch)
    {
        if (!validMuseStep(step)) return {};
        std::array<int, 4> notes {};
        int count = 0;
        const auto root = 48 + step.root;
        for (int offset = 0; offset < 12; ++offset)
            if (step.tones & (1u << ((step.root + offset) % 12)))
                notes[static_cast<size_t>(count++)] = root + offset;
        if (arpeggio)
        {
            for (int index = 0; index * 0.5 < step.beats; ++index)
            {
                const auto offset = index * 0.5;
                pattern.notes.push_back({pattern.beats + offset, std::min(0.42, step.beats - offset),
                                         notes[static_cast<size_t>(index % count)], 76});
            }
        }
        else
            for (int index = 0; index < count; ++index)
                pattern.notes.push_back({pattern.beats, step.beats * 0.94, notes[static_cast<size_t>(index)], 73});
        pattern.beats += step.beats;
    }
    return pattern;
}

inline std::array<double, 12> musePitchProfile(const std::vector<MuseNote>& notes, double from, double to)
{
    std::array<double, 12> result {};
    for (const auto& note : notes)
    {
        const auto overlap = std::min(to, note.to) - std::max(from, note.from);
        if (overlap > 0) result[static_cast<size_t>(note.note % 12)] += overlap * note.weight;
    }
    return result;
}

inline double museFit(const std::array<double, 12>& profile, unsigned chord)
{
    double covered = 0, total = 0;
    for (size_t pitch = 0; pitch < profile.size(); ++pitch)
    {
        total += profile[pitch];
        if (chord & (1u << pitch)) covered += profile[pitch];
    }
    return total > 0 ? covered / total : 0.0;
}

inline MuseSketch makeMuseIdea(const std::array<GuitarChord, 7>& chords, const std::vector<MuseNote>& notes,
                             double from, double to, int mood)
{
    if (mood < 0 || mood >= static_cast<int>(museMoods.size()) || to - from < 0.5 || to - from > 256.0) return {};
    constexpr std::array<std::array<int, 4>, 5> directions {{
        {0, 3, 4, 0}, {5, 1, 3, 5}, {1, 5, 3, 4}, {3, 0, 4, 5}, {1, 3, 5, 4}
    }};
    const auto& direction = directions[static_cast<size_t>(mood)];
    const auto span = (to - from) * 0.25;
    MuseSketch sketch;
    int previous = -1;
    for (size_t i = 0; i < direction.size(); ++i)
    {
        const auto profile = musePitchProfile(notes, from + span * static_cast<double>(i), from + span * static_cast<double>(i + 1));
        auto strongest = -1.0;
        int selected = direction[i];
        for (int degree : {direction[i], direction[(i + 1) % direction.size()], direction[(i + 3) % direction.size()]})
        {
            if (i == 3 && (mood == 0 || mood == 2) && degree != direction[i]) continue;
            const auto score = museFit(profile, chords[static_cast<size_t>(degree)].tones) +
                (degree == direction[i] ? 0.29 : 0.0) - (degree == previous ? 0.18 : 0.0);
            if (score > strongest) { strongest = score; selected = degree; }
        }
        sketch.push_back(museStep(chords[static_cast<size_t>(selected)], span));
        previous = selected;
    }
    return sketch;
}

inline TimeRange museRange(const Arrangement& project, double playhead, int scope, bool forAudition)
{
    const auto timing = project.timing();
    if ((scope == 1 || (scope == 0 && forAudition)) && project.range.valid()) return project.range;
    if (scope == 0 && !forAudition) return {};
    if (scope == 1) return {};
    if (scope == 4)
        for (const auto& marker : project.markers)
            if (marker.end && marker.time <= playhead && playhead < *marker.end)
                return {marker.time, *marker.end};
    const auto bar = std::max(0.0, std::floor(timing.barAtTime(playhead)));
    return {timing.timeAtBar(bar), std::min(Session::maxTime, timing.timeAtBar(bar + (scope == 2 ? 2.0 : 4.0)))};
}
}
