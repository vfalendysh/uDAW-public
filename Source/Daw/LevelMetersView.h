#pragma once

#include "TimelineControls.h"

namespace studio
{
class LevelMetersView final : public juce::Component
{
public:
    LevelMetersView()
    {
        styleButton(clear);
        clear.onClick = [this] { if (clearClipping) clearClipping(); };
        viewport.setViewedComponent(&rows, false);
        viewport.setScrollBarsShown(true, false);
        addAndMakeVisible(clear);
        addAndMakeVisible(viewport);
        setSize(460, 320);
    }

    void updateTracks(const Arrangement& project)
    {
        rows.names.clear();
        for (const auto& track : project.tracks)
            rows.names.add(track.name);
        resized();
        rows.repaint();
    }

    void updateLevels(const Meters& levels)
    {
        rows.trails.resize(levels.tracks.size() + 1);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto advance = [&](size_t index, const TrackLevels& level) {
            rows.trails[index].advance({meterFraction(level.stereo ? level.peaks[0] : level.maximum()),
                                        meterFraction(level.peaks[1])}, meterAppearance.effect, now);
        };
        advance(0, levels.master);
        for (size_t i = 0; i < levels.tracks.size(); ++i) advance(i + 1, levels.tracks[i]);
        rows.levels = levels;
        clear.setEnabled(levels.clipped);
        rows.repaint();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        clear.setBounds(area.removeFromTop(26).removeFromRight(104));
        area.removeFromTop(8);
        viewport.setBounds(area);
        const auto height = (rows.names.size() + 1) * Rows::rowHeight;
        const auto scrollbar = height > area.getHeight() ? viewport.getScrollBarThickness() : 0;
        rows.setSize(std::max(0, area.getWidth() - scrollbar), height);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    std::function<void()> clearClipping;

private:
    class Rows final : public juce::Component
    {
    public:
        static constexpr int rowHeight = 34;
        juce::StringArray names;
        Meters levels;
        std::vector<MeterTrail> trails;

        void paint(juce::Graphics& g) override
        {
            const auto drawRow = [&](int index, const juce::String& name, const TrackLevels& level, bool master) {
                const auto row = juce::Rectangle<int>(0, index * rowHeight, getWidth(), rowHeight);
                if (!row.intersects(g.getClipBounds()))
                    return;
                g.setColour(master ? masterPanel : background);
                g.fillRect(row.withTrimmedBottom(1));
                auto content = row.reduced(9, 0);
                g.setColour(text);
                g.setFont(juce::FontOptions(13.0f));
                g.drawFittedText(name, content.removeFromLeft(122), juce::Justification::centredLeft, 1);
                const auto peak = level.maximum();
                const bool clipped = master ? levels.clipped : peak >= 1.0f;
                const auto caption = clipped ? tr("Clip") : peak > 0 ?
                    juce::String(juce::Decibels::gainToDecibels(peak), 1) + " dB" : juce::String("-inf dB");
                g.setColour(clipped ? red : secondary);
                g.drawFittedText(caption, content.removeFromRight(65), juce::Justification::centredRight, 1);
                paintLevelGauge(g, content.withSizeKeepingCentre(content.getWidth(), level.stereo ? 15 : 10), level,
                                LevelGaugeStyle::horizontal, 1.0f, {}, static_cast<size_t>(index) < trails.size()
                                    ? trails[static_cast<size_t>(index)].positions : std::array<float, 2>{});
            };
            drawRow(0, tr("Master"), levels.master, true);
            for (int index = 0; index < names.size(); ++index)
            {
                const auto slot = static_cast<size_t>(index);
                drawRow(index + 1, names[index], slot < levels.tracks.size() ? levels.tracks[slot] : TrackLevels{}, false);
            }
        }
    };

    Rows rows;
    juce::Viewport viewport;
    juce::TextButton clear {"Clear Clip"};
};
}
