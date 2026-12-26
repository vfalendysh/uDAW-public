#include "../Session.h"
#include "../Mixer.h"
#include "../InternalRecording.h"
#include "SessionDetail.h"

using SessionDetail::toFrame;
using SessionDetail::recordingLookAhead;
using SessionDetail::outputWindow;

void Session::prefetchRecordBacking(int channels, int64_t position, int64_t elapsed, int count)
{
    // Schedule by unwrapped time so even a short loop only refreshes every 40 ms.
    nextBackingLookAhead = elapsed + toFrame(0.04, rate);
    const auto horizon = recordingLookAhead(rate) + count;
    const auto remaining = recordPasses ? toFrame(captureRange.end, rate) - position : horizon;
    mixer->prefetchRecordings(state, channels, position, static_cast<int>(std::min<int64_t>(remaining, horizon)), -1, 0);
    if (recordPasses && remaining <= horizon && elapsed + remaining < captureEnd)
    {
        const auto span = toFrame(captureRange.end, rate) - captureStart;
        mixer->prefetchRecordings(state, channels, captureStart, static_cast<int>(std::min<int64_t>(span, horizon)), -1, 0);
    }
}

int Session::renderRecordBacking(float* const* outputs, int channels, int count, MixerInput* input,
                                  studio::MixerInternalCapture* capture)
{
    struct LoopLayers final : MixerTimelineInput
    {
        LoopLayers(Session& owner, int layer, int64_t length, int captured)
            : session(owner), pass(layer), passFrames(length), available(captured) {}

        int read(MixerInput::Tracks& tracks, int64_t start, int frames) override
        {
            const auto within = start - session.captureStart;
            if (within < 0 || within >= passFrames) return 0;
            // Mixer lookahead can read beyond the pass end. The next pass has its own reset and warmup.
            const auto count = static_cast<int>(std::min<int64_t>(frames, passFrames - within));
            session.readLoopLayers(tracks, count, static_cast<int>(within), pass, passFrames, available);
            return count;
        }

        Session& session;
        int pass;
        int64_t passFrames;
        int available;
    };
    const auto regionEnd = captureRange.valid() ? toFrame(captureRange.end, rate) : 0;
    const auto passFrames = regionEnd - captureStart;
    std::bitset<64> silentClips;
    if (!recordPasses && !recordInTakeLane && autoLoopPasses == 0)
        for (const auto& take : takes)
            if (!captureRange.valid() || take.route.midi)
                silentClips.set(static_cast<size_t>(take.route.track));
    for (const auto& take : takes)
        if (take.route.isInternal())
            silentClips.set(static_cast<size_t>(take.route.track));
    int offset = 0;
    while (offset < count)
    {
        if (captureRange.valid() && backingOffset >= captureEnd)
        {
            requestedStop = captureEnd;
            break;
        }
        if (recordPasses && frame >= regionEnd)
        {
            frame = captureStart + (backingOffset - captureStart) % passFrames;
            mixer->reset(true);
            resetPluginsAtBoundary();
        }
        const auto size = captureRange.valid()
            ? static_cast<int>(std::min<int64_t>(count - offset, (autoLoopPasses > 0 ? captureEnd : regionEnd) - frame)) : count - offset;
        if (size <= 0)
        {
            requestedStop = backingOffset;
            break;
        }
        auto output = outputWindow<OutputControl::maxChannels>(outputs, channels, offset);
        const auto pass = loopOverdub ? static_cast<int>((backingOffset - captureStart) / passFrames) : 0;
        const auto within = loopOverdub ? static_cast<int>(frame - captureStart) : 0;
        if (pass > 0)
            scheduleLoopMidi(passFrames, within, pass, size);
        if (looperOnly && autoLoopPasses > 0)
        {
            if (autoLooperTake.hasLoop)
                renderStagedAutoLoop(output.data(), std::min(channels, OutputControl::maxChannels), size,
                                     backingOffset - captureStart + looperPhaseOffset, false);
        }
        else
        {
            if (backingOffset >= nextBackingLookAhead)
                prefetchRecordBacking(channels, frame, backingOffset, count - offset);
            LoopLayers layers(*this, pass, passFrames, captured + count);
            if (capture) capture->offset = offset;
            mixer->render(state, output.data(), std::min(channels, OutputControl::maxChannels), size, frame, true, input, offset,
                          pass > 0 ? &layers : nullptr, true, silentClips, false, nullptr, capture);
        }
        if (autoLoopPasses > 0 && (continuingLooper || frame + size > regionEnd))
        {
            const auto first = continuingLooper ? 0 : static_cast<int>(std::max<int64_t>(0, regionEnd - frame));
            const auto activeChannels = std::min(channels, OutputControl::maxChannels);
            auto next = outputWindow<OutputControl::maxChannels>(output.data(), activeChannels, first);
            renderAutoLoop(next.data(), activeChannels, size - first, frame + first);
        }
        const auto baseCompleted = looperOnly && autoLoopPasses > 0 && !continuingLooper &&
            looperOptions.stopMetronome && frame < regionEnd && frame + size >= regionEnd;
        const auto audibleClick = click && !looperClickSuppressed;
        const auto normalClickFrames = baseCompleted ? static_cast<int>(regionEnd - frame) : size;
        const auto renderNormalClick = [&](int first, int frames) {
            if (!audibleClick || frames <= 0) return;
            if (looperOnly && autoLoopPasses > 0)
                renderLooperClick(outputs, channels, frames, frame + first - captureStart + looperPhaseOffset,
                                  passFrames, offset + first);
            else
                renderClick(outputs, channels, frames, frame + first, true, offset + first);
        };
        const auto countInStart = captureStart + autoLoopPasses * passFrames;
        if (performanceCountInFrames > 0 && frame + size > countInStart && frame < countInStart + performanceCountInFrames)
        {
            const auto first = static_cast<int>(std::max<int64_t>(0, countInStart - frame));
            const auto end = static_cast<int>(std::min<int64_t>(size, countInStart + performanceCountInFrames - frame));
            renderNormalClick(0, std::min(first, normalClickFrames));
            renderLooperClick(outputs, channels, end - first, frame + first - countInStart, passFrames, offset + first);
            if (!baseCompleted) renderNormalClick(end, size - end);
        }
        else
            renderNormalClick(0, normalClickFrames);
        if (baseCompleted) looperClickSuppressed = click;
        offset += size;
        backingOffset += size;
        frame += size;
    }
    if (input && offset < count)
    {
        auto output = outputWindow<OutputControl::maxChannels>(outputs, channels, offset);
        mixer->render(state, output.data(), std::min(channels, OutputControl::maxChannels), count - offset, frame, false, input, offset);
    }
    if (captureRange.valid() && backingOffset >= captureEnd)
        requestedStop = captureEnd;
    return offset;
}
