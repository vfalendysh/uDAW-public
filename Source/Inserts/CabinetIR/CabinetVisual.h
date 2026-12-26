#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
struct CabinetShape
{
    int speakers;
    float widthCm, heightCm, depthCm, diameterCm;
    juce::uint32 finish;
    float width() const { return widthCm / 60; }
    float height() const { return heightCm / 60; }
    float depth() const { return depthCm / 30; }
    float radius() const { return diameterCm * 0.89f / 60; }
    juce::Point<float> cone(int index, bool combo) const
    {
        const auto columns = speakers == 1 ? 1 : 2;
        const auto rows = speakers / columns;
        const auto controls = combo ? 6.0f / 30 : 0.0f;
        return {(2 * (index % columns) + 1 - columns) * width() / columns,
                (2 * (index / columns) + 1 - rows) * (height() - controls * 0.5f) / rows + controls * 0.5f};
    }
};

// Enclosure dimensions and nominal speaker sizes in centimetres.
inline constexpr std::array cabinetShapes {
    CabinetShape{1, 50.5f, 40.6f, 24.1f, 25.4f, 0xff85807b},
    CabinetShape{1, 61.9f, 44.5f, 24.1f, 30.48f, 0xff74808b},
    CabinetShape{2, 67.3f, 50.5f, 26.4f, 30.48f, 0xff78808e},
    CabinetShape{4, 59.7f, 57.2f, 26.7f, 25.4f, 0xff917352},
    CabinetShape{2, 70, 50, 26, 30.48f, 0xff644342},
    CabinetShape{4, 77, 75.5f, 36.5f, 30.48f, 0xff5c665c},
    CabinetShape{4, 77.5f, 82.5f, 36, 30.48f, 0xff373e47},
    CabinetShape{2, 69, 48, 29, 30.48f, 0xff9cabb0},
    CabinetShape{1, 51, 45, 27, 30.48f, 0xffa39069},
    CabinetShape{1, 48, 43, 24, 30.48f, 0xff746d6d},
    CabinetShape{1, 43, 37, 24, 20.32f, 0xff888366},
    CabinetShape{1, 29, 27, 16, 15.24f, 0xffa18261},
    CabinetShape{1, 38, 22, 18, 12.7f, 0xff96705e},
    CabinetShape{1, 36, 31, 19, 20.32f, 0xff9d9487},
    CabinetShape{2, 62, 39, 31, 25.4f, 0xff536773},
    CabinetShape{1, 56, 60, 42, 38.1f, 0xff4a4f59},
    CabinetShape{4, 63, 71, 40, 25.4f, 0xff474c53},
    CabinetShape{1, 36, 42, 34, 25.4f, 0xff483928},
    CabinetShape{2, 64, 44, 37, 25.4f, 0xff476267},
    CabinetShape{1, 37.5f, 38.f, 20.5f, 20.32f, 0xff3b3532},
    CabinetShape{1, 34.9f, 30.5f, 24.7f, 16.51f, 0xff7e5941},
    CabinetShape{2, 46.1f, 33.8f, 23.9f, 16.51f, 0xff53565c},
    CabinetShape{1, 47.3f, 54.6f, 34.3f, 30.48f, 0xff373a3c},
    CabinetShape{1, 53.34f, 73.66f, 35.56f, 38.1f, 0xff797a78},
    CabinetShape{4, 63.8f, 63.2f, 26.7f, 25.4f, 0xff95928c},
    CabinetShape{1, 60.2f, 45.6f, 26.5f, 30.48f, 0xff695244},
    CabinetShape{2, 74.f, 61.f, 26.5f, 30.48f, 0xff574a3d},
    CabinetShape{1, 64.8f, 50.8f, 26.7f, 38.1f, 0xff90908d},
    CabinetShape{1, 47.6f, 46.4f, 29.5f, 30.48f, 0xff37393b}
};

inline CabinetShape cabinetShapeFor(int index)
{
    return juce::isPositiveAndBelow(index, static_cast<int>(cabinetShapes.size())) ? cabinetShapes[static_cast<size_t>(index)]
        : CabinetShape{1, 52, 45, 28, 30.48f, 0xff52637b};
}

inline void drawCabinetCone(juce::Graphics& g, juce::Point<float> centre, float radius)
{
    using Point = juce::Point<float>;
    const auto frame = juce::Rectangle<float>(radius * 2, radius * 2).withCentre(centre);
    const auto layer = [&](juce::Rectangle<float> bounds, juce::uint32 light, juce::uint32 dark) {
        g.setGradientFill(juce::ColourGradient(juce::Colour(light), bounds.getTopLeft(),
            juce::Colour(dark), bounds.getBottomRight(), false));
        g.fillEllipse(bounds);
    };
    layer(frame, 0xff1b1c20, 0xff62605c);
    layer(frame.reduced(radius * 0.08f), 0xff111316, 0xff34383e);
    layer(frame.reduced(radius * 0.15f), 0xff4f5051, 0xff151619);
    const auto paper = frame.reduced(radius * 0.23f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff141418), paper.getCentre() - Point(radius * 0.05f, radius * 0.10f),
        juce::Colour(0xff545351), paper.getBottomRight() - Point(radius * 0.20f, radius * 0.07f), true));
    g.fillEllipse(paper);
    g.setColour(juce::Colour(0x306e6d69));
    for (int ring = 1; ring <= 4; ++ring)
        g.drawEllipse(paper.reduced(radius * ring * 0.082f), radius * 0.014f);
    const auto cap = frame.reduced(radius * 0.65f);
    layer(cap.expanded(radius * 0.028f), 0xff131316, 0xff53514b);
    layer(cap, 0xff686660, 0xff202025);
    g.setColour(juce::Colour(0xff777672));
    for (int screw = 0; screw < 4; ++screw)
    {
        const auto angle = juce::MathConstants<float>::pi * (0.25f + 0.5f * screw);
        const auto point = centre + Point(std::cos(angle), std::sin(angle)) * (radius * 0.935f);
        g.fillEllipse(juce::Rectangle<float>(0.026f, 0.026f).withCentre(point));
    }
}
}
