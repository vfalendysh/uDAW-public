#include "WorkflowCases.h"
#include "../../SamplerZones.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int lowKey = 48, overlapKey = 60, highKey = 72, gapKey = 100;
constexpr double lowFrequency = 190, highFrequency = 315;
constexpr int samplesPerSlot = 24000, excerpt = 4800, steady = 1440;

std::shared_ptr<AudioSource> fixture(const char* name, double frequency)
{
    auto audio = std::make_shared<AudioSource>();
    audio->name = name;
    audio->rate = rate;
    audio->samples.setSize(1, samplesPerSlot);
    for (int i = 0; i < samplesPerSlot; ++i)
    {
        const auto t = i / rate;
        audio->samples.setSample(0, i, t < 0.10 ? 0.65f :
            static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * frequency * t)));
    }
    Session::buildPeaks(*audio);
    return audio;
}

bool matchesPitch(const juce::AudioBuffer<float>& audio, int offset, double hz)
{
    if (audio.getNumSamples() < offset + steady + excerpt) return false;
    const auto* samples = audio.getReadPointer(0, offset + steady);
    int cycles = 0;
    for (int i = 1; i < excerpt; ++i)
        if (samples[i - 1] <= 0 && samples[i] > 0) ++cycles;
    if (hz == 0) return audio.getMagnitude(0, offset + steady, excerpt) < 0.000001f;
    return std::abs(cycles - hz * excerpt / rate) <= 1.1;
}

std::shared_ptr<const AudioSource> preview(const Track& track, int key)
{
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 1;
    pattern->notes = {{0, 1, key, 100, 1}};
    return Session::renderSoundPreview(track, {}, rate, 120, std::move(pattern));
}

bool verifyMappedMix(const juce::AudioBuffer<float>& audio)
{
    return matchesPitch(audio, 0, lowFrequency) && matchesPitch(audio, samplesPerSlot, lowFrequency * 2) &&
           matchesPitch(audio, 2 * samplesPerSlot, highFrequency) && matchesPitch(audio, 3 * samplesPerSlot, 0) &&
           audio.getMagnitude(0, 15600, 2000) < 0.000001f &&
           audio.getMagnitude(0, 2 * samplesPerSlot + 12000, 2000) < 0.000001f;
}

bool readMix(const juce::File& file, juce::AudioBuffer<float>& audio)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    return reader && reader->sampleRate == rate && reader->lengthInSamples >= audio.getNumSamples() &&
           reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
}
}

int exerciseSamplerZones(const juce::File& root)
{
    const auto fail = [](const char* detail) {
        std::cerr << "Sampler zones: " << detail << std::endl;
        return 2970;
    };
    const auto lows = fixture("Zulu low sample", lowFrequency);
    const auto highs = fixture("Amber high sample", highFrequency);
    SampleInstrument low {lows, 0.12, 0.42, lowKey};
    const SampleInstrument high {highs, 0.14, 0.34, highKey};
    auto map = studio::orderedSamplerMap({low, high});
    if (!map.valid() || map.zones[0].source != lows || map.zones[1].source != highs ||
        map.zones[0].low != 0 || map.zones[0].high != 63 || map.zones[1].low != 64 || map.zones[1].high != 127)
        return fail("file order or initial partition changed");
    const auto singleZone = studio::orderedSamplerMap({low});
    if (!singleZone.valid() || singleZone.zones.front().low != 0 || singleZone.zones.front().high != 127)
        return fail("a single sample did not cover the whole keyboard");
    map.zones[0].low = 36;
    map.zones[0].high = 64;
    map.zones[1].low = 60;
    map.zones[1].high = 88;

    auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return fail("could not set up the MIDI track");
    session->setTempo(120);
    const auto id = session->arrangement().tracks.front().id;
    SampleInstrument instrument;
    instrument.keyboard = std::make_shared<const SamplerKeyboardMap>(map);
    if (!session->setSampleInstrument(id, instrument, session->revision()) || !session->undo() ||
        session->arrangement().tracks.front().sampleInstrument || !session->redo() ||
        session->arrangement().tracks.front().sampleInstrument->keyboard->zones != map.zones)
        return fail("Undo and Redo did not restore the complete map");
    if (!session->setTrackEditLocks({id}, EditLock::all) || session->setSampleInstrument(id, instrument, session->revision()) ||
        !session->undo())
        return fail("a locked track allowed editing the map");

    auto phrase = std::make_shared<MidiPattern>();
    phrase->beats = 4;
    phrase->notes = {{0, 1, lowKey, 100, 1}, {1, 1, overlapKey, 100, 1},
                     {2, 1, highKey, 100, 1}, {3, 1, gapKey, 100, 1}};
    if (!session->putMidiClip({juce::Uuid{}, id, "Mapped notes", 0, 4, phrase}))
        return fail("could not add the mapped MIDI fixture");
    const auto folder = root.getChildFile("Sampler keyboard zones");
    const auto projectFile = folder.getChildFile("Keyboard.mydaw");
    const auto collected = folder.getChildFile("Collected").getChildFile("Keyboard.mydaw");
    const auto patch = folder.getChildFile("Patches").getChildFile("Mapped.udawpatch");
    if (session->saveProject(projectFile, false).isNotEmpty() ||
        session->savePortableProject(projectFile, collected, {}).isNotEmpty() ||
        session->saveTrackPatch(id, patch, "Mapped keyboard").isNotEmpty())
        return fail("project, portable project or full patch save failed");

    session = std::make_unique<Session>();
    Track patchTrack;
    if (session->openProject(collected).isNotEmpty() ||
        Session::readTrackPatch(patch, patchTrack, Session::memoryLimit).isNotEmpty() ||
        !patchTrack.sampleInstrument || !patchTrack.sampleInstrument->keyboard)
        return fail("could not reopen the portable mapped project and patch");
    const auto track = session->arrangement().tracks.front();
    for (const auto* reopened : {&track, static_cast<const Track*>(&patchTrack)})
    {
        if (!reopened->sampleInstrument || !reopened->sampleInstrument->keyboard)
            return fail("saved map is absent");
        const auto& zones = reopened->sampleInstrument->keyboard->zones;
        if (zones.size() != 2 || !zones[0].source || !zones[1].source ||
            zones[0].source->id != lows->id || zones[1].source->id != highs->id ||
            zones[0].in != map.zones[0].in || zones[1].out != map.zones[1].out ||
            zones[0].root != lowKey || zones[1].root != highKey || zones[0].high != 64 || zones[1].low != 60)
            return fail("saved zone identity, order, roots, trims or ranges changed");
    }
    const auto mix = folder.getChildFile("Mapped.wav");
    juce::AudioBuffer<float> audio(2, 4 * samplesPerSlot);
    if (session->exportWav(mix, 48000, 32).isNotEmpty() || !readMix(mix, audio) || !verifyMappedMix(audio))
        return fail("export did not retain overlap priority, gaps, trim lengths and independent roots");

    session->seek(0);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 480);
    for (int frame = 0; frame < audio.getNumSamples(); frame += block.getNumSamples())
    {
        tick(*session, block, block.getNumSamples());
        for (int channel = 0; channel < 2; ++channel)
            audio.copyFrom(channel, frame, block, channel, 0, block.getNumSamples());
    }
    if (!verifyMappedMix(audio)) return fail("live playback differed from export");

    // A standalone patch is also a project manifest with a sibling Audio folder.
    const auto missing = patch.getSiblingFile("Audio").getChildFile("Zulu low sample.wav");
    if (!missing.deleteFile() || Session::readTrackPatch(patch, patchTrack, Session::memoryLimit).isNotEmpty())
        return fail("missing zone audio stopped the patch loading");
    if (!patchTrack.sampleInstrument || !patchTrack.sampleInstrument->keyboard ||
        patchTrack.sampleInstrument->keyboard->zones.size() != 2)
        return fail("the missing source removed the keyboard map");
    auto recovered = *patchTrack.sampleInstrument->keyboard;
    if (recovered.zones[0].source || !recovered.zones[0].missing || recovered.zones[0].missing->id != lows->id ||
        !recovered.zones[1].source || recovered.zones[1].source->id != highs->id || recovered.zones[0].out != 0.42)
        return fail("the missing source lost a zone or its settings");
    const auto silent = preview(patchTrack, overlapKey);
    const auto sounding = preview(patchTrack, highKey);
    if (!silent || !sounding || !matchesPitch(silent->samples, 0, 0) || !matchesPitch(sounding->samples, 0, highFrequency))
        return fail("missing source incorrectly fell through the overlap or muted another zone");
    auto tooShort = fixture("Short relink", lowFrequency);
    tooShort->samples.setSize(1, 2400);
    if (studio::relinkSamplerZone(recovered.zones[0], tooShort) ||
        !studio::relinkSamplerZone(recovered.zones[0], lows) || recovered.zones[0] != map.zones[0])
        return fail("relink did not guard the trim and retain exact zone settings");
    instrument.keyboard = std::make_shared<const SamplerKeyboardMap>(std::move(recovered));
    patchTrack.sampleInstrument = instrument;
    if (!session->applyTrackPatch(id, patchTrack, session->revision()) ||
        session->arrangement().tracks.front().sampleInstrument->keyboard->zones[0].source->id != lows->id)
        return fail("recovered full patch did not apply");

    // Only a chromatic patch upgrades to a full-range zone at load time.
    auto legacy = std::make_unique<Session>();
    if (legacy->addTrack({}, true) != 0) return fail("could not create legacy sampler");
    const auto legacyId = legacy->arrangement().tracks.front().id;
    for (const int mode : {0, 1, 2})
    {
        low.slices = mode == 1 ? 4 : 0;
        low.grainMs = mode == 2 ? 60 : 0;
        if (!legacy->setSampleInstrument(legacyId, low, legacy->revision())) return fail("legacy sample rejected");
        const auto before = preview(legacy->arrangement().tracks.front(), mode == 1 ? 37 : lowKey);
        const auto name = "Legacy " + juce::String(mode);
        if (legacy->saveTrackPatch(legacyId, patch.getSiblingFile(name + ".udawpatch"), name).isNotEmpty() ||
            Session::readTrackPatch(patch.getSiblingFile(name + ".udawpatch"), patchTrack, Session::memoryLimit).isNotEmpty())
            return fail("legacy single-source patch did not round-trip");
        if (mode == 0)
        {
            const auto* zone = patchTrack.sampleInstrument ? studio::singleChromaticZone(*patchTrack.sampleInstrument) : nullptr;
            if (!zone || zone->root != low.root || !near(zone->in, low.in) || !near(zone->out, low.out) ||
                patchTrack.sampleInstrument->source || !patchTrack.sampleInstrument->valid())
                return fail("legacy patch did not load as a single chromatic zone");
        }
        else if (!patchTrack.sampleInstrument || patchTrack.sampleInstrument->keyboard ||
                 patchTrack.sampleInstrument->slices != low.slices || patchTrack.sampleInstrument->grainMs != low.grainMs)
            return fail("legacy slice or grain mode changed");
        const auto after = preview(patchTrack, mode == 1 ? 37 : lowKey);
        if (!before || !after || before->frameCount() != after->frameCount() || before->frameCount() <= excerpt)
            return fail("legacy playback length changed");
        for (int i = 0; i < before->frameCount(); ++i)
            if (!near(before->samples.getSample(0, i), after->samples.getSample(0, i), 0.000001))
                return fail("legacy playback changed after reopen or chromatic zone upgrade");
    }
    auto legacyPattern = std::make_shared<MidiPattern>();
    legacyPattern->beats = 4;
    legacyPattern->notes = {{0, 2, lowKey, 100, 1}};
    const auto legacyMix = folder.getChildFile("Legacy grain.wav");
    const auto reopenedMix = folder.getChildFile("Reopened grain.wav");
    if (!legacy->putMidiClip({juce::Uuid{}, legacyId, "Legacy grain", 0, 4, legacyPattern}) ||
        legacy->exportWav(legacyMix, 48000, 32).isNotEmpty() ||
        !legacy->applyTrackPatch(legacyId, patchTrack, legacy->revision()) ||
        legacy->exportWav(reopenedMix, 48000, 32).isNotEmpty())
        return fail("legacy grain export or reopened patch apply failed");
    juce::AudioBuffer<float> after(2, audio.getNumSamples());
    if (!readMix(legacyMix, audio) || !readMix(reopenedMix, after))
        return fail("could not read the two legacy exports");
    for (int i = 0; i < audio.getNumSamples(); ++i)
        if (!near(audio.getSample(0, i), after.getSample(0, i), 0.000001))
            return fail("legacy grain export changed after reopening its patch");
    return 0;
}
}
