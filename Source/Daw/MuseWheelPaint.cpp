#include "MuseWheel.h"

namespace studio
{
void MuseWheel::resized()
{
    auto area = getLocalBounds().reduced(laneFrameInset);
    auto tools = area.removeFromBottom(channelButtonSize);
    const auto controls = 4 * channelButtonSize + 3 * channelButtonGap;
    if (tools.getWidth() < controls + 94)
        tools = tools.withSizeKeepingCentre(controls, channelButtonSize);
    for (juce::Button* button : std::array<juce::Button*, 4>{&transpose, &next, &audition, &previous})
    {
        button->setBounds(tools.removeFromRight(channelButtonSize));
        tools.removeFromRight(channelButtonGap);
    }
    area.removeFromBottom(leftPanelPadding);
    centre = area.toFloat().getCentre();
    const auto half = .5f * std::min(area.getWidth(), area.getHeight());
    node = std::clamp(half * .185f, 9.f, 15.f);
    radius = std::max(0.f, half - node);
}

juce::String MuseWheel::name(int pitch) const
{
    const auto index = degreeAt(pitch);
    return index < 0 ? juce::String(ChordEvent::roots[static_cast<size_t>(pitch)])
                     : chords[static_cast<size_t>(index)].noteName;
}

juce::String MuseWheel::spelledNotes() const
{
    if (shown < 0) return {};
    const auto& chord = chords[static_cast<size_t>(shown)];
    juce::StringArray notes;
    for (int step = 0; step < 12; ++step)
    {
        const auto pitch = (chord.root + step) % 12;
        if (chord.tones & (1u << pitch)) notes.add(name(pitch));
    }
    return notes.joinIntoString("  ");
}

juce::String MuseWheel::intervals() const
{
    if (shown < 0) return {};
    const auto& chord = chords[static_cast<size_t>(shown)];
    int last = 0;
    juce::StringArray gaps;
    for (int i = 1; i < 12; ++i)
        if (chord.tones & (1u << ((chord.root + i) % 12)))
        {
            gaps.add(juce::String(i - last));
            last = i;
        }
    return gaps.joinIntoString(" + ");
}

void MuseWheel::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(.5f);
    const auto face = panel.interpolatedWith(background, .67f);
    g.setColour(face);
    g.fillRoundedRectangle(bounds, 5);
    g.setColour(hasKeyboardFocus(false) ? accent : grid);
    g.drawRoundedRectangle(bounds, 5, 1);
    if (radius < 34) return;

    const auto diagram = juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(centre);
    const auto colour = isLightScheme() ? chordTint.darker(.62f) : chordTint;
    const unsigned tones = shown < 0 ? 0 : chords[static_cast<size_t>(shown)].tones;
    const int root = shown < 0 ? -1 : chords[static_cast<size_t>(shown)].root;
    g.setColour(grid.interpolatedWith(text, .25f));
    g.drawEllipse(diagram, 1.25f);
    juce::Path polygon;
    for (int pitch = 0; pitch < 12; ++pitch)
    {
        if ((tones & (1u << pitch)) == 0) continue;
        const auto point = pitchCentre(pitch);
        if (pitch == std::countr_zero(tones)) polygon.startNewSubPath(point);
        else polygon.lineTo(point);
    }
    if (tones)
    {
        polygon.closeSubPath();
        g.setColour(colour.withAlpha(.13f));
        g.fillPath(polygon);
        g.setColour(colour);
        g.strokePath(polygon, juce::PathStrokeType(2.1f, juce::PathStrokeType::curved));
    }
    const float size = std::min(74.f, (radius - node - 3) * 1.75f);
    auto hub = juce::Rectangle<float>(size, size).withCentre(centre);
    g.setColour(face);
    g.fillEllipse(hub);
    g.setColour(grid);
    g.drawEllipse(hub, 1);
    auto headline = hub.toNearestInt().reduced(3, 0);
    if (shown >= 0 && size >= 49)
    {
        headline = headline.withSizeKeepingCentre(headline.getWidth(), 34);
        g.setColour(text);
        g.setFont(juce::FontOptions(17.f, juce::Font::bold));
        g.drawFittedText(chords[static_cast<size_t>(shown)].label, headline.removeFromTop(19),
                         juce::Justification::centred, 1);
        g.setFont(juce::FontOptions(13.f));
        g.drawFittedText(intervals(), headline, juce::Justification::centred, 1);
    }
    else
    {
        g.setColour(text);
        g.setFont(juce::FontOptions(15.f, juce::Font::bold));
        g.drawFittedText(shown >= 0 ? chords[static_cast<size_t>(shown)].label : chords.front().noteName,
                         headline, juce::Justification::centred, 1);
    }

    for (int pitch = 0; pitch < 12; ++pitch)
    {
        const auto index = degreeAt(pitch);
        const auto bit = 1u << pitch;
        const bool selected = (tones & bit) != 0;
        const bool hover = pitch == hovered && (index >= 0 || transpose.getToggleState());
        const auto point = pitchCentre(pitch);
        const auto cell = juce::Rectangle<float>(2 * node, 2 * node).withCentre(point);
        const auto outline = selected ? colour : (index >= 0 ? accent : grid);
        const auto fill = selected ? chordTint : index >= 0 ? face.interpolatedWith(accent, .22f) : face;
        g.setColour(hover ? fill.interpolatedWith(text, .14f) : fill);
        g.fillEllipse(cell);
        g.setColour(hover || (playing & bit) ? text : outline);
        g.drawEllipse(cell.reduced(.7f), pitch == root || hover ? 2.f : 1.f);
        if (pitch == root)
        {
            g.setColour(colour);
            g.drawEllipse(cell.expanded(1.6f), 1.f);
        }
        if (source & bit)
        {
            const auto dot = point + (centre - point) * ((node - 1) / radius);
            g.setColour(isLightScheme() ? MuseChart::sourceColour.darker(.58f) : MuseChart::sourceColour);
            g.fillEllipse(dot.x - 2.2f, dot.y - 2.2f, 4.4f, 4.4f);
        }
        g.setColour(selected ? juce::Colour(0xff19222b) : (index >= 0 ? text : secondary));
        auto caption = cell.toNearestInt().reduced(1, 0);
        const auto dual = labels == MuseLabels::both && index >= 0 && node >= 13.f;
        g.setFont(juce::FontOptions(dual ? 12.f : node >= 11 ? 13.f : 11.f, juce::Font::bold));
        const auto degreeName = index >= 0 ? chords[static_cast<size_t>(index)].degree : juce::String{};
        if (dual)
        {
            caption = caption.withSizeKeepingCentre(caption.getWidth(), 23);
            g.drawFittedText(name(pitch), caption.removeFromTop(12), juce::Justification::centred, 1);
            g.setFont(juce::FontOptions(10.5f));
            g.drawFittedText(degreeName, caption, juce::Justification::centred, 1);
        }
        else
            g.drawFittedText(labels == MuseLabels::degrees && index >= 0 ? degreeName : name(pitch),
                             caption, juce::Justification::centred, 1);
    }
    const int available = previous.getX() - leftPanelPadding - laneFrameInset;
    if (available > 60)
    {
        g.setColour(text);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawFittedText(shown < 0 ? tr("Scale notes") : spelledNotes(),
                         {laneFrameInset, previous.getY(), available, channelButtonSize}, juce::Justification::centredLeft, 1);
    }
}
}
