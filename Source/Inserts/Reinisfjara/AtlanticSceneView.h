#pragma once

#include "AtlanticScene.h"
#include <juce_graphics/juce_graphics.h>

namespace studio::iceland
{
inline void paintAtlantic(juce::Graphics& g, juce::Rectangle<float> area, float phase, float steam,
                          const AtlanticScene::Mix& activity)
{
    using Point = juce::Point<float>;
    const auto point = [area](float x, float y) {
        return area.getPosition() + Point{x * area.getWidth(), y * area.getHeight()};
    };
    const auto polygon = [&](juce::Colour colour, std::initializer_list<Point> vertices) {
        juce::Path path;
        auto vertex = vertices.begin();
        path.startNewSubPath(point(vertex->x, vertex->y));
        for (++vertex; vertex != vertices.end(); ++vertex)
            path.lineTo(point(vertex->x, vertex->y));
        path.closeSubPath();
        g.setColour(colour);
        g.fillPath(path);
    };

    const juce::Colour foam(0xffc2e9ee), frost(0xff74bccb), purple(0xff746d91);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff1c293c), juce::Colour(0xff78808c), area));
    g.fillRect(area);
    g.setColour(juce::Colour(0xffc7d5e0).withAlpha(.55f));
    const auto moon = point(.73f, .22f);
    const auto moonSize = area.getHeight() * .22f;
    g.fillEllipse(juce::Rectangle<float>{moonSize, moonSize}.withCentre(moon));

    polygon(juce::Colour(0xff4f6277), {{0,.53f},{.13f,.39f},{.28f,.12f},{.46f,.50f},{.60f,.36f},{.70f,.28f},
                                       {.93f,.56f},{1,.54f},{1,1},{0,1}});
    polygon(juce::Colour(0xffa5bfca), {{.13f,.39f},{.28f,.12f},{.46f,.50f},{.34f,.39f},{.31f,.43f},{.28f,.31f},
                                       {.25f,.37f},{.20f,.34f}});
    polygon(juce::Colour(0xff668da4), {{.23f,.42f},{.28f,.31f},{.31f,.43f},{.38f,.46f},{.39f,.59f},{.27f,.61f},
                                       {.19f,.57f}});
    polygon(juce::Colour(0xff344758), {{0,.45f},{.16f,.4f},{.22f,.52f},{.35f,.57f},{.39f,.65f},{.66f,.62f},
                                       {.86f,.68f},{1,.55f},{1,1},{0,1}});

    const auto streamTop = point(.279f, .47f), streamFoot = point(.275f, .75f);
    for (int i = 0; i < 9; ++i)
    {
        const auto offset = static_cast<float>(i - 4) * 1.42f;
        const auto flicker = .5f + .5f * soundscapeDsp::Oscillator::sine(phase * 3.f + i * .19f);
        g.setColour(foam.withAlpha(.24f + (.27f + .16f * flicker) * activity[1]));
        const auto start = streamTop.translated(offset, offset * -.24f);
        const auto end = streamFoot.translated(offset * 1.76f, flicker * 2.f);
        g.drawLine({start, end}, 1.1f);
    }

    polygon(juce::Colour(0xff132b3a), {{0,.78f},{.18f,.72f},{.35f,.78f},{.61f,.71f},{.82f,.73f},{1,.68f},
                                       {1,1},{0,1}});
    polygon(juce::Colour(0xff101a23), {{0,.96f},{.30f,.85f},{.51f,.87f},{.68f,.91f},{.81f,.87f},{1,.79f},
                                       {1,1},{0,1}});
    constexpr std::array stacks {.23f, .36f, .18f, .48f, .31f, .22f, .15f};
    for (size_t i = 0; i < stacks.size(); ++i)
    {
        const auto x = .65f + .047f * static_cast<float>(i);
        const auto h = stacks[i];
        const auto base = .811f + .008f * static_cast<float>(i % 3);
        polygon(juce::Colour(i % 2 == 0 ? 0xff1b252f : 0xff202e3c),
            {{x,base},{x + .006f,base - h * .70f},{x + .019f,base - h},{x + .035f,base - h * .69f},
             {x + .042f,base}});
        const auto ridge = point(x + .028f, base - h * .73f);
        g.setColour(juce::Colour(0xff4a5363).withAlpha(.66f));
        g.drawLine({ridge, point(x + .033f, base - .011f)}, .8f);
    }

    for (int i = 0; i < 5; ++i)
    {
        juce::Path breaker;
        const auto depth = static_cast<float>(i);
        for (int j = 0; j <= 60; ++j)
        {
            const auto x = static_cast<float>(j) / 60.f;
            const auto amplitude = (.015f + depth * .002f) * (.55f + .69f * activity[0]);
            const auto y = .79f + .035f * depth + amplitude *
                soundscapeDsp::Oscillator::sine(x * 1.7f - phase - depth * .14f) - .067f * x;
            if (j == 0) breaker.startNewSubPath(point(x, y));
            else breaker.lineTo(point(x, y));
        }
        g.setColour(foam.withAlpha(.18f + .40f * activity[0]));
        g.strokePath(breaker, juce::PathStrokeType(1.f + .14f * depth));
    }

    for (int i = 0; i < 4; ++i)
    {
        const auto x = .042f + .083f * static_cast<float>(i);
        const auto y = .84f + .025f * static_cast<float>(i % 2);
        polygon(frost.withAlpha(.53f + .43f * activity[3]),
            {{x,y},{x + .026f,y - .072f},{x + .048f,y - .054f},{x + .060f,y - .001f},{x + .022f,y + .014f}});
        polygon(foam.withAlpha(.53f + .35f * activity[3]), {{x,y},{x + .026f,y - .072f},{x + .036f,y - .006f}});
    }
    if (activity[2] > .001f)
    {
        g.setColour(foam.withAlpha(.16f + .32f * activity[2]));
        for (int i = 0; i < 4; ++i)
        {
            juce::Path streak;
            const auto x = std::fmod(phase + i * .29f, 1.f) - .12f;
            const auto y = .19f + .071f * static_cast<float>(i);
            streak.startNewSubPath(point(x, y));
            streak.quadraticTo(point(x + .075f, y - .016f), point(x + .23f, y + .022f));
            g.strokePath(streak, juce::PathStrokeType(.75f));
        }
    }
    if (activity[4] > .001f)
    {
        for (int i = 0; i < 6; ++i)
        {
            const auto rise = std::fmod(2.f * phase + i * .17f, 1.f);
            const auto center = point(.56f + .046f * rise, .67f - rise * (.09f + .38f * steam));
            const auto width = 5.f + rise * (9.f + 17.f * steam);
            g.setColour(purple.interpolatedWith(foam, .69f)
                            .withAlpha(activity[4] * (1.f - rise) * (.14f + .58f * steam)));
            g.fillEllipse(juce::Rectangle<float>{width, width * .69f}.withCentre(center));
        }
    }
}
}
