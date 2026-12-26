#include "WorkflowCases.h"
#include "../../AudioZeroCrossing.h"
#include "../../DiskRecording.h"

#include <limits>

namespace workflow_tests
{
namespace
{
int compareSplitExports()
{
    constexpr int trim = 80, crossing = 232, length = 1024;
    auto source = std::make_shared<AudioSource>();
    source->name = "Short stereo fade";
    source->rate = rate;
    source->samples.setSize(2, trim + length);
    for (int i = 0; i < source->frameCount(); ++i)
    {
        const float value = i < crossing ? 0.5f : -0.25f;
        source->samples.setSample(0, i, value);
        source->samples.setSample(1, i, -0.5f * value);
    }
    Session::buildPeaks(*source);
    Clip clip {source, 0, trim / rate, (trim + length) / rate};
    clip.fadeIn = 240 / rate;
    clip.fadeOut = 120 / rate;
    auto session = std::make_unique<Session>();
    int index = -1;
    if (session->pasteClip(clip, 0, 0, index).isNotEmpty()) return 2920;
    const auto render = [&](juce::AudioBuffer<float>& output) {
        const juce::TemporaryFile file(".wav");
        if (session->exportWav(file.getFile(), 48000, 32).isNotEmpty()) return false;
        // A recorded clip can be backed by a WAV with no in-memory sample data.
        auto recording = std::make_shared<AudioSource>();
        recording->rate = rate;
        recording->disk = DiskRecording::open(file.getFile());
        if (!recording->disk) return false;
        const auto snapped = studio::nearestClipZeroCrossing({recording, 0, 0, length / rate},
            150 / rate, {0, length / rate}, {120, {}, {}});
        if (!snapped || std::llround(*snapped * rate) != crossing - trim) return false;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.getFile().createInputStream().release(), true));
        return reader && reader->numChannels == 2 && reader->lengthInSamples >= length &&
               reader->read(&output, 0, length, 0, true, true);
    };
    juce::AudioBuffer<float> before(2, length), after(2, length);
    std::optional<double> boundary;
    if (!render(before) || session->split(index, 150 / rate, {}, true, &boundary) != 1 ||
        !boundary || std::llround(*boundary * rate) != crossing - trim) return 2921;
    const auto split = session->snapshot();
    if (split.size() != 2 || std::llround(split[0].out * rate) != crossing ||
        std::llround(split[1].in * rate) != crossing || std::llround(split[1].end() * rate) != length ||
        !render(after)) return 2922;
    for (int channel = 0; channel < 2; ++channel)
    {
        if (before.getMagnitude(channel, 0, length) < 0.1f) return 2923;
        for (int frame = 0; frame < length; ++frame)
            if (!near(before.getSample(channel, frame), after.getSample(channel, frame), 1.e-6)) return 2924;
    }
    return 0;
}
}

int exerciseZeroCrossingSearch()
{
    using studio::nearestZeroCrossing;
    juce::AudioBuffer<float> mono(1, 32);
    auto* samples = mono.getWritePointer(0);
    juce::FloatVectorOperations::fill(samples, 1.f, 32);
    if (nearestZeroCrossing(mono, 16, 1, 31, 8)) return 2900; // Clipped DC.
    juce::FloatVectorOperations::fill(samples + 10, -0.25f, 10);
    if (nearestZeroCrossing(mono, 15.0, 1, 31, 5) != 10 ||
        nearestZeroCrossing(mono, 15.1, 1, 31, 5) != 20 ||
        nearestZeroCrossing(mono, 15.0, 1, 31, 4) ||
        nearestZeroCrossing(mono, 10.0, 11, 19, 15) ||
        nearestZeroCrossing(mono, 10.0, 11, 20, 10) != 20) return 2901;
    if (nearestZeroCrossing(mono, std::numeric_limits<double>::quiet_NaN(), 1, 31, 4) ||
        nearestZeroCrossing(mono, 10, 11, 9, 4) ||
        nearestZeroCrossing(mono, 10, 1, 31, -1)) return 2902;

    // The zero sample itself is a valid cut, including at a very short fade.
    samples[25] = 0.f;
    if (nearestZeroCrossing(mono, 25.0, 25, 25, 2) != 25) return 2903;
    juce::AudioBuffer<float> single(1, 1);
    single.clear();
    if (nearestZeroCrossing(single, 0, 0, 1, 96)) return 2904;

    juce::AudioBuffer<float> stereo(2, 32);
    stereo.clear();
    if (nearestZeroCrossing(stereo, 15.5, 1, 31, 8)) return 2905;
    stereo.copyFrom(0, 0, mono, 0, 0, 32);
    if (nearestZeroCrossing(stereo, 11, 1, 31, 3) != 10) return 2906;
    auto* right = stereo.getWritePointer(1);
    juce::FloatVectorOperations::fill(right, -0.5f, 32);
    juce::FloatVectorOperations::fill(right + 11, 0.5f, 9);
    // Only the crossing at 20 is shared. Independent per-channel edits would shift phase.
    if (nearestZeroCrossing(stereo, 10, 1, 31, 4) ||
        nearestZeroCrossing(stereo, 10, 1, 31, 10) != 20) return 2907;
    return compareSplitExports();
}
}
