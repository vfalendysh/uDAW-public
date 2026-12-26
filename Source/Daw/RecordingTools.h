#pragma once

#include "../Shared/Dsp/PitchEditing.h"
#include "SpectralRepair.h"
#include "PolyphonicTranscription.h"

namespace studio
{
inline std::pair<int, int> clipFrames(const Clip& clip)
{
    const auto rate = clip.source->rate;
    const auto size = clip.source->samples.getNumSamples();
    const auto first = static_cast<int>(std::clamp<int64_t>(std::llround(clip.in * rate), 0, size));
    const auto last = static_cast<int>(std::clamp<int64_t>(std::llround(clip.out * rate), first, size));
    return {first, last};
}

struct TranscriptionSettings
{
    float threshold = -43;
    double minimumSeconds = 0.060;
    bool polyphonic = false;
};

inline juce::String transcribeAudio(const Clip& clip, TempoMap timing, TranscriptionSettings settings, MidiPattern& result,
                                    const std::atomic<bool>* cancel = nullptr, bool allowEmpty = false)
{
    if (!clip.validSourceBounds() || clip.loop || clip.compound || !std::isfinite(settings.threshold) ||
        settings.threshold < -80 || settings.threshold > -12 || !std::isfinite(settings.minimumSeconds) ||
        settings.minimumSeconds < 0.03 || settings.minimumSeconds > 0.30)
        return "Choose a regular audio clip and valid detection settings.";

    if (settings.polyphonic)
        return transcribeChords(clip, timing, settings.threshold, settings.minimumSeconds, result, cancel, allowEmpty);

    const auto& source = *clip.source;
    const auto channels = source.channels();
    if (!std::isfinite(source.rate) || source.rate < 1000 || source.rate > 384000 || channels < 1 || channels > 2)
        return "Choose mono or stereo audio for note detection.";
    const auto first = static_cast<int>(std::clamp<int64_t>(std::llround(clip.in * source.rate), 0, source.frameCount()));
    const auto end = static_cast<int>(std::clamp<int64_t>(std::llround(clip.out * source.rate), first, source.frameCount()));
    const auto stride = std::max(1, juce::roundToInt(source.rate / 9500));
    const auto analysisRate = source.rate / stride;
    const auto hop = std::max(1, juce::roundToInt(0.010 * analysisRate));
    const auto window = std::max(32, juce::roundToInt(0.061 * analysisRate));
    const auto maxLag = juce::roundToInt(analysisRate / 37.0);
    const auto minLag = std::max(2, juce::roundToInt(analysisRate / 1500));
    const auto clipStart = timing.midiQuarterAtTime(clip.start);
    MidiPattern pattern;
    pattern.beats = timing.midiQuarterAtTime(clip.end()) - clipStart;
    if (pattern.beats < MidiPattern::minimumLength || pattern.beats > 18000) return "This clip is outside the supported MIDI length.";
    const auto threshold = juce::Decibels::decibelsToGain(settings.threshold);
    int selected = 0;
    std::vector<float> frame(static_cast<size_t>(window));
    std::vector<double> differences(static_cast<size_t>(maxLag + 1));
    juce::AudioBuffer<float> windowAudio(channels, window * stride);
    const auto count = (end - first) / stride;

    int active = -1, pending = -1, stable = 0;
    double start = 0, change = 0;
    float peak = 0, pendingPeak = 0;
    bool overflow = false;
    const auto finish = [&](double stop) {
        if (active < 0 || stop - start < settings.minimumSeconds) return;
        const auto beat = std::max(0.0, timing.midiQuarterAtTime(clip.start + start) - clipStart);
        const auto until = std::min(pattern.beats, timing.midiQuarterAtTime(clip.start + stop) - clipStart);
        const auto velocity = std::clamp(juce::roundToInt(34 + 94 * std::sqrt(peak)), 1, 127);
        if (until - beat >= MidiPattern::minimumLength)
        {
            if (pattern.notes.size() == MidiPattern::maxEvents) overflow = true;
            else pattern.notes.push_back({beat, until - beat, active, velocity, 1});
        }
    };
    for (int at = 0; at < count; at += hop)
    {
        if (cancel && cancel->load(std::memory_order_relaxed)) return "Note detection stopped.";
        const auto firstInWindow = at - window / 2;
        const auto low = std::max(0, firstInWindow);
        const auto high = std::min(count, firstInWindow + window);
        windowAudio.clear();
        if (!source.readSamples(windowAudio, (low - firstInWindow) * stride, first + low * stride, (high - low) * stride))
            return "Could not read audio for note detection.";
        if (channels > 1)
        {
            const auto localEnergy = [&](int lane) {
                const auto* samples = windowAudio.getReadPointer(lane);
                float energy = 0;
                for (int i = window / 2 - hop + 1; i < window / 2 + hop; ++i)
                {
                    const auto value = samples[i * stride];
                    if (std::isfinite(value)) energy += value * value;
                }
                return energy;
            };
            const auto previous = selected;
            auto strongest = localEnergy(previous);
            for (int lane = 0; lane < channels; ++lane)
            {
                if (lane == previous) continue;
                const auto energy = localEnergy(lane);
                if (energy > strongest)
                {
                    strongest = energy;
                    selected = lane;
                }
            }
        }
        const auto* input = windowAudio.getReadPointer(selected);
        float power = 0;
        for (int i = 0; i < window; ++i)
        {
            float value = 0;
            for (int k = 0; k < stride; ++k)
            {
                const auto sample = input[i * stride + k];
                if (std::isfinite(sample)) value += sample;
            }
            value /= static_cast<float>(stride);
            frame[static_cast<size_t>(i)] = value;
            if (std::abs(i - window / 2) < hop) power += value * value;
        }
        const auto rms = std::sqrt(power / static_cast<float>(std::max(1, 2 * hop - 1)));
        const auto pitch = rms >= threshold
            ? detectMonophonicFrequency(frame, analysisRate, minLag, maxLag, differences, 0) : std::nullopt;
        const auto midi = pitch && std::isfinite(*pitch) && *pitch > 0
            ? std::clamp(juce::roundToInt(69 + 12 * std::log2(*pitch / 440)), 0, 127) : -1;
        if (midi != pending)
        {
            pending = midi;
            change = std::max(0.0, (at - 0.5 * hop) / analysisRate);
            pendingPeak = rms;
            stable = 0;
        }
        pendingPeak = std::max(pendingPeak, rms);
        if (active == midi) peak = std::max(peak, rms);
        if (++stable >= 2 && pending != active)
        {
            finish(change);
            if (overflow) return "Too many notes for one MIDI clip.";
            active = pending;
            start = change;
            peak = pendingPeak;
        }
    }
    finish(clip.duration());
    if (overflow) return "Too many notes for one MIDI clip.";
    if (!allowEmpty && pattern.notes.empty()) return "No stable notes found. Try a lower detection threshold or a cleaner take.";
    if (!pattern.valid()) return "Could not create MIDI from this clip.";
    result = std::move(pattern);
    return {};
}

namespace cleanup
{
inline void suppressClicks(std::vector<float>& signal)
{
    for (size_t i = 3; i + 3 < signal.size(); ++i)
    {
        const auto a = signal[i - 1], b = signal[i + 1];
        const auto context = std::max({std::abs(signal[i - 2] - a), std::abs(signal[i + 2] - b),
                                       std::abs(signal[i - 3] - signal[i - 2]), std::abs(signal[i + 3] - signal[i + 2])});
        const auto estimate = 0.5f * (a + b);
        if (std::abs(a - b) <= 0.035f + context && std::abs(signal[i] - estimate) > 0.04f + 7 * context)
            signal[i] = estimate;
    }
}

inline void notchHum(std::vector<float>& signal, int frequency, double rate)
{
    for (int harmonic = 1; harmonic <= 4 && harmonic * frequency < rate * 0.44; ++harmonic)
    {
        const auto angle = juce::MathConstants<double>::twoPi * harmonic * frequency / rate;
        const auto c = std::cos(angle);
        const auto damping = std::sin(angle) / 24.0;
        const auto b = 1.0 / (1.0 + damping);
        const auto a1 = -2.0 * c * b, a2 = (1.0 - damping) * b;
        double last1 = 0, last2 = 0;
        for (auto& x : signal)
        {
            const auto y = b * x + last1;
            last1 = a1 * (x - y) + last2;
            last2 = b * x - a2 * y;
            x = static_cast<float>(y);
        }
    }
}
}

inline juce::String cleanRecording(Clip& clip, CleanupSettings settings, int64_t budget, bool preview = false)
{
    if (!clip.validSourceBounds() || clip.loop || clip.compound)
        return "Choose a regular audio clip for recording cleanup.";
    if (!std::isfinite(settings.reduction) || settings.reduction < 0 || settings.reduction > 36 ||
        (settings.hum != 0 && settings.hum != 50 && settings.hum != 60) ||
        !std::isfinite(settings.profileStart) || !std::isfinite(settings.profileLength) ||
        settings.profileStart < 0 || settings.profileLength < 0 ||
        (settings.reduction > 0 && (settings.profileLength < 0.025 || settings.profileStart + settings.profileLength > clip.duration() + 0.0005)))
        return "Choose a quiet noise profile inside the clip.";

    const auto& original = *clip.source;
    const auto rate = original.rate;
    const auto [first, clipEnd] = clipFrames(clip);
    const auto end = preview ? first + std::min(clipEnd - first, juce::roundToInt(20 * rate)) : clipEnd;
    const auto length = end - first;
    if (length < 2) return "The selected clip is too short.";
    const auto channels = original.samples.getNumChannels();
    const auto storedFrames = preview ? length : original.samples.getNumSamples();
    const auto bytes = static_cast<int64_t>(sizeof(float)) * (static_cast<int64_t>(storedFrames) * channels + 2LL * length);
    if (bytes > budget || bytes >= (1LL << 30)) return "There is not enough audio memory for this edit.";
    auto audio = std::make_shared<AudioSource>();
    audio->name = original.name.substring(0, 150) + " (Cleaned)";
    audio->rate = rate;
    audio->format = "Rendered WAV";
    if (preview) audio->samples.setSize(channels, length);
    else audio->samples.makeCopyOf(original.samples);

    constexpr int size = spectral::size, hop = spectral::hop;
    const auto window = spectral::window();
    const auto profileFirst = settings.reduction > 0 ? first + juce::roundToInt(settings.profileStart * rate) : first;
    const auto profileLast = settings.reduction > 0 ? std::min(clipEnd, profileFirst + juce::roundToInt(settings.profileLength * rate)) : first;
    const auto minimumGain = juce::Decibels::decibelsToGain(-settings.reduction);
    const auto fadeSamples = std::min(length / 2, std::max(1, juce::roundToInt(0.012 * rate)));
    juce::dsp::FFT fft(spectral::order);
    std::array<float, 2 * size> frame {};
    std::vector<float> signal(length), removed(length);
    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* input = original.samples.getReadPointer(channel);
        std::copy_n(input + first, length, signal.begin());
        if (settings.clicks) cleanup::suppressClicks(signal);
        if (settings.reduction > 0 && profileLast > profileFirst)
        {
            std::array<float, size / 2 + 1> profile {};
            int measured = 0;
            const auto usable = profileLast - profileFirst;
            const auto portion = std::min(size, usable);
            const auto centre = (size - portion) / 2;
            double weight = 0, fullWeight = 0;
            for (int i = 0; i < size; ++i)
            {
                const auto square = window[i] * window[i];
                fullWeight += square;
                if (i >= centre && i < centre + portion) weight += square;
            }
            for (int start = profileFirst; start <= std::max(profileFirst, profileLast - size); start += hop)
            {
                frame.fill(0);
                for (int i = 0; i < portion; ++i)
                    frame[static_cast<size_t>(i + centre)] = input[start + i] * window[static_cast<size_t>(i + centre)];
                fft.performRealOnlyForwardTransform(frame.data(), true);
                for (size_t bin = 0; bin < profile.size(); ++bin)
                    profile[bin] += frame[2 * bin] * frame[2 * bin] + frame[2 * bin + 1] * frame[2 * bin + 1];
                ++measured;
            }
            const auto normalization = static_cast<float>(fullWeight / (std::max(1e-8, weight) * measured));
            for (auto& power : profile) power *= normalization;
            std::fill(removed.begin(), removed.end(), 0.0f);
            for (int start = -size + hop; start < length; start += hop)
            {
                frame.fill(0);
                for (int i = std::max(0, -start); i < size && start + i < length; ++i)
                    frame[static_cast<size_t>(i)] = signal[static_cast<size_t>(start + i)] * window[static_cast<size_t>(i)];
                fft.performRealOnlyForwardTransform(frame.data(), true);
                for (size_t bin = 0; bin < profile.size(); ++bin)
                {
                    const auto power = frame[2 * bin] * frame[2 * bin] + frame[2 * bin + 1] * frame[2 * bin + 1];
                    const auto noise = std::min(1.0f, 1.65f * profile[bin] / (power + 1e-12f));
                    const auto remove = noise * (minimumGain - 1);
                    frame[2 * bin] *= remove;
                    frame[2 * bin + 1] *= remove;
                }
                fft.performRealOnlyInverseTransform(frame.data());
                for (int i = std::max(0, -start); i < size && start + i < length; ++i)
                    removed[static_cast<size_t>(start + i)] += frame[static_cast<size_t>(i)] * window[static_cast<size_t>(i)] * (2.0f / 3);
            }
            for (int i = 0; i < length; ++i) signal[static_cast<size_t>(i)] += removed[static_cast<size_t>(i)];
        }
        if (settings.hum != 0) cleanup::notchHum(signal, settings.hum, rate);
        auto* output = audio->samples.getWritePointer(channel, preview ? 0 : first);
        for (int i = 0; i < length; ++i)
        {
            const auto edge = static_cast<float>(std::min({fadeSamples, i, length - 1 - i})) / static_cast<float>(fadeSamples);
            output[i] = std::lerp(input[first + i], signal[static_cast<size_t>(i)], edge);
        }
    }
    if (!preview)
    {
        Session::buildPeaks(*audio);
        clip.rememberAudioBeforeEdit();
    }
    clip.source = std::move(audio);
    return {};
}

inline juce::String previewRecordingCleanup(Clip clip, CleanupSettings settings, double playbackRate, int64_t budget,
                                            std::shared_ptr<const AudioSource>& preview)
{
    if (const auto error = cleanRecording(clip, settings, budget, true); error.isNotEmpty()) return error;
    preview = renderRepairPreview(std::move(clip.source), playbackRate, budget);
    return preview ? juce::String{} : juce::String("There is not enough audio memory for this preview.");
}
}
