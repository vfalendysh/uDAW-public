#include "AutoPiano.h"
#include "AutoBass.h"
#include "Session.h"

namespace
{
std::vector<int> chordVoicing(const ChordEvent& chord, const std::vector<int>& previous, int detail)
{
    const auto& intervals = ChordEvent::tones[static_cast<size_t>(chord.quality)];
    std::vector<int> rootPosition;
    const auto root = 60 + chord.root;
    for (const auto offset : intervals)
        if (offset >= 0) rootPosition.push_back(root + offset);
    if (detail < 20 && rootPosition.size() > 3) rootPosition.pop_back();
    std::vector<int> best;
    auto bestCost = std::numeric_limits<int>::max();
    auto candidate = rootPosition;
    for (size_t inversion = 0; inversion < rootPosition.size(); ++inversion)
    {
        for (const auto shift : {-24, -12, 0})
        {
            auto notes = candidate;
            for (auto& note : notes) note += shift;
            if (notes.front() < 53 || notes.back() > 79) continue;
            auto cost = std::abs(notes.front() - 60) + static_cast<int>(inversion);
            for (size_t i = 0; i < std::min(previous.size(), notes.size()); ++i)
                cost += 2 * std::abs(previous[i] - notes[i]);
            if (cost < bestCost) { best = std::move(notes); bestCost = cost; }
        }
        std::rotate(candidate.begin(), candidate.begin() + 1, candidate.end());
        candidate.back() += 12;
    }
    return best.empty() ? rootPosition : best;
}
}

std::optional<MidiClip> generatePiano(const Arrangement& project, const juce::Uuid& track, const AutoPianoOptions& options)
{
    if (!options.valid() || track == options.rhythm) return {};
    const auto timing = project.timing();
    const auto start = timing.quarterAtBar(options.firstBar);
    const auto end = timing.quarterAtBar(options.firstBar + options.bars);
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = end - start;
    std::vector<int> previous, voicing;
    const ChordEvent* voiced = nullptr;
    auto chord = std::upper_bound(project.chords.begin(), project.chords.end(), start,
        [](double beat, const ChordEvent& entry) { return beat < entry.beat; });
    if (chord != project.chords.begin()) --chord;
    const auto velocity = (36 + options.intensity * 77 / 100) * RhythmStyles::intensity(options.feel) / 100;
    const auto rhythm = bandRhythm(project, options.rhythm, options.firstBar, options.bars);
    for (auto bar = options.firstBar; bar < options.firstBar + options.bars; ++bar)
    {
        const auto barStart = timing.quarterAtBar(bar);
        const auto barEnd = timing.quarterAtBar(bar + 1);
        const auto pulse = 4.0 / timing.atTime(timing.timeAtQuarter(barStart) + 1.0e-5).meter.denominator;
        for (; chord != project.chords.end() && chord->beat < barEnd; ++chord)
        {
            const auto next = std::next(chord);
            const auto chordEnd = next != project.chords.end() ? next->beat : end;
            const auto first = std::max(barStart, chord->beat);
            const auto last = std::min(barEnd, chordEnd);
            if (last - first >= MidiPattern::minimumLength && chord->quality != ChordEvent::noChord)
            {
                if (voiced != &*chord)
                {
                    voicing = chordVoicing(*chord, previous, options.complexity);
                    previous = voicing;
                    voiced = &*chord;
                }
                const auto push = [&](double time, double duration, int note, int accent) {
                    const auto length = std::min(last - time, duration);
                    if (length >= MidiPattern::minimumLength)
                        pattern->notes.push_back({time - start, length, note, std::clamp(velocity + accent, 1, 127), 1});
                };
                const auto bass = 36 + chord->root;
                const auto& hits = rhythm[static_cast<size_t>(bar - options.firstBar)];
                if (std::any_of(hits.begin(), hits.end(), [&](double hit) { return barStart + hit >= first && barStart + hit < last; }))
                {
                    size_t step = 0;
                    for (const auto hit : hits)
                    {
                        const auto time = barStart + hit;
                        if (time < first || time >= last) continue;
                        if (options.style == 1) push(time, pulse * 0.6, voicing[step++ % voicing.size()], 0);
                        else
                            for (size_t note = 0; note < voicing.size(); ++note)
                                push(time + (options.style == 3 ? note * pulse * 0.037 : 0), pulse * 0.65, voicing[note], 0);
                    }
                }
                else if (options.style == 0)
                {
                    push(first, last - first, bass, -8);
                    for (const auto note : voicing) push(first, last - first, note, 0);
                }
                else
                {
                    push(first, pulse * (options.style == 2 ? 0.72 : 1.85), bass, -7);
                    const auto division = pulse / (options.complexity >= 70 && options.style == 1 ? 4 : 2);
                    const auto onset = options.style == 2 && last - first > division * 1.1 ? first + division : first;
                    for (int step = 0; onset + step * division < last - MidiPattern::minimumLength; ++step)
                    {
                        const auto time = onset + step * division;
                        if (options.style == 1)
                        {
                            const auto index = static_cast<size_t>(step) % voicing.size();
                            push(time, division * (options.complexity > 45 ? 0.96 : 0.78), voicing[index], step % 4 == 0 ? 3 : -5);
                        }
                        else if (options.style == 2)
                        {
                            if (step % 2 == 0 || (options.complexity >= 65 && step % 4 == 3))
                                for (const auto note : voicing) push(time, division * 0.70, note, step % 4 == 0 ? 3 : -6);
                        }
                        else if (step == 0 || (step % 4 == 2 && options.complexity >= 30))
                        {
                            for (size_t note = 0; note < voicing.size(); ++note)
                                push(time + note * division * 0.12, division * 1.65, voicing[note], note == 0 ? 2 : -5);
                        }
                    }
                }
                if (options.fills != RhythmStyles::noFills &&
                    bar % (options.fills == RhythmStyles::frequentFills ? 2 : 4) == 0 && last == barEnd)
                    for (size_t i = 0; i < voicing.size(); ++i)
                    {
                        const auto onset = last - pulse * (0.43 - 0.06 * i);
                        if (onset >= first) push(onset, pulse * 0.17, voicing[i] + 12, -10);
                    }
            }
            if (chordEnd >= barEnd - 1.0e-8) break;
        }
        if (pattern->notes.size() > MidiPattern::maxEvents) return {};
    }
    if (pattern->notes.empty() || !pattern->valid()) return {};
    MidiClip clip {juce::Uuid{}, track, "Auto Piano", start, pattern->beats, std::move(pattern)};
    clip.band = options.design();
    return clip;
}
