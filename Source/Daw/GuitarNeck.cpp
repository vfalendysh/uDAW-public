#include "GuitarNeck.h"

namespace studio
{
void GuitarNeck::paint(juce::Graphics& g, const GuitarTuning& tuning) const
{
    const auto walnut = juce::Colour(0xff352623);
    auto wood = juce::ColourGradient(walnut.darker(0.36f), neck.getTopLeft(),
                                    walnut.darker(0.32f), neck.getBottomLeft(), false);
    wood.addColour(0.25, walnut.brighter(0.13f));
    wood.addColour(0.57, walnut.brighter(0.04f));
    g.setGradientFill(wood);
    g.fillRoundedRectangle(neck, 4);
    g.setColour(juce::Colour(0xff927972).withAlpha(0.57f));
    g.drawRoundedRectangle(neck.reduced(0.5f), 4, 1);

    for (int fret = 1; fret <= lastFret; ++fret)
    {
        const auto x = wireX(fret);
        g.setColour(juce::Colour(0xff1d1718));
        g.drawLine(x + 0.65f, neck.getY() + 1, x + 0.65f, neck.getBottom() - 1, 2.15f);
        g.setColour(juce::Colour(0xffbcaea2));
        g.drawLine(x, neck.getY() + 1, x, neck.getBottom() - 1, 1.1f);
        const auto octaveMarker = fret % 12 == 0;
        const auto position = fret % 12;
        if (octaveMarker || position == 3 || position == 5 || position == 7 || position == 9)
        {
            const auto middle = (wireX(fret - 1) + x) / 2;
            const auto radius = std::clamp(spacing * 0.21f, 2.5f, 6.0f);
            const auto inlay = [&](float y) {
                const auto pearl = juce::Rectangle<float>(2 * radius, 2 * radius).withCentre({middle, y});
                g.setColour(juce::Colour(0xff1a1211));
                g.fillEllipse(pearl.expanded(1.0f));
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff9f4de), pearl.getTopLeft(),
                                                     juce::Colour(0xffa5b8b8), pearl.getBottomRight(), false));
                g.fillEllipse(pearl);
            };
            if (octaveMarker)
            {
                inlay(neck.getCentreY() - spacing);
                inlay(neck.getCentreY() + spacing);
            }
            else inlay(neck.getCentreY());
        }
    }
    const auto bone = juce::Rectangle<float>(nut - 4, neck.getY() + 1, 8, neck.getHeight() - 2);
    auto ivory = juce::ColourGradient(juce::Colour(0xffb6a58b), bone.getTopLeft(),
                                     juce::Colour(0xff94816b), bone.getTopRight(), false);
    ivory.addColour(0.32, juce::Colour(0xfffffae4));
    ivory.addColour(0.77, juce::Colour(0xffe5d5ba));
    g.setGradientFill(ivory);
    g.fillRoundedRectangle(bone, 2.0f);

    g.setFont(juce::FontOptions(10.0f));
    for (int fret = 0; fret <= lastFret; ++fret)
    {
        const auto start = fret == 0 ? neck.getX() : wireX(fret - 1);
        const auto end = wireX(fret);
        g.setColour(secondary);
        g.drawText(juce::String(fret), juce::Rectangle<float>(start, neck.getBottom() + 2, end - start, 12),
                   juce::Justification::centred);
    }
    for (size_t string = 0; string < tuning.size(); ++string)
    {
        const auto y = stringArea.getBottom() - spacing * static_cast<float>(string);
        constexpr std::array gauges {3.2f, 2.75f, 2.25f, 1.55f, 1.2f, 0.95f};
        const auto thickness = gauges[string];
        g.setColour(secondary);
        const auto openNote = juce::String(ChordEvent::roots[static_cast<size_t>(tuning[string] % 12)]);
        g.drawText(openNote, juce::Rectangle<float>(area.getX(), y - 7, 17, 14), juce::Justification::centred);
        const auto x = neck.getX() + 2;
        const auto end = neck.getRight() - 1;
        g.setColour(juce::Colour(0xff544438));
        g.drawLine(bone.getX(), y, bone.getRight(), y, thickness + 1.7f);
        g.setColour(juce::Colour(0x990c0908));
        g.drawLine(x, y + 1, end, y + 1, thickness + 0.65f);
        const auto top = y - thickness * 0.5f;
        auto steel = juce::ColourGradient(juce::Colour(0xff92897f), x, top,
                                          juce::Colour(0xff787a81), x, top + thickness, false);
        steel.addColour(0.36, juce::Colour(0xfff6f4ed));
        g.setGradientFill(steel);
        g.fillRect(x, top, end - x, thickness);
        if (string < 3)
        {
            juce::Path winding;
            for (auto at = x; at < end - 1; at += 2.2f)
                winding.addLineSegment({at, top + thickness, at + 1.1f, top}, 0.72f);
            g.setColour(juce::Colour(0x882b2320));
            g.fillPath(winding);
        }
    }
}
}
