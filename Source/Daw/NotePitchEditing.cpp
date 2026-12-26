#include "NotePitchEditing.h"
#include "RecordingTools.h"

namespace studio
{
namespace
{
bool sustainsSeparatePitches(const MidiPattern& pattern)
{
    constexpr double minOverlap = 0.12;
    for (auto first = pattern.notes.begin(); first != pattern.notes.end(); ++first)
    {
        const auto end = first->beat + first->length;
        for (auto second = std::next(first); second != pattern.notes.end() && second->beat < end - minOverlap; ++second)
        {
            if (std::min(end, second->beat + second->length) - second->beat < minOverlap) continue;
            const auto semitones = std::abs(first->key - second->key);
            if (semitones < 3 || std::min(first->velocity, second->velocity) < 70) continue;
            const auto ratio = std::exp2(semitones / 12.0);
            const auto harmonic = std::round(ratio);
            if (harmonic < 2 || std::abs(ratio - harmonic) > 0.015 * harmonic) return true;
        }
    }
    return false;
}
}

juce::String detectEditablePitchNotes(Clip clip, std::vector<EditablePitchNote>& notes, const std::atomic<bool>* cancel)
{
    clip.start = 0;
    const TempoMap seconds{60, {4, 4}, {}};
    MidiPattern detected;
    if (const auto error = transcribeAudio(clip, seconds, {}, detected, cancel, true); error.isNotEmpty()) return error;
    if (detected.notes.empty()) return "No stable single notes were found. Choose a clear vocal or single-note recording.";
    MidiPattern concurrent;
    if (const auto error = transcribeChords(clip, seconds, -38, 0.12, concurrent, cancel, true); error.isNotEmpty())
        return error;
    if (sustainsSeparatePitches(concurrent))
        return "Overlapping pitches were detected. Choose a monophonic recording.";
    auto result = std::vector<EditablePitchNote>{};
    result.reserve(detected.notes.size());
    for (const auto& note : detected.notes)
        result.push_back({note.beat, note.beat + note.length, note.key, 0, {note.key}});
    notes = std::move(result);
    return {};
}

juce::String renderEditablePitchNote(Clip& clip, const ClipProcessStep& step, int64_t budget)
{
    if (!step.noteDetail || !step.valid(clip.source->duration())) return "Choose valid note pitch settings.";
    const auto& detail = *step.noteDetail;
    // Use the full source for resynthesis context. Only the selected note frames are replaced.
    auto context = clip;
    context.start = context.in = 0;
    context.out = context.source->duration();
    const PitchDetail settings{detail.strength, detail.drift, detail.vibrato, step.semitones * 100.0 + detail.cents};
    const auto result = Session::renderDetailedPitch(context, {120, {4, 4}, {}}, settings, budget,
                                                     TimeRange{step.first, step.last}, detail.midi, detail.preserveTransitions);
    if (result.isEmpty()) clip.source = std::move(context.source);
    return result;
}
}
