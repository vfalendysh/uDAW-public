#include "MasterVisualizer.h"

namespace studio
{
void MasterVisualizer::drawStereoMap(juce::Graphics& g, juce::Rectangle<int> area) const
{
    auto footer = area.removeFromBottom(14);
    auto labels = area.removeFromLeft(25);
    const auto graph = area.reduced(2, 2);
    if (graph.isEmpty()) return;
    glass(g, graph.toFloat(), orchid);
    g.setColour(grid);
    g.drawVerticalLine(graph.getCentreX(), static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
    for (const int frequency : {100, 1000, 10000})
    {
        const auto y = graph.getBottom() - juce::roundToInt(frequencyPosition(frequency) * graph.getHeight());
        g.drawHorizontalLine(y, static_cast<float>(graph.getX()), static_cast<float>(graph.getRight()));
        caption(g, frequency < 1000 ? "100" : frequency == 1000 ? "1k" : "10k",
                labels.withHeight(11).withCentre({labels.getCentreX(), y}), secondary, 9);
    }
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(graph);
        for (size_t i = 0; i < trace.size(); ++i)
        {
            if (trace[i] < -64.0f) continue;
            const auto energy = unit(trace[i], -64.0f);
            const auto x = graph.getCentreX() + spatial.position[i] * (graph.getWidth() - 6) * 0.5f;
            const auto y = graph.getBottom() - (i + 0.5f) * graph.getHeight() / trace.size();
            const auto width = 4.0f + spatial.spread[i] * graph.getWidth() * 0.72f;
            const auto colour = cool.interpolatedWith(orchid, i / static_cast<float>(trace.size() - 1));
            g.setColour(colour.withAlpha(0.1f + energy * 0.50f));
            g.fillEllipse(juce::Rectangle<float>(width, std::max(2.5f, graph.getHeight() / 64.0f)).withCentre({x, y}));
        }
    }
    footer = footer.withLeft(graph.getX()).withRight(graph.getRight());
    caption(g, "L", footer.removeFromLeft(14), cool, 10);
    caption(g, "R", footer.removeFromRight(14), orchid, 10);
    caption(g, "C", footer, secondary, 9);
}

void MasterVisualizer::drawPassage(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (!rendered || !visibleTime.valid()) return drawAnalyzerStatus(g, area, "No audio in this passage");
    const auto graph = passageBounds(area);
    if (graph.isEmpty()) return;
    glass(g, graph.toFloat(), mode == Mode::harmony ? mint : warm);
    const auto noteHeight = graph.getHeight() / 12.0f;
    if (mode == Mode::harmony)
    {
        for (const auto& chord : rendered->chords)
        {
            const auto x = std::max(graph.getX(), juce::roundToInt(xForTime(chord.time, graph)));
            const auto end = std::min(graph.getRight(), juce::roundToInt(xForTime(chord.end.value_or(visibleTime.end), graph)));
            if (end > x + 8)
                caption(g, chord.name, {x, graph.getY() - 15, end - x, 13}, mint, 10);
        }
        for (const int note : {0, 4, 7, 11})
            caption(g, ChordEvent::roots[static_cast<size_t>(note)],
                    {area.getX(), juce::roundToInt(graph.getBottom() - (note + 0.5f) * noteHeight - 5), 24, 10},
                    secondary, 9);
    }
    if (beats && !beats->empty())
    {
        g.setColour(grid);
        for (const auto time : *beats)
            if (time >= visibleTime.start && time < visibleTime.end)
                g.drawVerticalLine(juce::roundToInt(xForTime(time, graph)), static_cast<float>(graph.getY()),
                                   static_cast<float>(graph.getBottom()));
    }
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(graph);
        if (mode == Mode::transients)
        {
            for (const auto& hit : rendered->attacks)
            {
                if (hit.time < visibleTime.start || hit.time > visibleTime.end) continue;
                const auto x = static_cast<float>(xForTime(hit.time, graph));
                const auto height = graph.getHeight() * (0.24f + std::sqrt(hit.strength) * 0.69f);
                g.setColour(warm);
                g.fillRoundedRectangle(x - 1.0f, graph.getBottom() - height, 2.0f, height, 0.7f);
            }
        }
        else
        {
            const auto width = std::max(1.0f, static_cast<float>(graph.getWidth() /
                (15.0 * (visibleTime.end - visibleTime.start))));
            for (const auto& frame : rendered->pitch)
            {
                if (frame.time < visibleTime.start || frame.time > visibleTime.end) continue;
                const auto x = static_cast<float>(xForTime(frame.time, graph));
                for (size_t note = 0; note < frame.energy.size(); ++note)
                {
                    if (frame.energy[note] < 0.17f) continue;
                    g.setColour(mint.withAlpha(frame.energy[note] * 0.92f));
                    g.fillRect(x, graph.getBottom() - (note + 1) * noteHeight, width, std::max(1.0f, noteHeight - 0.5f));
                }
            }
        }
        if (cursor >= visibleTime.start && cursor <= visibleTime.end)
        {
            g.setColour(text.withAlpha(0.72f));
            g.drawVerticalLine(juce::roundToInt(xForTime(cursor, graph)),
                               static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
        }
    }
    const auto footer = area.withY(graph.getBottom()).withHeight(16);
    caption(g, juce::String(visibleTime.start, 1) + " s", footer.withWidth(52), secondary, 9);
    caption(g, juce::String(visibleTime.end, 1) + " s", footer.withLeft(footer.getRight() - 52), secondary, 9);
}

void MasterVisualizer::drawAnalyzerStatus(juce::Graphics& g, juce::Rectangle<int> area, const char* empty) const
{
    caption(g, loading ? tr("Analyzing audio...") : analyzerStatus.isNotEmpty() ? analyzerStatus : tr(empty),
            area.reduced(2), secondary, 11);
}

void MasterVisualizer::drawSections(juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (!rendered || rendered->sections.empty()) return drawAnalyzerStatus(g, area, "No named song sections");
    const auto graph = sectionBounds(area);
    if (graph.isEmpty()) return;
    caption(g, "LUFS-I   /   LRA   /   dBTP", area.withHeight(14), secondary, 9);
    auto rows = graph;
    const auto number = [](std::optional<double> value) {
        return value && std::isfinite(*value) ? juce::String(*value, 1) : juce::String::fromUTF8("—");
    };
    for (int i = 0; i < sectionRowCount(graph); ++i)
    {
        const auto& section = rendered->sections[sectionOffset(graph) + i];
        const auto row = rows.removeFromTop(sectionRowHeight).reduced(1, 1);
        const auto active = cursor >= section.marker.time && cursor < section.marker.end.value_or(cursor);
        glass(g, row.toFloat(), active ? warm : mint);
        auto content = row.reduced(4, 1);
        auto title = content.removeFromTop(11);
        caption(g, section.marker.name, title, active ? warm : colourPalettes.front().foreground, 11);
        const auto& meter = section.loudness;
        caption(g, number(meter.integrated) + "   /   " + number(meter.range) + "   /   " + number(meter.truePeak),
                content, meter.truePeak >= 0.0 ? red : colourPalettes.front().secondary, 12);
    }
}
}
