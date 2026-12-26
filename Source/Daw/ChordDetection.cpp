#include "ChordDetection.h"
#include "Mixer.h"
#include <juce_dsp/juce_dsp.h>
#include <numbers>
#include <numeric>

namespace studio
{
namespace
{
constexpr auto rate = 12000;
constexpr auto fftOrder = 13;
constexpr auto fftSize = 1 << fftOrder;
constexpr auto maxWindow = 4096;

struct Chroma
{
    std::array<float, 12> strength {}, bass {};
    int windows = 0;
};

struct Peak
{
    float frequency, magnitude;
    int pitch;
};

class ChromaAnalyser
{
public:
    juce::String read(const std::vector<const Clip*>& clips, TempoMap timing, double from, double to, Chroma& result)
    {
        const auto count = std::min(maxWindow, juce::roundToInt((to - from) * rate));
        if (count < 512) return {};
        const auto fromFrame = static_cast<int64_t>(std::llround((from + to) * 0.5 * rate)) - count / 2;
        const auto bufferStart = static_cast<size_t>(count);
        std::fill_n(left.begin(), count, 0.0f);
        std::fill_n(right.begin(), count, 0.0f);
        for (const auto* clip : clips)
            if (clip->start < to && clip->end() > from)
                if (const auto error = Mixer::renderClip(*clip, left.data(), right.data(), count, fromFrame, rate, timing);
                    error.isNotEmpty()) return error;

        const auto energy = [&](const auto& samples) {
            return std::inner_product(samples.begin(), samples.begin() + count, samples.begin(), 0.0);
        };
        const auto leftEnergy = energy(left), rightEnergy = energy(right);
        if (std::max(leftEnergy, rightEnergy) / count < 3.0e-8) return {};
        const auto& channel = leftEnergy >= rightEnergy ? left : right;
        const auto mean = std::accumulate(channel.begin(), channel.begin() + count, 0.0f) / count;
        const auto angle = 2.0 * std::numbers::pi / (count - 1);
        for (int i = 0; i < count; ++i)
            work[static_cast<size_t>(i)] = (channel[static_cast<size_t>(i)] - mean) *
                static_cast<float>(0.5 - 0.5 * std::cos(angle * i));
        std::fill(work.begin() + bufferStart, work.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform(work.data(), true);

        constexpr auto hzPerBin = static_cast<float>(rate) / fftSize;
        constexpr auto floorBin = static_cast<int>(50 / hzPerBin);
        constexpr auto topBin = static_cast<int>(1450 / hzPerBin);
        const auto maximum = *std::max_element(work.begin() + floorBin, work.begin() + topBin);
        if (!(maximum > 0)) return {};
        peaks.clear();
        for (int i = floorBin; i < topBin; ++i)
        {
            const auto current = work[static_cast<size_t>(i)];
            const auto lower = work[static_cast<size_t>(i - 1)], upper = work[static_cast<size_t>(i + 1)];
            if (current < maximum * 0.052f || current <= lower || current < upper) continue;
            const auto curvature = lower - 2 * current + upper;
            const auto delta = curvature < -1.0e-8f ? 0.5f * (lower - upper) / curvature : 0.0f;
            const auto frequency = hzPerBin * (i + delta);
            const auto note = 69.0f + 12.0f * std::log2(frequency / 440.0f);
            const auto semitone = juce::roundToInt(note);
            if (std::abs(note - semitone) < 0.42f)
                peaks.push_back({frequency, current / maximum, semitone % 12});
        }
        if (peaks.empty()) return {};

        const auto lowFrequency = std::find_if(peaks.begin(), peaks.end(), [](const Peak& peak) {
            return peak.magnitude >= 0.16f;
        });
        std::array<float, 12> chroma {};
        for (auto peak = peaks.begin(); peak != peaks.end(); ++peak)
        {
            auto weight = std::sqrt(peak->magnitude);
            for (auto fundamental = peaks.begin(); fundamental != peak; ++fundamental)
            {
                const auto ratio = peak->frequency / fundamental->frequency;
                if (ratio < 1.98f || ratio > 6.03f || fundamental->magnitude < 0.17f * peak->magnitude) continue;
                if (std::abs(ratio - std::round(ratio)) < 0.035f)
                {
                    weight *= 0.30f;
                    break;
                }
            }
            const auto pitch = static_cast<size_t>(peak->pitch);
            const auto rolloff = std::min(1.0f, 450.0f / peak->frequency);
            chroma[pitch] = std::max(chroma[pitch], weight * rolloff);
        }
        const auto sum = std::accumulate(chroma.begin(), chroma.end(), 0.0f);
        if (sum <= 0) return {};
        for (size_t i = 0; i < chroma.size(); ++i) result.strength[i] += chroma[i] / sum;
        if (lowFrequency != peaks.end()) result.bass[static_cast<size_t>(lowFrequency->pitch)] += 1.0f;
        ++result.windows;
        return {};
    }

private:
    juce::dsp::FFT fft {fftOrder};
    std::array<float, maxWindow> left {}, right {};
    std::array<float, fftSize * 2> work {};
    std::vector<Peak> peaks;
};

DetectedChord match(const Chroma& profile, double beat)
{
    if (profile.windows == 0) return {{beat, 0, ChordEvent::noChord}, 0};
    float best = -1, second = -1;
    ChordEvent guess {beat, 0, ChordEvent::noChord};
    const auto total = static_cast<float>(profile.windows);
    const auto strongest = *std::max_element(profile.strength.begin(), profile.strength.end());
    for (int quality = 0; quality < ChordEvent::noChord; ++quality)
        for (int root = 0; root < 12; ++root)
        {
            float included = 0, missing = 0;
            const auto& tones = ChordEvent::tones[static_cast<size_t>(quality)];
            for (size_t i = 0; i < tones.size() && tones[i] >= 0; ++i)
            {
                const auto energy = profile.strength[static_cast<size_t>((root + tones[i]) % 12)];
                included += energy;
                missing += std::max(0.0f, (i == 3 ? 0.44f : 0.29f) * strongest - energy);
            }
            const auto bass = profile.bass[static_cast<size_t>(root)];
            const auto rootStrength = profile.strength[static_cast<size_t>(root)];
            const auto score = (included - 2.5f * missing + 0.16f * bass + 0.12f * rootStrength) / total -
                               (tones[3] >= 0 ? 0.11f : 0.0f);
            if (score > best)
            {
                second = best;
                best = score;
                guess = {beat, root, quality};
            }
            else second = std::max(second, score);
        }
    if (best < 0.50f || best - second < 0.025f) return {{beat, 0, ChordEvent::noChord}, 0};
    return {guess, std::clamp(0.48f * best + 2.2f * (best - second), 0.0f, 1.0f)};
}
}

ChordAnalysis detectChords(const Arrangement& project, const juce::Uuid& id, TimeRange selection, int beatsPerChord,
                           const std::atomic<bool>& cancelled)
{
    ChordAnalysis result;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& source) {
        return source.id == id && source.acceptsAudio();
    });
    if (track == project.tracks.end() || (beatsPerChord != 1 && beatsPerChord != 2 && beatsPerChord != 4))
    {
        result.error = "Choose an audio track and a valid detection interval.";
        return result;
    }
    const auto row = static_cast<int>(track - project.tracks.begin());
    std::vector<const Clip*> clips;
    TimeRange coverage {Session::maxTime, 0};
    for (const auto& clip : project.clips)
        if (clip.track == row && clip.lane == 0 && !clip.muted &&
            (!selection.valid() || (clip.start < selection.end && selection.start < clip.end())))
        {
            clips.push_back(&clip);
            coverage.start = std::min(coverage.start, clip.start);
            coverage.end = std::max(coverage.end, clip.end());
        }
    result.range = selection.valid()
        ? TimeRange{std::max(selection.start, coverage.start), std::min(selection.end, coverage.end)} : coverage;
    if (clips.empty() || !result.range.valid())
    {
        result.error = "The selected range has no audio clips to analyse.";
        return result;
    }
    std::sort(clips.begin(), clips.end(), [](const Clip* left, const Clip* right) { return left->start < right->start; });
    const auto timing = project.timing();
    const auto end = timing.quarterAtTime(result.range.end);
    auto beat = timing.quarterAtTime(result.range.start);
    ChromaAnalyser analyser;
    while (beat < end - 1.0e-7)
    {
        if (cancelled.load(std::memory_order_relaxed)) return {};
        const auto time = timing.timeAtQuarter(beat);
        const auto local = timing.atTime(time + 1.0e-6);
        const auto bar = std::floor(timing.barAtQuarter(beat) + 1.0e-8);
        const auto barStart = timing.quarterAtBar(bar);
        const auto span = beatsPerChord * 4.0 / local.meter.denominator;
        const auto gridEnd = barStart + (std::floor((beat - barStart) / span + 1.0e-8) + 1) * span;
        auto after = std::min({end, timing.quarterAtBar(bar + 1), gridEnd});
        if (after <= beat + 1.0e-7) after = std::min(end, beat + span);
        const auto duration = timing.timeAtQuarter(after) - time;
        Chroma chroma;
        auto error = analyser.read(clips, timing, time + duration * 0.05, time + duration * 0.75, chroma);
        if (error.isEmpty() && duration >= 0.23)
            error = analyser.read(clips, timing, time + duration * 0.31, time + duration * 0.98, chroma);
        if (error.isNotEmpty())
        {
            result.chords.clear();
            result.error = std::move(error);
            return result;
        }
        auto candidate = match(chroma, beat);
        if (!result.chords.empty() && result.chords.back().chord.root == candidate.chord.root &&
            result.chords.back().chord.quality == candidate.chord.quality)
            result.chords.back().confidence = std::min(result.chords.back().confidence, candidate.confidence);
        else result.chords.push_back(candidate);
        beat = after;
    }
    if (std::none_of(result.chords.begin(), result.chords.end(), [](const DetectedChord& result) {
            return result.chord.quality != ChordEvent::noChord;
        }))
        result.error = "No chords were detected in the selected audio.";
    return result;
}
}
