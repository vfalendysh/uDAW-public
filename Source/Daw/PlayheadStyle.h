#pragma once

#include <array>

namespace studio
{
enum class PlayheadStyle { standard, bold, glow, lightTrail, shadowTrail, comet };
inline constexpr std::array playheadStyleNames {"Standard", "Bold line", "Soft glow", "Light trail", "Shadow trail", "Comet"};

enum class PlayheadColour { theme, red, orange, yellow, green, cyan, blue, violet, pink, monochrome };
inline constexpr std::array playheadColourNames {"Theme", "Red", "Orange", "Yellow", "Green", "Cyan",
                                                "Blue", "Violet", "Pink", "Monochrome"};

struct PlayheadAppearance
{
    PlayheadStyle style = PlayheadStyle::standard;
    PlayheadColour colour = PlayheadColour::theme;
    float intensity = 1.0f;
    bool operator==(const PlayheadAppearance&) const = default;
};

class PlayheadFade
{
public:
    static constexpr double durationMs = 500.0;
    float update(bool playing, double nowMs);
    static float curve(double elapsedMs);

private:
    bool running = false;
    double changedAt = 0.0;
    float initial = 0.0f;
};

constexpr PlayheadStyle visiblePlayheadStyle(PlayheadStyle style, bool moving)
{
    if (moving || style == PlayheadStyle::bold || style == PlayheadStyle::glow) return style;
    return PlayheadStyle::standard;
}
}
