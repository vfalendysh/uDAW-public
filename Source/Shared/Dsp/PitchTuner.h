#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <vector>

namespace studio
{
class PitchTuner
{
public:
    struct Snapshot { std::vector<float> samples; double rate = 0; };
    static constexpr int harmonicCount = 8;

    struct Harmonic
    {
        float cosine = 0, sine = 0;
        float amplitude() const { return std::hypot(cosine, sine); }
    };
    using Harmonics = std::array<Harmonic, harmonicCount>;

    using GuitarStrings = std::array<std::optional<float>, 6>;
    static constexpr std::array openGuitarNotes {40, 45, 50, 55, 59, 64};

    // The editor calls this on a snapshot. A Hann window separates neighbouring
    // strings, and the harmonic check avoids lighting the high E for a low-E pluck.
    static GuitarStrings guitarStrings(const Snapshot& input, double reference, int flat)
    {
        GuitarStrings result {};
        if (input.rate <= 0 || reference <= 0 || input.samples.size() < input.rate * 0.10) return result;
        const int stride = std::max(1, static_cast<int>(input.rate / 4000));
        const auto rate = input.rate / stride;
        std::vector<double> window(input.samples.size() / stride);
        for (size_t i = 0; i < window.size(); ++i)
        {
            double sum = 0;
            for (int j = 0; j < stride; ++j) sum += input.samples[i * stride + j];
            window[i] = sum / stride * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / (window.size() - 1)));
        }
        const auto amplitude = [&](double frequency) {
            const auto factor = 2 * std::cos(2 * std::numbers::pi * frequency / rate);
            double last = 0, previous = 0;
            for (const auto sample : window)
            {
                const double next = sample + factor * last - previous;
                previous = last;
                last = next;
            }
            return 4 * std::sqrt(std::max(0.0, last * last + previous * previous - factor * last * previous)) / window.size();
        };
        std::array<double, 6> levels {}, frequencies {};
        for (size_t s = 0; s < result.size(); ++s)
        {
            const double target = reference * std::exp2((openGuitarNotes[s] - flat - 69) / 12.0);
            int best = 0;
            for (int cents = -65; cents <= 65; cents += 5)
            {
                const auto level = amplitude(target * std::exp2(cents / 1200.0));
                if (level > levels[s]) { levels[s] = level; best = cents; }
            }
            frequencies[s] = target * std::exp2(best / 1200.0);
            if (std::abs(best) < 65) result[s] = static_cast<float>(best);
        }
        const auto peak = *std::max_element(levels.begin(), levels.end());
        for (size_t s = 0; s < result.size(); ++s)
        {
            double threshold = std::max(0.0007, peak * 0.045);
            for (size_t low = 0; low < s; ++low)
            {
                if (!result[low]) continue;
                const auto ratio = frequencies[s] / frequencies[low];
                const auto harmonic = std::round(ratio);
                if (harmonic >= 2 && std::abs(1200 * std::log2(ratio / harmonic)) < 30)
                    threshold = std::max(threshold, levels[low] * 1.35 / harmonic);
            }
            if (levels[s] < threshold) result[s].reset();
        }
        return result;
    }

    static Harmonics harmonics(const Snapshot& snapshot, double fundamental)
    {
        Harmonics result {};
        const auto length = snapshot.samples.size();
        if (snapshot.rate <= 0 || fundamental <= 0 || length < 2)
            return result;
        constexpr double tau = 2 * std::numbers::pi;
        std::vector<float> tapered(length);
        for (size_t i = 0; i < length; ++i)
            tapered[i] = snapshot.samples[i] * static_cast<float>(0.5 - 0.5 * std::cos(tau * i / (length - 1)));
        // Evaluate the windowed Fourier transform at the detected note's overtones.
        // Fixed FFT bins would miss energy between bins or combine nearby bass harmonics.
        const auto normalization = 4.0 / (length - 1);
        for (size_t h = 0; h < result.size(); ++h)
        {
            const auto frequency = fundamental * (h + 1);
            if (frequency >= snapshot.rate * 0.5)
                break;
            const auto angle = tau * frequency / snapshot.rate;
            const auto cosStep = std::cos(angle);
            const auto sinStep = std::sin(angle);
            double cosine = 1, sine = 0, real = 0, quadrature = 0;
            for (const auto sample : tapered)
            {
                real += sample * cosine;
                quadrature += sample * sine;
                const auto nextCosine = cosine * cosStep - sine * sinStep;
                sine = sine * cosStep + cosine * sinStep;
                cosine = nextCosine;
            }
            result[h] = {static_cast<float>(real * normalization), static_cast<float>(quadrature * normalization)};
        }
        return result;
    }

    void clear() { next = count = 0; }

    void append(const float* input, int frames)
    {
        for (int frame = 0; frame < frames; ++frame)
        {
            ring[next] = input[frame];
            next = (next + 1) % ring.size();
        }
        count = std::min(ring.size(), count + static_cast<size_t>(frames));
    }

    Snapshot snapshot(double rate) const
    {
        const auto length = std::min(count, static_cast<size_t>(rate * 0.14));
        const auto first = (next + ring.size() - length) % ring.size();
        Snapshot result {{}, rate};
        result.samples.resize(length);
        const auto beforeWrap = std::min(length, ring.size() - first);
        std::copy_n(ring.begin() + first, beforeWrap, result.samples.begin());
        std::copy_n(ring.begin(), length - beforeWrap, result.samples.begin() + beforeWrap);
        return result;
    }

    static std::optional<double> detect(const Snapshot& snapshot)
    {
        if (snapshot.rate <= 0)
            return {};
        const auto stride = std::max(1, static_cast<int>(snapshot.rate / 11000));
        const auto rate = snapshot.rate / stride;
        const auto length = static_cast<int>(snapshot.samples.size()) / stride;
        const auto minLag = std::max(2, static_cast<int>(rate / 1300));
        const auto maxLag = static_cast<int>(rate / 25);
        const auto window = length - maxLag;
        if (window < maxLag)
            return {};

        std::vector<float> samples(static_cast<size_t>(length));
        double square = 0, mean = 0;
        for (int i = 0; i < length; ++i)
        {
            float sum = 0;
            for (int sample = 0; sample < stride; ++sample)
                sum += snapshot.samples[static_cast<size_t>(i * stride + sample)];
            const auto value = sum / stride;
            samples[static_cast<size_t>(i)] = value;
            mean += value;
            square += value * value;
        }
        if (square / length - std::pow(mean / length, 2) < 1.0e-7)
            return {};

        // YIN cumulative mean normalized difference, searched for the first stable period.
        std::vector<double> difference(static_cast<size_t>(maxLag + 1), 1.0);
        double cumulative = 0;
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            double sum = 0;
            for (int sample = 0; sample < window; ++sample)
            {
                const auto delta = samples[static_cast<size_t>(sample)] - samples[static_cast<size_t>(sample + lag)];
                sum += delta * delta;
            }
            cumulative += sum;
            difference[static_cast<size_t>(lag)] = cumulative > 0 ? sum * lag / cumulative : 1.0;
            if (lag <= minLag)
                continue;
            const auto centre = difference[static_cast<size_t>(lag - 1)];
            const auto left = difference[static_cast<size_t>(lag - 2)];
            const auto right = difference[static_cast<size_t>(lag)];
            if (centre < 0.13 && centre <= left && centre < right)
            {
                const auto correction = 0.5 * (left - right) / (left - 2 * centre + right);
                return rate / (lag - 1 + correction);
            }
        }
        return {};
    }

private:
    std::vector<float> ring = std::vector<float>(32768);
    size_t next = 0, count = 0;
};
}
