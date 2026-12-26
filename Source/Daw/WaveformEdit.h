#pragma once

#include "Session.h"
#include "../Shared/Dsp/DynamicsDSP.h"
#include <map>
#include <set>

namespace studio
{
enum class WaveTool
{
    gain, normalise, fadeIn, fadeOut, silence, compress, smooth, pencil,
    reverse, stretch, pitch, cut, nudge, repeat, crossfade, count
};
enum class WaveChannels { linked, left, right };

struct WaveEdit
{
    WaveTool tool = WaveTool::gain;
    juce::Range<int> range;
    WaveChannels channels = WaveChannels::linked;
    double amount = 0, ratio = 3, featherMs = 3;
    std::map<int, float> stroke;
};

inline bool changesWaveLength(WaveTool tool)
{
    return tool == WaveTool::stretch || tool == WaveTool::cut || tool == WaveTool::repeat || tool == WaveTool::crossfade;
}

constexpr int64_t waveFileLimit = (1LL << 30) - 4096;
inline int64_t waveBytes(int64_t frames, int channels) { return frames * channels * static_cast<int64_t>(sizeof(float)); }

struct WaveSpan
{
    std::shared_ptr<const AudioSource> audio;
    int from = 0, frames = 0;
};

class WaveDraft
{
public:
    explicit WaveDraft(const Clip& clip)
        : rate(clip.source->rate), channels(clip.source->samples.getNumChannels())
    {
        const auto first = juce::jlimit(0, clip.source->samples.getNumSamples(), static_cast<int>(std::floor(clip.in * rate)));
        const auto last = juce::jlimit(first, clip.source->samples.getNumSamples(), static_cast<int>(std::ceil(clip.out * rate)));
        add({clip.source, first, last - first});
    }

    double rate;
    int channels;

    int frames() const { return length; }

    float sample(int channel, int frame) const
    {
        if (frame < 0 || frame >= length) return 0;
        float result = 0;
        visit({frame, frame + 1}, [&](const WaveSpan& span, int, int offset, int) {
            result = span.audio->samples.getSample(channel, span.from + offset);
        });
        return result;
    }

    juce::Range<float> extrema(int channel, int first, int last) const
    {
        float minimum = 0, maximum = 0;
        visit({first, last}, [&](const WaveSpan& span, int, int offset, int count) {
            const auto& audio = *span.audio;
            const auto from = span.from + offset;
            const auto end = from + count;
            const auto size = audio.samples.getNumSamples();
            const auto bins = static_cast<int>(audio.peaks.size());
            if (bins > 0 && count > 2 * size / bins)
            {
                const auto beginBin = static_cast<int>(static_cast<int64_t>(from) * bins / size);
                const auto endBin = std::min(bins - 1, static_cast<int>(static_cast<int64_t>(end - 1) * bins / size));
                for (int bin = beginBin; bin <= endBin; ++bin)
                {
                    const auto& peak = audio.peaks[static_cast<size_t>(bin)];
                    minimum = std::min(minimum, peak.low[static_cast<size_t>(channel)]);
                    maximum = std::max(maximum, peak.high[static_cast<size_t>(channel)]);
                }
            }
            else
            {
                const auto values = audio.samples.findMinMax(channel, from, count);
                minimum = std::min(minimum, values.getStart());
                maximum = std::max(maximum, values.getEnd());
            }
        });
        return {minimum, maximum};
    }

    void copy(juce::AudioBuffer<float>& destination, int at, juce::Range<int> range) const
    {
        visit(range, [&](const WaveSpan& span, int begin, int offset, int count) {
            for (int channel = 0; channel < channels; ++channel)
                destination.copyFrom(channel, at + begin - range.getStart(), span.audio->samples, channel, span.from + offset, count);
        });
    }

    void replace(juce::Range<int> remove, const std::vector<WaveSpan>& replacement)
    {
        WaveDraft result(rate, channels);
        for (const auto& span : excerpt({0, remove.getStart()})) result.add(span);
        for (const auto& span : replacement) result.add(span);
        for (const auto& span : excerpt({remove.getEnd(), length})) result.add(span);
        *this = std::move(result);
    }

    std::vector<WaveSpan> excerpt(juce::Range<int> range) const
    {
        std::vector<WaveSpan> result;
        visit(range, [&](const WaveSpan& span, int, int offset, int count) {
            result.push_back({span.audio, span.from + offset, count});
        });
        return result;
    }

    int64_t extraMemory(std::set<const AudioSource*>& seen) const
    {
        int64_t bytes = 0;
        for (const auto& span : spans)
            if (seen.insert(span.audio.get()).second)
                bytes += waveBytes(span.audio->samples.getNumSamples(), channels);
        return bytes;
    }

private:
    WaveDraft(double sampleRate, int channelCount) : rate(sampleRate), channels(channelCount) {}

    template <class Visitor>
    void visit(juce::Range<int> range, Visitor&& visitSpan) const
    {
        if (range.isEmpty()) return;
        const auto first = std::upper_bound(ends.begin(), ends.end(), range.getStart());
        for (auto i = static_cast<size_t>(first - ends.begin()); i < spans.size(); ++i)
        {
            const auto at = i == 0 ? 0 : ends[i - 1];
            if (at >= range.getEnd()) break;
            const auto from = std::max(at, range.getStart());
            const auto end = std::min(ends[i], range.getEnd());
            if (from < end) visitSpan(spans[i], from, from - at, end - from);
        }
    }

    void add(WaveSpan span)
    {
        if (span.frames <= 0) return;
        length += span.frames;
        if (!spans.empty() && spans.back().audio == span.audio && spans.back().from + spans.back().frames == span.from)
        {
            spans.back().frames += span.frames;
            ends.back() = length;
        }
        else
        {
            spans.push_back(std::move(span));
            ends.push_back(length);
        }
    }

    std::vector<WaveSpan> spans;
    std::vector<int> ends;
    int length = 0;
};

inline std::shared_ptr<AudioSource> waveAudio(int channels, int frames, double rate)
{
    auto source = std::make_shared<AudioSource>();
    source->rate = rate;
    source->samples.setSize(channels, frames);
    return source;
}

inline juce::String prepareWaveClip(Clip& clip, int64_t budget, TempoMap tempo)
{
    if (!clip.validSourceBounds()) return "Choose a clip with valid audio.";
    if (clip.loop)
        if (const auto error = Session::bakeAudioLoop(clip, budget, tempo); error.isNotEmpty()) return error;
    // A compound clip already has a rendered source. The draft edits that render.
    return {};
}

inline juce::String runWaveEdit(WaveDraft& draft, WaveEdit edit, int64_t budget, juce::Range<int>& result) try
{
    auto range = edit.range.getIntersectionWith({0, draft.frames()});
    const auto channels = draft.channels;
    const auto rate = draft.rate;
    const auto tool = edit.tool;
    if (!std::isfinite(edit.amount) || !std::isfinite(edit.ratio) || !std::isfinite(edit.featherMs) ||
        (channels != 1 && channels != 2)) return "Choose valid waveform edit settings.";
    if (tool == WaveTool::pencil && !edit.stroke.empty())
        range = juce::Range<int>(edit.stroke.begin()->first, edit.stroke.rbegin()->first + 1).getIntersectionWith({0, draft.frames()});
    const auto count = range.getLength();
    if (count <= 0) return "Select audio in the waveform first.";
    if (changesWaveLength(tool)) edit.channels = WaveChannels::linked;
    if (tool == WaveTool::cut)
    {
        if (count >= draft.frames()) return "Leave some audio in the clip.";
        draft.replace(range, {});
        const auto at = std::min(range.getStart(), draft.frames() - 1);
        result = {at, at + 1};
        return {};
    }
    if (tool == WaveTool::repeat)
    {
        const auto copies = juce::jlimit(2, 8, juce::roundToInt(edit.amount));
        if (waveBytes(static_cast<int64_t>(draft.frames()) + static_cast<int64_t>(copies - 1) * count, channels) > waveFileLimit)
            return "The repeated audio exceeds the clip size limit.";
        const auto segment = draft.excerpt(range);
        std::vector<WaveSpan> copiesOfRange;
        for (int i = 0; i < copies; ++i) copiesOfRange.insert(copiesOfRange.end(), segment.begin(), segment.end());
        draft.replace(range, copiesOfRange);
        result = {range.getStart(), range.getStart() + count * copies};
        return {};
    }
    if (tool == WaveTool::nudge)
    {
        const auto frames = juce::roundToInt(juce::jlimit(-500.0, 500.0, edit.amount) * rate * 0.001);
        if (frames == 0) return "Choose a nonzero nudge.";
        const auto destination = range + frames;
        if (destination.getStart() < 0 || destination.getEnd() > draft.frames()) return "The nudge would move audio outside the clip.";
        const auto combined = range.getUnionWith(destination);
        if (waveBytes(count + combined.getLength(), channels) > budget) return "There is not enough audio memory for this edit.";
        auto transfer = waveAudio(channels, count, rate);
        auto updated = waveAudio(channels, combined.getLength(), rate);
        draft.copy(transfer->samples, 0, range);
        draft.copy(updated->samples, 0, combined);
        for (int channel = 0; channel < channels; ++channel)
            if (channels == 1 || edit.channels == WaveChannels::linked || channel == static_cast<int>(edit.channels) - 1)
            {
                updated->samples.clear(channel, range.getStart() - combined.getStart(), count);
                updated->samples.copyFrom(channel, destination.getStart() - combined.getStart(), transfer->samples, channel, 0, count);
            }
        Session::buildPeaks(*updated);
        draft.replace(combined, {{updated, 0, combined.getLength()}});
        result = destination;
        return {};
    }
    if (tool == WaveTool::smooth && (range.getStart() == 0 || range.getEnd() >= draft.frames() || count > 0.05 * rate))
        return "Select up to 50 ms and leave a sample on each side to smooth.";
    if (tool == WaveTool::pencil && edit.stroke.empty()) return "Draw on the waveform at sample zoom.";
    if (tool == WaveTool::crossfade && count < 2) return "Select a short range across the join to crossfade.";

    const auto scale = tool == WaveTool::stretch ? juce::jlimit(0.5, 2.0, edit.amount * 0.01) : 1.0;
    const auto estimated = std::max<int64_t>(count, std::llround(count * scale));
    const auto bufferCopies = tool == WaveTool::stretch || tool == WaveTool::pitch ? 4 : 2;
    if (waveBytes(estimated * bufferCopies, channels) > budget ||
        waveBytes(draft.frames() + estimated - count, channels) > waveFileLimit)
        return "There is not enough audio memory for this edit.";

    auto audio = waveAudio(channels, count, rate);
    draft.copy(audio->samples, 0, range);
    const auto selected = [&](int channel) {
        return channels == 1 || edit.channels == WaveChannels::linked || channel == static_cast<int>(edit.channels) - 1;
    };
    const auto amountDb = juce::Decibels::decibelsToGain(static_cast<float>(juce::jlimit(-60.0, 24.0, edit.amount)));
    if (tool == WaveTool::stretch || tool == WaveTool::pitch)
    {
        Clip segment {audio, 0, 0, audio->duration()};
        const auto remaining = budget - waveBytes(count, channels);
        const auto error = tool == WaveTool::stretch ? Session::renderStretchedClip(segment, count * scale / rate, remaining) :
            Session::renderTransposedClip(segment, static_cast<float>(juce::jlimit(-24.0, 24.0, edit.amount)), remaining, true);
        if (error.isNotEmpty()) return error;
        if (segment.source == audio) return "The selection already matches this setting.";
        if (tool == WaveTool::stretch)
        {
            const auto output = segment.source->samples.getNumSamples();
            draft.replace(range, {{segment.source, 0, output}});
            result = {range.getStart(), range.getStart() + output};
            return {};
        }
        for (int channel = 0; channel < channels; ++channel)
            if (selected(channel)) audio->samples.copyFrom(channel, 0, segment.source->samples, channel, 0, count);
    }
    else if (tool == WaveTool::crossfade)
    {
        const auto overlap = count / 2;
        const auto second = count - overlap;
        for (int channel = 0; channel < channels; ++channel)
            for (int frame = 0; frame < overlap; ++frame)
            {
                const auto mix = (frame + 1.0f) / (overlap + 1.0f);
                audio->samples.setSample(channel, frame, juce::jmap(mix, audio->samples.getSample(channel, frame),
                                                                           audio->samples.getSample(channel, second + frame)));
            }
        audio->samples.setSize(channels, overlap, true);
    }
    else if (tool == WaveTool::compress)
    {
        const auto threshold = std::max(0.0005f, amountDb);
        const auto exponent = static_cast<float>(1.0 / juce::jlimit(1.0, 20.0, edit.ratio) - 1.0);
        const auto attack = DynamicsProcessorState::coefficient(5.0f, rate);
        const auto release = DynamicsProcessorState::coefficient(80.0f, rate);
        DynamicsProcessorState compressor;
        for (int frame = 0; frame < count; ++frame)
        {
            float detector = 0;
            for (int channel = 0; channel < channels; ++channel)
                if (selected(channel)) detector = std::max(detector, std::abs(audio->samples.getSample(channel, frame)));
            if (frame == 0) compressor.envelope = detector;
            const auto gain = compressor.gain(DynamicsProcessor::compressor, detector, threshold, exponent, 1, attack, release);
            for (int channel = 0; channel < channels; ++channel)
                if (selected(channel)) audio->samples.setSample(channel, frame, audio->samples.getSample(channel, frame) * gain);
        }
    }
    else
    {
        float peak = 0;
        if (tool == WaveTool::normalise)
            for (int channel = 0; channel < channels; ++channel)
                if (selected(channel)) peak = std::max(peak, audio->samples.getMagnitude(channel, 0, count));
        if (tool == WaveTool::normalise && peak <= 1.0e-7f) return "The selected audio is silent.";
        for (int channel = 0; channel < channels; ++channel)
        {
            if (!selected(channel)) continue;
            auto* data = audio->samples.getWritePointer(channel);
            switch (tool)
            {
                case WaveTool::gain: audio->samples.applyGain(channel, 0, count, amountDb); break;
                case WaveTool::normalise: audio->samples.applyGain(channel, 0, count, amountDb / peak); break;
                case WaveTool::silence: audio->samples.clear(channel, 0, count); break;
                case WaveTool::reverse: std::reverse(data, data + count); break;
                case WaveTool::fadeIn: case WaveTool::fadeOut:
                    for (int frame = 0; frame < count; ++frame)
                    {
                        const auto t = count <= 1 ? 0.0f : frame / static_cast<float>(count - 1);
                        data[frame] *= fadeAmplitude(FadeShape::smooth, tool == WaveTool::fadeIn ? t : 1.0f - t);
                    }
                    break;
                case WaveTool::smooth:
                {
                    const auto left = draft.sample(channel, range.getStart() - 1);
                    const auto right = draft.sample(channel, range.getEnd());
                    for (int frame = 0; frame < count; ++frame)
                        data[frame] = juce::jmap((frame + 1.0f) / (count + 1.0f), left, right);
                    break;
                }
                case WaveTool::pencil:
                {
                    auto right = edit.stroke.begin();
                    auto left = right;
                    for (int frame = range.getStart(); frame < range.getEnd(); ++frame)
                    {
                        while (std::next(right) != edit.stroke.end() && right->first < frame) { left = right; ++right; }
                        const auto t = right == left ? 0.0f : (frame - left->first) / static_cast<float>(right->first - left->first);
                        data[frame - range.getStart()] = std::clamp(juce::jmap(t, left->second, right->second), -1.0f, 1.0f);
                    }
                    break;
                }
                default: break;
            }
        }
    }
    const auto output = audio->samples.getNumSamples();
    if (output == count && tool != WaveTool::pencil && tool != WaveTool::smooth)
    {
        const auto feather = std::min(count / 2, juce::roundToInt(rate * juce::jlimit(0.0, 50.0, edit.featherMs) * 0.001));
        for (int channel = 0; channel < channels; ++channel)
            if (selected(channel))
            {
                auto* data = audio->samples.getWritePointer(channel);
                for (int edge = 0; edge < feather; ++edge)
                {
                    const auto mix = (edge + 1.0f) / (feather + 1.0f);
                    if (range.getStart() > 0) data[edge] = juce::jmap(mix, draft.sample(channel, range.getStart() + edge), data[edge]);
                    if (range.getEnd() < draft.frames())
                    {
                        const auto frame = count - edge - 1;
                        data[frame] = juce::jmap(mix, draft.sample(channel, range.getStart() + frame), data[frame]);
                    }
                }
            }
    }
    Session::buildPeaks(*audio);
    draft.replace(range, {{audio, 0, output}});
    result = {range.getStart(), range.getStart() + output};
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio for this edit."; }

inline juce::String renderWaveDraft(Clip& target, const WaveDraft& draft, int64_t budget) try
{
    const auto& original = *target.source;
    const auto from = static_cast<int>(std::floor(target.in * draft.rate));
    const auto last = std::min(original.samples.getNumSamples(), static_cast<int>(std::ceil(target.out * draft.rate)));
    const auto difference = draft.frames() - (last - from);
    const auto frames = static_cast<int64_t>(original.samples.getNumSamples()) + difference;
    const auto bytes = waveBytes(frames, draft.channels);
    if (frames <= 0 || bytes > budget || bytes > waveFileLimit) return "There is not enough audio memory to apply the edit.";
    const auto finish = target.out + difference / draft.rate;
    if (target.start + finish - target.in > Session::maxTime || finish <= target.in) return "The edited clip would exceed the timeline.";
    auto output = waveAudio(draft.channels, static_cast<int>(frames), draft.rate);
    for (int channel = 0; channel < draft.channels; ++channel)
    {
        if (from > 0) output->samples.copyFrom(channel, 0, original.samples, channel, 0, from);
        const auto tail = original.samples.getNumSamples() - last;
        if (tail > 0) output->samples.copyFrom(channel, from + draft.frames(), original.samples, channel, last, tail);
    }
    draft.copy(output->samples, from, {0, draft.frames()});
    output->name = target.displayName().substring(0, 172) + " (Waveform edit)";
    output->format = "Rendered WAV";
    output->bitDepth = 32;
    output->floatingPoint = true;
    Session::buildPeaks(*output);
    if (target.name.isEmpty()) target.name = target.displayName().substring(0, 120);
    const auto previousEnd = target.out;
    target.source = std::move(output);
    target.out = std::min(finish, target.source->duration());
    if (difference != 0)
    {
        target.normalizeFades();
        if (target.syncPoint && *target.syncPoint >= previousEnd) *target.syncPoint += difference / draft.rate;
        if (target.syncPoint && *target.syncPoint > target.source->duration()) target.syncPoint.reset();
    }
    target.offlineFx.reset();
    target.processHistory.reset();
    target.compound.reset();
    return {};
}
catch (const std::bad_alloc&) { return "Could not allocate audio to apply the edit."; }

inline std::shared_ptr<const AudioSource> renderWavePreview(const WaveDraft& draft, juce::Range<int> selection,
                                                          double outputRate, int64_t budget,
                                                          const std::atomic<bool>* cancelled = nullptr) try
{
    const auto stopped = [&] { return cancelled && cancelled->load(std::memory_order_relaxed); };
    if (stopped()) return {};
    const auto span = selection.getIntersectionWith({0, draft.frames()});
    const auto count = juce::roundToInt(span.getLength() * outputRate / draft.rate);
    if (span.isEmpty() || count <= 0 || waveBytes(count, 2) + waveBytes(span.getLength(), draft.channels) > budget)
        return {};
    auto output = waveAudio(2, count, outputRate);
    juce::AudioBuffer<float> input(draft.channels, span.getLength());
    constexpr int blockFrames = 4096;
    for (int start = span.getStart(); start < span.getEnd(); start += blockFrames)
    {
        if (stopped()) return {};
        draft.copy(input, start - span.getStart(), {start, std::min(start + blockFrames, span.getEnd())});
    }
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto* data = input.getReadPointer(std::min(channel, draft.channels - 1));
        auto* sink = output->samples.getWritePointer(channel);
        for (int frame = 0; frame < count; ++frame)
        {
            if (frame % blockFrames == 0 && stopped()) return {};
            const auto offset = frame * draft.rate / outputRate;
            const auto left = std::min(span.getLength() - 1, static_cast<int>(offset));
            const auto right = std::min(span.getLength() - 1, left + 1);
            sink[frame] = juce::jmap(static_cast<float>(offset - left), data[left], data[right]);
        }
    }
    const auto fade = std::min(count / 2, juce::roundToInt(outputRate * 0.005));
    output->samples.applyGainRamp(0, fade, 0.0f, 1.0f);
    output->samples.applyGainRamp(count - fade, fade, 1.0f, 0.0f);
    return output;
}
catch (const std::bad_alloc&) { return {}; }
}
