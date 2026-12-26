#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class OutputControlView final : public juce::Component
{
    using Grid = SettingsPanel;
    using Point = OutputControl::Point;
    using Source = OutputControl::Source;
    using Mix = OutputControl::Mix;
    static constexpr int off = 1, minimumColumnWidth = 160;
    static constexpr int rowStep = Grid::rowHeight + Grid::padding;

    static void configureSlider(ValueHintSlider& slider, FaderLook& look, const juce::String& label, bool bipolar = false)
    {
        Grid::styleParameterSlider(slider, look, label);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 46, Grid::rowHeight);
        slider.setColour(juce::Slider::textBoxTextColourId, text);
        slider.setRange(bipolar ? -100 : 0, 100, 1);
    }

    static int pointId(Point point) { return static_cast<int>(point) + 2; }

    static juce::String pointLabel(Point point, bool shortLabel)
    {
        switch (point)
        {
            case Point::preFader: return shortLabel ? tr("Pre-fader") : tr("Before fader");
            case Point::postFader: return shortLabel ? tr("Post-fader") : tr("After fader");
            case Point::postPan: return shortLabel ? tr("Post-pan") : tr("After fader and pan");
            case Point::preMasterEffects: return shortLabel ? tr("Pre-Master FX") : tr("Before Master effects");
        }
        return {};
    }

    class ConnectionView final : public juce::Component
    {
    public:
        ConnectionView(const juce::String& name, const juce::Uuid& track, const Source* opening)
        {
            Grid::styleLabel(path, {});
            path.setText(name, juce::dontSendNotification);
            Grid::styleLabel(pointTitle, "Signal point");
            Grid::styleLabel(levelTitle, "Level (%)");
            Grid::styleLabel(panTitle, "Balance");
            Grid::styleChoice(point, "Signal point");
            setUiTooltip(point, "Choose where to take the signal from this source.");
            point.addItem(tr("Off"), off);
            for (const auto item : {Point::preFader, Point::postFader, Point::postPan, Point::preMasterEffects})
                if (track.isNull() || item != Point::preMasterEffects)
                    point.addItem(pointLabel(item, false), pointId(item));
            configureSlider(level, look, tr("Level (%)"));
            configureSlider(pan, look, tr("Balance"), true);
            point.setSelectedId(opening ? pointId(opening->point) : off, juce::dontSendNotification);
            level.setValue(opening ? opening->level * 100 : 100, juce::dontSendNotification);
            pan.setValue(opening ? opening->pan * 100 : 0, juce::dontSendNotification);
            const auto publish = [this, track] {
                const auto connected = point.getSelectedId() > off;
                level.setEnabled(connected);
                pan.setEnabled(connected);
                if (changed)
                    changed(connected ? std::optional{Source{track, static_cast<Point>(point.getSelectedId() - 2),
                                static_cast<float>(level.getValue() * .01), static_cast<float>(pan.getValue() * .01)}} : std::nullopt);
            };
            point.onChange = publish;
            level.onValueChange = publish;
            pan.onValueChange = publish;
            publish();
            for (auto* item : std::array<juce::Component*, 7>{&path, &pointTitle, &point, &levelTitle, &level, &panTitle, &pan})
                fields.addAndMakeVisible(*item);
            addAndMakeVisible(fields);
            setSize(436, Grid::heightForRows(4));
        }

        void resized() override
        {
            fields.setBounds(getLocalBounds());
            auto rows = fields.contentBounds();
            path.setBounds(Grid::nextRow(rows));
            point.setBounds(Grid::fieldBounds(Grid::nextRow(rows), pointTitle));
            level.setBounds(Grid::fieldBounds(Grid::nextRow(rows), levelTitle));
            pan.setBounds(Grid::fieldBounds(Grid::nextRow(rows), panTitle));
        }

        void paint(juce::Graphics& g) override { g.fillAll(panel); }
        std::function<void(std::optional<Source>)> changed;

    private:
        FaderLook look;
        Grid fields {"Connection"};
        juce::Label path, pointTitle, levelTitle, panTitle;
        juce::ComboBox point;
        ValueHintSlider level, pan;
    };

    struct MatrixViewport final : juce::Viewport
    {
        std::function<void(juce::Rectangle<int>)> scrolled;
        void visibleAreaChanged(const juce::Rectangle<int>& area) override
        {
            if (scrolled) scrolled(area);
        }
    };

    struct Column
    {
        int first = 0;
        bool online = false;
        juce::String pair;
        juce::Label title;
        ValueHintSlider level;
        juce::OwnedArray<juce::TextButton> cells;
    };

    struct Row
    {
        juce::Uuid track;
        juce::Label label;
    };

public:
#if defined(UDAW_ENABLE_TESTS)
    using TestConnection = ConnectionView;
#endif
    OutputControlView(const Arrangement& project, juce::AudioIODevice* device)
        : OutputControlView(project, device ? HardwareOutputLayout::key(*device) : juce::String{},
                            device ? device->getName() : tr("No playback device"),
                            device ? device->getOutputChannelNames() : juce::StringArray{},
                            device ? device->getActiveOutputChannels() : juce::BigInteger{})
    {}

    OutputControlView(const Arrangement& project, juce::String key, const juce::String& deviceName,
                      const juce::StringArray& names, const juce::BigInteger& active)
        : draft(project.outputControl), deviceKey(std::move(key))
    {
        Grid::styleLabel(deviceLabel, "Playback device");
        Grid::styleLabel(deviceValue, {});
        deviceValue.setText(deviceName, juce::dontSendNotification);
        deviceValue.setTooltip(deviceName);
        Grid::styleLabel(hint, {});
        hint.setColour(juce::Label::textColourId, secondary);
        enabled.setColour(juce::ToggleButton::textColourId, text);
        enabled.setColour(juce::ToggleButton::tickColourId, accent);
        setUiTitle(enabled, enabled.getButtonText());
        for (auto* item : std::array<juce::Component*, 4>{&deviceLabel, &deviceValue, &enabled, &hint})
            devicePanel.addAndMakeVisible(*item);

        addRow(juce::Uuid::null(), tr("Master"));
        for (const auto& track : project.tracks)
            addRow(track.id, track.name);
        Grid::styleLabel(clickTitle, "Metronome");
        sourceLabels.addAndMakeVisible(clickTitle);
        Grid::styleLabel(sourceTitle, "Source");
        Grid::styleLabel(levelTitle, "Output level (%)");
        headerClip.addAndMakeVisible(headers);
        sourceClip.addAndMakeVisible(sourceLabels);
        headerClip.setInterceptsMouseClicks(false, true);
        sourceClip.setInterceptsMouseClicks(false, true);
        viewport.setViewedComponent(&cells, false);
        viewport.setScrollBarsShown(true, true);
        viewport.scrolled = [this](auto area) {
            headers.setTopLeftPosition(-area.getX(), 0);
            sourceLabels.setTopLeftPosition(0, -area.getY());
        };
        for (auto* item : std::array<juce::Component*, 5>{&sourceTitle, &levelTitle, &headerClip, &sourceClip, &viewport})
            matrix.addAndMakeVisible(*item);
        for (int first = 0; first + 1 < std::min(names.size(), OutputControl::maxChannels); first += 2)
            addColumn(first, names[first] + " / " + names[first + 1], active[first] && active[first + 1]);

        page.addAndMakeVisible(devicePanel);
        page.addAndMakeVisible(matrix);
        page.layout = [this](auto area) { layoutPage(area); };
        styleSettingsTabs(tabs);
        tabs.addTab(tr("Outputs"), panel, &page, false);
        addAndMakeVisible(tabs);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        addAndMakeVisible(message);
        message.setColour(juce::Label::textColourId, secondary);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            if (!onApply) return;
            auto applied = draft;
            applied.enabled = enabled.getToggleState();
            const auto error = onApply(std::move(applied));
            if (error.isEmpty()) close();
            else message.setText(error, juce::dontSendNotification);
        };
        enabled.onClick = [this] {
            draft.enabled = enabled.getToggleState();
            if (draft.enabled && draft.device != deviceKey)
            {
                draft.device = deviceKey;
                draft.mixes.clear();
                const auto firstActive = std::find_if(columns.begin(), columns.end(), [](const auto& col) { return col->online; });
                if (firstActive != columns.end())
                    draft.mixes.push_back({(*firstActive)->first, 1.f, true, {Source{}}});
            }
            refresh();
        };
        enabled.setToggleState(draft.enabled && draft.device == deviceKey, juce::dontSendNotification);
        enabled.setEnabled(!columns.empty());
        refresh();
        const auto visibleRows = std::clamp(static_cast<int>(rows.size() + 1), 4, 8);
        const auto width = std::max(600, 8 * Grid::padding + Grid::labelWidth +
            std::min(4, static_cast<int>(columns.size())) * (minimumColumnWidth + Grid::padding));
        const auto deviceRows = hint.getText().isNotEmpty() ? 3 : 2;
        setSize(width, settingsDialogHeight(tabs, Grid::heightForRows(deviceRows) + Grid::padding + Grid::heightForRows(2 + visibleRows)));
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(Grid::padding);
        message.setBounds(layoutSettingsFooter(bounds.removeFromBottom(settingsFooterHeight), cancel, apply));
        tabs.setBounds(bounds.withTrimmedBottom(Grid::padding));
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    std::function<juce::String(OutputControl)> onApply;

private:
    void addRow(const juce::Uuid& track, const juce::String& name)
    {
        auto row = std::make_unique<Row>();
        row->track = track;
        Grid::styleLabel(row->label, {});
        row->label.setText(name, juce::dontSendNotification);
        row->label.setTooltip(name);
        sourceLabels.addAndMakeVisible(row->label);
        rows.push_back(std::move(row));
    }

    void addColumn(int first, const juce::String& names, bool online)
    {
        auto column = std::make_unique<Column>();
        column->first = first;
        column->online = online;
        column->pair = juce::String(first + 1) + juce::String::charToString(0x2013) + juce::String(first + 2);
        Grid::styleLabel(column->title, {});
        column->title.setJustificationType(juce::Justification::centred);
        column->title.setText(column->pair + "   " + (online ? names : tr("Inactive")), juce::dontSendNotification);
        setUiTitle(column->title, tr("Output") + " " + column->pair);
        column->title.setTooltip(names);
        if (!online) column->title.setColour(juce::Label::textColourId, secondary);
        headers.addAndMakeVisible(column->title);
        configureSlider(column->level, look, tr("Output level (%)") + " / " + column->pair);
        column->level.onValueChange = [this, col = column.get()] {
            mixForEdit(col->first).level = static_cast<float>(col->level.getValue() * .01);
        };
        headers.addAndMakeVisible(column->level);
        for (size_t index = 0; index <= rows.size(); ++index)
        {
            const auto isClick = index == rows.size();
            auto* cell = column->cells.add(new juce::TextButton);
            styleButton(*cell);
            const auto name = isClick ? clickTitle.getText() : rows[index]->label.getText();
            setUiTitle(*cell, name + " / " + column->pair);
            if (isClick)
                cell->onClick = [this, col = column.get()] {
                    auto& mix = mixForEdit(col->first);
                    mix.click = !mix.click;
                    refreshCell(*col, rows.size());
                };
            else
                cell->onClick = [this, col = column.get(), index] { showConnection(*col, index); };
            cells.addAndMakeVisible(*cell);
        }
        columns.push_back(std::move(column));
    }

    auto findMix(int first)
    {
        return std::find_if(draft.mixes.begin(), draft.mixes.end(), [&](const auto& mix) { return mix.firstChannel == first; });
    }

    Mix& mixForEdit(int first)
    {
        const auto mix = findMix(first);
        if (mix != draft.mixes.end()) return *mix;
        draft.mixes.push_back({first, 1.f, false, {}});
        return draft.mixes.back();
    }

    static auto findSource(Mix& mix, const juce::Uuid& track)
    {
        return std::find_if(mix.sources.begin(), mix.sources.end(), [&](const auto& source) { return source.track == track; });
    }

    void refreshCell(Column& column, size_t index)
    {
        const auto mix = findMix(column.first);
        auto* cell = column.cells[static_cast<int>(index)];
        auto caption = tr("Off");
        auto detail = caption;
        bool connected = false;
        if (mix != draft.mixes.end() && draft.device == deviceKey)
        {
            if (index == rows.size())
            {
                connected = mix->click;
                if (connected) detail = caption = tr("On");
            }
            else if (const auto source = findSource(*mix, rows[index]->track); source != mix->sources.end())
            {
                connected = true;
                const auto amount = juce::String(juce::roundToInt(source->level * 100)) + "%";
                caption = pointLabel(source->point, true) + "  " + amount;
                detail = pointLabel(source->point, false) + " / " + amount + " / " + tr("Balance") +
                         " " + juce::String(juce::roundToInt(source->pan * 100));
            }
        }
        cell->setButtonText(caption);
        const auto active = connected && column.online;
        cell->setColour(juce::TextButton::buttonColourId, active ? interfaceColours.active : panel);
        cell->setColour(juce::TextButton::textColourOffId, active ? text : secondary);
        cell->setTooltip(cell->getTitle() + " / " + detail);
    }

    void refresh()
    {
        const auto editing = enabled.getToggleState();
        matrix.setEnabled(editing);
        const auto unavailable = columns.empty();
        const auto inactive = std::any_of(columns.begin(), columns.end(), [](const auto& column) { return !column->online; });
        hint.setText(unavailable ? tr("No stereo output pairs are available.")
                     : !draft.device.isEmpty() && draft.device != deviceKey ? tr("Saved mixes belong to another playback device.")
                     : inactive ? tr("Enable inactive pairs on the Playback tab in Settings.")
                     : juce::String{}, juce::dontSendNotification);
        for (auto& column : columns)
        {
            const auto mix = findMix(column->first);
            column->level.setValue(mix == draft.mixes.end() || draft.device != deviceKey ? 100 : mix->level * 100,
                                   juce::dontSendNotification);
            for (size_t index = 0; index <= rows.size(); ++index) refreshCell(*column, index);
        }
        if (page.getWidth() > 0) page.resized();
    }

    void showConnection(Column& column, size_t index)
    {
        const auto& row = *rows[index];
        const auto mix = findMix(column.first);
        const Source* opening = nullptr;
        if (mix != draft.mixes.end())
            if (const auto source = findSource(*mix, row.track); source != mix->sources.end())
                opening = &*source;
        auto view = std::make_unique<ConnectionView>(row.label.getText() + " / " + tr("Output") + " " + column.pair, row.track, opening);
        view->changed = [safe = juce::Component::SafePointer<OutputControlView>(this), col = &column, index, track = row.track]
                        (std::optional<Source> source) {
            if (auto* owner = safe.getComponent())
            {
                auto& target = owner->mixForEdit(col->first);
                const auto existing = findSource(target, track);
                if (!source)
                {
                    if (existing != target.sources.end()) target.sources.erase(existing);
                }
                else if (existing != target.sources.end())
                    *existing = *source;
                else
                    target.sources.push_back(*source);
                owner->refreshCell(*col, index);
            }
        };
        const auto* anchor = column.cells[static_cast<int>(index)];
        juce::CallOutBox::launchAsynchronously(std::move(view), getLocalArea(anchor, anchor->getLocalBounds()), this);
    }

    void layoutPage(juce::Rectangle<int> area)
    {
        const auto showHint = hint.getText().isNotEmpty();
        devicePanel.setBounds(area.removeFromTop(Grid::heightForRows(showHint ? 3 : 2)));
        auto fields = devicePanel.contentBounds();
        deviceValue.setBounds(Grid::fieldBounds(Grid::nextRow(fields), deviceLabel));
        enabled.setBounds(Grid::nextRow(fields));
        hint.setBounds(showHint ? Grid::nextRow(fields) : juce::Rectangle<int>{});

        area.removeFromTop(Grid::padding);
        matrix.setBounds(area);
        area = matrix.contentBounds();
        auto titles = area.removeFromTop(2 * rowStep - Grid::padding);
        sourceTitle.setBounds(titles.withWidth(Grid::labelWidth).withHeight(Grid::rowHeight));
        levelTitle.setBounds(sourceTitle.getBounds().translated(0, rowStep));
        titles.removeFromLeft(Grid::labelWidth + Grid::padding);
        area.removeFromTop(Grid::padding);
        auto legend = area.removeFromLeft(Grid::labelWidth);
        area.removeFromLeft(Grid::padding);
        viewport.setBounds(area);
        const auto count = static_cast<int>(columns.size());
        const auto height = static_cast<int>(rows.size() + 1) * rowStep - Grid::padding;
        const auto minimumWidth = count * (minimumColumnWidth + Grid::padding) - Grid::padding;
        const auto scrollbar = viewport.getScrollBarThickness();
        const auto needsVertical = height > area.getHeight() ||
            (minimumWidth > area.getWidth() && height > area.getHeight() - scrollbar);
        const auto available = area.getWidth() - (needsVertical ? scrollbar : 0);
        const auto width = count > 0 ? std::max(minimumColumnWidth, (available - (count - 1) * Grid::padding) / count) : 0;
        const auto extent = count > 0 ? count * (width + Grid::padding) - Grid::padding : 0;
        cells.setSize(extent, height);
        const auto visible = viewport.getViewArea();
        headerClip.setBounds(titles.withWidth(std::max(0, available)));
        sourceClip.setBounds(legend.withHeight(extent > available ? std::max(0, legend.getHeight() - scrollbar) : legend.getHeight()));
        headers.setBounds(-visible.getX(), 0, extent, titles.getHeight());
        sourceLabels.setBounds(0, -visible.getY(), legend.getWidth(), height);
        for (size_t index = 0; index < rows.size(); ++index)
            rows[index]->label.setBounds(0, static_cast<int>(index) * rowStep, legend.getWidth(), Grid::rowHeight);
        clickTitle.setBounds(0, static_cast<int>(rows.size()) * rowStep, legend.getWidth(), Grid::rowHeight);
        for (int index = 0; index < count; ++index)
        {
            auto& column = *columns[static_cast<size_t>(index)];
            const auto x = index * (width + Grid::padding);
            column.title.setBounds(x, 0, width, Grid::rowHeight);
            column.level.setBounds(x, rowStep, width, Grid::rowHeight);
            for (int row = 0; row < column.cells.size(); ++row)
                column.cells[row]->setBounds(x, row * rowStep, width, Grid::rowHeight);
        }
    }

    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }

    OutputControl draft;
    juce::String deviceKey;
    FaderLook look;
    Grid devicePanel {"Device"}, matrix {"Routing"};
    juce::Label deviceLabel, deviceValue, hint, sourceTitle, levelTitle, clickTitle, message;
    juce::ToggleButton enabled {tr("Enable advanced output control")};
    juce::Component headerClip, headers, sourceClip, sourceLabels, cells;
    MatrixViewport viewport;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<std::unique_ptr<Column>> columns;
    SettingsPage page {"Output Control", "Route sources to the physical output pairs on your playback device.", TrackBadge::headphones, 2};
    juce::TextButton cancel {tr("Cancel")}, apply {tr("Apply")};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
};
}
