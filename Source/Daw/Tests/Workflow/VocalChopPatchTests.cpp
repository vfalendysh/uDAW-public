#include "WorkflowCases.h"
#include "../../VocalChopPatch.h"
#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int beat = 24000;
constexpr std::array melody {36, 40, 44, 39, 41, 46};
constexpr int length = static_cast<int>(melody.size()) * beat;

// Analyse the stable middle of each syllable with a Hann-windowed tone probe.
double power(const AudioSource& source, double hz)
{
    constexpr int samples = 7200;
    const auto* data = source.samples.getReadPointer(0, 2880);
    double real = 0, imaginary = 0;
    for (int i = 0; i < samples; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * i;
        const auto weighted = data[i] * (.5 - .5 * std::cos(phase / samples));
        real += weighted * std::cos(phase * hz / rate);
        imaginary += weighted * std::sin(phase * hz / rate);
    }
    return real * real + imaginary * imaginary;
}

bool checkSound(const SamplerPadBank& bank)
{
    constexpr std::array steps {0, 3, 7, 12};
    for (int i = 0; i < 12; ++i)
    {
        const auto& pad = bank.pads[i];
        if (!pad.media || !pad.media->source || pad.tune != 0) return false;
        const auto& source = *pad.media->source;
        if (source.frameCount() < 12000 || source.rate != rate || source.channels() != 1 ||
            source.frameCount() != bank.pads[i - i % 4].media->source->frameCount()) return false;
        const auto hz = 110. * std::exp2(steps[i % 4] / 12.);
        double harmonics = 0, interleaved = 0;
        for (int n = 1; n <= 8; ++n)
        {
            harmonics += power(source, n * hz);
            interleaved += power(source, (n - .5) * hz);
        }
        if (!(harmonics > 1 && harmonics > 10 * interleaved))
        {
            std::cerr << source.name << " missing expected harmonic series at " << hz << " Hz\n";
            return false;
        }
    }

    // The Eh vowel's lower resonance stays near 520 Hz. Plain double-speed
    // playback would move the resonance to 1040 Hz and retain the raw ratio.
    const auto& base = *bank.pads[4].media->source;
    const auto& octave = *bank.pads[7].media->source;
    const auto ratio = [](const AudioSource& source, double pitch) {
        const auto body = power(source, 2 * pitch) + power(source, 3 * pitch);
        const auto upper = power(source, 4 * pitch) + power(source, 5 * pitch) + power(source, 6 * pitch);
        return body / std::max(1.e-12, upper);
    };
    const auto unchanged = ratio(base, 110), compensated = ratio(octave, 220);
    std::cout << "PL-014 Eh resonance ratios " << unchanged << " and " << compensated << "\n";
    return compensated > 1.5 * unchanged && compensated > 1;
}

bool exportPattern(const Session& session, const juce::File& path, juce::AudioBuffer<float>& audio)
{
    if (session.exportWav(path, static_cast<int>(rate), 32).isNotEmpty()) return false;
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(path.createInputStream().release(), true));
    return reader && reader->sampleRate == rate && reader->lengthInSamples >= length &&
           reader->read(&audio, 0, length, 0, true, true);
}

bool panMatches(const juce::AudioBuffer<float>& audio, int index, float pan)
{
    const auto offset = index * beat + 2500;
    const auto left = audio.getRMSLevel(0, offset, 8200);
    const auto right = audio.getRMSLevel(1, offset, 8200);
    if (left < .001f || right < .001f) return false;
    return near(right / left, (1.f + std::min(0.f, pan)) / (1.f - std::max(0.f, pan)), .005);
}
}

int exerciseVocalChopPatch(const juce::File& root)
{
    const auto fail = [](const char* reason) {
        std::cerr << "Vowel Steps: " << reason << "\n";
        return 2986;
    };
    const auto patch = studio::buildVocalChopPatch();
    if (!patch.isMidi || !patch.sampleInstrument || !patch.sampleInstrument->padBank ||
        !patch.sampleInstrument->valid() || !checkSound(*patch.sampleInstrument->padBank))
        return fail("unexpected pitch, formant location, duration or mapping");

    auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return fail("could not add an instrument track");
    const auto id = session->arrangement().tracks.front().id;
    session->setTempo(120);
    if (!session->applyTrackPatch(id, patch, session->revision()) || !session->undo() ||
        session->arrangement().tracks.front().sampleInstrument || !session->redo())
        return fail("could not apply, undo and redo the patch");
    auto phrase = std::make_shared<MidiPattern>();
    phrase->beats = static_cast<double>(melody.size());
    for (size_t i = 0; i < melody.size(); ++i)
        phrase->notes.push_back({static_cast<double>(i), .125, melody[i], 112, 1});
    if (!session->putMidiClip({juce::Uuid{}, id, "Vowel sequence", 0, phrase->beats, phrase}))
        return fail("could not sequence all three chops");

    const auto folder = root.getNonexistentChildFile("Vowel Steps", "");
    const auto working = folder.getChildFile("Working");
    const auto original = working.getChildFile("Steps.mydaw");
    const auto portable = folder.getChildFile("Collected").getChildFile("Steps.mydaw");
    const auto saved = folder.getChildFile("Patches").getChildFile("Steps.udawpatch");
    juce::AudioBuffer<float> audio(2, length), after(2, length);
    if (folder.createDirectory().failed() || !exportPattern(*session, folder.getChildFile("First.wav"), audio) ||
        !panMatches(audio, 0, -.55f) || !panMatches(audio, 1, 0) || !panMatches(audio, 2, .55f))
        return fail("default pad placement was not left, centre and right");

    auto changed = *patch.sampleInstrument;
    auto pads = std::make_shared<SamplerPadBank>(*changed.padBank);
    pads->pads[0].pan = .70f;
    changed.padBank = pads;
    if (!session->setSampleInstrument(id, changed, session->revision()) ||
        !exportPattern(*session, folder.getChildFile("Changed.wav"), audio) || !panMatches(audio, 0, .70f) ||
        !panMatches(audio, 1, 0) || !panMatches(audio, 2, .55f) || !panMatches(audio, 3, -.55f))
        return fail("editing one pad changed another pad's stereo placement");

    if (session->saveProject(original, false).isNotEmpty() ||
        session->savePortableProject(original, portable, {}).isNotEmpty() ||
        session->saveTrackPatch(id, saved, "Vowel Steps").isNotEmpty())
        return fail("could not save the sampler, project or portable copy");
    session.reset();
    if (!working.moveFileTo(folder.getChildFile("Disconnected")))
        return fail("could not take the original test project offline");

    session = std::make_unique<Session>();
    Track recalled;
    if (session->openProject(portable).isNotEmpty() ||
        Session::readTrackPatch(saved, recalled, Session::memoryLimit).isNotEmpty() ||
        !recalled.sampleInstrument || !recalled.sampleInstrument->padBank ||
        !checkSound(*recalled.sampleInstrument->padBank) || !near(recalled.sampleInstrument->padBank->pads[0].pan, .70f))
        return fail("portable project or patch could not resolve its own media");
    if (!exportPattern(*session, folder.getChildFile("Reopened.wav"), after))
        return fail("could not export the reopened sequence");
    for (int side = 0; side < 2; ++side)
        if (!std::equal(audio.getReadPointer(side), audio.getReadPointer(side) + length, after.getReadPointer(side)))
            return fail("portable sequence changed samples after reopening");

    session->seek(0);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 240);
    for (int i = 0; i < length; i += block.getNumSamples())
    {
        tick(*session, block, block.getNumSamples());
        for (int side = 0; side < 2; ++side)
            if (!std::equal(block.getReadPointer(side), block.getReadPointer(side) + block.getNumSamples(),
                            after.getReadPointer(side, i), [](float a, float b) { return near(a, b, .00001); }))
                return fail("live sequence differed from its reopened export");
    }
    return 0;
}
}
