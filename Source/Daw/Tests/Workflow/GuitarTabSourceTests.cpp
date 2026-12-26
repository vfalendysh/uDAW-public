#include "WorkflowFixtures.h"
#include "../../GuitarTabSource.h"
#include <algorithm>
#include <iostream>

namespace studio::guitartab
{
namespace
{
using workflow_tests::near;

bool midiSource()
{
    Arrangement project;
    project.revision = 19;
    project.tracks.resize(2);
    auto& track = project.tracks[1];
    project.tracks[0].isMidi = track.isMidi = true;
    track.followSectionTranspose = true;
    project.tempoChanges.emplace_back().overrides.transpose = -3; // Bar 2 starts at quarter 4.

    MidiPattern pattern;
    pattern.beats = 2;
    pattern.notes = {{0.25, 0.75, 52}, {0.25, 0.75, 55}, {0.25, 0.75, 60, 100, 1, 50},
                     {1.75, 0.25, 64}, {0.25, 0.25, 42, 100, 10}};
    MidiClip part{juce::Uuid{}, track.id, "Chords", 2, 2.5, std::make_shared<const MidiPattern>(pattern)};
    part.transpose = 2;
    part.chanceRepeatOffset = 3; // The 50% note plays on pass 4 only, counting from zero.
    auto muted = part;
    muted.id = juce::Uuid{};
    muted.muted = true;
    auto take = part;
    take.id = juce::Uuid{};
    take.takeLane = 1;
    auto other = part;
    other.id = juce::Uuid{};
    other.track = project.tracks[0].id;
    project.midiClips = {muted, take, other};
    if (!pattern.valid() || available(project, -1) || available(project, 2) || available(project, 1)) return false;
    project.midiClips.push_back(part);
    const auto before = project.midiClips;
    const std::atomic<bool> run{false}, cancel{true};
    std::vector<Note> notes;
    const auto has = [&](double start, double length, int pitch) {
        return std::any_of(notes.begin(), notes.end(), [&](const Note& note) {
            return near(note.start, start) && near(note.length, length) && note.pitch == pitch;
        });
    };
    if (!available(project, 1) || collect(project, 1, run, notes).isNotEmpty() || notes.size() != 6 ||
        !has(2.25, 0.75, 54) || !has(2.25, 0.75, 57) || !has(3.75, 0.25, 66) ||
        !has(4.25, 0.25, 51) || !has(4.25, 0.25, 54) || !has(4.25, 0.25, 59) ||
        project.revision != 19 || project.midiClips != before || *part.pattern != pattern ||
        !project.clips.empty() || track.autoScore) return false;

    track.followSectionTranspose = false;
    if (collect(project, 1, run, notes).isNotEmpty() || notes.size() != 6 || !has(4.25, 0.25, 62)) return false;
    // Quantizing to eighths pushes the short tail to the boundary. It must not spill into the next pass.
    track.midiProcessors.slots.push_back({juce::Uuid{}, MidiProcessorSlot::quantize, "1/8", false});
    if (collect(project, 1, run, notes).isNotEmpty() || notes.size() != 2 ||
        !has(2.5, 0.75, 54) || !has(2.5, 0.75, 57)) return false;
    track.midiProcessors.slots.clear();
    track.drumKit = true;
    if (available(project, 1)) return false;
    track.drumKit = false;
    pattern.notes = {{0, 0.25, 42, 100, 10}};
    project.midiClips.back().pattern = std::make_shared<const MidiPattern>(pattern);
    if (available(project, 1)) return false;

    // Rounding 3 * .3 just below .9 must not add another attack at the clip end.
    pattern.beats = .3;
    pattern.notes = {{0, .25, 64}};
    project.midiClips = {{juce::Uuid{}, track.id, "Three passes", 0, .9, std::make_shared<const MidiPattern>(pattern)}};
    if (collect(project, 1, run, notes).isNotEmpty() || notes.size() != 3) return false;

    // 67,200 repeats exceed the expansion limit. Failure and cancellation must preserve the old result.
    pattern.beats = MidiPattern::minimumLength;
    pattern.notes = {{0, pattern.beats, 55}};
    project.midiClips = {{juce::Uuid{}, track.id, "Short repeat", 0, 70, std::make_shared<const MidiPattern>(pattern)}};
    notes = {{1, 2, 63}};
    return available(project, 1) && collect(project, 1, cancel, notes) == "Note detection stopped." &&
           collect(project, 1, run, notes).contains("too many notes") && notes.size() == 1 && has(1, 2, 63);
}

bool audioSource()
{
    auto tone = std::make_shared<AudioSource>();
    tone->rate = workflow_tests::rate;
    tone->samples.setSize(1, juce::roundToInt(tone->rate * 0.5));
    for (int i = 0; i < tone->frameCount(); ++i)
        tone->samples.setSample(0, i, static_cast<float>(0.32 * std::sin(juce::MathConstants<double>::twoPi * 220 * i / tone->rate)));
    const auto original = tone->samples;
    Arrangement project;
    auto& track = project.tracks.emplace_back();
    auto& section = project.tempoChanges.emplace_back();
    section.bpm = 60;
    section.overrides.swing = 75;
    // Bar 2 begins at 2 s. A swung eighth later is 2.75 s, or MIDI quarter 4.5.
    project.clips = {{tone, 2.75, 0, 0.5}, {tone, 0, 0, 0.5, 1, true}, {tone, 1, 0, 0.5}};
    project.clips.back().lane = 1;
    const auto before = project.clips;
    const std::atomic<bool> run{false}, cancel{true};
    std::vector<Note> notes;
    if (!available(project, 0) || collect(project, 0, cancel, notes) != "Note detection stopped." || !notes.empty() ||
        collect(project, 0, run, notes).isNotEmpty() || notes.size() != 1 || notes.front().pitch != 57 ||
        !near(notes.front().start, 4.5, 0.06) || !near(notes.front().length, 2.0 / 3, 0.08) ||
        project.clips != before || project.revision != 0 || !project.midiClips.empty() || track.autoScore ||
        !std::equal(original.getReadPointer(0), original.getReadPointer(0) + original.getNumSamples(),
                    tone->samples.getReadPointer(0))) return false;

    track.frozen = true;
    if (available(project, 0)) return false;
    project.clips.push_back({tone, 4.75, 0, 0.5});
    project.clips.back().lane = Clip::frozenLane;
    if (!available(project, 0) || collect(project, 0, run, notes).isNotEmpty() || notes.size() != 1 ||
        notes.front().pitch != 57 || !near(notes.front().start, 6.5, 0.06)) return false;

    tone->samples.clear();
    return collect(project, 0, run, notes).contains("No stable notes") &&
           notes.size() == 1 && near(notes.front().start, 6.5, 0.06);
}

bool chordSource()
{
    constexpr std::array pitches{60, 64, 67};
    auto chord = std::make_shared<AudioSource>();
    chord->rate = workflow_tests::rate;
    chord->samples.setSize(2, static_cast<int>(chord->rate));
    for (int i = 0; i < chord->frameCount(); ++i)
    {
        double sample = 0;
        for (int pitch : pitches)
        {
            const auto hz = 440 * std::exp2((pitch - 69) / 12.0);
            sample += 0.15 * std::sin(juce::MathConstants<double>::twoPi * hz * i / chord->rate);
        }
        chord->samples.setSample(0, i, static_cast<float>(sample));
        chord->samples.setSample(1, i, static_cast<float>(-sample));
    }
    Arrangement project;
    project.tracks.emplace_back();
    project.clips.push_back({chord, 2, 0, 1});
    const std::atomic<bool> run{false}, cancel{true};
    std::vector<Note> notes;
    if (collect(project, 0, cancel, notes, true) != "Note detection stopped." || !notes.empty() ||
        collect(project, 0, run, notes, true).isNotEmpty() || notes.size() != pitches.size()) return false;
    for (int pitch : pitches)
        if (std::none_of(notes.begin(), notes.end(), [&](const Note& note) {
                return note.pitch == pitch && near(note.start, 4.0, 0.1) && note.length > 1.8;
            })) return false;
    return project.midiClips.empty() && project.tracks.size() == 1 && project.revision == 0;
}
}

bool testSources()
{
    if (!midiSource())
    {
        std::cerr << "Guitar tabs failed MIDI source checks.\n";
        return false;
    }
    if (!audioSource() || !chordSource())
    {
        std::cerr << "Guitar tabs failed audio source checks.\n";
        return false;
    }
    return true;
}
}
