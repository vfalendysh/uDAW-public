#pragma once

#include "Session.h"
#include "TimelineControls.h"
#include <map>
#include <optional>
#include <tuple>

namespace studio
{
class ArrangementNavigator final : public juce::Component, private juce::ListBoxModel
{
public:
    struct Row
    {
        int track;
        juce::String name;
        juce::Colour colour;
        bool group;
        bool operator==(const Row&) const = default;
    };

    ArrangementNavigator()
    {
        setUiCaption(mapTitle, "Song minimap");
        setUiCaption(trackTitle, "Track navigator");
        for (auto* title : {&mapTitle, &trackTitle})
        {
            styleChannelTitle(*title);
            addAndMakeVisible(*title);
        }
        setUiTitle(list, "Track navigator");
        setUiTooltip(map, "Click or drag to jump through the song.");
        list.setRowHeight(27);
        list.setColour(juce::ListBox::backgroundColourId, background);
        addAndMakeVisible(list);
        addAndMakeVisible(map);
        map.jump = [this](double time) { if (jump) jump(time); };
    }

    ~ArrangementNavigator() override { list.setModel(nullptr); }

    void update(const Arrangement& project, std::vector<Row> rows, int selected)
    {
        const juce::ScopedValueSetter<bool> syncing(updating, true);
        if (tracks != rows)
        {
            tracks = std::move(rows);
            list.updateContent();
        }
        const auto found = std::find_if(tracks.begin(), tracks.end(),
            [selected](const Row& row) { return row.track == selected; });
        if (found == tracks.end()) list.deselectAllRows();
        else list.selectRow(static_cast<int>(found - tracks.begin()), false, true);
        list.repaint();
        map.setProject(project);
    }

    void setView(double start, double end, double playhead) { map.setView(start, end, playhead); }

    void resized() override
    {
        auto content = getLocalBounds().reduced(SettingsGrid::padding);
        mapTitle.setBounds(content.removeFromTop(24));
        map.setBounds(content.removeFromTop(std::clamp(content.getHeight() / 3, 48, 140)));
        content.removeFromTop(SettingsGrid::padding);
        trackTitle.setBounds(content.removeFromTop(24));
        list.setBounds(content);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel);
        g.setColour(grid);
        g.fillRect(0, 0, 1, getHeight());
    }

    std::function<void(int)> select;
    std::function<void(double)> jump;

private:
    using ClipPalette = std::tuple<juce::Colour, float, float, float>;
    static ClipPalette currentPalette()
    {
        return {secondary, interfaceColours.trackGamma, interfaceColours.trackSaturation, interfaceColours.trackGreenShift};
    }

public:
    class Minimap final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Minimap(bool labels = false) : showLabels(labels) {}

        bool isCurrent(uint64_t projectRevision) const
        {
            return revision == projectRevision && clipPalette == currentPalette();
        }

        void setProject(const Arrangement& project)
        {
            if (isCurrent(project.revision)) return;
            revision = project.revision;
            clipPalette = currentPalette();
            spans.clear();
            markers = project.markers;
            duration = 1;
            rows = std::max(1, static_cast<int>(project.tracks.size()));
            const auto add = [&](int row, double start, double end, bool muted) {
                if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return;
                spans.push_back({row, start, end, muted ? secondary : trackColour(project.tracks[static_cast<size_t>(row)])});
                duration = std::max(duration, end);
            };
            for (const auto& clip : project.clips) add(clip.track, clip.start, clip.end(), clip.muted);
            std::map<juce::Uuid, int> trackRows;
            for (int i = 0; i < static_cast<int>(project.tracks.size()); ++i)
                trackRows.emplace(project.tracks[static_cast<size_t>(i)].id, i);
            const auto timing = project.timing();
            for (const auto& clip : project.midiClips)
                if (const auto row = trackRows.find(clip.track); row != trackRows.end())
                    add(row->second, timing.midiTimeAtQuarter(clip.beat), timing.midiTimeAtQuarter(clip.end()), clip.muted);
            for (const auto& marker : markers)
                duration = std::max(duration, marker.end.value_or(marker.time));
            if (showLabels)
                std::stable_sort(markers.begin(), markers.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
            repaint();
        }

        void setView(double start, double end, double position)
        {
            if (start == viewStart && end == viewEnd && position == playhead) return;
            const bool resizedView = start != viewStart || end != viewEnd;
            const auto oldX = cursorX(playhead);
            viewStart = start;
            viewEnd = end;
            playhead = position;
            if (resizedView) repaint();
            else if (const auto nextX = cursorX(position); oldX != nextX)
            {
                repaint(oldX, 0, 1, getHeight());
                repaint(nextX, 0, 1, getHeight());
            }
        }

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(background);
            g.fillRoundedRectangle(bounds, 5);
            g.setColour(grid);
            g.drawRoundedRectangle(bounds, 5, 1);
            const auto area = plotArea();
            if (area.isEmpty()) return;
            if (showLabels && spans.empty() && markers.empty())
            {
                g.setColour(secondary);
                g.setFont(juce::FontOptions(12.0f));
                g.drawText(tr("Song overview"), area, juce::Justification::centred);
                return;
            }
            const auto scale = area.getWidth() / duration;
            auto lanes = area;
            if (showLabels && !markers.empty() && area.getHeight() >= 24)
                lanes.removeFromTop(14);
            const auto height = lanes.getHeight() / rows;
            g.saveState();
            g.reduceClipRegion(area.getSmallestIntegerContainer());
            for (const auto& span : spans)
            {
                g.setColour(span.colour);
                g.fillRect(area.getX() + static_cast<float>(span.start * scale), lanes.getY() + span.row * height,
                           std::max(1.0f, static_cast<float>((span.end - span.start) * scale)), std::max(0.75f, height - 1));
            }
            const auto horizontal = [&](double time) {
                return area.getX() + static_cast<float>(std::clamp(time, 0.0, duration) * scale);
            };
            const auto x = horizontal(viewStart);
            auto visible = juce::Rectangle<float>(x, lanes.getY(), std::max(1.0f, horizontal(viewEnd) - x), lanes.getHeight());
            const float radius = showLabels ? std::min(3.0f, 0.5f * std::min(visible.getWidth(), visible.getHeight())) : 0.0f;
            g.setColour(accent.withAlpha(0.13f));
            if (radius > 0.5f) g.fillRoundedRectangle(visible, radius);
            else g.fillRect(visible);
            g.setColour(accent.withAlpha(0.85f));
            if (radius > 0.5f) g.drawRoundedRectangle(visible.reduced(0.5f), radius - 0.5f, 1.0f);
            else g.drawRect(visible, 1);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            for (size_t i = 0; i < markers.size(); ++i)
            {
                const auto left = juce::roundToInt(horizontal(markers[i].time));
                g.setColour(secondary.withAlpha(0.7f));
                g.drawVerticalLine(left, area.getY(), area.getBottom());
                if (lanes.getY() == area.getY()) continue;
                const auto right = juce::roundToInt(i + 1 < markers.size() ? horizontal(markers[i + 1].time) : area.getRight());
                if (right - left < 24) continue;
                g.setColour(text);
                g.drawText(markers[i].name, left + 5, juce::roundToInt(area.getY()), right - left - 8, 13,
                           juce::Justification::centredLeft);
            }
            g.setColour(text);
            g.drawVerticalLine(cursorX(playhead), area.getY(), area.getBottom());
            g.restoreState();
        }

        void mouseDown(const juce::MouseEvent& event) override { mouseDrag(event); }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu()) return;
            const auto area = plotArea();
            if (jump && area.getWidth() > 0)
                jump(duration * std::clamp((event.position.x - area.getX()) / area.getWidth(), 0.0f, 1.0f));
        }

        std::function<void(double)> jump;

    private:
        int cursorX(double time) const
        {
            const auto area = plotArea();
            const auto x = area.getX() + static_cast<float>(std::clamp(time, 0.0, duration) * (area.getWidth() / duration));
            return std::min(juce::roundToInt(area.getRight()) - 1, juce::roundToInt(x));
        }

        juce::Rectangle<float> plotArea() const { return getLocalBounds().toFloat().reduced(4); }
        struct Span { int row; double start, end; juce::Colour colour; };
        std::vector<Span> spans;
        const bool showLabels;
        std::optional<decltype(Arrangement::revision)> revision;
        std::optional<ClipPalette> clipPalette;
        std::vector<TimelineMarker> markers;
        int rows = 1;
        double duration = 1, viewStart = 0, viewEnd = 0, playhead = 0;
    };

private:
    int getNumRows() override { return static_cast<int>(tracks.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(tracks.size()))) return;
        const auto& track = tracks[static_cast<size_t>(row)];
        if (selected) g.fillAll(accent.withAlpha(0.20f));
        g.setColour(track.colour);
        g.fillRoundedRectangle(9.0f, height * 0.5f - 4, 8, 8, 2);
        g.setColour(text);
        g.setFont(juce::FontOptions(13.0f, track.group ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText(track.name, 24, 0, std::max(0, width - 31), height, juce::Justification::centredLeft, 1);
    }
    juce::String getNameForRow(int row) override
    {
        return juce::isPositiveAndBelow(row, static_cast<int>(tracks.size())) ? tracks[static_cast<size_t>(row)].name : juce::String{};
    }
    void selectedRowsChanged(int row) override
    {
        if (!updating && select && juce::isPositiveAndBelow(row, static_cast<int>(tracks.size())))
            select(tracks[static_cast<size_t>(row)].track);
    }
    void listBoxItemClicked(int row, const juce::MouseEvent&) override { selectedRowsChanged(row); }

    std::vector<Row> tracks;
    bool updating = false;
    juce::Label mapTitle, trackTitle;
    Minimap map;
    juce::ListBox list {"Track navigator", this};
};
}
