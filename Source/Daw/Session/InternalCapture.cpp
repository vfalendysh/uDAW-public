#include "../InternalRecording.h"
#include "CaptureSpool.h"
#include "CaptureRateTransfer.h"

studio::MixerInternalCapture Session::internalCaptureBuffers()
{
    studio::MixerInternalCapture capture;
    for (auto& take : takes)
        if (const auto index = take.route.internalTrack; take.route.isInternal() &&
            juce::isPositiveAndBelow(index, capture.sources.size()) && !capture.sources[static_cast<size_t>(index)][0])
            capture.sources[static_cast<size_t>(index)] = {take.internalSamples[0].data(), take.internalSamples[1].data()};
    return capture;
}

void Session::finishInternalCapture(const studio::MixerInternalCapture& capture, int renderedFrames, int64_t firstFrame)
{
    if (renderedFrames <= 0) return;
    const auto offset = recordingFrame(captured);
    const auto frames = recordingFrame(captured + renderedFrames) - offset;
    const auto decay = static_cast<float>(std::exp(-renderedFrames / (0.22 * rate)));
    for (auto& take : takes)
    {
        if (!take.route.isInternal() || !take.spool) continue;
        const auto& source = capture.sources[static_cast<size_t>(take.route.internalTrack)];
        if (!take.aligned)
        {
            take.start = firstFrame - captured;
            take.aligned = true;
        }
        for (int lane = 0; lane < take.route.channels(); ++lane)
        {
            auto* output = take.samples[static_cast<size_t>(lane)].data();
            const auto value = [&](int i) {
                return take.route.stereo ? source[static_cast<size_t>(lane)][i] : 0.5f * (source[0][i] + source[1][i]);
            };
            auto peak = take.peaks[static_cast<size_t>(lane)] * decay;
            if (take.rateTransfer)
                take.rateTransfer->convert(lane, output, frames, offset, captured, renderedFrames, rate / captureRate, value);
            else
                for (int i = 0; i < frames; ++i) output[i] = value(i);
            for (int i = 0; i < frames; ++i) peak = std::max(peak, std::abs(output[i]));
            take.peaks[static_cast<size_t>(lane)] = peak;
        }
        if (take.rateTransfer) writeCaptureRateBlock(take, offset, frames, captured + renderedFrames);
        else if (frames > 0) take.spool->push(&take.samples, frames);
        take.internalFrames = captured + renderedFrames;
    }
}
