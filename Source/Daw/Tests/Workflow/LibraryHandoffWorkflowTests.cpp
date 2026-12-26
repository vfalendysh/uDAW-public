#include "WorkflowCases.h"
#include "../../AudioFileFormats.h"
#include "../../LibraryHandoff.h"
#include <cstdio>

namespace workflow_tests
{
namespace
{
double frequency(const AudioSource& source, double from, double to)
{
    const auto first = juce::roundToInt(from * source.rate);
    const auto last = std::min(juce::roundToInt(to * source.rate), source.samples.getNumSamples());
    const auto* mono = source.samples.getReadPointer(0);
    int crossings = 0;
    for (int i = first + 1; i < last; ++i)
        if (mono[i - 1] < 0 && mono[i] >= 0) ++crossings;
    return last > first ? crossings * source.rate / (last - first) : 0;
}
}

int exerciseLibraryHandoff(const juce::File& root)
{
    const auto fail = [](const char* detail) { std::fprintf(stderr, "Library handoff: %s\n", detail); return 2066; };
    const auto folder = root.getChildFile("Library Handoff Fixtures");
    if (folder.createDirectory().failed()) return fail("could not create fixture directory");
    const auto path = folder.getChildFile("Tone [120bpm] [key C major].wav");
    const auto untagged = folder.getChildFile("Tone [120bpm] Version A.wav");
    juce::AudioBuffer<float> tone(1, static_cast<int>(rate * 2));
    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample(0, i, static_cast<float>(0.35 * std::sin(juce::MathConstants<double>::twoPi * 261.626 * i / rate)));
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = path.createOutputStream();
        auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                                                  .withNumChannels(1).withBitsPerSample(24));
        if (!writer || !writer->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples())) return fail("could not write source tone");
    }
    if (!path.copyFileTo(untagged)) return fail("could not create incomplete tag fixture");
    juce::MemoryBlock original;
    if (!path.loadFileAsData(original)) return fail("could not read original bytes");
    const auto sounds = studio::scanLoopLibrary({folder.getFullPathName()});
    const auto tagged = std::find_if(sounds.begin(), sounds.end(), [&](const auto& sound) { return sound.file == path; });
    const auto plain = std::find_if(sounds.begin(), sounds.end(), [&](const auto& sound) { return sound.file == untagged; });
    if (tagged == sounds.end() || plain == sounds.end() || tagged->bpm != 120 || tagged->taggedKey != MusicalKey{0, 0} ||
        plain->bpm != 120 || plain->taggedKey || studio::taggedLibraryKey("Hook [Bb minor]") != MusicalKey{10, 1} ||
        studio::taggedLibraryKey("Hook [Am] [Dm]")) return fail("trusted tags or loose filename filtering changed");

    Session project;
    TempoChange first{1, 120, {}}, next{2, 100, {}};
    first.overrides.key = {0, 0};
    next.overrides.key = {2, 0};
    if (!project.setTempoChange(1, first) || !project.setTempoChange(2, next) || project.addTrack("Loop", false) != 0)
        return fail("could not create Override Track sections");
    const auto arrangement = project.arrangement();
    const auto position = arrangement.timing().timeAtBar(2);
    const auto opening = studio::resolveLibraryDestination(arrangement.timing(), 0);
    const auto target = studio::resolveLibraryDestination(arrangement.timing(), position);
    if (opening != studio::LibraryDestination{120, {0, 0}} || target != studio::LibraryDestination{100, {2, 0}})
        return fail("wrong destination at the section boundary");
    const auto automatic = studio::resolveLibraryHandoff(*tagged, target, {true, true, {}});
    const auto manual = studio::resolveLibraryHandoff(*tagged, target, {true, true, -3});
    const auto tempoOnly = studio::resolveLibraryHandoff(*tagged, target, {true, false, {}});
    const auto fallback = studio::resolveLibraryHandoff(*plain, target, {false, true, -3});
    const auto differentScale = studio::resolveLibraryHandoff(*tagged, {100, {2, 1}}, {true, true, {}});
    if (!near(automatic.durationRatio, 1.2) || automatic.suggestedSemitones != 2 || automatic.semitones != 2 ||
        manual.semitones != -3 || tempoOnly.semitones != 0 || !tempoOnly.needsRender() || fallback.needsRender() ||
        fallback.canMatchKey || !differentScale.canMatchKey || differentScale.suggestedSemitones || differentScale.semitones != 0)
        return fail("incorrect automatic, manual, disabled, plain or incompatible-scale mapping");

    std::shared_ptr<const AudioSource> imported, audition, shifted, stretched, raw;
    const auto prepare = [&](const studio::LibrarySound& item, const studio::LibraryHandoff& handoff, bool preview,
                             std::shared_ptr<const AudioSource>& output) {
        const auto error = studio::prepareLibraryAudio(item, handoff, rate, project.audioMemoryAvailable(), preview, output);
        if (error.isNotEmpty()) std::fprintf(stderr, "Library handoff audio: %s\n", error.toRawUTF8());
        return error.isEmpty() && output;
    };
    if (!prepare(*tagged, automatic, false, imported) || !prepare(*tagged, automatic, true, audition) ||
        !prepare(*tagged, manual, false, shifted) || !prepare(*tagged, tempoOnly, false, stretched) ||
        !prepare(*plain, fallback, false, raw)) return fail("could not prepare comparison renders");
    constexpr double pitchToleranceHz = 5;
    if (!near(imported->duration(), 2.4) || !near(audition->duration(), imported->duration()) ||
        audition->samples.getNumChannels() != 2 || !near(frequency(*imported, 0.6, 1.6), 293.665, pitchToleranceHz) ||
        !near(frequency(*audition, 0.6, 1.6), frequency(*imported, 0.6, 1.6), 1) ||
        !near(shifted->duration(), 2.4) || !near(frequency(*shifted, 0.6, 1.6), 220, pitchToleranceHz) ||
        !near(stretched->duration(), 2.4) || !near(frequency(*stretched, 0.6, 1.6), 261.626, pitchToleranceHz) ||
        !near(raw->duration(), 2) || !near(frequency(*raw, 0.6, 1.6), 261.626, pitchToleranceHz))
        return fail("rendered tempo, pitch or preview differs from the selected mapping");

    auto listening = std::make_unique<Session>();
    if (!listening->previewAudio(audition, true)) return fail("session rejected corrected audition");
    AudioSource monitored;
    monitored.rate = rate;
    monitored.samples.setSize(2, static_cast<int>(rate * 1.7));
    juce::AudioBuffer<float> block(2, 256);
    for (int start = 0; start < monitored.samples.getNumSamples(); start += block.getNumSamples())
    {
        const auto frames = std::min(block.getNumSamples(), monitored.samples.getNumSamples() - start);
        tick(*listening, block, frames);
        monitored.samples.copyFrom(0, start, block, 0, 0, frames);
    }
    if (!near(frequency(monitored, 0.6, 1.6), 293.665, pitchToleranceHz))
        return fail("session preview did not output the corrected pitch");

    int index = -1;
    if (project.pasteClip({imported, 0, 0, imported->duration()}, 0, position, index).isNotEmpty() || index != 0 ||
        !project.undo() || !project.arrangement().clips.empty() || !project.redo()) return fail("insert undo/redo failed");
    const auto file = root.getChildFile("Library Handoff Project").getChildFile("Project.udaw");
    const auto exported = root.getChildFile("Library Handoff Export.wav");
    Session reopened;
    if (project.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.exportWav(exported, static_cast<int>(rate)).isNotEmpty()) return fail("project round trip or export failed");
    const auto restored = reopened.arrangement();
    SampleInstrument mix;
    juce::MemoryBlock unchanged;
    if (restored.clips.size() != 1 || !near(restored.clips.front().start, position) ||
        !near(restored.clips.front().duration(), 2.4) ||
        !near(frequency(*restored.clips.front().source, 0.6, 1.6), 293.665, pitchToleranceHz) ||
        Session::readSampleInstrument(exported, reopened.audioMemoryAvailable(), mix).isNotEmpty() ||
        !near(frequency(*mix.source, position + 0.6, position + 1.6), 293.665, pitchToleranceHz) ||
        !path.loadFileAsData(unchanged) || unchanged != original) return fail("printed derivative or original asset changed");
    return 0;
}
}
