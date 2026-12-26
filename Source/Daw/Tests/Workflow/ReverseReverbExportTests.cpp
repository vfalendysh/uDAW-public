#include "WorkflowCases.h"
#include "../../ReverseReverb.h"

#include <iostream>

namespace workflow_tests
{
int exerciseReverseReverbExport(const juce::File& root)
{
    namespace swell = studio::ReverseReverb;
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (!session->setTempoChange(3, TempoChange{3, 60, {4, 4}})) return 2840;

    // At 120 BPM bar 3 starts at 4 seconds. At 60 BPM the next half bar takes two
    // seconds. Two bars before the hit is 1 s + 1 frame, including the rate change.
    constexpr int anchor = 6 * 48000 + 2;
    constexpr int start = 48000 + 1;
    constexpr int trim = 6000, visible = 12000, hit = 2400;
    auto source = std::make_shared<AudioSource>();
    source->name = "Trimmed stereo hit";
    source->rate = rate;
    source->samples.setSize(2, trim + visible);
    source->samples.clear();
    for (int channel = 0; channel < 2; ++channel)
    {
        auto* data = source->samples.getWritePointer(channel);
        juce::FloatVectorOperations::fill(data, 0.75f, trim);
        for (int i = 0; i < hit; ++i)
            data[trim + i] = (channel == 0 ? 0.4f : -0.2f) * (1.0f - static_cast<float>(i) / hit);
    }
    Session::buildPeaks(*source);
    int index = -1;
    if (session->pasteClip({source, 0, trim / rate, (trim + visible) / rate}, 0, anchor / rate, index).isNotEmpty())
        return 2841;
    const auto original = session->arrangement();
    const auto& input = original.clips.front();
    swell::Settings settings;
    settings.bars = 2;
    const auto span = swell::placement(input, original.timing(), rate, settings);
    if (!span || span->start != start || span->anchor != anchor || span->end != anchor)
        return 2842;

    Clip result;
    const std::atomic<bool> cancelled {false};
    const auto error = swell::render(input, original.timing(), rate, session->audioMemoryAvailable(),
                                      settings, cancelled, result);
    if (error.isNotEmpty() || !result.source || result.source->channels() != 2 ||
        std::llround(result.start * rate) != start || std::llround(result.end() * rate) != anchor ||
        result.source->frameCount() != anchor - start)
        return 2843;
    const auto& wet = result.source->samples;
    for (int channel = 0; channel < 2; ++channel)
        if (wet.getMagnitude(channel, wet.getNumSamples() - 4800, 4800) < 0.00001f) return 2844;
    int inserted = -1;
    if (!session->addReverseReverb(index, result, original.revision, inserted) ||
        !session->undo() || session->snapshot() != original.clips || !session->redo())
        return 2845;

    const auto folder = root.getChildFile("Tempo-aligned swell");
    const auto project = folder.getChildFile("Swell.mydaw");
    const auto mix = folder.getChildFile("Swell.wav");
    if (session->saveProject(project, false).isNotEmpty()) return 2846;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty() || session->exportWav(mix, 48000, 32).isNotEmpty()) return 2847;
    const auto restored = session->snapshot();
    if (restored.size() != 2 || !juce::isPositiveAndBelow(inserted, 2)) return 2848;
    const auto& saved = restored[static_cast<size_t>(inserted)];
    if (saved.source->id != result.source->id || saved.source->externalFile != juce::File{} ||
        std::llround(saved.start * rate) != start || std::llround(saved.end() * rate) != anchor)
        return 2849;

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(mix.createInputStream().release(), true));
    juce::AudioBuffer<float> audio(2, anchor + visible);
    if (!reader || reader->numChannels != 2 || reader->sampleRate != rate ||
        reader->lengthInSamples < audio.getNumSamples() ||
        !reader->read(&audio, 0, audio.getNumSamples(), 0, true, true)) return 2850;
    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto expected = i < start ? 0.f : i < anchor ? wet.getSample(channel, i - start)
                : source->samples.getSample(channel, trim + i - anchor);
            if (!near(audio.getSample(channel, i), expected, 0.000001))
            {
                std::cerr << "Swell export mismatch on channel " << channel << " at frame " << i
                          << ": expected " << expected << ", got " << audio.getSample(channel, i) << std::endl;
                return 2851;
            }
        }
    return 0;
}
}
