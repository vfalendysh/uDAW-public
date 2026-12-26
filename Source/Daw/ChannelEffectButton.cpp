#include "TimelineControls.h"

namespace studio
{
void TrackIcon::setChannelEffect(bool configured, bool chainEnabled, const juce::String& action)
{
    // Keep the saved EQ switch intact while the whole FX chain is bypassed.
    const bool bypass = !chainEnabled && (kind == Kind::fx || configured);
    if (bypassed != bypass)
    {
        bypassed = bypass;
        repaint();
    }
    setToggleState(configured, juce::dontSendNotification);
    const auto state = tr(bypass ? "Bypassed" : configured ? "Enabled" : "Off");
    setUiTooltip(*this, (kind == Kind::fx ? "FX " : "EQ ") + state + "\n" + action);
}

void TrackIcon::setPanelOpen(bool open)
{
    if (panelOpen == open) return;
    panelOpen = open;
    repaint();
}

void TrackIcon::drawEffect(juce::Graphics& g, juce::Rectangle<int> bounds, Kind type, bool configured,
                           bool bypass, bool enabled, bool hovered, bool pressed, bool open)
{
    const bool active = configured && !bypass;
    const auto activeFill = isLightScheme() ? accent : interfaceColours.active;
    const auto fill = drawChannelButtonFace(g, bounds, active, enabled, hovered, pressed, activeFill);
    const auto opacity = enabled ? 1.0f : 0.45f;
    const auto ink = active ? juce::Colours::white : studio::text;
    g.setColour(ink.withMultipliedAlpha(opacity));
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText(type == Kind::fx ? "FX" : "EQ", bounds, juce::Justification::centred);
    if (bypass)
    {
        const auto face = bounds.toFloat().reduced(3.5f);
        g.setColour(fill.withMultipliedAlpha(opacity));
        g.drawLine(face.getX(), face.getBottom(), face.getRight(), face.getY(), 3.0f);
        g.setColour(red.withMultipliedAlpha(opacity));
        g.drawLine(face.getX(), face.getBottom(), face.getRight(), face.getY(), 1.6f);
    }
    if (open)
    {
        g.setColour((active ? ink : accent).withMultipliedAlpha(opacity));
        g.fillRect(bounds.getCentreX() - 5, bounds.getBottom() - 4, 10, 2);
    }
}
}
