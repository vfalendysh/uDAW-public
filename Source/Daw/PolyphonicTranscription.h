#pragma once

#include "Session.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
inline juce::String transcribeChords(const Clip& clip, TempoMap timing, float threshold, double minimumSeconds,
                                    MidiPattern& result, const std::atomic<bool>* cancel, bool allowEmpty)
{
    const auto& source = *clip.source;
    const auto rate = source.rate;
    if (!std::isfinite(rate) || rate < 1000 || rate > 384000 || source.channels() < 1 || source.channels() > 2)
        return "Choose mono or stereo audio for chord detection.";
    const auto first = static_cast<int>(std::floor(clip.in * rate));
    const auto last = static_cast<int>(std::min<double>(source.frameCount(), std::ceil(clip.out * rate)));
    const auto stride = std::max(1, static_cast<int>(rate / 11025));
    const auto analysisRate = rate / stride;
    constexpr int order = 12, frames = 1 << order;
    const auto windowSize = std::min(frames, juce::roundToInt(analysisRate * 0.16));
    const auto hop = std::max(1, juce::roundToInt(analysisRate * 0.02));
    const auto count = (last - first) / stride;
    const auto binHz = analysisRate / frames;
    const auto cutoff = juce::Decibels::decibelsToGain(threshold);
    const auto originBeat = timing.midiQuarterAtTime(clip.start);
    MidiPattern pattern;
    pattern.beats = timing.midiQuarterAtTime(clip.end()) - originBeat;
    if (pattern.beats < MidiPattern::minimumLength || pattern.beats > MidiPattern::maximumLength || windowSize < 32)
        return "This clip is outside the supported MIDI length.";

    juce::dsp::FFT transform(order);
    std::vector<float> spectral(frames * 2), window(static_cast<size_t>(windowSize));
    for (int i = 0; i < windowSize; ++i)
        window[i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * i / (windowSize - 1));
    juce::AudioBuffer<float> input(source.channels(), windowSize * stride);
    struct Note { int present = 0, absent = 0; double start = 0; float peak = 0; };
    struct Peak { double hz; float amplitude; int key; };
    std::array<Note, 128> notes;
    std::vector<Peak> peaks;
    const auto flush = [&](int key, double stop) {
        auto& note = notes[static_cast<size_t>(key)];
        if (note.present < 2 || stop - note.start < minimumSeconds) { note = {}; return true; }
        const auto beat = timing.midiQuarterAtTime(clip.start + note.start) - originBeat;
        const auto end = std::min(pattern.beats, timing.midiQuarterAtTime(clip.start + stop) - originBeat);
        if (end - beat >= MidiPattern::minimumLength)
        {
            if (pattern.notes.size() == MidiPattern::maxEvents) return false;
            const auto velocity = std::clamp(juce::roundToInt(34 + 94 * std::sqrt(note.peak)), 1, 127);
            pattern.notes.push_back({beat, end - beat, key, velocity, 1});
        }
        note = {};
        return true;
    };

    for (int at = 0; at < count; at += hop)
    {
        if (cancel && cancel->load(std::memory_order_relaxed)) return "Note detection stopped.";
        const auto start = at - windowSize / 2;
        const auto low = std::max(0, start), high = std::min(count, start + windowSize);
        input.clear();
        if (high > low && !source.readSamples(input, (low - start) * stride, first + low * stride, (high - low) * stride))
            return "Could not read audio for note detection.";
        // Take the strongest spectrum at each bin so phase-opposed channels still contribute.
        std::array<float, frames / 2> magnitudes {};
        for (int channel = 0; channel < input.getNumChannels(); ++channel)
        {
            std::fill(spectral.begin(), spectral.end(), 0.0f);
            const auto* samples = input.getReadPointer(channel);
            for (int i = 0; i < windowSize; ++i)
            {
                float sum = 0;
                for (int j = 0; j < stride; ++j)
                {
                    const auto value = samples[i * stride + j];
                    if (std::isfinite(value)) sum += value;
                }
                spectral[static_cast<size_t>(i)] = sum * window[i] / stride;
            }
            transform.performFrequencyOnlyForwardTransform(spectral.data(), true);
            for (size_t bin = 0; bin < magnitudes.size(); ++bin)
                magnitudes[bin] = std::max(magnitudes[bin], spectral[bin] * 4.0f / windowSize);
        }

        peaks.clear();
        const auto firstBin = std::max(2, static_cast<int>(45.0 / binHz));
        const auto lastBin = std::min(frames / 2 - 2, static_cast<int>(3000.0 / binHz));
        for (int bin = firstBin; bin <= lastBin; ++bin)
        {
            const auto a = magnitudes[bin - 1], b = magnitudes[bin], c = magnitudes[bin + 1];
            if (b < cutoff || b < a || b <= c) continue;
            const auto offset = std::clamp(0.5f * (a - c) / (a - 2 * b + c), -0.5f, 0.5f);
            const auto hz = (bin + offset) * binHz;
            const auto midi = 69 + 12 * std::log2(hz / 440);
            const auto key = juce::roundToInt(midi);
            if (key < 30 || key > 102 || std::abs(midi - key) > 0.40) continue;
            peaks.push_back({hz, b, key});
        }
        std::array<float, 128> detected {};
        const auto strongest = std::max_element(peaks.begin(), peaks.end(),
            [](const auto& a, const auto& b) { return a.amplitude < b.amplitude; });
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const auto& peak = peaks[i];
            if (peak.amplitude < strongest->amplitude * 0.12f) continue;
            const auto harmonic = std::any_of(peaks.begin(), peaks.begin() + i, [&](const Peak& lower) {
                if (detected[lower.key] == 0 || peak.amplitude > lower.amplitude * 0.7f) return false;
                const auto multiple = std::round(peak.hz / lower.hz);
                return multiple >= 2 && multiple <= 8 &&
                    std::abs(peak.hz - multiple * lower.hz) < std::max(binHz, peak.hz * 0.008);
            });
            if (!harmonic) detected[peak.key] = std::max(detected[peak.key], peak.amplitude);
        }
        const auto time = std::clamp(at / analysisRate, 0.0, clip.duration());
        for (int key = 0; key < static_cast<int>(notes.size()); ++key)
        {
            auto& note = notes[static_cast<size_t>(key)];
            const auto level = detected[static_cast<size_t>(key)];
            if (level > 0)
            {
                if (note.present == 0) note.start = time;
                note.present = std::min(note.present + 1, 2);
                note.peak = std::max(note.peak, level);
                note.absent = 0;
            }
            else if (note.present != 0 && ++note.absent >= 2 &&
                     !flush(key, std::max(0.0, time - hop / analysisRate)))
                return "Too many notes for one MIDI clip.";
        }
    }
    for (int key = 0; key < static_cast<int>(notes.size()); ++key)
        if (!flush(key, clip.duration())) return "Too many notes for one MIDI clip.";
    if (!allowEmpty && pattern.notes.empty()) return "No stable notes found. Try a lower detection threshold or a cleaner take.";
    std::stable_sort(pattern.notes.begin(), pattern.notes.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    if (!pattern.valid()) return "Could not create MIDI from this clip.";
    result = std::move(pattern);
    return {};
}
}
