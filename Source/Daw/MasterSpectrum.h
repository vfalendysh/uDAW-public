#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <optional>

class MasterSpectrum
{
public:
    static constexpr size_t frames = 4096;
    static constexpr size_t points = 144;
    using Trace = std::array<float, points>;

    struct Snapshot
    {
        std::array<std::array<float, frames>, 2> channels;
        double rate = 0;
        int64_t endSample = 0; // Exclusive timeline position of the last analysis block.
        std::array<float, 2> intervalPeaks {};
        std::optional<double> momentaryLufs, shortTermLufs, truePeakDb;
    };

    void clear() { next = filled = 0; }

    std::array<float, 2> append(float* const* outputs, int channels, int count)
    {
        std::array<float, 2> peaks {};
        for (int i = 0; i < count; ++i)
        {
            const auto validSample = [](float value) { return std::isfinite(value) ? value : 0.0f; };
            const auto left = channels > 0 && outputs[0] != nullptr ? validSample(outputs[0][i]) : 0.0f;
            const auto right = channels > 1 && outputs[1] != nullptr ? validSample(outputs[1][i]) : left;
            pending[0][next] = left;
            pending[1][next] = right;
            peaks[0] = std::max(peaks[0], std::abs(left));
            peaks[1] = std::max(peaks[1], std::abs(right));
            next = (next + 1) % frames;
        }
        filled = std::min(frames, filled + static_cast<size_t>(count));
        return peaks;
    }

    Snapshot snapshot(double rate) const
    {
        Snapshot result {};
        copySnapshot(result, rate);
        return result;
    }

    void copySnapshot(Snapshot& result, double rate) const
    {
        if (filled < frames)
        {
            result.rate = 0;
            return;
        }
        for (size_t channel = 0; channel < pending.size(); ++channel)
            std::rotate_copy(pending[channel].begin(), pending[channel].begin() + next, pending[channel].end(), result.channels[channel].begin());
        result.rate = rate;
    }

    struct Detail
    {
        Trace position {}, spread {};
        std::array<float, 12> pitch {};
    };

    static double frequencyAt(double index)
    {
        return 25.0 * std::pow(14000.0 / 25.0, index / (points - 1));
    }

    static Trace analyse(const Snapshot& snapshot, Detail* detail = nullptr)
    {
        Trace result {};
        result.fill(-90);
        if (detail) *detail = {};
        if (!std::isfinite(snapshot.rate) || snapshot.rate < 1000.0)
            return result;
        // Silence has exactly the floor trace and zero detail. Do not infer
        // silence from transport state: live monitoring and tails still count.
        if (std::all_of(snapshot.channels.begin(), snapshot.channels.end(), [](const auto& channel) {
            return std::all_of(channel.begin(), channel.end(), [](float value) { return value == 0.0f; });
        })) return result;
        const auto a = transform(snapshot.channels[0]);
        const auto b = transform(snapshot.channels[1]);
        const auto magnitude = [&](size_t bin) { return (std::norm(a[bin]) + std::norm(b[bin])) * 0.5f; };
        for (size_t i = 0; i < result.size(); ++i)
        {
            const auto frequency = frequencyAt(static_cast<double>(i));
            if (frequency > snapshot.rate * 0.5)
                break;
            const auto bin = frequency * frames / snapshot.rate;
            const auto spread = std::max(0.5, bin * 0.021);
            const auto low = std::clamp(static_cast<size_t>(std::max(1.0, std::floor(bin - spread))), size_t{1}, frames / 2);
            const auto high = std::clamp(static_cast<size_t>(std::ceil(bin + spread)), low, frames / 2);
            auto strongest = low;
            for (auto index = low + 1; index <= high; ++index)
                if (magnitude(index) > magnitude(strongest)) strongest = index;
            const auto power = magnitude(strongest);
            constexpr auto normalization = 4.0f / frames;
            result[i] = std::clamp(10.0f * std::log10(std::max(1.0e-12f, power * normalization * normalization)), -90.0f, 0.0f);
            if (detail && power > 1.0e-12f)
            {
                detail->position[i] = (std::norm(b[strongest]) - std::norm(a[strongest])) / (2 * power);
                detail->spread[i] = std::clamp(std::norm(a[strongest] - b[strongest]) / (4 * power) -
                    detail->position[i] * detail->position[i] * 0.5f, 0.0f, 1.0f);
            }
        }
        if (detail)
        {
            const auto first = std::max<size_t>(2, static_cast<size_t>(std::ceil(65.0 * frames / snapshot.rate)));
            const auto last = std::min(frames / 2 - 1, static_cast<size_t>(4200.0 * frames / snapshot.rate));
            for (auto bin = first; bin <= last; ++bin)
            {
                const auto power = magnitude(bin);
                const auto lower = magnitude(bin - 1), upper = magnitude(bin + 1);
                if (power < 0.01f || power <= lower || power <= upper) continue;
                const auto shift = 0.5 * (upper - lower) / (2.0 * power - lower - upper);
                const auto hz = (bin + shift) * snapshot.rate / frames;
                const auto note = 69.0 + 12.0 * std::log2(hz / 440.0);
                const auto nearest = static_cast<int>(std::lround(note));
                const auto pitch = static_cast<size_t>((nearest % 12 + 12) % 12);
                detail->pitch[pitch] += static_cast<float>(1.0 - std::abs(nearest - note)) * std::sqrt(power);
            }
            const auto peak = *std::max_element(detail->pitch.begin(), detail->pitch.end());
            if (peak > 0)
                for (auto& pitch : detail->pitch) pitch /= peak;
        }
        return result;
    }

private:
    static std::array<std::complex<float>, frames> transform(const std::array<float, frames>& signal)
    {
        constexpr auto tau = 2 * std::numbers::pi_v<float>;
        static const auto window = [] {
            std::array<float, frames> values;
            for (size_t i = 0; i < frames; ++i)
                values[i] = 0.5f - 0.5f * std::cos(tau * static_cast<float>(i) / (frames - 1));
            return values;
        }();
        static const auto roots = [] {
            std::array<std::complex<float>, frames / 2> values;
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = std::polar(1.0f, -tau * static_cast<float>(i) / frames);
            return values;
        }();
        std::array<std::complex<float>, frames> fft;
        for (size_t i = 0, reverse = 0; i < frames; ++i)
        {
            fft[reverse] = signal[i] * window[i];
            auto bit = frames / 2;
            while (bit != 0 && (reverse & bit) != 0)
            {
                reverse ^= bit;
                bit >>= 1;
            }
            reverse ^= bit;
        }
        for (size_t width = 2; width <= frames; width *= 2)
        {
            const auto half = width / 2;
            for (size_t start = 0; start < frames; start += width)
                for (size_t i = 0; i < half; ++i)
                {
                    const auto odd = fft[start + half + i] * roots[i * (frames / width)];
                    const auto even = fft[start + i];
                    fft[start + i] = even + odd;
                    fft[start + half + i] = even - odd;
                }
        }
        return fft;
    }

    std::array<std::array<float, frames>, 2> pending {};
    size_t next = 0, filled = 0;
};
