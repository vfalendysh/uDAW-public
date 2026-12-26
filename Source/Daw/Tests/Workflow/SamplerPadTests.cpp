#include "WorkflowCases.h"
#include "../../SamplerZones.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int bankBorderA = 51, bankBorderB = 52, closedNote = 83, openNote = 99;
constexpr int probeFrames = 48000;

std::shared_ptr<AudioSource> fixture(const char* name, int frames, const auto& signal)
{
    auto source = std::make_shared<AudioSource>();
    source->name = name;
    source->rate = rate;
    source->samples.setSize(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const auto [left, right] = signal(i);
        source->samples.setSample(0, i, left);
        source->samples.setSample(1, i, right);
    }
    Session::buildPeaks(*source);
    return source;
}

SamplerMedia media(const std::shared_ptr<AudioSource>& source, int first, int last)
{
    return {source, first / rate, last / rate};
}

bool verifyDrums(const juce::AudioBuffer<float>& buffer)
{
    const auto at = [&](int frame, double left, double right) {
        if (near(buffer.getSample(0, frame), left, 0.00001) &&
            near(buffer.getSample(1, frame), right, 0.00001)) return true;
        std::cerr << "Sampler pads frame " << frame << ": expected " << left << ", " << right
                  << "; got " << buffer.getSample(0, frame) << ", " << buffer.getSample(1, frame) << std::endl;
        return false;
    };
    const auto reversedGain = 0.85 * juce::Decibels::decibelsToGain(-6.f) * std::lerp(1.0, 64 / 127.0, 0.25);
    return at(1000, 0.085, 0.0425) && at(3300, 0.34, 0.17) &&
           at(12000 + 700, 0.4 * reversedGain, 0) && at(12000 + 1600, 0.1 * reversedGain, 0) &&
           at(12000 + 2700, 0, 0) && at(24000 + 600, 0, 0.2975) &&
           at(30000 + 600, 0.238, 0) && at(30000 + 2500, 0, 0) &&
           at(45000, 0, 0);
}

bool hasEquivalentPads(const Track& track, const SamplerPadBank& expected, std::optional<int> missingIndex = {})
{
    if (!track.sampleInstrument || !track.sampleInstrument->padBank) return false;
    const auto& bank = *track.sampleInstrument->padBank;
    if (!bank.valid()) return false;
    for (size_t i = 0; i < bank.pads.size(); ++i)
    {
        auto actual = bank.pads[i];
        const auto& original = expected.pads[i];
        if (actual.media.has_value() != original.media.has_value()) return false;
        if (actual.media)
        {
            const auto& sample = *actual.media;
            const auto id = sample.source ? sample.source->id : sample.missing->id;
            if (id != original.media->source->id || sample.in != original.media->in || sample.out != original.media->out ||
                static_cast<bool>(sample.source) == (missingIndex && static_cast<int>(i) == *missingIndex))
                return false;
            actual.media = original.media;
        }
        if (actual != original) return false;
    }
    return true;
}
}

int exerciseSamplerPads(const juce::File& root)
{
    const auto fail = [](const char* detail) {
        std::cerr << "Sampler pads: " << detail << std::endl;
        return 2985;
    };
    const auto asymmetric = fixture("Trimmed sides", 5300, [](int frame) {
        if (frame < 240 || frame >= 5040) return std::pair{0.65f, 0.65f};
        return frame < 2640 ? std::pair{0.1f, 0.05f} : std::pair{0.4f, 0.2f};
    });
    const auto opened = fixture("Open hat", 20000, [](int) { return std::pair{0.f, 0.35f}; });
    const auto closed = fixture("Closed hat", 1850, [](int) { return std::pair{0.28f, 0.f}; });

    auto bank = SamplerPadBank{};
    const auto set = [&](int note, SamplerPad pad) {
        bank.pads[static_cast<size_t>(note - SamplerPadBank::firstNote)] = std::move(pad);
    };
    set(bankBorderA, {media(asymmetric, 240, 5040)});
    set(bankBorderB, {media(asymmetric, 240, 5040), -6, -1, 12, 0.25f, 0, true});
    set(closedNote, {media(closed, 0, closed->frameCount()), 0, 0, 0, 1, 3});
    set(openNote, {media(opened, 0, opened->frameCount()), 0, 0, 0, 1, 3});
    if (!bank.valid() || !bank.forNote(bankBorderA) || !bank.forNote(bankBorderB) || !bank.forNote(openNote) ||
        bank.forNote(35) || bank.forNote(36) || bank.forNote(100))
        return fail("bank boundaries or empty note mapping are wrong");

    auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return fail("could not create the instrument track");
    session->setTempo(120);
    const auto id = session->arrangement().tracks.front().id;
    SampleInstrument instrument;
    instrument.padBank = std::make_shared<const SamplerPadBank>(bank);
    if (!session->setSampleInstrument(id, instrument, session->revision()) ||
        !session->undo() || session->arrangement().tracks.front().sampleInstrument ||
        !session->redo() || !hasEquivalentPads(session->arrangement().tracks.front(), bank))
        return fail("changing the bank did not undo and redo as one edit");
    const auto phrase = std::make_shared<MidiPattern>();
    phrase->beats = 2;
    phrase->notes = {{0, 0.02, bankBorderA, 127, 1}, {0.5, 0.02, bankBorderB, 64, 1},
                     {1, 0.02, openNote, 127, 1}, {1.25, 0.02, closedNote, 127, 1},
                     {1.8, 0.02, 100, 127, 1}};
    if (!session->putMidiClip({juce::Uuid{}, id, "Cross-bank pads", 0, 2, phrase}))
        return fail("could not add the cross-bank MIDI pattern");
    const auto folder = root.getChildFile("Sampler drum pads");
    const auto project = folder.getChildFile("Pads.mydaw");
    const auto portable = folder.getChildFile("Portable").getChildFile("Pads.mydaw");
    const auto patch = folder.getChildFile("Patches").getChildFile("Pads.udawpatch");
    if (session->saveProject(project, false).isNotEmpty() || session->savePortableProject(project, portable, {}).isNotEmpty() ||
        session->saveTrackPatch(id, patch, "Pad kit").isNotEmpty())
        return fail("pad project, portable copy or full patch save failed");
    session = std::make_unique<Session>();
    Track patchTrack;
    if (session->openProject(portable).isNotEmpty() || !hasEquivalentPads(session->arrangement().tracks.front(), bank) ||
        Session::readTrackPatch(patch, patchTrack, Session::memoryLimit).isNotEmpty() || !hasEquivalentPads(patchTrack, bank))
        return fail("reopening lost bank assignments, trim, source identity or pad settings");

    juce::AudioBuffer<float> output(2, probeFrames);
    const auto wave = folder.getChildFile("Pads.wav");
    if (session->exportWav(wave, static_cast<int>(rate), 32).isNotEmpty())
        return fail("could not export the reopened pad project");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(wave.createInputStream().release(), true));
    if (!reader || !reader->read(&output, 0, probeFrames, 0, true, true) || !verifyDrums(output))
        return fail("export did not retain note mapping, reverse, gain, pan, tuning, velocity or choke");

    session->seek(0);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 125);
    for (int i = 0; i < probeFrames; i += block.getNumSamples())
    {
        tick(*session, block, block.getNumSamples());
        for (int channel = 0; channel < 2; ++channel)
            output.copyFrom(channel, i, block, channel, 0, block.getNumSamples());
    }
    if (!verifyDrums(output)) return fail("live pad playback differed from export");

    const auto lost = patch.getSiblingFile("Audio").getChildFile("Open hat.wav");
    if (!lost.deleteFile() || Session::readTrackPatch(patch, patchTrack, Session::memoryLimit).isNotEmpty() ||
        !hasEquivalentPads(patchTrack, bank, openNote - SamplerPadBank::firstNote))
        return fail("a missing source prevented reopening or disturbed other pads");
    const auto audition = [&](int note) {
        auto single = std::make_shared<MidiPattern>();
        single->beats = 1;
        single->notes = {{0, 0.1, note, 127, 1}};
        return Session::renderSoundPreview(patchTrack, {}, rate, 120, std::move(single));
    };
    const auto missing = audition(openNote), playing = audition(closedNote);
    if (!missing || !playing || missing->samples.getMagnitude(0, 0, missing->frameCount()) > 0.00001f ||
        missing->samples.getMagnitude(1, 0, missing->frameCount()) > 0.00001f ||
        playing->samples.getMagnitude(0, 400, 400) < 0.2f)
        return fail("missing audio was not silent or disabled another pad");

    const auto bankWithoutOpen = patchTrack.sampleInstrument->padBank;
    auto recovered = *bankWithoutOpen;
    auto& openPad = recovered.pads[static_cast<size_t>(openNote - SamplerPadBank::firstNote)];
    if (studio::relinkSamplerMedia(*openPad.media, closed) || recovered != *bankWithoutOpen)
        return fail("a replacement shorter than the trim was accepted or mutated the bank");
    if (!studio::relinkSamplerMedia(*openPad.media, opened) || openPad.media->source != opened)
        return fail("relink did not install the replacement audio");
    // Other pads have been reloaded from disk. Compare their stable source IDs and trims.
    patchTrack.sampleInstrument->padBank = std::make_shared<const SamplerPadBank>(std::move(recovered));
    if (!hasEquivalentPads(patchTrack, bank)) return fail("relink changed media identity, trim or settings");
    const auto restored = audition(openNote);
    if (!restored || restored->samples.getMagnitude(1, 400, 400) < 0.25f)
        return fail("relinked open hat stayed silent");
    return 0;
}
}
