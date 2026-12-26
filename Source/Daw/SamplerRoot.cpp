#include "SamplerRoot.h"

#include "Session.h"
#include "../Shared/Dsp/PitchEditing.h"
#include <juce_dsp/juce_dsp.h>
#include <new>
#include <numeric>

namespace studio
{
namespace
{
constexpr int windowCount = 7, fftOrder = 12, fftSize = 1 << fftOrder;
constexpr double minimumFrequency = 28.0, maximumFrequency = 2200.0;
constexpr double minimumPower = 0.003 * 0.003;

bool isHarmonic(std::span<const float> frame, double rate, double fundamental, std::span<const float> taper,
                juce::dsp::FFT& fft, std::span<float> spectrum)
{
    std::fill(spectrum.begin(), spectrum.end(), 0.f);
    for (size_t i = 0; i < frame.size(); ++i) spectrum[i] = frame[i] * taper[i];
    fft.performFrequencyOnlyForwardTransform(spectrum.data(), true);
    const auto binHz = rate / fftSize;
    const auto mainLobe = 1.8 * rate / frame.size();
    double totalPower = 0, harmonicPower = 0, fundamentalPower = 0;
    for (int bin = 1; bin <= fftSize / 2; ++bin)
    {
        const auto magnitude = spectrum[static_cast<size_t>(bin)];
        const auto power = static_cast<double>(magnitude) * magnitude;
        totalPower += power;
        const auto frequency = bin * binHz;
        const auto multiple = std::round(frequency / fundamental);
        if (multiple < 1) continue;
        const auto tolerance = std::min(0.23 * fundamental, std::max(mainLobe, 0.012 * frequency));
        if (std::abs(frequency - multiple * fundamental) > tolerance) continue;
        harmonicPower += power;
        if (multiple == 1) fundamentalPower += power;
    }
    // A chord can have a periodicity below all the notes that are actually present.
    return totalPower > 0 && fundamentalPower >= 0.04 * totalPower && harmonicPower >= 0.86 * totalPower;
}

std::optional<int> noteForWindow(std::span<const float> frame, double rate, int minLag, int maxLag,
                                 std::span<double> differences, std::span<const float> taper,
                                 juce::dsp::FFT& fft, std::span<float> spectrum)
{
    const auto detected = detectMonophonicFrequency(frame, rate, minLag, maxLag, differences, minimumPower);
    if (!detected || !std::isfinite(*detected) || *detected < minimumFrequency || *detected > maximumFrequency)
        return {};
    const auto lag = juce::roundToInt(rate / *detected);
    if (lag < minLag || lag >= maxLag || differences[static_cast<size_t>(lag)] > 0.065 ||
        !isHarmonic(frame, rate, *detected, taper, fft, spectrum))
        return {};
    const auto pitch = 69 + 12 * std::log2(*detected / 440);
    const auto midi = juce::roundToInt(pitch);
    return std::abs(pitch - midi) <= 0.4 ? std::optional{midi} : std::nullopt;
}
}

std::optional<int> estimateSamplerRoot(const SampleInstrument& sample) try
{
    // The sampler accepts rendered or decoded RAM audio. Disk-backed clips are rendered by Send to Sampler first.
    if (!sample.valid()) return {};
    const auto& source = *sample.source;
    const auto rate = source.rate;
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || source.channels() < 1 || source.channels() > 2 ||
        sample.out - sample.in < 0.085)
        return {};

    const auto first = static_cast<int>(std::ceil(sample.in * rate));
    const auto end = static_cast<int>(std::min<double>(source.frameCount(), std::floor(sample.out * rate)));
    const auto stride = std::max(1, static_cast<int>(rate / 12000));
    const auto analysisRate = rate / stride;
    const auto count = (end - first) / stride;
    const auto length = std::min(juce::roundToInt(0.16 * analysisRate), static_cast<int>(static_cast<int64_t>(count) * 3 / 5));
    const auto minLag = std::max(2, static_cast<int>(std::floor(analysisRate / maximumFrequency)));
    const auto maxLag = std::min(static_cast<int>(std::ceil(analysisRate / minimumFrequency)), length * 2 / 5);
    if (minLag >= maxLag || length >= fftSize) return {};

    juce::dsp::FFT fft(fftOrder);
    std::vector<float> taper(static_cast<size_t>(length)), frame(static_cast<size_t>(length)), spectrum(2 * fftSize);
    std::vector<double> differences(static_cast<size_t>(maxLag + 1));
    for (int i = 0; i < length; ++i)
        taper[static_cast<size_t>(i)] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * i / (length - 1));

    int audibleWindows = 0, confidentWindows = 0;
    std::optional<int> root;
    for (int window = 0; window < windowCount; ++window)
    {
        const auto offset = first + stride * static_cast<int>(static_cast<int64_t>(window) * (count - length) / (windowCount - 1));
        bool audible = false, ambiguous = false;
        std::optional<int> windowRoot;
        for (int channel = 0; channel < source.channels(); ++channel)
        {
            const auto* input = source.samples.getReadPointer(channel, offset);
            for (int i = 0; i < length; ++i)
            {
                const auto* group = input + i * stride;
                frame[static_cast<size_t>(i)] = std::accumulate(group, group + stride, 0.f) / stride;
            }
            const auto mean = std::accumulate(frame.begin(), frame.end(), 0.0) / length;
            double power = 0;
            for (auto& value : frame)
            {
                value -= static_cast<float>(mean);
                power += static_cast<double>(value) * value;
            }
            if (!std::isfinite(power)) return {};
            if (power < length * minimumPower) continue;
            audible = true;
            const auto detected = noteForWindow(frame, analysisRate, minLag, maxLag, differences, taper, fft, spectrum);
            if (!detected || (windowRoot && detected != windowRoot))
            {
                ambiguous = true;
                break;
            }
            windowRoot = detected;
        }
        if (!audible) continue;
        ++audibleWindows;
        if (ambiguous || !windowRoot) continue;
        if (root && root != windowRoot) return {};
        root = windowRoot;
        ++confidentWindows;
    }
    return confidentWindows >= 3 && confidentWindows * 4 >= audibleWindows * 3 ? root : std::nullopt;
}
catch (const std::bad_alloc&) { return {}; }
}
