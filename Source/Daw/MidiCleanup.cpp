#include "MidiCleanup.h"

namespace studio::cleanup
{
bool available(const Track& track)
{
    return track.isMidi && !track.drumKit && !track.frozen && track.editLock == EditLock::none;
}

namespace
{
struct Candidate
{
    MidiNote note;
    int offset;
    bool included, removed;
    int pitch() const { return note.key + offset; }
};

int closest(int pitch, int low, int high, const MusicalKey& key)
{
    for (int delta = 0; delta < 128; ++delta)
        for (int test : {pitch - delta, pitch + delta})
            if (test >= low && test <= high && key.contains(test)) return test;
    return pitch;
}

void cleanChannel(std::vector<Candidate>& notes, std::vector<size_t>& order, const Options& options,
                  TempoMap timing, double start)
{
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return notes[a].note.beat < notes[b].note.beat;
    });
    // Always judge jumps against the original melody. A correction must never cascade.
    std::vector<int> pitches;
    for (auto i : order) pitches.push_back(notes[i].pitch());
    const auto single = [&](size_t i) {
        const auto at = notes[order[i]].note.beat;
        return (!i || at - notes[order[i - 1]].note.beat > 0.025) &&
               (i + 1 == order.size() || notes[order[i + 1]].note.beat - at > 0.025);
    };
    std::array<Candidate*, 128> last {};
    for (size_t i = 0; i < order.size(); ++i)
    {
        auto& event = notes[order[i]];
        if (!event.included) continue;
        auto& note = event.note;
        auto key = options.key;
        if (options.sectionKeys)
        {
            const auto local = timing.keyAtQuarter(start + note.beat);
            if (local.root >= 0) key = local;
        }
        int pitch = pitches[i];
        bool passing = false;
        if (i && i + 1 < order.size() && single(i - 1) && single(i) && single(i + 1))
        {
            const auto& left = notes[order[i - 1]].note;
            const auto& right = notes[order[i + 1]].note;
            const int a = pitches[i - 1], b = pitches[i + 1];
            if (note.beat - left.beat - left.length <= 1 && right.beat - note.beat - note.length <= 1 &&
                left.beat + left.length <= note.beat + 0.05 && note.beat + note.length <= right.beat + 0.05)
            {
                passing = options.preservePassing && note.length <= 0.5 && key.contains(a) && key.contains(b) &&
                          std::abs(pitch - a) <= 2 && std::abs(pitch - b) <= 2 && (pitch - a) * (b - pitch) > 0;
                if (std::abs(a - b) <= 5 && std::min(std::abs(pitch - a), std::abs(pitch - b)) >= options.jump)
                {
                    if (options.octaves == Action::remove) { event.removed = true; continue; }
                    if (options.octaves == Action::correct)
                        pitch += 12 * juce::roundToInt(((a + b) * 0.5 - pitch) / 12.0);
                }
            }
        }
        const int low = std::max(options.low, event.offset), high = std::min(options.high, 127 + event.offset);
        if (low > high) continue;
        if (pitch < low) pitch += 12 * ((low - pitch + 11) / 12);
        if (pitch > high) pitch -= 12 * ((pitch - high + 11) / 12);
        if (pitch < low || pitch > high) continue;
        if (!passing && !key.contains(pitch))
        {
            if (options.outside == Action::remove) { event.removed = true; continue; }
            if (options.outside == Action::correct) pitch = closest(pitch, low, high, key);
        }
        note.key = pitch - event.offset;
        auto& prior = last[static_cast<size_t>(note.key)];
        if (prior && prior->note.chance == note.chance && prior->note.chanceGroup == note.chanceGroup &&
            prior->note.processed == note.processed)
        {
            auto& prev = prior->note;
            const auto gap = note.beat - prev.beat;
            if ((gap == 0 && options.duplicates) ||
                (gap > 0 && gap < prev.length && options.overlap == Overlap::merge))
            {
                prev.length = std::max(prev.length, gap + note.length);
                prev.velocity = std::max(prev.velocity, note.velocity);
                event.removed = true;
                continue;
            }
            if (gap >= MidiPattern::minimumLength && gap < prev.length && options.overlap == Overlap::trim)
                prev.length = gap;
        }
        prior = &event;
    }
}
}

Result process(const Arrangement& project, const Track& track, const Options& options,
               const std::vector<juce::Uuid>& selected)
{
    Result result;
    if (!available(track) || !options.key.valid() || options.low > options.high) return result;
    const auto timing = project.timing();
    const bool range = options.scope == Scope::range;
    if (range && !project.range.valid()) return result;
    const auto begin = range ? timing.quarterAtTime(project.range.start) : 0.0;
    const auto end = range ? timing.quarterAtTime(project.range.end) : std::numeric_limits<double>::max();
    for (const auto& clip : project.midiClips)
    {
        if (clip.track != track.id || clip.takeLane || clip.muted || !clip.pattern ||
            clip.end() <= begin || clip.beat >= end) continue;
        if (options.scope == Scope::clips && std::find(selected.begin(), selected.end(), clip.id) == selected.end()) continue;
        // Partial edits to repeats would also affect the same note outside the range.
        if (clip.editLock != EditLock::none || !clip.patternLink.isNull() || clip.drummer || clip.steps ||
            clip.band || clip.compSource || !clip.launcherSource.isNull() ||
            (clip.length > clip.pattern->beats + 1e-8 && (clip.beat < begin || clip.end() > end)))
        {
            ++result.skipped;
            continue;
        }
        std::array<std::vector<size_t>, 16> channels;
        std::vector<Candidate> events;
        for (const auto& note : clip.pattern->notes)
        {
            const auto at = clip.beat + note.beat;
            const bool included = note.beat < clip.length && at >= begin && at < end;
            const bool removed = included && (note.velocity < options.velocity || (options.minimumMs > 0 &&
                (timing.timeAtQuarter(at + note.length) - timing.timeAtQuarter(at)) * 1000 + 1e-7 < options.minimumMs));
            if (!removed && note.beat < clip.length) channels[static_cast<size_t>(note.channel - 1)].push_back(events.size());
            events.push_back({note, transposedMidiKey(clip, track, timing, at, 0), included, removed});
        }
        for (auto& channel : channels)
            if (!channel.empty()) cleanChannel(events, channel, options, timing, clip.beat);
        auto pattern = std::make_shared<MidiPattern>(*clip.pattern);
        pattern->notes.clear();
        for (size_t i = 0; i < events.size(); ++i)
        {
            const auto& event = events[i];
            if (!event.removed) pattern->notes.push_back(event.note);
            if (!event.included) continue;
            const auto& old = clip.pattern->notes[i];
            const bool changed = !event.removed && event.note != old;
            result.corrected += changed;
            result.removed += event.removed;
            result.marks.push_back({clip.beat + old.beat, old.length, event.note.length, old.key + event.offset,
                                    event.removed ? -1 : event.pitch(), changed, old.channel, old.velocity, event.note.velocity});
        }
        if (*pattern != *clip.pattern)
        {
            auto& replacement = result.replacements.emplace_back(clip);
            replacement.pattern = std::move(pattern);
        }
    }
    return result;
}

MidiPattern Result::audition(bool after) const
{
    MidiPattern phrase;
    if (marks.empty()) return phrase;
    auto first = std::numeric_limits<double>::max();
    auto edit = first;
    for (const auto& mark : marks)
    {
        first = std::min(first, mark.start);
        if (mark.changed || mark.pitch < 0) edit = std::min(edit, mark.start);
    }
    const auto start = edit == std::numeric_limits<double>::max() ? first : std::max(first, edit - 2);
    phrase.beats = 16;
    for (const auto& mark : marks)
    {
        const auto beat = mark.start - start;
        const auto pitch = after ? mark.pitch : mark.original;
        if (beat < 0 || beat > phrase.beats - MidiPattern::minimumLength || !juce::isPositiveAndBelow(pitch, 128)) continue;
        phrase.notes.push_back({beat, std::min(after ? mark.duration : mark.length, phrase.beats - beat), pitch,
                                after ? mark.newVelocity : mark.velocity, mark.channel});
        if (phrase.notes.size() == MidiPattern::maxEvents) break;
    }
    return phrase;
}
}
