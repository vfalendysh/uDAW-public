#include "Crossover.h"

namespace studio::bandTools
{
void Crossover::prepare(double sampleRate)
{
    binHz = static_cast<float>(sampleRate / latency);
    smoothing = static_cast<float>(-std::expm1(-hop / (.018 * sampleRate)));
    for (int i = 0; i < latency; ++i)
        window[i] = .5f - .5f * std::cos(juce::MathConstants<float>::twoPi * i / latency);
    reset();
}

void Crossover::reset()
{
    cursor = 0;
    input = {};
    output = {};
    delayed = {};
    starting = true;
}

void Crossover::configure(int count, Cutoffs frequencies)
{
    bands = std::clamp(count, 2, capacity);
    float previous = 20;
    for (int i = 0; i < bands - 1; ++i)
    {
        const auto hz = std::isfinite(frequencies[i]) ? frequencies[i] : previous;
        target[i] = std::clamp(hz, previous, std::max(previous, binHz * latency * .48f));
        previous = target[i];
    }
}

Crossover::Frame Crossover::process(float left, float right)
{
    delayed = {input[0][cursor], input[1][cursor]};
    input[0][cursor] = std::isfinite(left) ? left : 0.f;
    input[1][cursor] = std::isfinite(right) ? right : 0.f;
    Frame result {};
    Stereo sum {};
    for (int band = 0; band < capacity - 1; ++band)
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& sample = output[band][ch][cursor];
            if (band < bands - 1)
            {
                result[band][ch] = sample;
                sum[ch] += sample;
            }
            sample = 0;
        }

    // Taking the complement in time preserves reconstruction even during automation.
    for (int ch = 0; ch < 2; ++ch)
        result[bands - 1][ch] = delayed[ch] - sum[ch];
    cursor = (cursor + 1) % latency;
    if (cursor % hop == 0) renderFrame();
    return result;
}

void Crossover::renderFrame()
{
    // Smooth edges before windowing. Adjacent bands share the same transition.
    for (int band = 0; band < bands - 1; ++band)
    {
        auto& hz = cutoff[band];
        hz = starting || hz == 0 ? target[band] : std::lerp(hz, target[band], smoothing);
        if (band > 0) hz = std::max(hz, cutoff[band - 1]);
    }
    starting = false;
    for (int bin = 0; bin < bins; ++bin)
    {
        float lower = 0;
        for (int band = 0; band < bands - 1; ++band)
        {
            const auto hz = cutoff[band];
            const auto t = std::clamp(.5f + (hz - bin * binHz) / std::max(.45f * hz, 2 * binHz), 0.f, 1.f);
            const auto lowPass = t * t * (3.f - 2.f * t);
            masks[band][bin] = lowPass - lower;
            lower = lowPass;
        }
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int i = 0; i < latency; ++i)
            transform[i] = window[i] * input[ch][(cursor + i) % latency];
        fft.performRealOnlyForwardTransform(transform.data(), true);
        for (int band = 0; band < bands - 1; ++band)
        {
            for (int i = 0; i < bins; ++i)
            {
                scratch[2 * i] = transform[2 * i] * masks[band][i];
                scratch[2 * i + 1] = transform[2 * i + 1] * masks[band][i];
            }
            fft.performRealOnlyInverseTransform(scratch.data());
            // Four overlapping squared periodic Hann windows sum to 1.5.
            for (int i = 0; i < latency; ++i)
                output[band][ch][(cursor + i) % latency] += scratch[i] * window[i] * (2.f / 3.f);
        }
    }
}
}
