#pragma once

#include <array>
#include <cmath>
#include <numbers>

struct GraphicEq
{
    static constexpr std::array frequencies {25, 45, 80, 140, 250, 450, 800, 1400, 2500, 4500, 8000, 14000};
    static constexpr float maxGain = 12;
    std::array<float, frequencies.size()> gains {};
    bool enabled = false;
    bool operator==(const GraphicEq&) const = default;
};

struct EqCoefficients
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static EqCoefficients peak(double rate, int frequency, float gain)
    {
        const auto angle = 2 * std::numbers::pi * frequency / rate;
        const auto amplitude = std::pow(10.0, gain / 40.0);
        const auto alpha = std::sin(angle) / 3.4;
        const auto centre = -2 * std::cos(angle);
        const auto divisor = 1 + alpha / amplitude;
        return {(1 + alpha * amplitude) / divisor, centre / divisor, (1 - alpha * amplitude) / divisor,
                centre / divisor, (1 - alpha / amplitude) / divisor};
    }
};

class GraphicEqFilter
{
public:
    void reset() { bands = {}; }

    void process(const GraphicEq& settings, double rate, float* left, float* right, int count)
    {
        for (size_t band = 0; band < bands.size(); ++band)
        {
            auto& state = bands[band];
            const auto gain = settings.gains[band];
            if (gain != state.gain)
            {
                state.coefficients = EqCoefficients::peak(rate, GraphicEq::frequencies[band], gain);
                if (gain == 0)
                    state.history = {};
                state.gain = gain;
            }
            if (gain == 0)
                continue;
            state.process(left, count, state.history[0]);
            state.process(right, count, state.history[1]);
        }
    }

private:
    struct Band
    {
        void process(float* samples, int count, std::array<double, 2>& memory) const
        {
            const auto& [b0, b1, b2, a1, a2] = coefficients;
            auto [z1, z2] = memory;
            for (int i = 0; i < count; ++i)
            {
                const auto in = samples[i];
                const auto out = b0 * in + z1;
                z1 = b1 * in - a1 * out + z2;
                z2 = b2 * in - a2 * out;
                samples[i] = static_cast<float>(out);
            }
            memory = {z1, z2};
        }

        EqCoefficients coefficients;
        std::array<std::array<double, 2>, 2> history {};
        float gain = 0;
    };
    std::array<Band, GraphicEq::frequencies.size()> bands;
};
