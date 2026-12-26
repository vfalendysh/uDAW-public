#include "AudioFileFormats.h"
#include "EditLockChecks.h"
#include "LoopTempoClock.h"
#include "ClipEnvelope.h"
#include "../Shared/Dsp/PitchEditing.h"
#include "Mixer.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace
{
struct AudioSlice
{
    const AudioSource& source;
    int first, length;

    explicit AudioSlice(const Clip& clip)
        : source(*clip.source),
          first(std::clamp(static_cast<int>(std::llround(clip.in * source.rate)), 0, source.samples.getNumSamples())),
          length(std::clamp(static_cast<int>(std::llround(clip.out * source.rate)), first, source.samples.getNumSamples()) - first)
    {}

    int channels() const { return source.samples.getNumChannels(); }

    auto inputAt(int offset) const
    {
        std::array<const float*, 2> pointers {};
        for (int channel = 0; channel < channels(); ++channel)
            pointers[channel] = source.samples.getReadPointer(channel, first + offset);
        return pointers;
    }
};

std::shared_ptr<AudioSource> editSource(juce::String name, double rate, int channels, int frames)
{
    auto source = std::make_shared<AudioSource>();
    source->name = name.substring(0, 200);
    source->rate = rate;
    source->format = "Rendered WAV";
    source->bitDepth = 32;
    source->floatingPoint = true;
    source->samples.setSize(channels, frames);
    return source;
}

juce::String checkRender(int64_t frames, double rate, int channels, int64_t available)
{
    if (frames * channels * static_cast<int64_t>(sizeof(float)) > (1LL << 30) - 4096)
        return "The edit would exceed the 1 GiB audio file limit.";
    return AudioFileFormats::validateLength(frames, rate, channels, available);
}

void assignSource(Clip& clip, std::shared_ptr<AudioSource> source)
{
    Session::buildPeaks(*source);
    clip.source = std::move(source);
    clip.syncPoint.reset();
    clip.loop.reset();
    clip.offlineFx.reset();
    clip.compound.reset();
    clip.processHistory.reset();
    clip.in = 0;
    clip.out = std::min(clip.source->duration(), Session::maxTime - clip.start);
    clip.normalizeFades();
}

bool stretchChannels(const auto& input, int count, const auto& output, int length, int channels, double rate, float semitones = 0)
{
    if (count == length && semitones == 0)
    {
        for (int channel = 0; channel < channels; ++channel)
            std::copy_n(input[channel], count, output[channel]);
        return true;
    }
    const auto window = std::max(64, static_cast<int>(std::min({rate * 0.12, count * 0.5, length * 0.5})));
    signalsmith::stretch::SignalsmithStretch<float> stretch(0);
    stretch.configure(channels, window, window / 4);
    stretch.setTransposeSemitones(semitones);
    return stretch.exact(input, count, output, length);
}

bool stretchRegion(const AudioSlice& slice, int first, int count, AudioSource& result, int start, int length, float semitones = 0)
{
    const auto input = slice.inputAt(first);
    std::array<float*, 2> output {};
    for (int channel = 0; channel < slice.channels(); ++channel)
        output[channel] = result.samples.getWritePointer(channel, start);
    return stretchChannels(input, count, output, length, slice.channels(), slice.source.rate, semitones);
}

std::optional<double> estimatePitch(const AudioSlice& slice, int centre, bool chooseChannel = false)
{
    const auto stride = std::max(1, juce::roundToInt(slice.source.rate / 6000));
    const auto rate = slice.source.rate / stride;
    const auto minLag = std::max(2, static_cast<int>(rate / (chooseChannel ? 1500 : 1100)));
    const auto maxLag = static_cast<int>(rate / (chooseChannel ? 37 : 55));
    const auto length = maxLag + maxLag / 2;
    auto input = slice.inputAt(0);
    const auto begin = std::clamp(centre - (length + maxLag) * stride / 2, 0, slice.length);
    if (begin + (length + maxLag) * stride > slice.length)
        return {};
    const auto energy = [&](int channel) {
        double sum = 0;
        for (int i = begin; i < begin + (length + maxLag) * stride; i += stride)
            sum += input[channel][i] * input[channel][i];
        return sum;
    };
    const auto channel = chooseChannel && slice.channels() == 2 && energy(1) > energy(0) ? 1 : 0;
    const auto sample = [&](int i) {
        float value = 0;
        for (int j = 0; j < stride; ++j)
            value += input[channel][begin + i * stride + j];
        return value / stride;
    };
    std::array<float, 640> samples {};
    if (length + maxLag > static_cast<int>(samples.size()))
        return {};
    for (int i = 0; i < length + maxLag; ++i)
        samples[static_cast<size_t>(i)] = sample(i);
    std::array<double, 256> differences {};
    const auto detected = studio::detectMonophonicFrequency(std::span(samples).first(length + maxLag),
                                                             rate, minLag, maxLag, differences);
    if (!detected) return {};
    return 69 + 12 * std::log2(*detected / 440.0);
}
}

int64_t Session::audioMemoryAvailable() const
{
    const std::scoped_lock guard(mutex);
    return availableMemory();
}

juce::String Session::renderStretchedClip(Clip& clip, double duration, int64_t available) try
{
    if (clip.loop) return "Bake the audio loop before processing its samples.";
    if (!clip.source || !std::isfinite(duration) || !(clip.duration() > 0))
        return "Choose a valid clip and length.";
    const auto ratio = duration / clip.duration();
    if (ratio < 0.5 || ratio > 2)
        return "Choose a length between 50% and 200% of the clip.";
    if (clip.start + duration > maxTime)
        return "The stretched clip would extend past the timeline.";
    if (clip.source->disk) return "Bounce a shorter range before processing this recording.";
    const AudioSlice slice(clip);
    const auto rate = slice.source.rate;
    if (std::abs(duration - clip.duration()) <= 0.5 / rate)
        return {};
    if (studio::hasClipPitchSuffix(clip) && !clip.offlineFx && !clip.compound)
        return studio::stretchClipPitchEnvelope(clip, duration, available);
    const auto outputFrames = static_cast<int64_t>(std::llround(duration * rate));
    if (slice.length <= 0)
        return "The clip has no audio to stretch.";
    if (const auto error = checkRender(outputFrames, rate, slice.channels(), available); error.isNotEmpty())
        return error;

    auto source = editSource(clip.displayName() + " (Stretched)", rate, slice.channels(), static_cast<int>(outputFrames));
    if (!stretchRegion(slice, 0, slice.length, *source, 0, static_cast<int>(outputFrames)))
        return "This clip is too short for pitch-preserving stretch.";
    clip.fadeIn *= ratio;
    clip.fadeOut *= ratio;
    clip.fadeInOffset *= ratio;
    clip.fadeOutOffset *= ratio;
    for (auto& point : clip.gainEnvelope) point.time *= ratio;
    std::erase_if(clip.gainEnvelope, [](const auto& point) { return point.time > maxTime; });
    assignSource(clip, std::move(source));
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate the stretched audio.";
}

juce::String Session::renderReversedClip(Clip& clip, int64_t available) try
{
    if (clip.loop) return "Bake the audio loop before processing its samples.";
    if (clip.source->disk) return "Bounce a shorter range before processing this recording.";
    const AudioSlice slice(clip);
    if (const auto error = checkRender(slice.length, slice.source.rate, slice.channels(), available); error.isNotEmpty())
        return error;
    auto source = editSource(clip.displayName() + " (Reversed)", slice.source.rate, slice.channels(), slice.length);
    const auto input = slice.inputAt(0);
    for (int channel = 0; channel < slice.channels(); ++channel)
        std::reverse_copy(input[channel], input[channel] + slice.length, source->samples.getWritePointer(channel));
    std::swap(clip.fadeIn, clip.fadeOut);
    std::swap(clip.fadeInOffset, clip.fadeOutOffset);
    std::swap(clip.fadeInShape, clip.fadeOutShape);
    if (!clip.gainEnvelope.empty())
    {
        const auto duration = clip.duration();
        auto reversed = Envelope{};
        if (clip.gainEnvelope.back().time > duration) reversed.push_back({0, studio::clipGainAt(clip.gainEnvelope, duration)});
        for (auto point = clip.gainEnvelope.rbegin(); point != clip.gainEnvelope.rend(); ++point)
            if (point->time <= duration && (reversed.empty() || point->time < duration))
                reversed.push_back({duration - point->time, point->value});
        if (reversed.size() > Clip::maxGainPoints) reversed.pop_back();
        clip.gainEnvelope = std::move(reversed);
    }
    assignSource(clip, std::move(source));
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

juce::String Session::bakeClipGainEnvelope(Clip& clip, int64_t available, TempoMap timing) try
{
    if (clip.gainEnvelope.empty()) return {};
    const auto rate = clip.source->rate;
    const auto frames = std::llround(clip.duration() * rate);
    const auto channels = clip.source->channels();
    if (const auto error = checkRender(frames, rate, channels, available); error.isNotEmpty()) return error;
    auto source = editSource(clip.displayName() + " (Gain)", rate, channels, static_cast<int>(frames));
    auto render = clip;
    render.gain = 1;
    render.muted = render.invertedPolarity = false;
    render.fadeIn = render.fadeOut = render.fadeInOffset = render.fadeOutOffset = 0;
    source->samples.clear();
    std::array<float, Mixer::blockSize> unusedRight {};
    const auto start = std::llround(clip.start * rate);
    for (int offset = 0; offset < frames; offset += Mixer::blockSize)
    {
        const auto count = static_cast<int>(std::min<int64_t>(Mixer::blockSize, frames - offset));
        unusedRight.fill(0);
        if (const auto error = Mixer::renderClip(render, source->samples.getWritePointer(0, offset),
                channels == 2 ? source->samples.getWritePointer(1, offset) : unusedRight.data(), count, start + offset, rate, timing);
            error.isNotEmpty()) return error;
    }
    assignSource(clip, std::move(source));
    clip.gainEnvelope.clear();
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

juce::String Session::bakeAudioLoop(Clip& clip, int64_t available, TempoMap timing) try
{
    if (!clip.loop || !clip.validSourceBounds()) return "Choose a valid audio loop.";
    const auto& dry = *clip.source;
    const auto frames = std::llround(clip.duration() * dry.rate);
    if (dry.disk) return "Bounce a shorter range before processing this recording.";
    const auto channels = dry.samples.getNumChannels();
    if (const auto error = checkRender(frames, dry.rate, channels, available); error.isNotEmpty()) return error;
    auto rendered = editSource(clip.displayName() + " (Loop)", dry.rate, channels, static_cast<int>(frames));
    const LoopTempoClock clock(timing, clip.start, clip.start, clip.end());
    for (int i = 0; i < rendered->samples.getNumSamples(); ++i)
    {
        const auto elapsed = i / dry.rate;
        const auto offset = clip.loop->followsTempo() ? clock.sinceStart(clip.start + elapsed) * clip.loop->sourceSecondsPerBeat() : elapsed;
        const auto [lower, upper, fraction] = clip.loop->samplePoint(clip.in + offset, dry.rate, dry.samples.getNumSamples() - 1);
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* input = dry.samples.getReadPointer(channel);
            rendered->samples.setSample(channel, i, input[lower] + (input[upper] - input[lower]) * fraction);
        }
    }
    assignSource(clip, std::move(rendered));
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

juce::String Session::renderTransposedClip(Clip& clip, float semitones, int64_t available, bool preserveSource) try
{
    if (clip.loop) return "Bake the audio loop before processing its samples.";
    if (semitones == 0)
        return {};
    if (!std::isfinite(semitones) || semitones < -24 || semitones > 24)
        return "Choose a shift between -24 and +24 semitones.";
    if (clip.source->disk) return "Bounce a shorter range before processing this recording.";
    const AudioSlice slice(clip);
    const auto frames = preserveSource ? slice.source.samples.getNumSamples() : slice.length;
    if (const auto error = checkRender(frames, slice.source.rate, slice.channels(), available); error.isNotEmpty())
        return error;
    auto source = editSource(clip.displayName() + " (Transposed)", slice.source.rate, slice.channels(), frames);
    if (preserveSource)
        for (int channel = 0; channel < slice.channels(); ++channel)
            source->samples.copyFrom(channel, 0, slice.source.samples, channel, 0, frames);
    if (!stretchRegion(slice, 0, slice.length, *source, preserveSource ? slice.first : 0, slice.length, semitones))
        return "This clip is too short to transpose.";
    if (preserveSource)
    {
        const auto taper = std::min(slice.length / 2, juce::roundToInt(slice.source.rate * 0.005));
        for (int channel = 0; channel < slice.channels(); ++channel)
            for (int edge = 0; edge < taper; ++edge)
            {
                const auto amount = static_cast<float>(edge) / static_cast<float>(taper);
                for (const auto position : {slice.first + edge, slice.first + slice.length - edge - 1})
                    source->samples.setSample(channel, position, std::lerp(slice.source.samples.getSample(channel, position),
                                                                          source->samples.getSample(channel, position), amount));
            }
        buildPeaks(*source);
        clip.source = std::move(source);
    }
    else assignSource(clip, std::move(source));
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

std::shared_ptr<AudioSource> Session::renderReversePreview(Clip clip, double rate, int64_t available) try
{
    clip = clip.section(std::max(clip.start, clip.end() - 20), clip.end());
    clip.start = 0;
    clip.muted = false;
    const auto frames = std::llround(clip.duration() * rate);
    if (checkRender(frames, rate, 2, available).isNotEmpty() ||
        renderReversedClip(clip, available - frames * 2 * static_cast<int64_t>(sizeof(float))).isNotEmpty())
        return {};
    auto preview = editSource(clip.displayName(), rate, 2, static_cast<int>(frames));
    preview->samples.clear();
    Mixer::renderClip(clip, preview->samples.getWritePointer(0), preview->samples.getWritePointer(1),
                      static_cast<int>(frames), 0, rate);
    return preview;
}
catch (const std::bad_alloc&) { return {}; }

namespace
{
juce::String renderWarp(std::span<Clip*> clips, const std::vector<WarpPoint>& points, int64_t available)
{
    if (std::any_of(clips.begin(), clips.end(), [](const auto* clip) { return clip->loop.has_value(); }))
        return "Bake the audio loop before processing its samples.";
    if (std::none_of(points.begin(), points.end(), [](WarpPoint item) { return item.source != item.target; }))
        return {};
    const auto& first = *clips.front();
    const AudioSlice reference(first);
    const auto rate = reference.source.rate;
    const auto totalFrames = reference.length;
    auto channels = 0;
    std::vector<AudioSlice> slices;
    for (const auto* clip : clips)
    {
        const auto& slice = slices.emplace_back(*clip);
        if (slice.source.rate != rate || slice.length != totalFrames || std::abs(clip->start - first.start) >= 1e-6 ||
            std::abs(clip->end() - first.end()) >= 1e-6)
            return "Linked quantize requires aligned clips at the same sample rate.";
        if (const auto error = checkRender(totalFrames, rate, slice.channels(), available); error.isNotEmpty())
            return error;
        available -= static_cast<int64_t>(totalFrames) * slice.channels() * sizeof(float);
        channels += slice.channels();
    }
    std::vector<std::shared_ptr<AudioSource>> sources;
    for (size_t i = 0; i < clips.size(); ++i)
        sources.push_back(editSource(clips[i]->displayName() + " (Warped)", rate, slices[i].channels(), totalFrames));
    std::vector<const float*> inputs(static_cast<size_t>(channels));
    std::vector<float*> outputs(static_cast<size_t>(channels));
    std::vector<std::vector<float>> previous(static_cast<size_t>(channels));
    int from = 0, to = 0;
    const auto segment = [&](int finish, int target) {
        const auto count = finish - from;
        const auto length = target - to;
        if (count <= 0 || length <= 0 || length < count * 0.25 || length > count * 4.0)
            return false;
        const auto overlap = std::min({juce::roundToInt(rate * 0.002), to, from, length / 4});
        const auto inputOverlap = std::min(from, juce::roundToInt(overlap * static_cast<double>(count) / length));
        size_t channelIndex = 0;
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const auto input = slices[i].inputAt(from - inputOverlap);
            for (int channel = 0; channel < slices[i].channels(); ++channel, ++channelIndex)
            {
                inputs[channelIndex] = input[channel];
                outputs[channelIndex] = sources[i]->samples.getWritePointer(channel, to - overlap);
                if (overlap > 0) previous[channelIndex].assign(outputs[channelIndex], outputs[channelIndex] + overlap);
            }
        }
        if (!stretchChannels(inputs, count + inputOverlap, outputs, length + overlap, channels, rate))
            return false;
        for (size_t channel = 0; channel < outputs.size(); ++channel)
            for (int i = 0; i < overlap; ++i)
                outputs[channel][i] = juce::jmap((i + 1.0f) / (overlap + 1), previous[channel][i], outputs[channel][i]);
        from = finish;
        to = target;
        return true;
    };
    for (const auto point : points)
    {
        if (!std::isfinite(point.source) || !std::isfinite(point.target) ||
            !(point.source > 0 && point.source < first.duration() && point.target > 0 && point.target < first.duration()) ||
            !segment(juce::roundToInt(point.source * rate), juce::roundToInt(point.target * rate)))
            return "Keep warp markers ordered and spread out.";
    }
    if (!segment(totalFrames, totalFrames))
        return "The last warp marker is too close to the end.";
    for (size_t i = 0; i < clips.size(); ++i)
        assignSource(*clips[i], std::move(sources[i]));
    return {};
}
}

juce::String Session::renderWarpedClip(Clip& clip, const std::vector<WarpPoint>& points, int64_t available) try
{
    std::array clips {&clip};
    return renderWarp(clips, points, available);
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

juce::String Session::renderLinkedWarp(std::vector<std::pair<int, Clip>>& edits, const std::vector<WarpPoint>& points, int64_t available) try
{
    std::vector<Clip*> clips;
    for (auto& [index, clip] : edits)
    {
        juce::ignoreUnused(index);
        clips.push_back(&clip);
    }
    return clips.size() < 2 ? juce::String("Choose at least two aligned clips on linked tracks.") : renderWarp(clips, points, available);
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

juce::String Session::renderCorrectedClip(Clip& clip, TempoMap timing, double strength, int64_t available)
{
    if (!std::isfinite(strength) || strength <= 0 || strength > 1)
        return "Choose a pitch correction strength above 0% and up to 100%.";
    return renderDetailedPitch(clip, timing, {strength, 0, 0}, available);
}

juce::String Session::renderDetailedPitch(Clip& clip, TempoMap timing, studio::PitchDetail settings, int64_t available,
                                          std::optional<TimeRange> region, std::optional<int> targetNote,
                                          bool preserveTransitions) try
{
    if (region)
    {
        if (!region->valid() || !std::isfinite(region->start) || !std::isfinite(region->end))
            return "Select a valid ruler range and destination.";
        if (clip.start >= region->end || clip.end() <= region->start) return {};
    }
    if (clip.loop) return "Bake the audio loop before processing its samples.";
    if (clip.compound || !clip.validSourceBounds()) return "Choose a valid audio clip.";
    const std::array amounts {settings.strength, settings.drift, settings.vibrato};
    if (std::any_of(amounts.begin(), amounts.end(), [](double value) { return !std::isfinite(value) || value < 0 || value > 1; }))
        return "Choose pitch amounts from 0% to 100%.";
    if (targetNote && !juce::isPositiveAndBelow(*targetNote, 128))
        return "Choose a supported target note.";
    if (!std::isfinite(settings.cents) || std::abs(settings.cents) > (targetNote ? 2499 : 1200))
        return targetNote ? "Choose a supported note pitch shift." : "Choose a pitch shift from -1200 to +1200 cents.";
    const bool corrective = std::any_of(amounts.begin(), amounts.end(), [](double value) { return value > 0; });
    if (!corrective && settings.cents == 0) return {};
    if (clip.source->disk) return "Bounce a shorter range before processing this recording.";
    const AudioSlice slice(clip);
    const auto rate = slice.source.rate;
    const auto manual = static_cast<float>(settings.cents / 100);
    int first = 0, end = slice.length;
    if (region)
    {
        first = juce::roundToInt(std::clamp((region->start - clip.start) * rate, 0.0, static_cast<double>(slice.length)));
        end = juce::roundToInt(std::clamp((region->end - clip.start) * rate, 0.0, static_cast<double>(slice.length)));
        if (end <= first) return {};
    }
    const auto frames = slice.source.samples.getNumSamples();
    if (const auto error = checkRender(frames, rate, slice.channels(), available); error.isNotEmpty())
        return error;
    signalsmith::stretch::SignalsmithStretch<float> stretch(0);
    const auto window = std::max(64, juce::roundToInt(rate * 0.04));
    stretch.configure(slice.channels(), window, window / 4);
    const auto seek = stretch.outputSeekLength(1.0f);
    if (slice.length <= seek || end - first <= seek)
        return "This clip is too short for pitch correction.";
    auto source = editSource(clip.displayName().substring(0, 150) + " (Pitch Corrected)", rate, slice.channels(), frames);
    for (int channel = 0; channel < slice.channels(); ++channel)
        source->samples.copyFrom(channel, 0, slice.source.samples, channel, 0, frames);
    const auto analysisHop = std::max(1, juce::roundToInt(rate * 0.01));
    const auto left = std::max(0, first - std::max(seek, 20 * analysisHop));
    const auto right = std::min(slice.length, end + std::max(seek, 20 * analysisHop));
    auto analysis = slice;
    const auto analysisStart = targetNote ? first : left;
    const auto analysisEnd = targetNote ? end : right;
    if (targetNote)
    {
        analysis.first += first;
        analysis.length = end - first;
    }
    std::vector<std::optional<double>> pitches;
    if (settings.drift > 0 || settings.vibrato > 0 || (targetNote && corrective))
    {
        pitches.reserve(static_cast<size_t>((analysisEnd - analysisStart - 1) / analysisHop + 1));
        for (int frame = analysisStart; frame < analysisEnd; frame += analysisHop)
            pitches.push_back(targetNote ? estimatePitch(analysis, frame - first, true) : estimatePitch(slice, frame));
        if (targetNote && std::none_of(pitches.begin(), pitches.end(), [](const auto& pitch) { return pitch.has_value(); }))
            return "No stable pitch was found inside this note. Adjust its boundaries and try again.";
    }
    const auto shiftAt = [&](int frame) {
        if (!corrective) return manual;
        const auto key = timing.atTime(clip.start + frame / rate).overrides.key;
        if (pitches.empty())
        {
            const auto pitch = estimatePitch(slice, frame);
            return manual + (pitch ? static_cast<float>((studio::closestNote(*pitch, key) - *pitch) * settings.strength) : 0.0f);
        }
        const auto distance = std::max(0, frame - analysisStart);
        const auto index = std::min(static_cast<size_t>((distance + analysisHop / 2) / analysisHop), pitches.size() - 1);
        if (!pitches[index]) return manual;
        const auto pitch = *pitches[index];
        const auto local = studio::smoothedPitch(pitches, index, 5);
        const auto noteCentre = studio::smoothedPitch(pitches, index, 20);
        const auto target = targetNote ? *targetNote : studio::closestNote(noteCentre, key);
        return manual + static_cast<float>((target - noteCentre) * settings.strength +
                                  (noteCentre - local) * settings.drift + (local - pitch) * settings.vibrato);
    };
    auto shift = shiftAt(left + seek / 2);
    stretch.setTransposeSemitones(shift);
    stretch.outputSeek(slice.inputAt(left), seek);
    const auto hop = std::max(1, juce::roundToInt(rate * 0.02));
    for (int at = left; at < end;)
    {
        const auto count = std::min({hop, slice.length - seek - at, end - at});
        std::array<float*, 2> out {};
        for (int channel = 0; channel < slice.channels(); ++channel)
            out[channel] = source->samples.getWritePointer(channel, slice.first + at);
        if (count <= 0)
        {
            stretch.flush(out, end - at, 1.0);
            break;
        }
        shift = 0.5f * (shift + shiftAt(at + count / 2));
        stretch.setTransposeSemitones(shift);
        stretch.process(slice.inputAt(at + seek), count, out, count);
        at += count;
    }
    const auto taper = std::min((end - first) / 2, std::max(1, juce::roundToInt(rate * (preserveTransitions ? 0.02 : 0.005))));
    for (int channel = 0; channel < slice.channels(); ++channel)
    {
        const auto* dry = slice.source.samples.getReadPointer(channel, slice.first);
        auto* pitched = source->samples.getWritePointer(channel, slice.first);
        std::copy(dry + left, dry + first, pitched + left);
        for (int i = 0; i < taper; ++i)
        {
            const auto amount = static_cast<float>(i) / static_cast<float>(taper);
            if (first > 0 || targetNote) pitched[first + i] = juce::jmap(amount, dry[first + i], pitched[first + i]);
            if (end < slice.length || targetNote) pitched[end - i - 1] = juce::jmap(amount, dry[end - i - 1], pitched[end - i - 1]);
        }
    }
    clip.rememberAudioBeforeEdit();
    buildPeaks(*source);
    clip.source = std::move(source);
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

std::vector<double> Session::detectTransients(const Clip& clip, double minimumSpacing, bool precise)
{
    if (clip.loop) return {};
    if (clip.source->disk) return {};
    const AudioSlice slice(clip);
    const auto hop = std::max(1, juce::roundToInt(slice.source.rate * 0.005));
    const auto input = slice.inputAt(0);
    const auto margin = std::min(0.035, minimumSpacing);
    std::vector<double> found;
    float baseline = 0, previous = 0;
    double last = -std::numeric_limits<double>::infinity();
    for (int at = 0; at + hop < slice.length; at += hop)
    {
        float peak = 0;
        for (int channel = 0; channel < slice.channels(); ++channel)
            for (int i = 0; i < hop; ++i)
                peak = std::max(peak, std::abs(input[channel][at + i]));
        const auto time = at / slice.source.rate;
        if (time > margin && time < clip.duration() - margin &&
            time + (precise ? hop / slice.source.rate : 0.0) - last >= minimumSpacing &&
            peak > std::max({0.017f, baseline * 1.6f, previous * 1.35f}) && peak - previous > 0.01f)
        {
            auto onset = at;
            if (precise)
            {
                const auto threshold = std::max(0.012f, peak * 0.2f);
                while (onset < at + hop - 1 && std::abs(input[0][onset]) < threshold &&
                       (slice.channels() < 2 || std::abs(input[1][onset]) < threshold)) ++onset;
            }
            const auto attack = onset / slice.source.rate;
            if (attack - last >= minimumSpacing && attack < clip.duration() - margin)
            {
                last = attack;
                found.push_back(last);
            }
        }
        baseline = baseline * 0.92f + peak * 0.08f;
        previous = peak;
    }
    return found;
}

juce::String Session::renderSamplerClip(Clip clip, double rate, int64_t available, TempoMap timing, SampleInstrument& result) try
{
    if (!clip.validSourceBounds() || !clip.validPlaybackSettings()) return "Choose a valid audio clip.";
    const auto start = std::llround(clip.start * rate);
    const auto frames = std::llround(clip.end() * rate) - start;
    const auto channels = clip.source->channels() > 1 ? 2 : 1;
    if (const auto error = checkRender(frames, rate, channels, available); error.isNotEmpty()) return error;
    auto source = editSource(clip.displayName().substring(0, 200), rate, channels, static_cast<int>(frames));
    source->samples.clear();
    clip.muted = false;
    auto* left = source->samples.getWritePointer(0);
    if (channels == 2)
    {
        if (const auto error = Mixer::renderClip(clip, left, source->samples.getWritePointer(1),
                static_cast<int>(frames), start, rate, timing); error.isNotEmpty()) return error;
    }
    else
    {
        std::array<float, 512> right {};
        for (int offset = 0; offset < frames;)
        {
            const auto count = static_cast<int>(std::min<int64_t>(frames - offset, right.size()));
            right.fill(0);
            if (const auto error = Mixer::renderClip(clip, left + offset, right.data(), count, start + offset, rate, timing);
                error.isNotEmpty()) return error;
            offset += count;
        }
    }
    buildPeaks(*source);
    result = {source, 0, source->duration()};
    return {};
}
catch (const std::exception&) { return "Could not prepare the selected clip for the sampler."; }

juce::String Session::renderConsolidation(std::vector<Clip> clips, double rate, int64_t available, Clip& result,
                                          ClipSequence sequence, TempoMap timing) try
{
    const auto endToEnd = sequence == ClipSequence::endToEnd;
    const auto compound = sequence == ClipSequence::compound;
    if (clips.size() < 2)
        return endToEnd ? "Select two or more audio clips to join." : "Select two or more audio clips to consolidate.";
    if (compound && clips.size() > CompoundAudioClip::maxEvents)
        return "A compound clip can contain up to 4096 audio events.";
    if (compound && std::any_of(clips.begin(), clips.end(), [](const Clip& clip) { return clip.compound != nullptr; }))
        return "Unpack existing compound clips before packing them again.";
    if (std::any_of(clips.begin(), clips.end(), [](const Clip& clip) { return !clip.validSourceBounds(); }))
        return "Choose a valid audio clip.";
    if (endToEnd)
        std::stable_sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    const auto startFrame = [rate](const Clip& clip) { return std::llround(clip.start * rate); };
    const auto endFrame = [rate](const Clip& clip) { return std::llround(clip.end() * rate); };
    const auto& first = clips.front();
    auto start = startFrame(first), finish = start;
    int channels = 1;
    for (const auto& clip : clips)
    {
        if (clip.track != first.track || clip.lane != first.lane)
            return "Select clips on one track and take lane.";
        start = std::min(start, startFrame(clip));
        finish = endToEnd ? finish + endFrame(clip) - startFrame(clip) : std::max(finish, endFrame(clip));
        if (clip.source->channels() > 1) channels = 2;
    }
    if (endToEnd && finish > std::llround(maxTime * rate)) return "The joined clip would extend past the timeline.";
    if (const auto error = checkRender(finish - start, rate, channels, available); error.isNotEmpty())
        return error;
    const auto frames = static_cast<int>(finish - start);
    const auto name = first.displayName().substring(0, 105) +
                      (compound ? " (Compound)" : endToEnd ? " (Joined)" : " (Consolidated)");
    auto source = editSource(name, rate, channels, frames);
    source->samples.clear();
    std::array<float, 512> unusedRight;
    int destination = 0;
    for (const auto& clip : clips)
    {
        const auto from = startFrame(clip);
        const auto length = static_cast<int>(endFrame(clip) - from);
        if (length <= 0) continue;
        const auto offset = endToEnd ? destination : static_cast<int>(from - start);
        auto* left = source->samples.getWritePointer(0, offset);
        if (channels == 2)
        {
            if (const auto error = Mixer::renderClip(clip, left, source->samples.getWritePointer(1, offset),
                    length, from, rate, timing); error.isNotEmpty()) return error;
        }
        else
        {
            for (int frame = 0; frame < length;)
            {
                const auto count = std::min(length - frame, static_cast<int>(unusedRight.size()));
                std::fill_n(unusedRight.data(), count, 0.0f);
                if (const auto error = Mixer::renderClip(clip, left + frame, unusedRight.data(), count, from + frame, rate, timing);
                    error.isNotEmpty()) return error;
                frame += count;
            }
        }
        if (endToEnd) destination += length;
    }
    buildPeaks(*source);
    result = {source, start / rate, 0, source->duration(), 1, false, first.track};
    result.lane = first.lane;
    if (compound)
        result.compound = std::make_shared<const CompoundAudioClip>(CompoundAudioClip{result.start, std::move(clips)});
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

bool Session::installRenderedClips(std::vector<std::pair<int, Clip>> edits, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision)
        return false;
    for (const auto& [index, clip] : edits)
    {
        if (!editableClip(index) || !clip.validSourceBounds() || !clip.validPlaybackSettings() || clip.end() > maxTime + 1e-9)
            return false;
        const auto& old = state.clips[static_cast<size_t>(index)];
        if (old.start != clip.start || old.track != clip.track || old.lane != clip.lane ||
            (studio::changesPlacement(old, clip) && studio::lockedClip(state, old)))
            return false;
    }
    std::erase_if(edits, [&](const auto& item) { return state.clips[static_cast<size_t>(item.first)] == item.second; });
    if (edits.empty())
        return true;
    Arrangement pending;
    pending.clips.reserve(edits.size());
    for (auto& [index, clip] : edits)
    {
        clip.editLock = state.clips[static_cast<size_t>(index)].editLock;
        if (!clip.hasProcessHistory()) clip.processHistory.reset();
        pending.clips.push_back(std::move(clip));
    }
    if (availableMemory(&pending) < 0) return false;
    checkpoint();
    for (size_t i = 0; i < edits.size(); ++i)
        state.clips[static_cast<size_t>(edits[i].first)] = std::move(pending.clips[i]);
    return true;
}

bool Session::installConsolidation(const std::vector<int>& indices, Clip clip, uint64_t expectedRevision, int& index)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !clip.source || indices.size() < 2 ||
        clip.end() > maxTime + 1e-9 || !std::is_sorted(indices.begin(), indices.end()) ||
        std::adjacent_find(indices.begin(), indices.end()) != indices.end() ||
        static_cast<int64_t>(clip.source->samples.getNumSamples()) * clip.source->channels() *
            static_cast<int64_t>(sizeof(float)) > availableMemory())
        return false;
    for (const auto item : indices)
        if (!editableClip(item, true) || state.clips[static_cast<size_t>(item)].track != clip.track ||
            state.clips[static_cast<size_t>(item)].lane != clip.lane)
            return false;
    checkpoint();
    for (auto item = indices.rbegin(); item != indices.rend(); ++item)
        state.clips.erase(state.clips.begin() + *item);
    index = static_cast<int>(state.clips.size());
    state.clips.push_back(std::move(clip));
    return true;
}
