#pragma once

#include <array>

namespace studio
{
enum class MeterPalette { standard, ocean, rainbow, neonBlue, sunset, aurora };
enum class MeterEffect { standard, line, glow, lightTrail, shadowTrail, comet };

struct MeterAppearance
{
    MeterPalette palette = MeterPalette::standard;
    MeterEffect effect = MeterEffect::standard;
    bool operator==(const MeterAppearance&) const = default;

    static constexpr std::array palettes {"Standard", "Ocean", "Rainbow", "Neon Blue", "Sunset", "Aurora"};
    static constexpr std::array effects {"Standard", "Peak line", "Soft glow", "Light trail", "Shadow trail", "Comet"};
};

// UI thread only. Like the interface palette, this is independent of the mix.
inline MeterAppearance meterAppearance;

struct MeterTrail
{
    std::array<float, 2> positions {};
    double lastMs = -1;
    bool advance(std::array<float, 2> levels, MeterEffect effect, double nowMs);
};
}
