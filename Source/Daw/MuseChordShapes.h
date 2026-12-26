#pragma once

#include "GuitarHarmony.h"

namespace studio
{
class MuseChordShapes final : public juce::Component
{
public:
    using Shapes = std::array<std::optional<GuitarShape>, 7>;

    MuseChordShapes() { setComponentID("muse-chord-shapes"); }

    void update(const std::array<GuitarChord, 7>& next, const Shapes& fingerings, int position, juce::Colour ink)
    {
        chords = next;
        shapes = fingerings;
        firstFret = std::max(1, position);
        openPosition = position == 0;
        chordInk = ink;
        repaint();
    }

    void highlight(int selected, int previewed)
    {
        active = previewed >= 0 ? previewed : selected;
        repaint();
    }

    int minimumWidth() const
    {
        return 94 * static_cast<int>(std::count_if(shapes.begin(), shapes.end(), [](const auto& shape) { return shape.has_value(); }));
    }

    void paint(juce::Graphics& g) override
    {
        const auto count = std::count_if(shapes.begin(), shapes.end(), [](const auto& shape) { return shape.has_value(); });
        auto area = getLocalBounds();
        if (count == 0)
        {
            g.setColour(secondary);
            g.drawFittedText(tr("No playable shapes at these frets."), area, juce::Justification::centred, 1);
            return;
        }

        constexpr int gap = leftPanelPadding;
        const auto width = std::min(132, (area.getWidth() + gap) / static_cast<int>(count) - gap);
        for (size_t chord = 0; chord < shapes.size(); ++chord)
        {
            if (!shapes[chord]) continue;
            drawCard(g, area.removeFromLeft(width).toFloat(), chord);
            area.removeFromLeft(gap);
        }
    }

private:
    void drawCard(juce::Graphics& g, juce::Rectangle<float> card, size_t chord) const
    {
        const auto featured = active == static_cast<int>(chord);
        g.setColour(background.interpolatedWith(panel, 0.42f));
        g.fillRoundedRectangle(card, 5.0f);
        g.setColour(featured ? chordInk : grid);
        g.drawRoundedRectangle(card.reduced(0.5f), 5.0f, featured ? 1.5f : 1.0f);

        auto body = card.reduced(1.0f + leftPanelPadding);
        auto heading = body.removeFromTop(19.0f);
        auto degree = heading.removeFromRight(20.0f);
        g.setColour(featured ? chordInk : text);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawFittedText(chords[chord].label, heading.toNearestInt(), juce::Justification::centredLeft, 1);
        g.setColour(secondary);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(chords[chord].degree, degree, juce::Justification::centredRight);
        constexpr float fretLabelsHeight = 14.0f;
        body.removeFromTop(fretLabelsHeight);
        const auto neckArea = body.withTrimmedLeft(17.0f).withTrimmedRight(4.0f).withTrimmedBottom(6.0f);
        if (neckArea.getHeight() < 23.0f || neckArea.getWidth() < 40.0f) return;

        const auto neck = neckArea.withSizeKeepingCentre(neckArea.getWidth(),
            std::min(neckArea.getHeight(), neckArea.getWidth() * 0.76f));
        const auto fretWidth = neck.getWidth() * 0.25f;
        const auto stringGap = neck.getHeight() / 5.0f;
        const auto fretWire = [&](int fret) { return neck.getX() + static_cast<float>(fret) * fretWidth; };
        const auto fretInk = grid.interpolatedWith(secondary, 0.36f);
        for (int fret = 0; fret <= 4; ++fret)
        {
            const auto x = fretWire(fret);
            const auto nut = fret == 0 && openPosition;
            g.setColour(nut ? text : fretInk);
            g.drawLine(x, neck.getY(), x, neck.getBottom(), nut ? 2.2f : 1.0f);
            if (fret == 4) continue;

            g.setColour(secondary);
            g.drawText(juce::String(firstFret + fret),
                       juce::Rectangle<float>(x, neck.getY() - fretLabelsHeight - 3.0f, fretWidth, fretLabelsHeight),
                       juce::Justification::centred);
        }

        const auto& shape = *shapes[chord];
        const auto radius = std::min({5.2f, stringGap * 0.40f, fretWidth * 0.31f});
        const auto markerX = neck.getX() - 8.5f;
        for (size_t string = 0; string < shape.size(); ++string)
        {
            const auto y = neck.getBottom() - static_cast<float>(string) * stringGap;
            g.setColour(secondary.withAlpha(0.75f));
            g.drawLine(neck.getX(), y, neck.getRight(), y, 0.8f + (5.0f - static_cast<float>(string)) * 0.12f);
            const auto fret = shape[string];
            if (fret < 0)
            {
                g.setColour(secondary);
                g.drawLine(markerX - 2.7f, y - 2.7f, markerX + 2.7f, y + 2.7f, 1.0f);
                g.drawLine(markerX + 2.7f, y - 2.7f, markerX - 2.7f, y + 2.7f, 1.0f);
            }
            else if (fret == 0)
            {
                g.setColour(chordInk);
                g.drawEllipse(markerX - 3.0f, y - 3.0f, 6.0f, 6.0f, 1.3f);
            }
            else
            {
                const auto centre = fretWire(fret - firstFret) + fretWidth * 0.5f;
                g.setColour(chordInk);
                g.fillEllipse(centre - radius, y - radius, 2.0f * radius, 2.0f * radius);
            }
        }
    }

    std::array<GuitarChord, 7> chords;
    Shapes shapes;
    juce::Colour chordInk;
    int firstFret = 1, active = -1;
    bool openPosition = true;
};
}
