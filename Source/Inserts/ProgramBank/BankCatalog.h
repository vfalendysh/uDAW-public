#pragma once

#include <array>

namespace studio::programBank
{
// Oscillator spectra shared across related instruments. Ratios are multiples
// of the note frequency. Fine offsets live in the individual programs.
enum class Colour
{
    felt, bright, reedKeys, tine, struck, bell, wood, pipes, drawbars, freeReed,
    nylon, wire, pickup, drive, roundBass, stringBass, bowed, section, choir,
    brass, reed, bore, flute, square, saw, pad, glass, wireBell, noise
};

struct Program
{
    const char* name;
    Colour colour;
    float attackMs, decayMs, sustain, releaseMs;
    float brilliance, driftCents, air;
};

struct Spectrum
{
    std::array<float, 6> ratios, weights;
};

const Spectrum& spectrum(Colour);
extern const std::array<Program, 128> programs;

enum class Hit
{
    kick, snare, clap, skin, wood, metal, hat, cymbal, bell, brush, whistle, rub
};

struct Drum
{
    Hit hit;
    float hz, durationMs, sweep, noise;
    int choke = 0;
};

extern const std::array<Drum, 47> drums;
}
