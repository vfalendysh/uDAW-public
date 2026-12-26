#include "GuitarTabSource.h"
#include "AutoScore.h"
#include "MidiPlayback.h"
#include "RecordingTools.h"
#include "TrackTranscription.h"
#include <algorithm>
#include <cstdint>
#include <utility>

namespace studio::guitartab
{
namespace
{
constexpr auto selectSource = "Select a track with unmuted audio or pitched MIDI notes.";
constexpr double timingEpsilon = 1.0e-9;
constexpr auto stopped = "Note detection stopped.";
constexpr size_t maximumNotes = 65536;
constexpr auto tooMany = "This track has too many notes for guitar tablature.";

bool melodicClip(const MidiClip& clip, const Track& track)
{
    return clip.track == track.id && clip.takeLane == 0 && !clip.muted && !clip.drummer && !clip.steps &&
           clip.length > 0 && clip.pattern && clip.pattern->beats >= MidiPattern::minimumLength &&
           !clip.pattern->notes.empty();
}

bool pitched(const MidiNote& note, const MidiClip& clip)
{
    // Imported General MIDI files can carry percussion on an otherwise melodic track.
    return note.channel != 10 && note.velocity > 0 && note.chance > 0 && clip.length - note.beat > timingEpsilon;
}

juce::String collectMidi(const Arrangement& project, const Track& track, const std::atomic<bool>& cancel,
                         std::vector<Note>& notes)
{
    // Bound both very short repeats (even with low note probability) and processor output.
    size_t examined = 0;
    const auto timing = project.timing();
    for (const auto& clip : project.midiClips)
    {
        if (cancel.load(std::memory_order_relaxed)) return stopped;
        if (!melodicClip(clip, track)) continue;
        const auto period = clip.pattern->beats;
        for (const auto& note : clip.pattern->notes)
        {
            if (!pitched(note, clip)) continue;
            for (uint32_t repeat = 0;; ++repeat)
            {
                const auto base = clip.beat + repeat * period;
                const auto boundary = std::min(clip.end(), base + period);
                const auto on = base + note.beat;
                if (boundary - on <= timingEpsilon) break;
                if (cancel.load(std::memory_order_relaxed)) return stopped;
                if (++examined > maximumNotes) return tooMany;
                if (!playsMidiNote(note, static_cast<uint32_t>(clip.chanceRepeatOffset) + repeat)) continue;
                const auto off = std::min(boundary, on + note.length);
                visitMidiNotes(track, clip, timing, note, on, off, boundary, [&](const MidiPlaybackNote& placed) {
                    if (placed.off - placed.on > timingEpsilon && juce::isPositiveAndBelow(placed.voice.key, 128))
                        notes.push_back({placed.on, placed.off - placed.on, placed.voice.key});
                });
                if (notes.size() > maximumNotes) return tooMany;
            }
        }
    }
    if (notes.empty()) return "No notes play after MIDI processing.";
    return {};
}
}

bool available(const Arrangement& project, int track)
{
    if (!juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size()))) return false;
    const auto& channel = project.tracks[static_cast<size_t>(track)];
    if (!channel.isMidi) return hasAudioForAutoScore(project, track);
    if (channel.isGroup || channel.frozen || channel.drumKit) return false;
    return std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
        return melodicClip(clip, channel) && std::any_of(clip.pattern->notes.begin(), clip.pattern->notes.end(),
            [&](const MidiNote& note) { return pitched(note, clip); });
    });
}

juce::String collect(const Arrangement& project, int track, const std::atomic<bool>& cancel, std::vector<Note>& result,
                     bool chords)
{
    if (cancel.load(std::memory_order_relaxed)) return stopped;
    if (!available(project, track)) return selectSource;
    std::vector<Note> notes;
    const auto& channel = project.tracks[static_cast<size_t>(track)];
    if (channel.isMidi)
    {
        if (const auto error = collectMidi(project, channel, cancel, notes); error.isNotEmpty()) return error;
    }
    else if (chords)
    {
        std::vector<MidiPhrase> phrases;
        const auto error = transcribeTrackToMidi(project, track, {.polyphonic = true}, phrases, cancel,
                                                  TrackNoteLimit{maximumNotes, tooMany});
        if (error.isNotEmpty()) return error;
        for (const auto& phrase : phrases)
            for (const auto& note : phrase.pattern.notes)
            {
                if (cancel.load(std::memory_order_relaxed)) return stopped;
                notes.push_back({phrase.start + note.beat, note.length, note.key});
            }
    }
    else
    {
        AutoScore score;
        if (const auto error = transcribeAutoScore(project, track, score, cancel); error.isNotEmpty()) return error;
        const auto timing = project.timing();
        notes.reserve(score.size());
        for (const auto& note : score)
        {
            if (cancel.load(std::memory_order_relaxed)) return stopped;
            const auto start = timing.midiQuarterAtTime(note.start);
            notes.push_back({start, timing.midiQuarterAtTime(note.end) - start, note.pitch});
        }
    }
    if (cancel.load(std::memory_order_relaxed)) return stopped;
    result = std::move(notes);
    return {};
}
}
