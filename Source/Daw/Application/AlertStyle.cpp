#include "../DawMenu.h"
#include "AlertStyle.h"
#include "../../Shared/Ui/SettingsPanel.h"

namespace studio
{
namespace
{
constexpr int gap = SettingsPanel::padding;
constexpr int inset = 1 + gap;
constexpr int iconSize = 32;

void drawAlertIcon(juce::Graphics& g, juce::MessageBoxIconType kind, juce::Rectangle<int> box)
{
    if (kind == juce::MessageBoxIconType::WarningIcon)
    {
        const auto r = box.toFloat();
        juce::Path warning;
        warning.addTriangle(r.getCentreX(), r.getY(), r.getRight(), r.getBottom(), r.getX(), r.getBottom());
        g.setColour(red);
        g.fillPath(warning.createPathWithRoundedCorners(3.0f));
        g.setColour(panel);
        g.fillRoundedRectangle(r.getCentreX() - 1.5f, r.getY() + 11, 3, 10, 1.5f);
        g.fillEllipse(r.getCentreX() - 2, r.getY() + 23, 4, 4);
        return;
    }

    g.setColour(accent);
    g.fillEllipse(box.toFloat());
    g.setColour(panel);
    g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
    g.drawText(kind == juce::MessageBoxIconType::InfoIcon ? "i" : "?", box, juce::Justification::centred);
}
}

void layoutAlertButtons(juce::AlertWindow& alert)
{
    const int count = alert.getNumButtons();
    if (count == 0) return;
    int width = settingsButtonWidth;
    for (int i = 0; i < count; ++i)
    {
        auto& button = *static_cast<juce::TextButton*>(alert.getButton(i));
        const auto font = button.getLookAndFeel().getTextButtonFont(button, settingsFooterHeight);
        width = juce::jmax(width, juce::GlyphArrangement::getStringWidthInt(font, button.getButtonText()) + 2 * gap);
        // Keep the keyboard focus, shortcuts and localized captions set by AlertWindow.
        button.setColour(juce::TextButton::buttonColourId, panel.brighter(0.18f));
        button.setColour(juce::TextButton::textColourOffId, text);
        button.setColour(juce::ComboBox::outlineColourId, grid);
    }
    const int rowWidth = count * width + (count - 1) * gap;
    if (alert.getWidth() < rowWidth + 2 * inset)
        alert.setBounds(alert.getBounds().withSizeKeepingCentre(rowWidth + 2 * inset, alert.getHeight()));
    int x = alert.getWidth() - inset - rowWidth;
    const int y = alert.getHeight() - inset - settingsFooterHeight;
    for (int i = 0; i < count; ++i)
    {
        alert.getButton(i)->setBounds(x, y, width, settingsFooterHeight);
        x += width + gap;
    }
}

juce::AlertWindow* DawLookAndFeel::createAlertWindow(const juce::String& title, const juce::String& message,
    const juce::String& first, const juce::String& second, const juce::String& third,
    juce::MessageBoxIconType kind, int count, juce::Component* owner)
{
    // V2 creates the standard JUCE buttons and result codes. V4 adds a second inset and offsets them.
    auto* alert = juce::LookAndFeel_V2::createAlertWindow(title, message, first, second, third, kind, count, owner);
    layoutAlertButtons(*alert);
    return alert;
}

int DawLookAndFeel::getAlertWindowButtonHeight() { return settingsFooterHeight; }

void DawLookAndFeel::drawAlertBox(juce::Graphics& g, juce::AlertWindow& alert,
                                  const juce::Rectangle<int>&, juce::TextLayout& layout)
{
    g.fillAll(panel);
    g.setColour(grid);
    g.drawRect(alert.getLocalBounds());
    auto body = alert.getLocalBounds().reduced(inset);
    if (alert.getNumButtons() > 0)
        body.setBottom(alert.getButton(0)->getY() - gap);
    if (alert.getAlertType() != juce::MessageBoxIconType::NoIcon)
    {
        drawAlertIcon(g, alert.getAlertType(), body.removeFromLeft(iconSize).removeFromTop(iconSize));
        body.removeFromLeft(gap);
    }
    layout.draw(g, body.toFloat());
}
}
