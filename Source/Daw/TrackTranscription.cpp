#include "TrackTranscription.h"
#include "AutoScore.h"
#include "Mixer.h"
#include "RecordingTools.h"

namespace studio
{
namespace
{
bool usesAudio(const Clip& clip, int track, int lane)
{
    return clip.track == track && clip.lane == lane && !clip.muted && clip.gain > 0;
}
}

bool hasAudioForAutoScore(const Arrangement& project, int track)
{
    if (!juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size()))) return false;
    const auto& channel = project.tracks[static_cast<size_t>(track)];
    const auto lane = channel.frozen ? Clip::frozenLane : 0;
    return channel.acceptsAudio() && std::any_of(project.clips.begin(), project.clips.end(),
        [track, lane](const Clip& clip) { return usesAudio(clip, track, lane); });
}

namespace
{
// Render only the occupied spans. Context on both sides lets a sustained note
// survive a block boundary without transcribing the overlap twice.
template<class Consume>
juce::String scanTrack(const Arrangement& project, int track, TranscriptionSettings settings,
                       const std::atomic<bool>& cancel, double rangeStart, double rangeEnd, Consume consume)
{
    if (!juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size())) ||
        !project.tracks[static_cast<size_t>(track)].acceptsAudio()) return "Choose an audio track.";

    constexpr double rate = 12000;
    constexpr int chunk = static_cast<int>(24 * rate), context = static_cast<int>(0.12 * rate);
    struct SourceSpan { const Clip* clip; int first, last; };
    std::vector<SourceSpan> sources;
    const auto lane = project.tracks[static_cast<size_t>(track)].frozen ? Clip::frozenLane : 0;
    for (const auto& clip : project.clips)
        if (usesAudio(clip, track, lane))
        {
            const auto start = rangeEnd > rangeStart ? std::max(clip.start, rangeStart) : clip.start;
            const auto end = rangeEnd > rangeStart ? std::min(clip.end(), rangeEnd) : clip.end();
            if (end > start) sources.push_back({&clip, juce::roundToInt(start * rate), juce::roundToInt(end * rate)});
        }
    if (sources.empty()) return "Choose a track with unmuted audio.";
    std::stable_sort(sources.begin(), sources.end(), [](const SourceSpan& a, const SourceSpan& b) { return a.first < b.first; });
    std::vector<std::pair<int, int>> phrases;
    for (const auto& item : sources)
    {
        if (phrases.empty() || item.first > phrases.back().second + context)
            phrases.emplace_back(item.first, item.last);
        else
            phrases.back().second = std::max(phrases.back().second, item.last);
    }

    const auto timing = project.timing();
    const TempoMap seconds {60, {4, 4}, {}};
    auto audio = std::make_shared<AudioSource>();
    audio->rate = rate;
    const int margin = std::max(context, juce::roundToInt(rate * (settings.minimumSeconds + .06)));
    auto from = sources.begin();
    for (const auto& [begin, end] : phrases)
        for (int cursor = begin; cursor < end; cursor += chunk)
        {
            if (cancel.load(std::memory_order_relaxed)) return "Note detection stopped.";
            const auto limit = std::min(end, cursor + chunk);
            const auto readFrom = std::max(begin, cursor - margin);
            const auto readTo = std::min(end, limit + margin);
            const auto frames = readTo - readFrom;
            if (frames < juce::roundToInt(rate * settings.minimumSeconds)) continue;
            audio->samples.setSize(2, frames, false, false, true);
            audio->samples.clear();
            while (from != sources.end() && from->last <= readFrom) ++from;
            for (auto it = from; it != sources.end() && it->first < readTo; ++it)
            {
                if (cancel.load(std::memory_order_relaxed)) return "Note detection stopped.";
                const auto first = std::max(readFrom, it->first);
                const auto last = std::min(readTo, it->last);
                if (first >= last) continue;
                if (const auto error = Mixer::renderClip(*it->clip, audio->samples.getWritePointer(0, first - readFrom),
                        audio->samples.getWritePointer(1, first - readFrom), last - first, first, rate, timing);
                    error.isNotEmpty()) return error;
            }
            MidiPattern phrase;
            if (const auto error = transcribeAudio({audio, 0, 0, frames / rate}, seconds, settings, phrase, &cancel, true);
                error.isNotEmpty()) return error;
            for (const auto& note : phrase.notes)
            {
                const auto start = std::max(cursor / rate, readFrom / rate + note.beat);
                const auto stop = std::min(limit / rate, readFrom / rate + (note.beat + note.length));
                if (stop <= start) continue;
                if (const auto error = consume(begin / rate, end / rate, start, stop, note, start == cursor / rate);
                    error.isNotEmpty()) return error;
            }
        }
    return {};
}
}

juce::String transcribeAutoScore(const Arrangement& project, int track, AutoScore& result, const std::atomic<bool>& cancel,
                               double rangeStart, double rangeEnd)
{
    AutoScore detected;
    const auto error = scanTrack(project, track, {}, cancel, rangeStart, rangeEnd,
        [&](double, double, double start, double stop, const MidiNote& note, bool atBoundary) -> juce::String {
            if (!detected.empty()) start = std::max(start, detected.back().end);
            if (stop <= start) return {};
            if (atBoundary && !detected.empty() && detected.back().pitch == note.key && detected.back().end == start)
                detected.back().end = stop;
            else
            {
                if (detected.size() == maximumScoreNotes) return "The track has too many notes for one auto score.";
                detected.push_back({start, stop, note.key});
            }
            return {};
        });
    if (error.isNotEmpty()) return error;
    if (detected.empty()) return "No stable notes found. Try a clean recording with one note at a time.";
    if (!validAutoScore(detected)) return "Could not create a valid score for this audio.";
    result = std::move(detected);
    return {};
}

juce::String transcribeTrackToMidi(const Arrangement& project, int track, TranscriptionSettings settings,
                                   std::vector<MidiPhrase>& result)
{
    const std::atomic<bool> cancel {false};
    return transcribeTrackToMidi(project, track, settings, result, cancel);
}

juce::String transcribeTrackToMidi(const Arrangement& project, int track, TranscriptionSettings settings,
                                   std::vector<MidiPhrase>& result, const std::atomic<bool>& cancel,
                                   std::optional<TrackNoteLimit> limit)
{
    const auto timing = project.timing();
    size_t totalNotes = 0;
    std::vector<MidiPhrase> phrases;
    std::array<int, 128> lastNote {};
    const auto error = scanTrack(project, track, settings, cancel, 0, 0,
        [&](double begin, double end, double start, double stop, MidiNote note, bool atBoundary) -> juce::String {
            const double origin = timing.midiQuarterAtTime(begin);
            const double length = timing.midiQuarterAtTime(end) - origin;
            if (length > MidiPattern::maximumLength) return "The audio span is too long for one MIDI clip.";
            note.beat = std::max(0.0, timing.midiQuarterAtTime(start) - origin);
            const auto until = std::min(length, timing.midiQuarterAtTime(stop) - origin);
            note.length = until - note.beat;
            if (note.length < MidiPattern::minimumLength) return {};
            if (phrases.empty() || phrases.back().start != origin)
            {
                if (phrases.size() >= 4096) return "The track has too many separate MIDI clips.";
                auto& phrase = phrases.emplace_back();
                phrase.start = origin;
                phrase.pattern.beats = length;
                lastNote.fill(-1);
            }

            // Join each sustained pitch independently, including notes in chords.
            auto& notes = phrases.back().pattern.notes;
            auto& index = lastNote[static_cast<size_t>(note.key)];
            if (atBoundary && index >= 0)
            {
                auto& previous = notes[static_cast<size_t>(index)];
                if (std::abs(previous.beat + previous.length - note.beat) < 1e-8)
                {
                    previous.length = until - previous.beat;
                    previous.velocity = std::max(previous.velocity, note.velocity);
                    return {};
                }
            }
            if (limit && ++totalNotes > limit->maximum) return limit->message;
            if (notes.size() >= MidiPattern::maxEvents) return "Too many notes for one MIDI clip.";
            index = static_cast<int>(notes.size());
            notes.push_back(note);
            return {};
        });
    if (error.isNotEmpty()) return error;
    if (cancel.load(std::memory_order_relaxed)) return "Note detection stopped.";
    if (phrases.empty()) return "No stable notes found. Try a lower detection threshold or a cleaner take.";
    for (const auto& phrase : phrases)
        if (!phrase.pattern.valid()) return "Could not create MIDI from this track.";
    result = std::move(phrases);
    return {};
}
}
