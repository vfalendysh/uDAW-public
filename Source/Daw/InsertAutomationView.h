#pragma once

#include "SoundToolViews.h"

namespace studio
{
class InsertAutomationView final : public SoundToolView
{
    using Grid = SettingsPanel;

    class Graph final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        Graph() { setUiTitle(*this, "Parameter envelope"); }
        void paint(juce::Graphics& g) override
        {
            const auto frame = getLocalBounds().toFloat();
            g.setColour(panel);
            g.fillRoundedRectangle(frame, 6);
            const auto area = frame.reduced(Grid::padding);
            g.setColour(grid);
            for (int i = 0; i <= 4; ++i)
                g.drawHorizontalLine(juce::roundToInt(area.getY() + i * area.getHeight() / 4), area.getX(), area.getRight());
            if (!lane || lane->points.empty()) return;
            const auto x = [&](double at) { return area.getX() + static_cast<float>(at / end) * area.getWidth(); };
            const auto y = [&](float value) { return area.getBottom() - value * area.getHeight(); };
            juce::Path line;
            line.startNewSubPath(area.getX(), y(lane->points.front().value));
            for (int pixel = 1; pixel <= static_cast<int>(area.getWidth()); ++pixel)
            {
                const auto fraction = pixel / static_cast<double>(area.getWidth());
                line.lineTo(x(fraction * end), y(lane->valueAt(fraction * end)));
            }
            g.setColour(lane->enabled ? accent : secondary);
            g.strokePath(line, juce::PathStrokeType(1.5f));
            for (const auto& point : lane->points)
                g.fillEllipse(x(point.time) - 3.0f, y(point.value) - 3.0f, 6.0f, 6.0f);
        }
        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!edit || !event.mods.isLeftButtonDown()) return;
            const auto area = getLocalBounds().reduced(Grid::padding);
            if (!area.contains(event.getPosition())) return;
            edit(end * (event.position.x - area.getX()) / area.getWidth(),
                1.0 - (event.position.y - area.getY()) / area.getHeight());
        }
        const PluginAutomation* lane = nullptr;
        double end = 1;
        std::function<void(double, double)> edit;
    };

public:
    InsertAutomationView(const PluginSlot& slot, double playhead, double duration)
        : SoundToolView("Plug-in automation", "Set how an insert parameter changes over the timeline.",
                        TrackBadge::effects, "Parameter envelope"), fields(slot.live->automatableParameters()),
          automation(slot.automation), initial(std::clamp(playhead, 0.0, Session::maxTime)),
          visibleEnd(std::clamp(duration, 1.0, Session::maxTime))
    {
        for (size_t i = 0; i < fields.size(); ++i)
            parameter.addItem(fields[i].name, static_cast<int>(i) + 1);
        Grid::styleChoice(parameter, "Parameter");
        Grid::styleChoice(curve, "Curve");
        Grid::styleChoice(points, "Point");
        configureChoice(curve, std::array{"Linear", "Stepped", "Smooth"}, 0);
        configureSlider(time, 0, Session::maxTime, 0.001, initial);
        configureSlider(value, 0, 100, 0.1, 50);
        addRow(parameterLabel, parameter, "Parameter");
        addRow(curveLabel, curve, "Curve");
        addRow(pointsLabel, points, "Point");
        addRow(timeLabel, time, "Time (seconds)");
        addRow(valueLabel, value, "Value (%)");
        setUiCaption(enabled, "Enable parameter automation");
        enabled.setColour(juce::ToggleButton::textColourId, text);
        enabled.setColour(juce::ToggleButton::tickColourId, accent);
        panelContent.addAndMakeVisible(enabled);
        panelContent.addAndMakeVisible(graph);
        for (auto* button : {&playheadButton, &add, &remove})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        setUiTooltip(graph, "Click to add a point at this time and value.");
        graph.edit = [this](double at, double amount) {
            time.setValue(at, juce::dontSendNotification);
            value.setValue(amount * 100, juce::dontSendNotification);
            setPoint();
        };
        parameter.onChange = [this] { loadParameter(); };
        curve.onChange = [this] {
            if (auto* lane = current()) lane->shape = static_cast<AutomationShape>(curve.getSelectedId() - 1);
            graph.repaint();
        };
        enabled.onClick = [this] {
            if (auto* lane = current()) lane->enabled = enabled.getToggleState();
            graph.repaint();
        };
        points.onChange = [this] { loadPoint(); };
        playheadButton.onClick = [this] {
            time.setValue(initial, juce::dontSendNotification);
            points.setSelectedId(0, juce::dontSendNotification);
            remove.setEnabled(false);
        };
        add.onClick = [this] { setPoint(); };
        remove.onClick = [this] {
            auto* lane = current();
            const auto point = points.getSelectedId() - 1;
            if (!lane || !juce::isPositiveAndBelow(point, lane->points.size())) return;
            lane->points.erase(lane->points.begin() + point);
            std::erase_if(automation, [](const auto& item) { return item.points.empty(); });
            refreshPoints(0);
        };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, parameterLabel, parameter);
            placeRow(area, curveLabel, curve);
            enabled.setBounds(Grid::nextRow(area));
            graph.setBounds(area.removeFromTop(graphHeight));
            area.removeFromTop(Grid::padding);
            placeRow(area, pointsLabel, points);
            placeRow(area, timeLabel, time);
            placeRow(area, valueLabel, value);
            auto buttons = Grid::nextRow(area);
            playheadButton.setBounds(buttons.removeFromLeft(100));
            remove.setBounds(buttons.removeFromRight(104));
            buttons.removeFromRight(Grid::padding);
            add.setBounds(buttons.removeFromRight(100));
        };
        apply = [this] { return validPluginAutomation(automation) && onApply && onApply(automation); };
        if (!fields.empty()) parameter.setSelectedId(1, juce::dontSendNotification);
        loadParameter();
        const auto height = 7 * (Grid::rowHeight + Grid::padding) + graphHeight;
        setPreferredContentSize(600, height, height);
    }

    std::function<bool(std::vector<PluginAutomation>)> onApply;

private:
    PluginAutomation* current()
    {
        const auto index = parameter.getSelectedId() - 1;
        if (!juce::isPositiveAndBelow(index, fields.size())) return nullptr;
        const auto found = std::find_if(automation.begin(), automation.end(), [&](const auto& item) {
            return item.id == fields[static_cast<size_t>(index)].id;
        });
        return found == automation.end() ? nullptr : &*found;
    }

    void loadParameter()
    {
        const auto index = parameter.getSelectedId() - 1;
        const auto* lane = current();
        curve.setSelectedId(lane ? static_cast<int>(lane->shape) + 1 : 1, juce::dontSendNotification);
        enabled.setToggleState(!lane || lane->enabled, juce::dontSendNotification);
        add.setEnabled(juce::isPositiveAndBelow(index, fields.size()));
        time.setValue(initial, juce::dontSendNotification);
        if (add.isEnabled())
            value.setValue(fields[static_cast<size_t>(index)].value * 100, juce::dontSendNotification);
        refreshPoints(0);
    }

    void refreshPoints(int selection)
    {
        const auto* lane = current();
        points.clear(juce::dontSendNotification);
        if (lane)
            for (size_t i = 0; i < lane->points.size(); ++i)
            {
                const auto& point = lane->points[i];
                points.addItem(juce::String(point.time, 3) + " s   /   " + juce::String(point.value * 100, 1) + "%",
                               static_cast<int>(i) + 1);
            }
        points.setSelectedId(selection, juce::dontSendNotification);
        points.setEnabled(lane != nullptr);
        loadPoint();
        graph.lane = lane;
        graph.end = std::min(Session::maxTime, std::max({visibleEnd, initial + 1, lane ? lane->points.back().time : 0.0}));
        graph.repaint();
    }

    void loadPoint()
    {
        const auto index = points.getSelectedId() - 1;
        const auto* lane = current();
        const auto hasPoint = lane && juce::isPositiveAndBelow(index, lane->points.size());
        if (hasPoint)
        {
            const auto& item = lane->points[static_cast<size_t>(index)];
            time.setValue(item.time, juce::dontSendNotification);
            value.setValue(item.value * 100, juce::dontSendNotification);
        }
        remove.setEnabled(hasPoint);
    }

    void setPoint()
    {
        const auto index = parameter.getSelectedId() - 1;
        if (!juce::isPositiveAndBelow(index, fields.size())) return;
        auto* lane = current();
        if (!lane)
        {
            if (automation.size() == PluginAutomation::maxLanes)
            {
                setStatus("This plug-in already has the maximum number of envelopes.");
                return;
            }
            automation.push_back({fields[static_cast<size_t>(index)].id, {},
                                  static_cast<AutomationShape>(curve.getSelectedId() - 1), enabled.getToggleState()});
            lane = &automation.back();
        }
        const AutomationPoint edited {time.getValue(), static_cast<float>(value.getValue() * 0.01)};
        auto point = std::lower_bound(lane->points.begin(), lane->points.end(), edited.time,
            [](const auto& item, double at) { return item.time < at; });
        if (point != lane->points.end() && point->time == edited.time)
            *point = edited;
        else
        {
            if (lane->points.size() == PluginAutomation::maxPoints)
            {
                setStatus("This envelope already has the maximum number of points.");
                return;
            }
            point = lane->points.insert(point, edited);
        }
        setStatus({});
        refreshPoints(static_cast<int>(point - lane->points.begin()) + 1);
    }

    static constexpr int graphHeight = 135;
    std::vector<PluginRuntime::Parameter> fields;
    std::vector<PluginAutomation> automation;
    double initial, visibleEnd;
    Graph graph;
    juce::ComboBox parameter, curve, points;
    juce::Slider time, value;
    juce::Label parameterLabel, curveLabel, pointsLabel, timeLabel, valueLabel;
    juce::ToggleButton enabled;
    juce::TextButton playheadButton {tr("At playhead")}, add {tr("Set point")}, remove {tr("Remove point")};
};

inline void showInsertAutomation(juce::Component& parent, const PluginSlot& slot, double playhead, double duration,
                                 std::function<bool(std::vector<PluginAutomation>)> commit)
{
    if (!slot.live) return;
    auto form = std::make_unique<InsertAutomationView>(slot, playhead, duration);
    const juce::Component::SafePointer<InsertAutomationView> safe(form.get());
    form->onApply = [safe, commit = std::move(commit)](std::vector<PluginAutomation> automation) {
        if (commit(std::move(automation))) return true;
        if (safe) safe->setStatus("The plug-in changed. Reopen automation to try again.");
        return false;
    };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = insertDisplayName(slot) + " — " + tr("Plug-in automation");
    options.dialogBackgroundColour = panel;
    options.content.setOwned(form.release());
    options.componentToCentreAround = &parent;
    options.useNativeTitleBar = true;
    options.escapeKeyTriggersCloseButton = true;
    options.resizable = false;
    options.launchAsync();
}
}
