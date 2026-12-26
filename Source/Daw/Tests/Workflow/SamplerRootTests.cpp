#include "WorkflowCases.h"
#include "../../SamplerRoot.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
template<typename Signal>
std::shared_ptr<AudioSource> samplerFixture(Signal signal, int channels = 2)
{
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Sampler root fixture";
    audio->rate = rate;
    audio->samples.setSize(channels, static_cast<int>(0.6 * rate));
    for (int channel = 0; channel < channels; ++channel)
        for (int i = 0; i < audio->frameCount(); ++i)
            audio->samples.setSample(channel, i, static_cast<float>(signal(i / rate, channel)));
    Session::buildPeaks(*audio);
    return audio;
}

double wave(double hz, double seconds)
{
    return std::sin(juce::MathConstants<double>::twoPi * hz * seconds);
}

bool transposesAt(Track track, int note, double frequency)
{
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 1;
    notes->notes = {{0, 1, note, 100, 1}};
    const auto rendered = Session::renderSoundPreview(std::move(track), {}, rate, 120, std::move(notes));
    const auto start = static_cast<int>(0.03 * rate);
    const auto end = static_cast<int>(0.13 * rate);
    if (!rendered || rendered->frameCount() <= end) return false;
    const auto* samples = rendered->samples.getReadPointer(0);
    int cycles = 0;
    for (int i = start; i < end; ++i)
        if (samples[i - 1] <= 0 && samples[i] > 0) ++cycles;
    return std::abs(cycles - frequency * (end - start) / rate) <= 1.1;
}
}

int exerciseSamplerRoot(const juce::File& root)
{
    const auto fail = [](const char* detail) {
        std::cerr << "Sampler root: " << detail << std::endl;
        return 2960;
    };
    for (const auto expected : {40, 60, 81})
    {
        const auto hz = juce::MidiMessage::getMidiNoteInHertz(expected);
        const auto audio = samplerFixture([hz](double time, int channel) {
            const auto sound = time < 0.1 || time >= 0.55
                ? wave(197, time) + wave(428, time) : wave(hz, time) + 0.18 * wave(2 * hz, time);
            return (channel == 0 ? 0.3 : -0.25) * sound;
        });
        SampleInstrument sample {audio, 0.1, 0.55};
        const auto estimate = studio::estimateSamplerRoot(sample);
        if (estimate != expected)
        {
            std::cerr << "Sampler root: expected MIDI note " << expected << ", got " << estimate.value_or(-1) << std::endl;
            return 2961;
        }
        sample.root = *estimate;
        Track track;
        track.isMidi = true;
        track.sampleInstrument = sample;
        if (!transposesAt(track, expected, hz) || !transposesAt(track, expected + 12, 2 * hz))
            return fail("sample playback did not match the root and octave");
    }

    const auto detect = [](const std::shared_ptr<AudioSource>& audio) {
        return studio::estimateSamplerRoot({audio, 0, audio->duration()});
    };
    if (detect(samplerFixture([](double, int) { return 0.f; }, 1)) ||
        detect(samplerFixture([](double, int) { return 0.5f; }, 1)) ||
        detect(samplerFixture([](double t, int) { return 0.0005 * wave(440, t); })))
        return fail("silence, DC, or very quiet audio produced a root");
    juce::Random noise(1207);
    if (detect(samplerFixture([&](double t, int) {
            return (2 * noise.nextFloat() - 1) * 0.5 * std::exp(-t * 25);
        }, 1)))
        return fail("the percussive sample produced a root");
    if (detect(samplerFixture([](double t, int) {
            return 0.16 * (wave(261.6256, t) + wave(329.6276, t) + wave(391.9954, t));
        }, 1)) ||
        detect(samplerFixture([](double t, int channel) { return 0.3 * wave(channel == 0 ? 440 : 554.365, t); })) ||
        detect(samplerFixture([](double t, int) { return 0.3 * wave(t < 0.3 ? 220 : 330, t); }, 1)))
        return fail("chords or conflicting notes produced a root");

    auto instance = std::make_unique<Session>();
    auto& session = *instance;
    if (session.addTrack({}, true) != 0) return fail("could not create the sampler test track");
    const auto id = session.arrangement().tracks.front().id;
    auto audio = samplerFixture([](double t, int) { return 0.37 * wave(440, t); }, 1);
    SampleInstrument sample {audio, 0, audio->duration()};
    sample.root = studio::estimateSamplerRoot(sample).value_or(60);
    if (sample.root != 69 || !session.setSampleInstrument(id, sample, session.revision()))
        return fail("could not set the detected root");
    sample.root = 67;
    if (!session.setSampleInstrument(id, sample, session.revision()) ||
        !session.undo() || session.arrangement().tracks.front().sampleInstrument->root != 69 ||
        !session.redo() || session.arrangement().tracks.front().sampleInstrument->root != 67)
        return fail("manual root undo or redo did not preserve precedence");

    const auto folder = root.getChildFile("Detected sampler root");
    const auto project = folder.getChildFile("Sampler.mydaw");
    const auto patchFile = folder.getChildFile("Sampler.udawpatch");
    if (session.saveProject(project, true).isNotEmpty() ||
        session.saveTrackPatch(id, patchFile, "Sampler root test").isNotEmpty())
        return fail("could not save the sampler project and patch");
    instance = std::make_unique<Session>();
    auto& reopened = *instance;
    Track patch;
    if (reopened.openProject(project).isNotEmpty() ||
        Session::readTrackPatch(patchFile, patch, Session::memoryLimit).isNotEmpty())
        return fail("could not reopen the sampler project and patch");
    const auto projectSampler = reopened.arrangement().tracks.front().sampleInstrument;
    if (!projectSampler || projectSampler->root != 67 || !patch.sampleInstrument || patch.sampleInstrument->root != 67)
        return fail("the manual root changed after project or patch reload");
    // With G4 chosen as the manual root, the next G must sound one octave above our 440 Hz sample.
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 1, 79, 100, 1}};
    const auto wav = folder.getChildFile("Manual root.wav");
    if (!reopened.putMidiClip({juce::Uuid{}, id, "Root octave", 0, 4, pattern}) ||
        reopened.exportWav(wav, 48000, 32).isNotEmpty())
        return fail("could not export the reopened sampler");
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(wav.createInputStream().release(), true));
    juce::AudioBuffer<float> output(2, 4800);
    if (!reader || reader->sampleRate != rate || !reader->read(&output, 0, 4800, 1440, true, true))
        return fail("could not read the exported sampler audio");
    int cycles = 0;
    const auto* data = output.getReadPointer(0);
    for (int i = 1; i < output.getNumSamples(); ++i)
        if (data[i - 1] <= 0 && data[i] > 0) ++cycles;
    if (std::abs(cycles - 88) > 1) return fail("export did not retain the manual root");
    return 0;
}
}
