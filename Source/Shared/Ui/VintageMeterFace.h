#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
inline constexpr auto vintageMeterHeightToWidth = 0.79f;
inline const juce::Colour vintageMeterInk {0xff452b16}, vintageMeterNeedle {0xffa8251c};

struct VintageMeterFace
{
    juce::Rectangle<float> paper, lip;
    float lipHeight;
};

struct VintageMeterSweep
{
    explicit VintageMeterSweep(const VintageMeterFace& meter)
        : pivot(meter.paper.getCentreX(), meter.paper.getBottom() + meter.lipHeight * 0.6f),
          horizontal(meter.paper.getWidth() * 0.47f),
          vertical(pivot.y - (meter.paper.getY() + meter.paper.getHeight() * 0.34f)) {}

    juce::Point<float> point(float reading, float reach = 1.0f) const
    {
        const auto angle = std::clamp(reading, -1.0f, 1.0f) * 0.88f;
        return pivot + juce::Point<float>(std::sin(angle) * horizontal, -std::cos(angle) * vertical) * reach;
    }

    juce::Rectangle<float> labelBounds(juce::Point<float> tip, float width, float height) const
    {
        const juce::Point<float> normal((tip.x - pivot.x) / (horizontal * horizontal),
                                        (tip.y - pivot.y) / (vertical * vertical));
        const auto outward = normal / normal.getDistanceFromOrigin();
        const auto clearance = 3.0f + 0.5f * (std::abs(outward.x) * width + std::abs(outward.y) * height);
        return juce::Rectangle<float>(width, height).withCentre(tip + outward * clearance);
    }

    juce::Point<float> pivot;

private:
    float horizontal, vertical;
};

inline VintageMeterFace paintVintageMeterHousing(juce::Graphics& g, juce::Rectangle<float> bezel)
{
    const auto lipHeight = bezel.getHeight() * 0.25f;
    const auto face = bezel.withTrimmedBottom(lipHeight).reduced(10.0f, 0)
                           .withTrimmedTop(10.0f).withTrimmedBottom(6.0f);
    const auto well = face.expanded(2.5f);
    const auto lip = bezel.withTop(well.getBottom());

    g.setColour(juce::Colours::black.withAlpha(0.48f));
    g.fillRoundedRectangle(bezel.translated(0, 2.0f).expanded(1.0f, 0.0f), 3.0f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff4b5057), juce::Colour(0xff08090b), bezel));
    g.fillRoundedRectangle(bezel, 2.5f);

    juce::Path bevel;
    bevel.startNewSubPath(bezel.getTopLeft().translated(2, 2));
    bevel.lineTo(well.getTopLeft());
    bevel.lineTo(well.getBottomLeft());
    bevel.lineTo(lip.getBottomLeft().translated(2, -2));
    bevel.closeSubPath();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff24272c), bezel.getX(), 0,
        juce::Colour(0xff08090b), well.getX(), 0, false));
    g.fillPath(bevel);
    bevel.applyTransform(juce::AffineTransform(-1, 0, 2 * bezel.getCentreX(), 0, 1, 0));
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff353941), bezel.getRight(), 0,
        juce::Colour(0xff0c0e10), well.getRight(), 0, false));
    g.fillPath(bevel);

    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff202329), juce::Colour(0xff0e1014), lip));
    g.fillRect(lip.reduced(2.0f, 1.0f));
    g.setColour(juce::Colour(0xff41454b));
    g.drawLine(lip.getX() + 3, lip.getY() + 2, lip.getRight() - 3, lip.getY() + 2, 1.0f);
    g.setColour(juce::Colour(0xff050608));
    g.drawRoundedRectangle(bezel, 2.5f, 1.0f);
    g.fillRect(well);
    g.setColour(juce::Colour(0xffa8713b));
    g.drawRect(face.expanded(0.5f), 1.0f);

    auto paper = juce::ColourGradient(juce::Colour(0xffffedbf), face.getCentreX(), face.getCentreY(),
        juce::Colour(0xffb87432), face.getRight(), face.getY(), true);
    paper.addColour(0.58, juce::Colour(0xffecc58a));
    g.setGradientFill(paper);
    g.fillRect(face);
    return {face, lip, lipHeight};
}

inline void paintVintageMeterGlass(juce::Graphics& g, juce::Rectangle<float> face)
{
    const auto shine = face.withHeight(face.getHeight() * 0.31f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(0.29f),
        juce::Colours::transparentWhite, shine));
    g.fillRect(shine);
    const auto lowerEdge = face.withTop(face.getBottom() - 7.0f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::transparentBlack,
        vintageMeterInk.withAlpha(0.28f), lowerEdge));
    g.fillRect(lowerEdge);
}
}
