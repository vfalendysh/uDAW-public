#pragma once

#include "TokyoRail.h"

namespace studio::citySoundscapes
{
using Area = juce::Rectangle<float>;

inline void paintTokyo(juce::Graphics& g, Area bounds, const std::array<TokyoRail::Display, 3>& trains,
                       bool station, const std::array<float, 3>& activity)
{
    const juce::Colour sky(0xff18243d), horizon(0xff694052), wire(0xff65dbd4), signal(0xffff9961);
    g.setGradientFill(juce::ColourGradient::vertical(sky, horizon, bounds));
    g.fillRect(bounds);
    const auto h = bounds.getHeight(), w = bounds.getWidth(), x = bounds.getX(), y = bounds.getY();
    const auto street = y + h * .73f;
    g.setColour(juce::Colour(0xfff48077).withAlpha(.56f));
    g.fillEllipse(Area{h * .31f, h * .31f}.withCentre({x + w * .75f, y + h * .25f}));

    constexpr std::array heights {.34f, .53f, .62f, .32f, .45f, .73f, .54f, .39f, .67f, .48f, .33f, .59f};
    for (size_t i = 0; i < heights.size(); ++i)
    {
        const auto buildingWidth = w / static_cast<float>(heights.size());
        const auto left = x + buildingWidth * static_cast<float>(i) + 3.f;
        const auto top = street - heights[i] * h * .79f;
        g.setColour(i % 2 == 0 ? juce::Colour(0xff172337) : juce::Colour(0xff111c2d));
        g.fillRect(left, top, buildingWidth - 5.f, street - top);
        g.setColour((i % 3 == 0 ? wire : signal).withAlpha(.32f + .35f * activity[1]));
        for (auto floor = top + 6.f; floor < street - 6.f; floor += 7.f)
            for (int lamp = 0; lamp < 3; ++lamp)
                if ((juce::roundToInt(floor) + lamp * 3 + static_cast<int>(i)) % 7 < 5)
                    g.fillRect(left + 3.f + static_cast<float>(lamp) * (buildingWidth - 10.f) / 3.f,
                               floor, 2.4f, 1.8f);
        if (i % 4 == 1)
        {
            g.setColour((i == 5 ? signal : wire).withAlpha(.78f));
            g.fillRect(left + buildingWidth * .64f, top + 3.f, 3.f, (street - top) * .58f);
        }
    }

    const auto towerX = x + w * .32f, towerTop = y + h * .13f, towerBase = street + 1.f;
    const auto towerWidth = h * .155f;
    const auto widthAt = [towerWidth](float level) { return towerWidth * (.10f + .90f * level * level); };
    for (int i = 0; i < 7; ++i)
    {
        const auto upper = i / 7.f, lower = (i + 1) / 7.f;
        const auto top = std::lerp(towerTop, towerBase, upper), bottom = std::lerp(towerTop, towerBase, lower);
        const auto narrow = widthAt(upper), wide = widthAt(lower);
        g.setColour(i % 3 == 0 ? juce::Colour(0xfff2c7a2) : juce::Colour(0xffdf744e));
        g.drawLine(towerX - narrow, top, towerX - wide, bottom, 1.45f);
        g.drawLine(towerX + narrow, top, towerX + wide, bottom, 1.45f);
        g.drawLine(towerX - wide, bottom, towerX + wide, bottom, .95f);
        g.drawLine(towerX - narrow, top, towerX + wide, bottom, .78f);
        g.drawLine(towerX + narrow, top, towerX - wide, bottom, .78f);
    }
    g.setColour(juce::Colour(0xfff6ad81));
    g.drawLine(towerX, towerTop - 9.f, towerX, towerTop, 1.f);
    g.fillRect(towerX - widthAt(.46f) - 3.f, std::lerp(towerTop, towerBase, .46f),
               (widthAt(.46f) + 3.f) * 2.f, 2.5f);

    const auto deck = y + h * .77f;
    g.setColour(juce::Colour(0xff0d1727));
    g.fillRect(x, street, w, bounds.getBottom() - street);
    g.setColour(juce::Colour(0xff3d5b70));
    g.drawLine(x, deck + 3.f, bounds.getRight(), deck + 3.f, 3.f);
    g.drawLine(x, deck + 10.f, bounds.getRight(), deck + 10.f, 1.4f);
    for (int i = 1; i < 10; ++i)
    {
        const auto beam = x + w * i / 10.f;
        g.drawLine(beam, deck + 10.f, beam, bounds.getBottom(), 2.f);
    }

    const auto drawTrain = [&](TokyoRail::Display train, float railHeight, float height, float length) {
        if (!train.visible) return;
        const auto trainLength = w * length;
        const auto trainLeft = x - trainLength + train.position * (w + trainLength);
        constexpr int carCount = 3, windowsPerCar = 5;
        constexpr float couplerGap = 6.f;
        const auto carWidth = (trainLength - (carCount - 1) * couplerGap) / carCount;
        for (int i = 0; i < carCount; ++i)
        {
            const auto carLeft = trainLeft + i * (carWidth + couplerGap);
            const Area car {carLeft, railHeight - height, carWidth, height};
            if (i > 0)
            {
                g.setColour(juce::Colour(0xff7ca1a9));
                g.drawLine(car.getX() - couplerGap, railHeight - 5.f, car.getX(), railHeight - 5.f, 2.f);
            }
            const bool endCar = i == 0 || i == carCount - 1;
            const auto radius = train.express && endCar ? height * .38f : 4.f;
            g.setColour(juce::Colour(train.express ? 0xffe1e6eb : 0xff172b3a));
            g.fillRoundedRectangle(car, radius);
            g.setColour(wire.withAlpha(.58f + .39f * activity[0]));
            g.drawRoundedRectangle(car.reduced(.5f), radius - .5f, 1.f);
            if (train.express) g.setColour(juce::Colour(0xff437cbd));
            g.fillRect(car.getX() + 3.f, car.getBottom() - 4.f, car.getWidth() - 6.f, 1.f);

            g.setColour(juce::Colour(train.express ? 0xff30465d : 0xffa8f4ec).withAlpha(.77f));
            const auto windowStep = (carWidth - 12.f) / windowsPerCar;
            for (int window = 0; window < windowsPerCar; ++window)
                g.fillRoundedRectangle(car.getX() + 6.f + (window + .17f) * windowStep,
                                       car.getY() + height * .26f, windowStep * .66f, height * .31f, 1.f);
        }
        g.setColour(signal.withAlpha(.65f + .34f * activity[2]));
        const auto lamp = train.westbound ? trainLeft + 3.f : trainLeft + trainLength - 6.f;
        g.fillEllipse(lamp, railHeight - height * .47f, 3.f, 3.f);
    };
    if (station)
    {
        constexpr std::array trackOffsets {.16f, .08f, .0f};
        for (size_t i = 0; i < trackOffsets.size(); ++i)
        {
            const auto railHeight = deck - h * trackOffsets[i];
            g.setColour(juce::Colour(0xff3d5b70));
            g.drawLine(x, railHeight + 1.f, bounds.getRight(), railHeight + 1.f, 1.1f);
            drawTrain(trains[i], railHeight, h * .072f, .33f + .032f * static_cast<float>(i));
        }
    }
    else
        drawTrain(trains.front(), deck, h * .16f, .41f);
}

inline void paintKyoto(juce::Graphics& g, Area bounds, float phase, const std::array<float, 3>& activity)
{
    const juce::Colour sky(0xff344943), mist(0xff8e8864), amber(0xfff0bd79), reed(0xff75a67d);
    const auto h = bounds.getHeight(), w = bounds.getWidth(), x = bounds.getX(), y = bounds.getY();
    g.setGradientFill(juce::ColourGradient::vertical(sky, mist, bounds));
    g.fillRect(bounds);
    g.setColour(amber.withAlpha(.70f));
    g.fillEllipse(Area{h * .35f, h * .35f}.withCentre({x + w * .65f, y + h * .30f}));

    const auto hill = [&](float height, float shift, juce::Colour colour) {
        juce::Path silhouette;
        silhouette.startNewSubPath(x, y + h * height);
        silhouette.cubicTo(x + w * .18f, y + h * (height - .35f), x + w * (.41f + shift), y + h * (height + .15f),
                          x + w * .53f, y + h * (height - .13f));
        silhouette.cubicTo(x + w * .73f, y + h * (height - .4f), x + w * .83f, y + h * (height + .13f),
                          bounds.getRight(), y + h * (height - .08f));
        silhouette.lineTo(bounds.getBottomRight());
        silhouette.lineTo(bounds.getBottomLeft());
        silhouette.closeSubPath();
        g.setColour(colour);
        g.fillPath(silhouette);
    };
    hill(.65f, .03f, juce::Colour(0xff506657));
    hill(.80f, -.04f, juce::Colour(0xff2c4a41));
    hill(.91f, -.14f, juce::Colour(0xff182f2b));

    const auto pagodaX = x + w * .68f;
    const auto base = y + h * .77f;
    const auto roof = [&](float top, float radius) {
        juce::Path eave;
        eave.startNewSubPath(pagodaX - radius, top + 7.f);
        eave.quadraticTo(pagodaX - radius * .43f, top + 10.f, pagodaX, top - 3.f);
        eave.quadraticTo(pagodaX + radius * .43f, top + 10.f, pagodaX + radius, top + 7.f);
        eave.quadraticTo(pagodaX, top + 16.f, pagodaX - radius, top + 7.f);
        eave.closeSubPath();
        g.setColour(juce::Colour(0xff242a25));
        g.fillPath(eave);
        g.setColour(amber.withAlpha(.56f));
        g.strokePath(eave, juce::PathStrokeType(.8f));
    };
    for (int i = 0; i < 3; ++i)
    {
        const auto width = h * (.33f - .061f * static_cast<float>(i));
        const auto top = base - h * (.17f + .15f * static_cast<float>(i));
        g.setColour(juce::Colour(0xff3c3829));
        g.fillRect(pagodaX - width * .28f, top + 6.f, width * .56f, h * .16f);
        g.setColour(amber.withAlpha(.35f + .49f * activity[2]));
        g.fillRect(pagodaX - 2.f, top + 10.f, 4.f, 5.f);
        roof(top, width * .63f);
    }
    g.setColour(amber.withAlpha(.65f));
    g.drawLine(pagodaX, base - .49f * h, pagodaX, base - .58f * h, 1.f);

    for (int i = 0; i < 8; ++i)
    {
        const auto n = static_cast<float>(i);
        const auto root = x + w * (.018f + n * .042f);
        const auto tilt = h * (.08f + .04f * static_cast<float>(i % 3)) +
                          h * .048f * Oscillator::sine(phase + n * .08f) * activity[0];
        const auto bottom = y + h * .93f;
        const auto top = y + h * (.025f + .12f * static_cast<float>(i % 4));
        g.setColour(reed.interpolatedWith(juce::Colour(0xff1b392c), .31f + .06f * n));
        g.drawLine(root, bottom, root + tilt, top, 2.4f + static_cast<float>(i % 3));
        for (int segment = 1; segment < 5; ++segment)
        {
            const auto fraction = segment / 5.f;
            const auto jointX = root + tilt * fraction, jointY = std::lerp(bottom, top, fraction);
            g.drawLine(jointX - 3.f, jointY, jointX + 3.f, jointY - 1.f, 1.2f);
            juce::Path leaf;
            const auto sign = (segment + i) % 2 == 0 ? -1.f : 1.f;
            leaf.startNewSubPath(jointX, jointY);
            leaf.quadraticTo(jointX + sign * 11.f, jointY - 13.f, jointX + sign * 24.f, jointY - 10.f);
            leaf.quadraticTo(jointX + sign * 13.f, jointY - 3.f, jointX, jointY);
            g.fillPath(leaf);
        }
    }
    for (int i = 0; i < 5; ++i)
    {
        const auto spread = std::fmod(phase * 2.f + i / 5.f, 1.f);
        const auto width = w * (.054f + spread * .31f);
        g.setColour(reed.withAlpha((.19f + .58f * activity[1]) * (1.f - spread)));
        g.drawEllipse(Area{width, width * .13f}.withCentre({x + w * .55f, y + h * .89f}), 1.f);
    }
}
}
