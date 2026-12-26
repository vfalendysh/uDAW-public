#include "../Session.h"
#include "../Mixer.h"
#include "SessionDetail.h"

#include <exception>

using SessionDetail::toFrame;
using SessionDetail::outputWindow;

static void mixTempoClick(std::span<float* const> destinations, int count, int64_t start, double rate,
                         TempoMap musical, ClickSettings settings)
{
    const auto sound = settings.sound;
    const auto volume = settings.volume / 100.0;
    const auto clickLength = static_cast<int>((sound == 2 ? 0.009 : 0.026) * rate);
    musical.eachClick((start - clickLength - 0.5) / rate, (start + count - 0.5) / rate,
                      [&](double seconds, int, int beat, int subdivision, const TempoMap::Section& section)
    {
        const auto onset = toFrame(seconds, rate);
        const bool downbeat = subdivision == 0 && (section.overrides.clickAccents & (1 << beat)) != 0;
        const auto strength = downbeat ? 0.43 : subdivision == 0 ? 0.31 : 0.17;
        const auto first = std::max<int64_t>(0, start - onset);
        const auto last = std::min<int64_t>(clickLength, start + count - onset);
        for (auto i = first; i < last; ++i)
        {
            const auto envelope = 1.0 - static_cast<double>(i) / clickLength;
            const auto phase = juce::MathConstants<double>::twoPi * i / rate;
            double wave = 0;
            switch (sound)
            {
                case 1:
                    wave = 0.78 * std::sin((downbeat ? 1040 : 740) * phase) +
                           0.22 * envelope * std::sin((downbeat ? 2670 : 1960) * phase);
                    break;
                case 2:
                    wave = 0.78 * std::sin((downbeat ? 4200 : 2600) * phase) +
                           0.22 * std::sin((downbeat ? 1900 : 1710) * phase);
                    break;
                default:
                    wave = std::sin((downbeat ? 1550 : 1080) * phase);
                    break;
            }
            const auto tone = static_cast<float>(volume * strength * envelope * envelope * wave);
            for (auto* output : destinations)
                if (output != nullptr)
                    output[onset + i - start] = juce::jlimit(-1.0f, 1.0f, output[onset + i - start] + tone);
        }
    });
}

void Session::renderClick(float* const* outputs, int channels, int count, int64_t start, bool enabled, int offset,
                         std::optional<TempoMap::Section> countIn) const
{
    if (!enabled || suppressClickOutput.load(std::memory_order_relaxed) ||
        clickSettings.volume == 0 || channels <= 0 || count <= 0)
        return;
    auto countInChange = TempoChange::inherited(1);
    if (countIn)
    {
        countInChange.bpm = countIn->bpm;
        countInChange.meter = countIn->meter;
        countInChange.overrides = countIn->overrides;
    }
    const auto musical = countIn ? TempoMap {countIn->bpm, countIn->meter, std::span{&countInChange, size_t{1}}}
                                 : state.timing();
    if (hardwareOutputs.uses(state.outputControl))
    {
        for (const auto& mix : state.outputControl.mixes)
        {
            const auto channel = hardwareOutputs.outputFor(mix.firstChannel, channels);
            if (!mix.click || mix.level <= 0.f || channel < 0) continue;
            auto settings = clickSettings;
            settings.volume = juce::roundToInt(settings.volume * mix.level);
            mixTempoClick(outputWindow(outputs + channel, 2, offset), count, start, rate, musical, settings);
        }
        return;
    }
    const bool separate = clickSettings.separateOutput && channels >= 4;
    if (!separate && state.master.mix.muted) return;
    mixTempoClick(outputWindow(outputs + (separate ? 2 : 0), std::min(2, channels), offset),
                  count, start, rate, musical, clickSettings);
}

std::shared_ptr<const AudioSource> Session::renderPerformanceTempoPreview(Clip clip, double from, TempoMap timing,
                                                                         double rate, ClickSettings settings) try
{
    const auto first = toFrame(std::max(clip.start, from), rate);
    const auto count = static_cast<int>(std::min<int64_t>(toFrame(clip.end(), rate) - first, toFrame(20, rate)));
    if (count <= 0) return {};
    auto audio = std::make_shared<AudioSource>();
    audio->rate = rate;
    audio->samples.setSize(2, count);
    audio->samples.clear();
    clip.muted = false;
    if (Mixer::renderClip(clip, audio->samples.getWritePointer(0), audio->samples.getWritePointer(1), count, first, rate, timing).isNotEmpty())
        return {};
    mixTempoClick({audio->samples.getArrayOfWritePointers(), 2}, count, first, rate, timing, settings);
    return audio;
}
catch (const std::exception&) { return {}; }

bool Session::previewAudio(std::shared_ptr<const AudioSource> source, bool sync, bool loop, double offset)
{
    const std::scoped_lock guard(mutex);
    return setAudioPreview(std::move(source), sync, loop, offset);
}

void Session::stopPreviewOf(const AudioSource& source)
{
    const std::scoped_lock guard(mutex);
    if (previewSource.get() == &source)
        setAudioPreview({}, false, false, 0);
}

bool Session::setAudioPreview(std::shared_ptr<const AudioSource> source, bool sync, bool loop, double offset)
{
    if (source && (!takes.empty() || source->rate != rate || source->samples.getNumChannels() != 2 ||
                   source->samples.getNumSamples() <= 0))
        return false;
    if (!source && previewSource && (previewFrame > 0 || (previewLooping && previewWaitFrames == 0)) &&
        previewFrame < previewSource->samples.getNumSamples())
    {
        if (previewFadeRemaining == 0)
        {
            previewFadeLength = std::max(1, juce::roundToInt(rate * 0.005));
            if (!previewLooping)
                previewFadeLength = std::min(previewFadeLength, previewSource->samples.getNumSamples() - previewFrame);
            previewFadeRemaining = previewFadeLength;
        }
        return false;
    }
    if (source) autoLooperPlaybackTime = -1;
    previewFadeRemaining = 0;
    previewSource = std::move(source);
    previewFrame = previewSource ? static_cast<int>(std::clamp(std::round((std::isfinite(offset) ? offset : 0.0) * rate), 0.0,
                              static_cast<double>(previewSource->samples.getNumSamples() - 1))) : 0;
    previewWaitFrames = 0;
    previewLooping = previewSource && loop;
    if (previewSource && sync && playing.load(std::memory_order_relaxed))
    {
        const auto timing = state.timing();
        const auto now = frame / rate;
        const auto local = timing.atTime(now);
        const auto pulse = 4.0 / local.meter.denominator;
        const auto quarter = timing.quarterAtTime(now);
        const auto next = local.quarter + (std::floor((quarter - local.quarter) / pulse + 1e-9) + 1) * pulse;
        previewWaitFrames = std::max<int64_t>(0, std::llround(timing.timeAtQuarter(next) * rate) - frame);
    }
    return previewSource != nullptr;
}

bool Session::isPreviewingAudio() const
{
    const std::scoped_lock guard(mutex);
    return previewSource && takes.empty() && previewFadeRemaining == 0 &&
           previewFrame < previewSource->samples.getNumSamples();
}

std::optional<double> Session::audioPreviewPosition() const
{
    const std::scoped_lock guard(mutex);
    if (!previewSource || previewFadeRemaining > 0 || previewFrame >= previewSource->samples.getNumSamples() || rate <= 0) return {};
    return static_cast<double>(previewFrame) / rate;
}

size_t Session::monitorDestinations(MonitorDestinations& destinations, int channels, bool processed) const
{
    if (channels <= 0) return 0;
    const auto& master = state.master.mix;
    const auto masterGain = master.muted ? 0.f : master.gain;
    if (!hardwareOutputs.uses(state.outputControl))
    {
        destinations.front() = processed ? MonitorDestination{0, 1.f, 1.f}
            : MonitorDestination{0, masterGain * (1.f - std::max(0.f, master.pan)),
                                 masterGain * (1.f + std::min(0.f, master.pan))};
        return 1;
    }

    size_t count = 0;
    for (const auto& mix : state.outputControl.mixes)
    {
        const auto channel = hardwareOutputs.outputFor(mix.firstChannel, channels);
        if (channel < 0) continue;
        const auto masterSource = std::find_if(mix.sources.begin(), mix.sources.end(),
            [](const auto& source) { return source.track.isNull(); });
        if (masterSource == mix.sources.end()) continue;
        const auto point = masterSource->point;
        const auto post = point == OutputControl::Point::postFader || point == OutputControl::Point::postPan;
        const auto gain = mix.level * masterSource->level * (!processed && post ? masterGain : 1.f);
        const auto pan = !processed && point == OutputControl::Point::postPan ? master.pan : 0.f;
        destinations[count++] = {channel, gain * (1.f - std::max(0.f, masterSource->pan)) * (1.f - std::max(0.f, pan)),
                                 gain * (1.f + std::min(0.f, masterSource->pan)) * (1.f + std::min(0.f, pan))};
    }
    return count;
}

void Session::renderAudioPreview(float* const* outputs, int channels, int count)
{
    if (!previewSource || !takes.empty() || previewFrame >= previewSource->samples.getNumSamples())
        return;
    auto offset = static_cast<int>(std::min<int64_t>(count, previewWaitFrames));
    previewWaitFrames -= offset;
    const auto length = previewSource->samples.getNumSamples();
    MonitorDestinations destinations;
    const auto targetCount = monitorDestinations(destinations, channels);
    while (offset < count && previewFrame < length)
    {
        const auto available = std::min(count - offset, length - previewFrame);
        const auto fading = previewFadeRemaining > 0;
        const auto frames = fading ? std::min(available, previewFadeRemaining) : available;
        const auto add = [&](float* output, const float* input, float gain) {
            if (!fading) juce::FloatVectorOperations::addWithMultiply(output, input, gain, frames);
            else
                for (int i = 0; i < frames; ++i)
                    output[i] += input[i] * gain * static_cast<float>(previewFadeRemaining - 1 - i) / previewFadeLength;
        };
        const auto* left = previewSource->samples.getReadPointer(0, previewFrame);
        const auto* right = previewSource->samples.getReadPointer(1, previewFrame);
        for (const auto& target : std::span(destinations).first(targetCount))
        {
            if (auto* output = outputs[target.channel])
            {
                output += offset;
                add(output, left, 0.65f * target.left * (channels == 1 ? .5f : 1.f));
                if (channels == 1)
                    add(output, right, 0.325f * target.right);
                juce::FloatVectorOperations::clip(output, output, -1, 1, frames);
            }
            if (channels > 1)
                if (auto* output = outputs[target.channel + 1])
                {
                    output += offset;
                    add(output, right, 0.65f * target.right);
                    juce::FloatVectorOperations::clip(output, output, -1, 1, frames);
                }
        }
        offset += frames;
        previewFrame += frames;
        if (fading && (previewFadeRemaining -= frames) == 0)
        {
            // Keep the buffer alive until the next UI-thread preview change.
            previewFrame = length;
            break;
        }
        if (previewLooping && previewFrame == length) previewFrame = 0;
    }
}
