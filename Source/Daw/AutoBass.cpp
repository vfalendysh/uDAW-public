#include "AutoBass.h"
#include "Session.h"

namespace
{
struct NoteEvent
{
    double first, last;
    int key, velocity;
    int quality = 0;
};

std::vector<std::vector<NoteEvent>> collectNotes(const Arrangement& project, const juce::Uuid& track,
                                                int firstBar, int count)
{
    std::vector<std::vector<NoteEvent>> results(static_cast<size_t>(count));
    const auto source = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& item) { return item.id == track; });
    if (track.isNull() || source == project.tracks.end())
        return results;
    const auto timing = project.timing();
    const auto first = timing.quarterAtBar(firstBar);
    const auto last = timing.quarterAtBar(firstBar + count);
    for (const auto& clip : project.midiClips)
    {
        if (clip.track != track || clip.takeLane > 0 || clip.muted || clip.beat >= last || clip.end() <= first)
            continue;
        const auto& pattern = *clip.pattern;
        const auto start = std::max(0, static_cast<int>(std::floor((first - clip.beat) / pattern.beats)));
        for (int repeat = start;; ++repeat)
        {
            const auto offset = clip.beat + repeat * pattern.beats;
            if (offset >= clip.end() || offset >= last)
                break;
            for (const auto& note : pattern.notes)
            {
                const auto begin = offset + note.beat;
                const auto end = std::min(clip.end(), begin + note.length);
                if (begin >= clip.end() || begin >= last || end <= first ||
                    !playsMidiNote(note, static_cast<uint32_t>(clip.chanceRepeatOffset) + repeat))
                    continue;
                const auto key = transposedMidiKey(clip, *source, timing, begin, note.key);
                if (!juce::isPositiveAndBelow(key, 128))
                    continue;
                const auto firstIndex = std::max(0, static_cast<int>(std::floor(timing.barAtQuarter(begin))) - firstBar);
                const auto lastIndex = std::min(count - 1, static_cast<int>(std::floor(timing.barAtQuarter(end - 1e-8))) - firstBar);
                for (int index = firstIndex; index <= lastIndex; ++index)
                {
                    auto& events = results[static_cast<size_t>(index)];
                    if (events.size() < 2048)
                        events.push_back({begin, end, key, note.velocity});
                }
            }
        }
    }
    return results;
}

const NoteEvent* bassSource(const std::vector<NoteEvent>& notes, double beat, bool hold)
{
    const NoteEvent* sounding = nullptr;
    const NoteEvent* previous = nullptr;
    for (const auto& note : notes)
        if (note.first <= beat + 1e-8)
        {
            if (note.last > beat + 1e-8 && (!sounding || note.key < sounding->key))
                sounding = &note;
            if (!previous || note.first > previous->first + 1e-8 ||
                (std::abs(note.first - previous->first) < 1e-8 && note.key < previous->key))
                previous = &note;
        }
    return sounding != nullptr || !hold ? sounding : previous;
}

std::vector<std::vector<NoteEvent>> collectChords(const Arrangement& project, int firstBar, int bars)
{
    std::vector<std::vector<NoteEvent>> notes(static_cast<size_t>(bars));
    const auto timing = project.timing();
    const auto first = timing.quarterAtBar(firstBar);
    const auto last = timing.quarterAtBar(firstBar + bars);
    for (size_t i = 0; i < project.chords.size(); ++i)
    {
        const auto& chord = project.chords[i];
        const auto end = i + 1 < project.chords.size() ? project.chords[i + 1].beat : last;
        if (chord.beat >= last || end <= first || chord.quality == ChordEvent::noChord)
            continue;
        const auto startBar = std::max(0, static_cast<int>(std::floor(timing.barAtQuarter(chord.beat))) - firstBar);
        const auto endBar = std::min(bars - 1, static_cast<int>(std::floor(timing.barAtQuarter(end - 1e-8))) - firstBar);
        for (int bar = startBar; bar <= endBar; ++bar)
            notes[static_cast<size_t>(bar)].push_back({chord.beat, end, 60 + chord.root, 95, chord.quality});
    }
    return notes;
}

constexpr std::array basicStyles {
    RhythmStyles::Style{"", RhythmStyles::pop, 0, 0, 0, 0, 0x1010, RhythmStyles::Grid::straight, RhythmStyles::Bass::root, 0.95f},
    RhythmStyles::Style{"", RhythmStyles::pop, 0, 0, 0, 0, 0x5555, RhythmStyles::Grid::straight, RhythmStyles::Bass::octave},
    RhythmStyles::Style{"", RhythmStyles::jazz, 0, 0, 0, 0, 0x1111, RhythmStyles::Grid::straight, RhythmStyles::Bass::walking}
};

void addStylePositions(std::vector<double>& positions, const RhythmStyles::Style& style, const AutoBassOptions& options,
                       TimeSignature meter)
{
    using namespace RhythmStyles;
    const auto pulseLength = 4.0 / meter.denominator;
    for (int pulse = 0; pulse < meter.numerator; ++pulse)
    {
        const auto phrase = pulseInPhrase(style, pulse, meter.numerator);
        for (int step = 0; step < 4; ++step)
        {
            const auto authored = hit(style.bass, phrase, step);
            const auto spare = options.variation == breakdown || options.complexity < 25;
            const auto added = (options.variation == chorus && pulse % 2 == 1 && step == 2) ||
                (options.complexity >= 76 && step == 3 && pulse % 2 == 1);
            const auto restrained = options.variation == verse && step != 0 && pulse % 2 == 1;
            const auto keep = spare ? step == 0 && (pulse == 0 || (authored && pulse % 2 == 0))
                                    : (authored || added) && !restrained;
            if (keep)
                positions.push_back((pulse + offset(style.grid, step)) * pulseLength);
        }
    }
    if (positions.empty())
        positions.push_back(0.0);
}

int movement(const NoteEvent& source, RhythmStyles::Bass motion, int role, int detail, size_t index)
{
    using enum RhythmStyles::Bass;
    if (index == 0 || detail < 25 || role == RhythmStyles::breakdown)
        return 0;
    const auto fifthOffset = source.quality == 7 ? 6 : source.quality == 8 ? 8 : 7;
    if (role == RhythmStyles::verse)
        return index % 4 == 2 && motion != root ? fifthOffset : 0;
    if (role >= RhythmStyles::alternateVariation && motion == walking)
    {
        const auto minorThird = source.quality == 1 || source.quality == 4 || source.quality == 7;
        const auto third = source.quality == 5 ? 2 : source.quality == 6 ? 5 : minorThird ? 3 : 4;
        const auto seventh = source.quality == 7 ? 9 : source.quality == 2 || minorThird ? 10 : 11;
        return std::array{0, third, fifthOffset, seventh}[index % 4];
    }
    if (motion == walking)
        return index % 4 == 2 ? fifthOffset : index % 4 == 3 && detail > 50 ? 12 : 0;
    if (motion == fifth)
        return index % 2 != 0 ? fifthOffset : 0;
    return index % 2 != 0 && (motion == octave || role == RhythmStyles::chorus) ? 12 : 0;
}
}

std::vector<std::vector<double>> bandRhythm(const Arrangement& project, const juce::Uuid& id, int firstBar, int bars)
{
    std::vector<std::vector<double>> hits(static_cast<size_t>(bars));
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& item) { return item.id == id; });
    if (track == project.tracks.end()) return hits;
    const auto timing = project.timing();
    const auto first = timing.quarterAtBar(firstBar);
    const auto last = timing.quarterAtBar(firstBar + bars);
    const auto append = [&](double quarter) {
        if (quarter < first || quarter >= last) return;
        const auto bar = static_cast<int>(std::floor(timing.barAtQuarter(quarter) + 1.0e-9));
        if (bar >= firstBar && bar < firstBar + bars)
            hits[static_cast<size_t>(bar - firstBar)].push_back(std::max(0.0, quarter - timing.quarterAtBar(bar)));
    };
    if (track->isMidi && !track->frozen)
    {
        const auto notes = collectNotes(project, id, firstBar, bars);
        for (int bar = 0; bar < bars; ++bar)
        {
            const auto& events = notes[static_cast<size_t>(bar)];
            for (const auto& note : events)
                if (!track->drumKit || note.key == 35 || note.key == 36) append(note.first);
        }
    }
    else
    {
        const auto row = static_cast<int>(track - project.tracks.begin());
        const auto from = timing.timeAtQuarter(first);
        const auto to = timing.timeAtQuarter(last);
        for (auto clip : project.clips)
        {
            if (clip.track != row || clip.muted || clip.loop || clip.compound ||
                clip.lane != (track->frozen ? Clip::frozenLane : 0) || clip.start >= to || clip.end() <= from) continue;
            if (clip.start >= from)
            {
                const auto begin = static_cast<int>(clip.in * clip.source->rate);
                const auto duration = std::min(clip.duration(), 0.02);
                const auto count = std::min(static_cast<int>(duration * clip.source->rate), clip.source->frameCount() - begin);
                juce::AudioBuffer<float> block;
                auto magnitude = 0.0f;
                if (count > 0 && clip.source->disk)
                {
                    block.setSize(clip.source->channels(), count);
                    if (clip.source->readSamples(block, 0, begin, count))
                        magnitude = block.getMagnitude(0, count);
                }
                else if (count > 0)
                    magnitude = clip.source->samples.getMagnitude(begin, count);
                if (magnitude > 0.017f)
                    append(timing.quarterAtTime(clip.start));
            }
            clip.out = std::min(clip.out, clip.in + to - clip.start + 0.05);
            const auto offset = std::max(0.0, from - clip.start - 0.05);
            clip.in += offset;
            clip.start += offset;
            for (const auto onset : Session::detectTransients(clip, 0.07, true))
                append(timing.quarterAtTime(clip.start + onset));
        }
    }
    for (auto& bar : hits)
    {
        std::sort(bar.begin(), bar.end());
        bar.erase(std::unique(bar.begin(), bar.end(), [](double a, double b) { return b - a < 0.03; }), bar.end());
    }
    return hits;
}

std::vector<MidiClip> generateBass(const Arrangement& project, const juce::Uuid& destination, const AutoBassOptions& options)
{
    if (!options.valid() || options.harmony == destination || options.groove == destination)
        return {};
    const auto timing = project.timing();
    const auto harmony = options.useChords ? collectChords(project, options.firstBar, options.bars)
                                          : collectNotes(project, options.harmony, options.firstBar, options.bars);
    const auto groove = bandRhythm(project, options.groove, options.firstBar, options.bars);
    const auto legacy = options.style < AutoBassOptions::basicStyles;
    const auto original = legacy && options.variation == RhythmStyles::main && options.complexity == 50;
    std::vector<MidiClip> result;
    for (int bar = 0; bar < options.bars; ++bar)
    {
        const auto number = options.firstBar + bar;
        const auto style = legacy ? basicStyles[static_cast<size_t>(options.style)] :
            RhythmStyles::variationStyle(options.style - AutoBassOptions::basicStyles, options.variation, number - 1);
        const auto meter = timing.atBar(number).meter;
        const auto pulse = 4.0 / meter.denominator;
        const auto barLength = meter.quartersPerBar();
        const auto at = timing.quarterAtBar(number);
        const auto index = static_cast<size_t>(bar);
        const auto& notes = harmony[index];
        if (notes.empty())
            continue;
        auto positions = groove[index];
        if (positions.empty())
        {
            if (original)
            {
                const auto step = options.style == 0 ? barLength / 2 : options.style == 1 ? pulse / 2 : pulse;
                for (double beat = 0; beat < barLength - 1e-8; beat += step)
                    positions.push_back(beat);
            }
            else
                addStylePositions(positions, style, options, meter);
            if (!original || options.style == 0)
                for (const auto& note : notes)
                    if (note.first > at && note.first < at + barLength)
                        positions.push_back(note.first - at);
        }
        if (options.fills != RhythmStyles::noFills &&
            number % (options.fills == RhythmStyles::frequentFills ? 2 : 4) == 0)
            positions.push_back(barLength - pulse * 0.25);
        std::sort(positions.begin(), positions.end());
        positions.erase(std::unique(positions.begin(), positions.end(), [](double a, double b) { return std::abs(a - b) < 0.015; }), positions.end());
        MidiPattern pattern;
        pattern.beats = barLength;
        const NoteEvent* previous = nullptr;
        size_t phraseNote = 0;
        for (size_t i = 0; i < positions.size(); ++i)
        {
            const auto beat = positions[i];
            const auto* source = bassSource(notes, at + beat, !options.useChords);
            if (!source)
                continue;
            auto key = 36 + source->key % 12;
            if (key > 43) key -= 12;
            if (original)
            {
                if (options.style == 2 && i % 4 == 2) key += 7;
            }
            else
            {
                if (!previous || previous->key % 12 != source->key % 12 || previous->quality != source->quality)
                    phraseNote = 0;
                key += movement(*source, style.movement, options.variation, options.complexity, phraseNote++);
            }
            previous = source;
            const auto next = i + 1 < positions.size() ? positions[i + 1] : barLength;
            const auto end = options.useChords ? std::min(next, source->last - at) : next;
            constexpr std::array articulation {1.0, 0.9, 0.8};
            const auto gate = original ? (options.style == 0 ? 0.95 : 0.78) :
                options.variation == RhythmStyles::breakdown ? 0.97 :
                options.variation >= RhythmStyles::alternateVariation ? style.gate :
                style.gate * articulation[static_cast<size_t>(options.variation)];
            const auto length = (end - beat) * gate;
            if (length >= MidiPattern::minimumLength)
            {
                const auto baseVelocity = 62 + source->velocity / 4 - (i % 2 ? 7 : 0);
                const auto velocity = juce::jlimit(1, 127, juce::roundToInt(
                    baseVelocity * RhythmStyles::intensity(options.feel) * options.intensity * 0.0001));
                pattern.notes.push_back({beat, length, key, velocity, 1});
            }
        }
        if (!pattern.notes.empty())
        {
            result.push_back({juce::Uuid{}, destination, legacy ? juce::String("Auto Bass") : juce::String(style.name) + " Bass",
                              at, barLength, std::make_shared<const MidiPattern>(std::move(pattern))});
            result.back().band = options.design();
        }
    }
    return result;
}
