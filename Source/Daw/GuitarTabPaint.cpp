#include "GuitarTabLane.h"
#include "TimelineControls.h"

namespace studio::guitartab
{
void Lane::paint(juce::Graphics& g, juce::Rectangle<int> bounds, TempoMap timing, double scale,
                 juce::Rectangle<int> view) const
{
    const auto visible = bounds.getIntersection(g.getClipBounds());
    if (visible.isEmpty() || scale <= 0) return;
    const juce::Graphics::ScopedSaveState restore(g);
    g.reduceClipRegion(visible);
    const auto base = trackLaneBodyColour(tint);
    const auto edge = trackLaneBorderColour(tint);
    g.setColour(base);
    g.fillRect(visible);
    g.setColour(edge);
    g.drawRect(bounds);
    g.reduceClipRegion(bounds.reduced(1));
    if (!hasEvents)
    {
        g.setColour(text);
        g.setFont(juce::FontOptions(14.f));
        g.drawFittedText(tr(message), bounds.withX(view.getX()).withWidth(view.getWidth()).reduced(leftPanelPadding),
                         juce::Justification::centred, 2);
        return;
    }

    const auto first = bounds.getY() + 25;
    const auto last = first + 5 * Header::stringSpacing;
    const auto left = std::max(0., (visible.getX() - 24) / scale);
    const auto right = (visible.getRight() + 24) / scale;
    timing.eachBeat(left, right, [&](double time, int, int beat, const TempoMap::Section&) {
        const auto x = juce::roundToInt(time * scale);
        g.setColour(beat == 0 ? edge.interpolatedWith(text, .28f) : edge.withAlpha(.45f));
        g.fillRect(x, first - 5, 1, last - first + 11);
    });
    for (int string = 0; string < 6; ++string)
    {
        g.setColour(base.interpolatedWith(text, .42f));
        g.fillRect(visible.getX(), last - Header::stringSpacing * string, visible.getWidth(), 1);
    }

    const auto chip = panel.interpolatedWith(tint, .16f);
    const auto tail = accent.interpolatedWith(text, .22f);
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    for (size_t string = 0; string < strings.size(); ++string)
    {
        const auto& list = strings[string];
        // Each string is monophonic. Include a held note whose attack lies
        // before the visible page, without rescanning the track on each repaint.
        auto it = std::lower_bound(list.begin(), list.end(), left,
            [](const Event& event, double time) { return event.start < time; });
        if (it != list.begin()) --it;
        const int y = last - static_cast<int>(string) * Header::stringSpacing;
        for (; it != list.end() && it->start <= right; ++it)
        {
            const int x = juce::roundToInt(it->start * scale);
            const int end = juce::roundToInt(it->end * scale);
            const auto width = it->fret < 10 ? 17 : 23;
            const int boxLeft = std::max(2, x - width / 2);
            const auto next = std::next(it);
            const bool crowded = next != list.end() &&
                juce::roundToInt(next->start * scale) - (next->fret < 10 ? 8 : 11) <= boxLeft + width;
            const auto start = std::max(2, x);
            const auto duration = end - start;
            if (duration > 3)
            {
                g.setColour(base.interpolatedWith(tail, .63f));
                g.fillRoundedRectangle(static_cast<float>(start), y - 1.5f, static_cast<float>(duration), 4.f, 2.f);
            }
            // The ruler fixes the onset. At overview zoom, preserve it as
            // a short tick instead of shifting or stacking unreadable digits.
            if (crowded)
            {
                g.setColour(tail);
                g.fillRect(start, y - 5, 2, 11);
                continue;
            }
            const juce::Rectangle<int> box(boxLeft, y - 9, width, 19);
            g.setColour(chip);
            g.fillRoundedRectangle(box.toFloat(), 4.f);
            g.setColour(text);
            g.drawText(juce::String(it->fret), box, juce::Justification::centred);
        }
    }
}
}
