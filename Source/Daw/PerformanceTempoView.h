#pragma once

#include "PerformanceTempo.h"
#include "PointMenu.h"
#include "SoundToolViews.h"

namespace studio
{
class PerformanceTempoView final : public SoundToolView
{
    class Waveform final : public juce::Component
    {
    public:
        explicit Waveform(PerformanceTempoView& view) : owner(view)
        {
            setWantsKeyboardFocus(true);
            setComponentID("downbeat-graph");
            setUiTitle(*this, "Downbeats");
        }

        void paint(juce::Graphics& graphics) override
        {
            graphics.fillAll(background);
            const auto area = waveformArea();
            const auto& clip = owner.reference;
            const auto& peaks = clip.source->peaks;
            const auto half = area.getHeight() * 0.47f;
            graphics.setColour(secondary);
            if (!peaks.empty())
            {
                for (int x = area.getX(); x < area.getRight(); ++x)
                {
                    const auto sourceTime = clip.in + (timeAt(x) - clip.start);
                    const auto bin = std::min(peaks.size() - 1, static_cast<size_t>(sourceTime / clip.source->duration() * peaks.size()));
                    const auto& peak = peaks[bin];
                    graphics.drawVerticalLine(x, area.getCentreY() - half * std::clamp(peak.high[0], -1.0f, 1.0f),
                                                 area.getCentreY() - half * std::clamp(peak.low[0], -1.0f, 1.0f) + 1);
                }
            }
            const auto mark = [&](double seconds) {
                return area.getX() + juce::roundToInt((seconds - clip.start) / clip.duration() * (area.getWidth() - 1));
            };
            if (!owner.draft.empty() && area.getWidth() > 0)
            {
                const TempoMap map{owner.timing.bpm, owner.timing.meter, owner.draft};
                const auto firstBar = std::max(1, static_cast<int>(std::ceil(map.barAtTime(clip.start) - 1.0e-8)));
                const auto lastBar = static_cast<int>(std::floor(map.barAtTime(clip.end()) + 1.0e-8));
                const auto step = std::max(1, (lastBar - firstBar + 100) / 100);
                graphics.setColour(accent.withAlpha(0.22f));
                for (int bar = firstBar; bar <= lastBar; bar += step)
                    graphics.drawVerticalLine(mark(map.timeAtBar(bar)), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
            }
            for (size_t i = 0; i < owner.anchors.size(); ++i)
            {
                const auto& downbeat = owner.anchors[i];
                const auto x = mark(downbeat.seconds);
                graphics.setColour(i == owner.selected ? accent.brighter(0.35f) : accent);
                graphics.drawVerticalLine(x, static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
                const auto leftSide = x + 45 > area.getRight();
                graphics.drawText(juce::String(downbeat.bar), leftSide ? x - 45 : x + 3, area.getY(), 42, 16,
                                  leftSide ? juce::Justification::centredRight : juce::Justification::centredLeft);
            }
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            dragging = false;
            const auto area = waveformArea();
            if (!area.contains(event.getPosition())) return;
            const auto seconds = timeAt(event.x);
            const auto margin = owner.reference.duration() * 7 / std::max(1, area.getWidth() - 1);
            const auto& anchors = owner.anchors;
            const auto found = std::find_if(anchors.begin(), anchors.end(), [&](const auto& anchor) {
                return std::abs(anchor.seconds - seconds) <= margin;
            });
            if (found != anchors.end())
            {
                owner.selected = static_cast<size_t>(found - anchors.begin());
                owner.refresh();
                grabKeyboardFocus();
                if (event.mods.isPopupMenu()) showPointMenu(event.getPosition());
                else dragging = event.mods.isLeftButtonDown();
            }
            else if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && anchors.size() < 128)
            {
                owner.addDownbeat(seconds);
                grabKeyboardFocus();
            }
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (dragging) owner.moveSelected(timeAt(event.x));
        }

        void mouseUp(const juce::MouseEvent&) override { dragging = false; }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (owner.selected >= owner.anchors.size()) return false;
            if (isContextMenuKey(key))
            {
                const auto area = waveformArea();
                const auto fraction = (owner.anchors[owner.selected].seconds - owner.reference.start) / owner.reference.duration();
                showPointMenu({area.getX() + juce::roundToInt(fraction * (area.getWidth() - 1)), area.getCentreY()});
            }
            else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
                owner.removeSelected();
            else return false;
            return true;
        }

    private:
        void showPointMenu(juce::Point<int> at)
        {
            dragging = false;
            const auto index = owner.selected;
            const auto point = owner.anchors[index];
            pointMenu::show(*this, at, "Edit", true, "Remove downbeat", [index, point](Waveform& wave, pointMenu::Action action) {
                auto& view = wave.owner;
                if (index != view.selected || index >= view.anchors.size()
                    || view.anchors[index].seconds != point.seconds || view.anchors[index].bar != point.bar) return;
                if (action == pointMenu::Action::remove) view.removeSelected();
                else view.barNumber.showTextBox();
            });
        }

        juce::Rectangle<int> waveformArea() const { return getLocalBounds().reduced(SettingsPanel::padding, 5); }
        double timeAt(int x) const
        {
            const auto area = waveformArea();
            return owner.reference.start + owner.reference.duration() *
                std::clamp(static_cast<double>(x - area.getX()) / std::max(1, area.getWidth() - 1), 0.0, 1.0);
        }
        PerformanceTempoView& owner;
        bool dragging = false;
    };

public:
    PerformanceTempoView(Clip source, TempoMap current)
        : SoundToolView("Tempo from performance", "Mark downbeats on the waveform, then preview the click.",
                        TrackBadge::waveform, "Downbeats"), reference(std::move(source)), wave(*this)
    {
        timing.update(current);
        configureSlider(barNumber, 1, 40000, 1, 1);
        configureSlider(offset, 0, reference.duration(), 0.0001, 0);
        addRow(barLabel, barNumber, "Bar number");
        addRow(timeLabel, offset, "Seconds from clip start");
        panelContent.addAndMakeVisible(wave);
        for (auto* button : {&preview, &stop, &remove})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        preview.onClick = [this] {
            if (onPreview && !draft.empty())
                onPreview(draft, anchors[selected].seconds < reference.end() - 0.1 ? anchors[selected].seconds : anchors.front().seconds);
        };
        stop.onClick = [this] { if (stopPreview) stopPreview(); refresh(); };
        remove.onClick = [this] { removeSelected(); };
        barNumber.onValueChange = [this] {
            if (selected < anchors.size()) anchors[selected].bar = juce::roundToInt(barNumber.getValue());
            refresh();
        };
        offset.onValueChange = [this] {
            moveSelected(reference.start + offset.getValue());
        };
        apply = [this] { return !draft.empty() && onApply && onApply(anchors); };
        layout = [this](juce::Rectangle<int> area) {
            const auto controlsHeight = 3 * (SettingsPanel::rowHeight + SettingsPanel::padding);
            wave.setBounds(area.removeFromTop(std::max(90, area.getHeight() - controlsHeight)));
            area.removeFromTop(SettingsPanel::padding);
            placeRow(area, barLabel, barNumber);
            placeRow(area, timeLabel, offset);
            auto actions = SettingsPanel::nextRow(area);
            for (auto* button : {&preview, &stop, &remove})
            {
                button->setBounds(actions.removeFromLeft(125));
                actions.removeFromLeft(SettingsPanel::padding);
            }
        };
        setPreferredContentSize(680, 270, 198);
        refresh();
    }

    ~PerformanceTempoView() override { if (stopPreview) stopPreview(); }

    std::function<bool(std::span<const PerformanceDownbeat>)> onApply;
    std::function<void(std::vector<TempoChange>, double)> onPreview;
    std::function<void()> stopPreview;

private:
    void addDownbeat(double seconds)
    {
        const auto at = std::lower_bound(anchors.begin(), anchors.end(), seconds,
            [](const auto& anchor, double time) { return anchor.seconds < time; });
        const auto first = at == anchors.begin() ? (seconds > 1.0e-6 ? 2 : 1) : std::prev(at)->bar + 1;
        const auto last = at == anchors.end() ? 40000 : at->bar - 1;
        const auto estimated = std::clamp(juce::roundToInt(timing.map().barAtTime(seconds)), 1, 40000);
        selected = static_cast<size_t>(at - anchors.begin());
        anchors.insert(at, {first <= last ? std::clamp(estimated, first, last) : estimated, seconds});
        refresh();
    }

    void moveSelected(double seconds)
    {
        if (selected >= anchors.size()) return;
        const auto minimum = selected == 0 ? reference.start : anchors[selected - 1].seconds + 0.0001;
        const auto maximum = selected + 1 == anchors.size() ? reference.end() : anchors[selected + 1].seconds - 0.0001;
        if (minimum <= maximum) anchors[selected].seconds = std::clamp(seconds, minimum, maximum);
        refresh();
    }

    void removeSelected()
    {
        if (selected >= anchors.size()) return;
        anchors.erase(anchors.begin() + static_cast<ptrdiff_t>(selected));
        if (selected >= anchors.size()) selected = 0;
        refresh();
    }

    void refresh()
    {
        draft.clear();
        const auto issue = fitPerformanceTempo(timing.map(), anchors, draft);
        const auto active = selected < anchors.size();
        if (active)
        {
            barNumber.setValue(anchors[selected].bar, juce::dontSendNotification);
            offset.setValue(anchors[selected].seconds - reference.start, juce::dontSendNotification);
        }
        for (auto* slider : {&barNumber, &offset}) slider->setEnabled(active);
        remove.setEnabled(active);
        preview.setEnabled(issue.isEmpty());
        done.setEnabled(issue.isEmpty());
        setStatus(issue);
        wave.repaint();
    }

    Clip reference;
    TempoDisplay timing;
    std::vector<PerformanceDownbeat> anchors;
    size_t selected = 0;
    std::vector<TempoChange> draft;
    Waveform wave;
    juce::Label barLabel, timeLabel;
    juce::Slider barNumber, offset;
    juce::TextButton preview {"Preview click"}, stop {"Stop preview"}, remove {"Remove downbeat"};
};
}
