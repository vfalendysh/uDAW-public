#include "WorkflowCases.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int hitFrames = 512;
constexpr int firstHit = 1024, secondHit = 4096, lastHit = 8192;
constexpr int totalFrames = lastHit + 2048;

bool writeStereoHit(const juce::File& file)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                                              .withNumChannels(2).withBitsPerSample(24));
    juce::AudioBuffer<float> samples(2, hitFrames);
    juce::FloatVectorOperations::fill(samples.getWritePointer(0), 0.25f, hitFrames);
    juce::FloatVectorOperations::fill(samples.getWritePointer(1), -0.125f, hitFrames);
    return writer && writer->writeFromAudioSampleBuffer(samples, 0, hitFrames);
}

bool checkHits(const juce::AudioBuffer<float>& sound, bool layer, const char* path)
{
    for (int i = 0; i < totalFrames; ++i)
    {
        const bool selected = (i >= firstHit && i < firstHit + 1536) || i >= lastHit;
        const bool original = (i >= secondHit && i < secondHit + 1024) || (layer && selected);
        const bool hit = (i >= firstHit && i < firstHit + hitFrames) || (i >= lastHit && i < lastHit + hitFrames);
        const float bed = original ? 0.0625f : 0.0f;
        if (!near(sound.getSample(0, i), bed + (hit ? 0.25f : 0.0f)) ||
            !near(sound.getSample(1, i), bed - (hit ? 0.125f : 0.0f)))
        {
            std::cerr << path << " (layer=" << layer << ") unexpected stereo sample at " << i
                      << ": " << sound.getSample(0, i) << ", " << sound.getSample(1, i) << std::endl;
            return false;
        }
    }
    return true;
}
}

int exerciseSampleBatchPlayback(const juce::File& root)
{
    using Action = Session::BatchSampleAction;
    for (const auto action : {Action::newLayer, Action::replaceInPlace})
    {
        const bool layer = action == Action::newLayer;
        const auto folder = root.getChildFile(layer ? "Layered hits" : "Replaced hits");
        const auto hit = folder.getChildFile("Short stereo.wav");
        const auto project = folder.getChildFile("Batch.mydaw");
        const auto output = folder.getChildFile("Mix.wav");
        if (folder.createDirectory().failed() || !writeStereoHit(hit)) return 2801;
        auto session = std::make_unique<Session>();
        auto source = std::make_shared<AudioSource>();
        source->name = "Original";
        source->rate = rate;
        source->samples.setSize(2, 4096);
        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::fill(source->samples.getWritePointer(channel), 0.0625f, 4096);
        Session::buildPeaks(*source);
        std::vector<int> pasted;
        if (session->pasteClips({{source, firstHit / rate, 128 / rate, 1664 / rate},
                                 {source, secondHit / rate, 0, 1024 / rate},
                                 {source, lastHit / rate, 768 / rate, 2816 / rate}},
                                0, firstHit / rate, pasted).isNotEmpty() || pasted.size() != 3) return 2802;
        if (session->applyBatchSample(hit, {pasted[0], pasted[2]}, action, session->revision()).isNotEmpty() ||
            !hit.deleteFile() || session->saveProject(project, false).isNotEmpty()) return 2803;

        // A regular linked save must still own the padded sound, even without the imported file.
        session = std::make_unique<Session>();
        if (session->openProject(project).isNotEmpty() || session->exportWav(output, 48000, 32).isNotEmpty())
            return 2804;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(output.createInputStream().release(), true));
        juce::AudioBuffer<float> mix(2, totalFrames);
        if (!reader || reader->numChannels != 2 || reader->lengthInSamples < totalFrames ||
            !reader->read(&mix, 0, totalFrames, 0, true, true) || !checkHits(mix, layer, "Export")) return 2805;
        session->seek(0);
        session->togglePlayback();
        juce::AudioBuffer<float> block(2, 256);
        for (int frame = 0; frame < totalFrames; frame += block.getNumSamples())
        {
            tick(*session, block, block.getNumSamples());
            for (int channel = 0; channel < 2; ++channel)
                mix.copyFrom(channel, frame, block, channel, 0, block.getNumSamples());
        }
        if (!checkHits(mix, layer, "Playback")) return 2806;
    }
    return 0;
}
}
