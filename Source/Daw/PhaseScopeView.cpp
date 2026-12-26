#include "PhaseScope.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
void PhaseScope::configure(int command)
{
    if (command == 1 || command == 2) beat = command == 2;
    if (command == 5 || command == 10 || command == 20) duration = command;
    if (command == 101 || command == 102 || command == 104) gain = command - 100;
    if (command > 0 && command < 100) reset();
}

void PhaseScope::options(juce::Component& owner)
{
    juce::PopupMenu menu;
    menu.addItem(1, tr("Transient trigger"), true, !beat);
    menu.addItem(2, tr("Beat trigger"), true, beat);
    menu.addSeparator();
    for (const int ms : {5, 10, 20})
        menu.addItem(ms, juce::String(ms) + " ms", true, duration == ms);
    menu.addSeparator();
    for (const int scale : {1, 2, 4})
        menu.addItem(100 + scale, tr("Display gain") + " " + juce::String(scale) + "x", true, gain == scale);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&owner),
        [this, safe = juce::Component::SafePointer<juce::Component>(&owner)](int result) {
            if (!safe || result == 0) return;
            configure(result);
            safe->repaint();
        });
}

void PhaseScope::draw(juce::Graphics& g, juce::Rectangle<int>& area) const
{
    const juce::Colour first(0xff8fffac), second(0xffffbe68);
    auto row = area.removeFromTop(20).reduced(1);
    const auto label = [&](juce::Rectangle<int> box, const juce::String& title, juce::Colour colour) {
        g.setColour(colour);
        g.setFont(juce::FontOptions(11.f));
        g.drawFittedText(title, box.reduced(2, 0), juce::Justification::centred, 1, .78f);
    };
    if (comparing())
    {
        const auto control = row.removeFromRight(std::min(100, row.getWidth() * 3 / 5));
        row.removeFromRight(3);
        g.setColour(juce::Colour(0xff28384b));
        g.fillRoundedRectangle(control.toFloat(), 3.f);
        label(control, (beat ? tr("Beat") : tr("Attack")) + " " + juce::String(duration) +
              " ms " + juce::String(gain) + "x", first);
    }
    g.setColour(juce::Colour(0xff28384b));
    g.fillRoundedRectangle(row.toFloat(), 3.f);
    label(row, comparing() ? reference : tr("Compare source..."), second);
    if (!comparing()) return;
    const auto footer = area.removeFromBottom(16);
    auto graph = area.reduced(2);
    if (graph.isEmpty()) return;
    g.setColour(first.withAlpha(.2f));
    g.drawHorizontalLine(graph.getCentreY(), static_cast<float>(graph.getX()), static_cast<float>(graph.getRight()));
    g.drawVerticalLine(graph.getX() + graph.getWidth() / 5, static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
    if (length == 0)
    {
        label(graph, tr("Waiting for trigger"), first);
        return;
    }
    auto message = tr("No clear match");
    if (offset)
        message = (negative ? tr("Inverted") : tr("Same polarity")) + "  " +
                  (*offset > 0 ? "+" : "") + juce::String(*offset) + " " + tr("samples");
    label(footer, message, second);
    for (int track = 0; track < 2; ++track)
    {
        juce::Path path;
        for (int i = 0; i < length; ++i)
        {
            const auto x = graph.getX() + i * (graph.getWidth() - 1.f) / (length - 1);
            const auto y = graph.getCentreY() - std::clamp(gain * traces[track][i], -1.f, 1.f) * (graph.getHeight() * .48f);
            if (i == 0) path.startNewSubPath(x, y);
            else path.lineTo(x, y);
        }
        g.setColour(track == 0 ? first : second.withAlpha(.85f));
        g.strokePath(path, juce::PathStrokeType(1.35f));
    }
}
}
