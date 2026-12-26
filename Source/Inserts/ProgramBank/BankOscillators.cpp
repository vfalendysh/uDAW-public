#include "BankVoices.h"
#include <algorithm>
#include <cmath>

namespace studio::programBank
{
namespace
{
float advance(float phase, float step)
{
    phase += step;
    return phase - std::floor(phase);
}
}

float Voices::sine(float phase) const
{
    const auto x = (phase - std::floor(phase)) * 2048.f;
    const auto i = std::min(2047, static_cast<int>(x));
    return std::lerp(wave[static_cast<size_t>(i)], wave[static_cast<size_t>(i + 1)], x - i);
}

float Voices::noise(Voice& v)
{
    v.seed = v.seed * 1664525u + 1013904223u;
    const float white = static_cast<float>(v.seed >> 8) / 8388608.f - 1;
    v.noiseLow += .26f * (white - v.noiseLow);
    return white - v.noiseLow;
}

float Voices::tonal(Voice& v, float step, float vibrato, float brightness)
{
    const auto& patch = *v.patch;
    const auto& shape = spectrum(patch.colour);
    const auto program = v.patch - programs.data();
    const auto lfo = sine(v.motion);
    v.motion = advance(v.motion, tick * 5.3f);
    step *= 1.f + (.019f * vibrato + .17f * v.detune) * lfo;
    float movement = 1;
    switch (program)
    {
        case 11: movement = .84f + .16f * lfo; break; // vibraphone
        case 44: movement = .69f + .31f * sine(1.0f / 4 + v.motion * 2); break;
        case 95: brightness *= .14f + .86f * std::min(1.f, v.age * tick); break;
        case 102: movement = .25f + .75f * std::abs(lfo); break;
        case 118: step *= 1.f + v.transient; break; // descending electronic tom
        case 123: step *= 1.f + .32f * lfo; break;
        case 124: movement = lfo > -.15f ? 1.f : .08f; break;
        case 125: movement = .25f + .75f * std::abs(sine(v.motion * 2.f)); break;
        case 126: movement = .6f + .4f * std::abs(sine(v.motion * 7.f)); break;
        default: break;
    }

    float fundamental = 0, overtones = 0;
    for (size_t i = 0; i < v.weights.size(); ++i)
    {
        if (v.weights[i] == 0) continue;
        const auto drift = i == 0 ? 0.f : i % 2 ? v.detune : -.58f * v.detune;
        const auto delta = step * shape.ratios[i] * (1.f + drift);
        v.phases[i] = advance(v.phases[i], delta);
        if (delta >= .49f) continue;
        const float partial = v.weights[i] * sine(v.phases[i]);
        if (i == 0) fundamental = partial;
        else overtones += partial;
    }
    const auto bloom = patch.sustain + (1.f - patch.sustain) * (.25f + .75f * v.transient);
    const auto edge = v.colour * brightness * bloom;
    auto tone = fundamental + overtones * edge;
    const auto grain = noise(v);
    if (patch.colour == Colour::noise)
    {
        const auto hiss = std::lerp(v.noiseLow * 2.f, grain, std::min(1.f, edge));
        tone = std::lerp(.5f * tone, hiss, patch.air);
    }
    else
    {
        tone += grain * patch.air * bloom;
        if (patch.colour == Colour::drive) tone = 1.4f * tone / (1.f + std::abs(tone));
    }
    return tone * movement;
}

float Voices::strike(Voice& v)
{
    const auto& drum = *v.drum;
    const auto seconds = v.age * tick;
    v.phase = advance(v.phase, v.step * (1.f + drum.sweep * v.transient));
    const auto grain = noise(v);
    const auto fundamental = sine(v.phase);
    const auto second = sine(v.phases[1]);
    const auto third = sine(v.phases[2]);
    v.phases[1] = advance(v.phases[1], 1.483f * v.step);
    v.phases[2] = advance(v.phases[2], 2.637f * v.step);
    float body = fundamental;
    float hiss = grain;
    switch (drum.hit)
    {
        case Hit::kick: hiss *= v.transient; break;
        case Hit::snare: body += .56f * second; break;
        case Hit::clap:
            hiss *= seconds < .042f && std::fmod(seconds, .013f) > .005f ? .13f : 1.f;
            break;
        case Hit::skin: body += .38f * second + .16f * third; break;
        case Hit::wood: body += .26f * third; break;
        case Hit::hat: case Hit::metal: case Hit::cymbal:
            body = .33f * third + .44f * sine(v.phase * 6 + second) + .38f * sine(v.phase * 9 + third);
            break;
        case Hit::bell: body = .73f * fundamental + .49f * second + .31f * third; break;
        case Hit::whistle: body = sine(v.phase + .08f * sine(17 * seconds)); break;
        case Hit::brush: hiss *= .53f + .47f * sine(11 * seconds); break;
        case Hit::rub:
            body = sine(v.phase + .28f * sine(36 * seconds));
            hiss *= .5f + .5f * sine(55 * seconds);
            break;
    }
    return std::lerp(body, hiss, drum.noise);
}
}
