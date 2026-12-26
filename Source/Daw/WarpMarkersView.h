#pragma once

#include "TimelineControls.h"
#include "PointMenu.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class WarpMarkersView final : public juce::Component
{
    class Wave final : public juce::Component
    {
    public:
        explicit Wave(Clip item) : clip(std::move(item))
        {
            setWantsKeyboardFocus(true);
            setComponentID("warp-graph");
            setUiTitle(*this, "Warp markers");
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(background);
            const auto area = bounds();
            const auto& source = *clip.source;
            const auto* data = source.samples.getReadPointer(0);
            const auto count = source.samples.getNumSamples();
            const auto centre = static_cast<float>(area.getCentreY());
            g.setColour(secondary);
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto from = std::clamp(static_cast<int>((clip.in + time(x)) * source.rate), 0, count - 1);
                const auto to = std::clamp(static_cast<int>((clip.in + time(x + 1)) * source.rate), from + 1, count);
                auto range = juce::Range<float>{};
                const auto bins = static_cast<int>(source.peaks.size());
                if (bins > 0 && (to - from) * static_cast<int64_t>(bins) > count)
                {
                    const auto first = static_cast<int>(static_cast<int64_t>(from) * bins / count);
                    const auto past = static_cast<int>((static_cast<int64_t>(to) * bins + count - 1) / count);
                    for (int bin = first; bin < past; ++bin)
                    {
                        const auto& peak = source.peaks[static_cast<size_t>(bin)];
                        range = range.getUnionWith({peak.low[0], peak.high[0]});
                    }
                }
                else
                    range = juce::FloatVectorOperations::findMinAndMax(data + from, to - from);
                const auto half = area.getHeight() * 0.49f;
                g.drawVerticalLine(x, centre - std::clamp(range.getEnd(), -1.0f, 1.0f) * half,
                                   centre - std::clamp(range.getStart(), -1.0f, 1.0f) * half + 1.0f);
            }
            for (const auto hit : transients)
            {
                g.setColour(secondary.withAlpha(0.38f));
                g.drawVerticalLine(pixel(hit), static_cast<float>(area.getY()), static_cast<float>(area.getY() + 9));
            }
            for (size_t i = 0; i < markers.size(); ++i)
            {
                const auto marker = markers[i];
                const auto x = pixel(marker.target);
                g.setColour(static_cast<int>(i) == active ? accent.brighter(0.35f) : accent);
                g.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
                g.fillEllipse(static_cast<float>(x - 3), static_cast<float>(area.getY()), 7, 7);
                g.setColour(accent.withAlpha(0.5f));
                g.drawLine(static_cast<float>(pixel(marker.source)), static_cast<float>(area.getBottom()),
                           static_cast<float>(x), static_cast<float>(area.getBottom() - 9), 1.0f);
            }
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            dragging = false;
            for (int i = 0; i < static_cast<int>(markers.size()); ++i)
                if (std::abs(pixel(markers[static_cast<size_t>(i)].target) - event.x) <= 6)
                {
                    active = i;
                    grabKeyboardFocus();
                    repaint();
                    if (event.mods.isPopupMenu()) showPointMenu(event.getPosition());
                    else dragging = event.mods.isLeftButtonDown();
                    return;
                }
            if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu() || markers.size() >= 128)
                return;
            auto at = time(event.x);
            for (const auto hit : transients)
                if (std::abs(pixel(hit) - event.x) <= 6)
                {
                    at = hit;
                    break;
                }
            const auto next = std::lower_bound(markers.begin(), markers.end(), at,
                [](WarpPoint point, double value) { return point.source < value; });
            const auto low = next == markers.begin() ? WarpPoint{} : *std::prev(next);
            const auto high = next == markers.end() ? WarpPoint{clip.duration(), clip.duration()} : *next;
            constexpr double margin = 0.025;
            if (at - low.source < margin || high.source - at < margin ||
                at - low.target < margin || high.target - at < margin)
                return;
            active = static_cast<int>(next - markers.begin());
            markers.insert(next, {at, at});
            dragging = true;
            grabKeyboardFocus();
            repaint();
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!dragging || active < 0) return;
            const auto [low, high] = targetLimits();
            if (low < high)
                markers[static_cast<size_t>(active)].target = std::clamp(time(event.x), low, high);
            repaint();
        }

        void mouseUp(const juce::MouseEvent&) override { dragging = false; }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (active < 0) return false;
            if (isContextMenuKey(key))
                showPointMenu({pixel(markers[static_cast<size_t>(active)].target), bounds().getY()});
            else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
                removeMarker();
            else return false;
            return true;
        }

        std::vector<double> transients;
        std::vector<WarpPoint> markers;

    private:
        void removeMarker()
        {
            dragging = false;
            markers.erase(markers.begin() + active);
            active = -1;
            repaint();
        }

        bool canReset() const
        {
            const auto& point = markers[static_cast<size_t>(active)];
            const auto [low, high] = targetLimits();
            return point.source != point.target && point.source >= low && point.source <= high;
        }

        void showPointMenu(juce::Point<int> at)
        {
            dragging = false;
            const auto index = static_cast<size_t>(active);
            const auto point = markers[index];
            pointMenu::show(*this, at, "Reset", canReset(), "Remove marker", [index, point](Wave& wave, pointMenu::Action action) {
                if (index != static_cast<size_t>(wave.active) || index >= wave.markers.size()
                    || wave.markers[index].source != point.source || wave.markers[index].target != point.target) return;
                if (action == pointMenu::Action::remove) wave.removeMarker();
                else if (wave.canReset())
                {
                    wave.markers[index].target = point.source;
                    wave.repaint();
                }
            });
        }

        std::pair<double, double> targetLimits() const
        {
            const auto& point = markers[static_cast<size_t>(active)];
            const auto left = active == 0 ? WarpPoint{} : markers[static_cast<size_t>(active - 1)];
            const auto right = static_cast<size_t>(active + 1) == markers.size()
                ? WarpPoint{clip.duration(), clip.duration()} : markers[static_cast<size_t>(active + 1)];
            const auto min = std::max(left.target + (point.source - left.source) * 0.25,
                                      right.target - (right.source - point.source) * 4.0);
            const auto max = std::min(left.target + (point.source - left.source) * 4.0,
                                      right.target - (right.source - point.source) * 0.25);
            return {min, max};
        }

        juce::Rectangle<int> bounds() const { return getLocalBounds().reduced(10); }
        int pixel(double value) const
        {
            return bounds().getX() + juce::roundToInt(value / clip.duration() * (bounds().getWidth() - 1));
        }
        double time(int x) const
        {
            const auto area = bounds();
            return clip.duration() * std::clamp(static_cast<double>(x - area.getX()) / std::max(1, area.getWidth() - 1), 0.0, 1.0);
        }

        Clip clip;
        int active = -1;
        bool dragging = false;
    };

public:
    explicit WarpMarkersView(Clip clip)
        : wave(std::move(clip))
    {
        frame.addAndMakeVisible(wave);
        page.addAndMakeVisible(frame);
        page.layout = [this](juce::Rectangle<int> area) {
            frame.setBounds(area);
            wave.setBounds(frame.contentBounds());
        };
        addAndMakeVisible(page);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        apply.onClick = [this] { if (onApply) onApply(wave.markers); close(); };
        cancel.onClick = [this] { close(); };
        setSize(640, 300);
    }

    void setTransients(std::vector<double> found) { wave.transients = std::move(found); wave.repaint(); }
    std::function<void(std::vector<WarpPoint>)> onApply;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + SettingsPanel::padding);
        layoutSettingsFooter(footer.withTrimmedBottom(SettingsPanel::padding).reduced(SettingsPanel::padding, 0),
                             cancel, apply);
        page.setBounds(area);
    }

private:
    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }

    SettingsPage page {"Warp markers", "Click to pin, drag to move, or right-click for marker options.", TrackBadge::waveform, 5};
    SettingsPanel frame {"Waveform"};
    Wave wave;
    juce::TextButton cancel {"Cancel"}, apply {"Apply"};
};
}
