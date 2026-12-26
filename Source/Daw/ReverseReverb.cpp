#include "ReverseReverb.h"

#include "EditLockChecks.h"
#include "Mixer.h"
#include "Session/SessionDetail.h"

#include <limits>
#include <new>
#include <juce_audio_basics/juce_audio_basics.h>

namespace studio::ReverseReverb
{
namespace
{
using SessionDetail::toFrame;

int measureOnset(juce::Reverb& reverb, double rate)
{
    const auto frames = static_cast<int>(std::ceil(rate * 0.06));
    juce::AudioBuffer<float> impulse(2, frames);
    impulse.clear();
    impulse.setSample(0, 0, 1.f);
    impulse.setSample(1, 0, 1.f);
    auto* left = impulse.getWritePointer(0);
    auto* right = impulse.getWritePointer(1);
    reverb.processStereo(left, right, frames);
    reverb.reset();
    for (int i = 0; i < frames; ++i)
        if (std::abs(left[i]) > 1.e-7f || std::abs(right[i]) > 1.e-7f) return i;
    return 0;
}
}

std::optional<Placement> placement(const Clip& clip, TempoMap timing, double rate, Settings settings)
{
    if (!std::isfinite(rate) || rate <= 0 || rate > 384000 ||
        (settings.bars != 1 && settings.bars != 2 && settings.bars != 4 && settings.bars != 8))
        return {};
    const auto offset = settings.anchor == Anchor::clipStart ? std::optional{0.0} : clip.visibleSyncOffset();
    if (!offset) return {};
    const auto anchor = clip.start + *offset;
    if (!std::isfinite(anchor) || anchor < 0 || anchor > Session::maxTime) return {};
    const auto first = timing.timeAtBar(timing.barAtTime(anchor) - settings.bars);
    if (!std::isfinite(first) || first >= anchor || first < -Session::maxTime) return {};
    const auto middle = toFrame(anchor, rate);
    const auto before = toFrame(first, rate);
    const auto end = settings.mirror ? std::min(toFrame(Session::maxTime, rate), 2 * middle - before) : middle;
    const auto start = std::max<int64_t>(0, before);
    if (end <= start) return {};
    return Placement{start, middle, end};
}

juce::String render(const Clip& clip, TempoMap timing, double rate, int64_t available, Settings settings,
                    const std::atomic<bool>& cancelled, Clip& result) try
{
    if (cancelled.load(std::memory_order_relaxed)) return {};
    const auto target = placement(clip, timing, rate, settings);
    if (!target) return "No reverse reverb fits before this anchor.";
    if (!clip.validSourceBounds() || !std::isfinite(settings.levelDb) || settings.levelDb < -60 || settings.levelDb > 6 ||
        !std::isfinite(settings.wet) || settings.wet < 0 || settings.wet > 1)
        return "Choose valid audio and reverse reverb levels.";

    const auto frames = target->end - target->start;
    constexpr int bytesPerFrame = 2 * sizeof(float);
    if (frames > std::numeric_limits<int>::max() || frames > available / bytesPerFrame)
        return "The reverse reverb exceeds the project's audio memory budget.";
    if (frames * bytesPerFrame > (1LL << 30) - 4096)
        return "The reverse reverb would exceed the 1 GiB audio file limit.";

    // Feed the beginning of the visible hit into the reverb, followed by silence for the tail.
    const auto responseLength = std::max(target->anchor - target->start, target->end - target->anchor);
    const auto hitLength = static_cast<int>(std::min({responseLength, toFrame(0.25, rate),
                                                    toFrame(clip.end(), rate) - target->anchor}));
    if (hitLength <= 0) return "The clip has no visible audio after this anchor.";
    juce::AudioBuffer<float> hit(2, hitLength);
    hit.clear();
    auto input = clip;
    input.muted = false;
    if (const auto error = Mixer::renderClip(input, hit.getWritePointer(0), hit.getWritePointer(1),
                                             hitLength, target->anchor, rate, timing); error.isNotEmpty())
        return error;
    const auto tailFade = std::min(hitLength / 4, static_cast<int>(toFrame(0.01, rate)));
    if (tailFade > 0) hit.applyGainRamp(hitLength - tailFade, tailFade, 1.f, 0.f);

    auto source = std::make_shared<AudioSource>();
    source->name = clip.displayName().substring(0, 100) + " - Reverse reverb";
    source->format = "Rendered WAV";
    source->rate = rate;
    source->samples.setSize(2, static_cast<int>(frames));

    juce::ScopedNoDenormals silence;
    juce::Reverb reverb;
    juce::Reverb::Parameters parameters;
    parameters.roomSize = 0.95f;
    parameters.damping = 0.38f;
    parameters.wetLevel = 1.f / 3.f;
    parameters.dryLevel = 0.f;
    reverb.setParameters(parameters);
    reverb.setSampleRate(rate);
    const auto onset = settings.wet > 0 ? measureOnset(reverb, rate) : 0;
    const auto gain = juce::Decibels::decibelsToGain(settings.levelDb);
    const auto edge = static_cast<int>(std::min(frames / 4, toFrame(0.002, rate)));
    const auto before = static_cast<int>(target->anchor - target->start);
    const auto after = static_cast<int>(target->end - target->anchor);
    std::array<float, Mixer::blockSize> left, right;
    const auto smoothEdge = [edge, frames](int index) {
        return edge == 0 ? 1.f : static_cast<float>(std::min<int64_t>({edge, index + 1, frames - index})) / edge;
    };
    auto* outputLeft = source->samples.getWritePointer(0);
    auto* outputRight = source->samples.getWritePointer(1);
    const auto* hitLeft = hit.getReadPointer(0);
    const auto* hitRight = hit.getReadPointer(1);
    for (int offset = 0; offset < responseLength + onset; offset += Mixer::blockSize)
    {
        if (cancelled.load(std::memory_order_relaxed)) return {};
        const auto count = static_cast<int>(std::min<int64_t>(Mixer::blockSize, responseLength + onset - offset));
        std::fill_n(left.begin(), count, 0.f);
        std::fill_n(right.begin(), count, 0.f);
        if (const auto inputCount = std::min(count, hitLength - offset); inputCount > 0)
        {
            std::copy_n(hitLeft + offset, inputCount, left.begin());
            std::copy_n(hitRight + offset, inputCount, right.begin());
        }
        if (settings.wet > 0) reverb.processStereo(left.data(), right.data(), count);
        for (int i = std::max(0, onset - offset); i < count; ++i)
        {
            const auto response = offset + i - onset;
            const auto dryLeft = response < hitLength ? hitLeft[response] : 0.f;
            const auto dryRight = response < hitLength ? hitRight[response] : 0.f;
            const auto l = gain * (settings.wet * left[static_cast<size_t>(i)] + (1.f - settings.wet) * dryLeft);
            const auto r = gain * (settings.wet * right[static_cast<size_t>(i)] + (1.f - settings.wet) * dryRight);
            if (!std::isfinite(l) || !std::isfinite(r)) return "The reverse reverb produced invalid audio.";
            if (response < before)
            {
                const auto index = before - 1 - response;
                outputLeft[index] = smoothEdge(index) * l;
                outputRight[index] = smoothEdge(index) * r;
            }
            if (response < after)
            {
                const auto index = before + response;
                outputLeft[index] = smoothEdge(index) * l;
                outputRight[index] = smoothEdge(index) * r;
            }
        }
    }
    if (cancelled.load(std::memory_order_relaxed)) return {};
    Session::buildPeaks(*source);
    result = {std::move(source), target->start / rate, 0, frames / rate, 1, false, clip.track};
    return {};
}
catch (const std::bad_alloc&)
{
    return "Could not allocate audio for the reverse reverb.";
}
}

bool Session::addReverseReverb(int sourceIndex, Clip result, uint64_t expectedRevision, int& inserted)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !editableClip(sourceIndex, true) ||
        !result.source || result.source->rate != rate || result.source->externalFile != juce::File{} ||
        !result.validSourceBounds() || !result.validPlaybackSettings() || !std::isfinite(result.start) ||
        result.start < 0 || result.end() > maxTime + 1.e-9 || result.lane != 0 ||
        result.track != state.clips[static_cast<size_t>(sourceIndex)].track ||
        !state.tracks[static_cast<size_t>(result.track)].acceptsAudio())
        return false;
    Arrangement pending;
    pending.clips.push_back(result);
    if (availableMemory(&pending) < 0) return false;

    state.clips.reserve(state.clips.size() + 1);
    checkpoint();
    inserted = static_cast<int>(state.clips.size());
    state.clips.push_back(std::move(result));
    return true;
}
