#include "SpectralEngine.h"

namespace studio
{
void SpectralEngine::prepare(double sampleRate)
{
    const auto binHz = static_cast<float>(sampleRate / size);
    meter.binHz.store(binHz, std::memory_order_relaxed);
    hopMs = static_cast<float>(1000.0 * hop / sampleRate);
    for (int i = 0; i < size; ++i)
        window[i] = .5f - .5f * std::cos(juce::MathConstants<float>::twoPi * i / size);
    for (int i = 0; i < bins; ++i)
        octave[i] = std::log2(std::max(1.f, i * binHz));
    reset();
}

void SpectralEngine::reset()
{
    cursor = 0;
    input = {};
    sidechain = {};
    residual = {};
    loss.fill(0);
    for (auto& level : meter.keyDb) level.store(-120, std::memory_order_relaxed);
    for (auto& level : meter.reductionDb) level.store(0, std::memory_order_relaxed);
}

void SpectralEngine::process(juce::AudioBuffer<float>& buffer, int channels, int keyChannels,
                             const Controls& controls, bool bypass)
{
    const juce::ScopedNoDenormals noDenormals;
    auto* const* audio = buffer.getArrayOfWritePointers();
    meter.connected.store(keyChannels > 0, std::memory_order_relaxed);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        for (int ch = 0; ch < keyChannels; ++ch)
        {
            const auto key = audio[channels + ch][i];
            sidechain[ch][cursor] = std::isfinite(key) ? key : 0.f;
        }
        for (int ch = 0; ch < channels; ++ch)
        {
            const auto dry = input[ch][cursor];
            const auto sample = audio[ch][i];
            input[ch][cursor] = std::isfinite(sample) ? sample : 0.f;
            audio[ch][i] = bypass ? dry : dry + residual[ch][cursor];
            residual[ch][cursor] = 0;
        }
        cursor = (cursor + 1) % size;
        if (cursor % hop == 0) processFrame(channels, keyChannels, controls);
    }
}

void SpectralEngine::analyse(const Frame& samples)
{
    for (int i = 0; i < size; ++i)
        transform[i] = window[i] * samples[(cursor + i) % size];
    fft.performRealOnlyForwardTransform(transform.data(), true);
}

void SpectralEngine::processFrame(int channels, int keyChannels, const Controls& controls)
{
    // Link by the stronger side at each frequency so out-of-phase keys still work.
    envelope.fill(0.f);
    for (int ch = 0; ch < keyChannels; ++ch)
    {
        analyse(sidechain[ch]);
        for (int i = 0; i < bins; ++i)
        {
            const auto re = transform[2 * i], im = transform[2 * i + 1];
            envelope[i] = std::max(envelope[i], re * re + im * im);
        }
    }
    for (int i = 0; i < bins; ++i)
    {
        const auto scale = (i == 0 || i == bins - 1 ? 2.f : 4.f) / size;
        envelope[i] = juce::Decibels::gainToDecibels(std::sqrt(envelope[i]) * scale, -120.f);
        meter.keyDb[i].store(envelope[i], std::memory_order_relaxed);
    }

    // Extend peaks in both directions on a log-frequency scale, in two bounded passes.
    if (controls.spread > 0)
    {
        const auto slope = 4800.f / controls.spread;
        for (int i = 1; i < bins; ++i)
            envelope[i] = std::max(envelope[i], envelope[i - 1] - slope * (octave[i] - octave[i - 1]));
        for (int i = bins - 2; i >= 0; --i)
            envelope[i] = std::max(envelope[i], envelope[i + 1] - slope * (octave[i + 1] - octave[i]));
    }

    const auto low = std::log2(std::min(controls.low, controls.high));
    const auto high = std::log2(std::max(controls.low, controls.high));
    const auto attack = 1.f - std::exp(-hopMs / controls.attack);
    const auto release = 1.f - std::exp(-hopMs / controls.release);
    bool active = false;
    for (int i = 0; i < bins; ++i)
    {
        const auto edge = std::min(octave[i] - low, high - octave[i]);
        const auto weight = std::clamp(1.f + 6.f * edge, 0.f, 1.f);
        const auto target = weight * std::clamp(envelope[i] - controls.threshold, 0.f, controls.depth);
        loss[i] += (target - loss[i]) * (target > loss[i] ? attack : release);
        if (loss[i] < .0001f) loss[i] = 0;
        const auto change = (juce::Decibels::decibelsToGain(-loss[i]) - 1.f) * (controls.mix * .01f);
        envelope[i] = change;
        active |= change != 0;
        meter.reductionDb[i].store(-juce::Decibels::gainToDecibels(1.f + change), std::memory_order_relaxed);
    }

    // Render only the difference. A silent key leaves the delayed dry signal bit-exact.
    if (!active) return;
    for (int ch = 0; ch < channels; ++ch)
    {
        analyse(input[ch]);
        for (int i = 0; i < bins; ++i)
        {
            transform[2 * i] *= envelope[i];
            transform[2 * i + 1] *= envelope[i];
        }
        fft.performRealOnlyInverseTransform(transform.data());
        // Four overlapping squared periodic Hann windows sum to 1.5.
        for (int i = 0; i < size; ++i)
            residual[ch][(cursor + i) % size] += transform[i] * window[i] * (2.f / 3.f);
    }
}
}
