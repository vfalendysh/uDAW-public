#include "AtlasEngine.h"

namespace studio::atlas
{
namespace
{
constexpr int period = 1024, tiers = 7;
using Cycle = std::array<float, period + 1>;

// Each family moves through four related spectra. The harmonic ceiling of
// each octave limits aliasing when a note is transposed or pitch-bent.
float harmonic(int family, int frame, int n)
{
    const float h = static_cast<float>(n);
    const float t = frame / 3.f;
    if (n == 1) return 1.f;
    switch (family)
    {
        case 0: return std::pow(t, .65f) * (n % 2 ? 1.f : t) / h;
        case 1: return (n % 2 ? 1.f : -.3f * t) * std::exp(-h / (3.f + t * 15)) / std::sqrt(h);
        case 2: return (n % (frame + 3) == 0 ? 1.8f : .1f) / h;
        default:
        {
            const float distance = (h - 3.f - t * 8.f) / 1.7f;
            return (.32f + 4.f * std::exp(-distance * distance)) / h;
        }
    }
}

struct Tables
{
    std::array<std::array<std::array<Cycle, tiers>, 4>, 4> data {};
    Tables()
    {
        Cycle sine;
        for (int i = 0; i < period; ++i)
            sine[i] = std::sin(juce::MathConstants<float>::twoPi * i / period);
        for (int family = 0; family < 4; ++family)
            for (int frame = 0; frame < 4; ++frame)
            {
                Cycle sum {};
                int n = 1;
                for (int tier = 0; tier < tiers; ++tier)
                {
                    for (; n <= (1 << tier); ++n)
                    {
                        const float scale = harmonic(family, frame, n);
                        for (int i = 0; i < period; ++i) sum[i] += scale * sine[(i * n) % period];
                    }
                    auto& table = data[family][frame][tier];
                    float peak = 0;
                    for (const auto sample : sum) peak = std::max(peak, std::abs(sample));
                    for (int i = 0; i < period; ++i) table[i] = sum[i] / peak;
                    table[period] = table[0];
                }
            }
    }
};
}

float wave(int table, float position, float phase, int tier)
{
    static const Tables tables;
    const float frame = std::clamp(position, 0.f, 1.f) * 3;
    const int a = std::min(2, static_cast<int>(frame));
    const float index = std::clamp(phase, 0.f, 1.f) * period;
    const int i = std::min(period - 1, static_cast<int>(index));
    const auto point = [&](const Cycle& shape) { return std::lerp(shape[i], shape[i + 1], index - i); };
    return std::lerp(point(tables.data[table][a][tier]), point(tables.data[table][a + 1][tier]), frame - a);
}

float Engine::Filter::process(float input, int kind)
{
    const float band = (z1 + g * (input - z2)) / (1.f + g * (g + k));
    const float low = z2 + g * band;
    z1 = 2 * band - z1;
    z2 = 2 * low - z2;
    if (kind == 0) return low;
    if (kind == 1) return band * k;
    return input - k * band - low;
}

void Engine::updateVoice(Voice& voice, float envelope, float lfo)
{
    const auto& ch = channels[voice.channel];
    const float note = static_cast<float>(voice.note);
    const float triangle = 1.f - 4.f * std::abs(static_cast<float>(lfoPhase) - .5f);
    const std::array sources {0.f, lfo, triangle, envelope, voice.velocity, (note - 60.f) / 60.f,
                              ch.wheel, ch.pressure};
    std::array<float, 10> modulation {};
    for (size_t i = 0; i < 4; ++i)
    {
        const auto row = slot(i);
        const auto target = static_cast<size_t>(sound[row + destination]);
        const auto input = static_cast<size_t>(sound[row + source]);
        modulation[target] += sources[input] * sound[row + depth] * .01f;
    }

    const float speed = voice.tick < 0 ? 1.f : smooth;
    const auto approach = [speed](float& current, float target) { current += (target - current) * speed; };
    const float pitch = note + ch.bend + 2.f * std::clamp(modulation[5], -1.f, 1.f);
    for (size_t i = 0; i < voice.waves.size(); ++i)
    {
        auto& oscillator = voice.waves[i];
        const auto base = osc(i);
        const float semitones = pitch + sound[base + tune] + sound[base + fine] * .01f;
        const float hz = 440.f * std::exp2((semitones - 69.f) / 12.f);
        approach(oscillator.step, std::min(.46f, hz / static_cast<float>(rate)));
        oscillator.tier = std::clamp(std::ilogb(.46f / oscillator.step), 0, tiers - 1);
        const float position = sound[base + scan] * .01f + modulation[0] + modulation[1 + i];
        approach(oscillator.position, std::clamp(position, 0.f, 1.f));
        const float volume = sound[base + level] * .01f;
        const auto path = static_cast<int>(sound[base + route]);
        approach(oscillator.send[0], path == 0 ? volume : path == 2 ? .5f * volume : 0.f);
        approach(oscillator.send[1], path == 1 ? volume : path == 2 ? .5f * volume : 0.f);
        approach(oscillator.send[2], path == 3 ? volume : 0.f);
    }

    for (size_t i = 0; i < voice.paths.size(); ++i)
    {
        const auto base = filter(i);
        auto& path = voice.paths[i];
        const float hz = sound[base + cutoff] * std::exp2(3.f * std::clamp(modulation[6 + i], -1.f, 1.f));
        const float normalized = std::clamp(hz / static_cast<float>(rate), .0001f, .43f);
        approach(path.g, std::tan(juce::MathConstants<float>::pi * normalized));
        approach(path.k, 1.8f - sound[base + resonance] * .015f);
        const float position = std::clamp(sound[base + pan] * .01f + modulation[9], -1.f, 1.f);
        approach(voice.balance[i], position);
    }
    approach(voice.amplitude, .18f * voice.velocity * std::clamp(1.f + modulation[8], 0.f, 2.f));
}

void Engine::sample(Voice& voice, float& left, float& right, float lfo)
{
    const float envelope = voice.envelope.getNextSample();
    if (voice.tick <= 0)
    {
        updateVoice(voice, envelope, lfo);
        voice.tick = 8;
    }
    --voice.tick;
    std::array<float, 3> buses {};
    for (size_t i = 0; i < voice.waves.size(); ++i)
    {
        auto& oscillator = voice.waves[i];
        const auto family = static_cast<int>(sound[osc(i) + bank]);
        const float signal = wave(family, oscillator.position, oscillator.phase, oscillator.tier);
        oscillator.phase += oscillator.step;
        if (oscillator.phase >= 1) oscillator.phase -= 1;
        for (size_t bus = 0; bus < buses.size(); ++bus) buses[bus] += signal * oscillator.send[bus];
    }

    const float volume = envelope * voice.amplitude;
    float l = buses[2] * .70710678f, r = l;
    for (size_t i = 0; i < voice.paths.size(); ++i)
    {
        const auto base = filter(i);
        const float path = voice.paths[i].process(buses[i], static_cast<int>(sound[base + mode]));
        const float value = path * sound[base + gain] * .01f;
        l += value * std::sqrt(.5f - .5f * voice.balance[i]);
        r += value * std::sqrt(.5f + .5f * voice.balance[i]);
    }
    left += l * volume;
    right += r * volume;
}
}
