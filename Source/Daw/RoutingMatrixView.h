#pragma once

#include "SoundToolViews.h"

namespace studio
{
class RoutingMatrixView final : public SoundToolView
{
    using Grid = SettingsPanel;

    class SendView final : public SoundToolView
    {
    public:
        SendView(const juce::String& source, const juce::String& destination, bool direct, const BusSend& send)
            : SoundToolView("Bus connection", "Set the main output and send for this connection.", TrackBadge::effects, "Connection")
        {
            Grid::styleLabel(path, {});
            path.setText(source + " → " + destination, juce::dontSendNotification);
            panelContent.addAndMakeVisible(path);
            setUiCaption(output, "Use as main output");
            output.setColour(juce::ToggleButton::textColourId, text);
            output.setColour(juce::ToggleButton::tickColourId, accent);
            output.setToggleState(direct, juce::dontSendNotification);
            panelContent.addAndMakeVisible(output);
            configureSlider(gain, 0, 100, 1, send.bus.isNull() ? 0 : send.gain * 100);
            Grid::styleChoice(point, "Send point");
            configureChoice(point, BusSend::pointNames, static_cast<int>(send.point));
            addRow(levelLabel, gain, "Send level (%)");
            addRow(pointLabel, point, "Send point");
            layout = [this](juce::Rectangle<int> area) {
                path.setBounds(Grid::nextRow(area));
                output.setBounds(Grid::nextRow(area));
                placeRow(area, levelLabel, gain);
                placeRow(area, pointLabel, point);
            };
            apply = [this] {
                return commit && commit(output.getToggleState(), static_cast<float>(gain.getValue() * 0.01),
                                        static_cast<BusSend::Point>(point.getSelectedId() - 1));
            };
            setPreferredContentSize(490, 4 * (Grid::rowHeight + Grid::padding) - Grid::padding,
                                        4 * (Grid::rowHeight + Grid::padding) - Grid::padding);
        }
        std::function<bool(bool, float, BusSend::Point)> commit;

    private:
        juce::Label path, levelLabel, pointLabel;
        juce::ToggleButton output;
        juce::Slider gain;
        juce::ComboBox point;
    };

    struct Row
    {
        juce::Label label;
        juce::ComboBox key;
        juce::OwnedArray<juce::TextButton> cells;
    };

public:
#if defined(UDAW_ENABLE_TESTS)
    using TestSend = SendView;
#endif
    explicit RoutingMatrixView(std::vector<Track> tracks)
        : SoundToolView("Routing matrix", "Set track outputs, group sends, and dynamics keys in one place.",
                        TrackBadge::effects, "Connections"), draft(std::move(tracks))
    {
        columns.emplace_back(juce::Uuid::null(), tr("Master"));
        for (const auto& track : draft)
            if (track.isGroup) columns.emplace_back(track.id, track.name);
        Grid::styleLabel(sourceTitle, "Source track");
        Grid::styleLabel(keyTitle, "Dynamics key");
        panelContent.addAndMakeVisible(sourceTitle);
        panelContent.addAndMakeVisible(keyTitle);
        for (const auto& column : columns)
        {
            auto* title = headers.add(new juce::Label);
            Grid::styleLabel(*title, {});
            title->setText(column.second, juce::dontSendNotification);
            title->setTooltip(column.second);
            panelContent.addAndMakeVisible(*title);
        }
        for (size_t i = 0; i < draft.size(); ++i) addRow(i);
        viewport.setScrollBarsShown(true, true);
        layout = [this](juce::Rectangle<int> area) {
            const auto minimumWidth = sourceWidth + keyWidth + static_cast<int>(columns.size()) * (columnWidth + Grid::padding) +
                2 * Grid::padding;
            if (area.getWidth() < minimumWidth)
            {
                area.setWidth(minimumWidth);
                panelContent.setSize(minimumWidth, area.getHeight());
            }
            auto titles = Grid::nextRow(area);
            sourceTitle.setBounds(titles.removeFromLeft(sourceWidth));
            titles.removeFromLeft(Grid::padding);
            for (auto* header : headers)
            {
                header->setBounds(titles.removeFromLeft(columnWidth));
                titles.removeFromLeft(Grid::padding);
            }
            keyTitle.setBounds(titles.removeFromLeft(keyWidth));
            for (auto& row : rows)
            {
                auto fields = Grid::nextRow(area);
                row->label.setBounds(fields.removeFromLeft(sourceWidth));
                fields.removeFromLeft(Grid::padding);
                for (auto* cell : row->cells)
                {
                    cell->setBounds(fields.removeFromLeft(columnWidth));
                    fields.removeFromLeft(Grid::padding);
                }
                row->key.setBounds(fields.removeFromLeft(keyWidth));
            }
        };
        apply = [this] {
            if (!onApply || onApply(draft)) return true;
            setStatus("The project routing changed. Reopen the matrix to try again.");
            return false;
        };
        const auto full = static_cast<int>(rows.size() + 1) * (Grid::rowHeight + Grid::padding) - Grid::padding;
        setPreferredContentSize(820, std::min(480, full + viewport.getScrollBarThickness()), full + viewport.getScrollBarThickness());
    }

    std::function<bool(std::span<const Track>)> onApply;

private:
    void addRow(size_t index)
    {
        auto row = std::make_unique<Row>();
        auto& track = draft[index];
        Grid::styleLabel(row->label, {});
        row->label.setText(track.name, juce::dontSendNotification);
        row->label.setTooltip(track.name);
        panelContent.addAndMakeVisible(row->label);
        Grid::styleChoice(row->key, "Dynamics key");
        row->key.addItem(tr("Self"), 1);
        int key = 1;
        for (size_t i = 0; i < draft.size(); ++i)
            if (i != index && (draft[i].acceptsAudio() || draft[i].isGroup))
            {
                const auto item = static_cast<int>(i) + 2;
                row->key.addItem(draft[i].name, item);
                if (track.dynamicsKey == draft[i].id) key = item;
            }
        row->key.setSelectedId(key, juce::dontSendNotification);
        row->key.setEnabled(!track.frozen);
        row->key.onChange = [this, index] {
            const auto chosen = rows[index]->key.getSelectedId() - 2;
            draft[index].dynamicsKey = juce::isPositiveAndBelow(chosen, draft.size()) ?
                draft[static_cast<size_t>(chosen)].id : juce::Uuid::null();
        };
        panelContent.addAndMakeVisible(row->key);
        for (size_t column = 0; column < columns.size(); ++column)
        {
            auto* cell = row->cells.add(new juce::TextButton);
            styleButton(*cell);
            cell->setTitle(track.name + " → " + columns[column].second);
            cell->setTooltip(cell->getTitle());
            cell->setEnabled(!track.isGroup);
            cell->onClick = [this, index, column] { editCell(index, column); };
            panelContent.addAndMakeVisible(*cell);
        }
        rows.push_back(std::move(row));
        updateRow(index);
    }

    void updateRow(size_t index)
    {
        const auto& track = draft[index];
        for (size_t col = 0; col < columns.size(); ++col)
        {
            const auto bus = columns[col].first;
            const auto send = std::find_if(track.sends.begin(), track.sends.end(), [&](const BusSend& item) {
                return !bus.isNull() && item.bus == bus && item.gain > 0;
            });
            const bool output = track.outputGroup == bus;
            juce::String caption = output ? tr("Output") : juce::String{};
            if (send != track.sends.end())
                caption += (output ? " · " : "") + juce::String(juce::roundToInt(send->gain * 100)) + "%";
            auto* cell = rows[index]->cells[static_cast<int>(col)];
            cell->setButtonText(caption.isNotEmpty() ? caption : "—");
            cell->setColour(juce::TextButton::buttonColourId, output || send != track.sends.end() ?
                interfaceColours.active : panel.brighter(0.18f));
        }
    }

    void editCell(size_t index, size_t col)
    {
        auto& track = draft[index];
        const auto id = columns[col].first;
        if (id.isNull())
        {
            track.outputGroup = id;
            updateRow(index);
            return;
        }
        const auto found = std::find_if(track.sends.begin(), track.sends.end(), [&](const BusSend& item) { return item.bus == id; });
        auto modal = std::make_unique<SendView>(track.name, columns[col].second, track.outputGroup == id,
                                               found == track.sends.end() ? BusSend{} : *found);
        const juce::Component::SafePointer<SendView> safeModal(modal.get());
        modal->commit = [safe = juce::Component::SafePointer<RoutingMatrixView>(this), safeModal, index, id]
                        (bool output, float gain, BusSend::Point point) {
            auto* view = safe.getComponent();
            if (!view) return false;
            auto& row = view->draft[index];
            auto send = std::find_if(row.sends.begin(), row.sends.end(), [&](const BusSend& item) { return item.bus == id; });
            if (gain > 0 && send == row.sends.end())
            {
                send = std::find_if(row.sends.begin(), row.sends.end(), [](const BusSend& item) { return item.bus.isNull(); });
                if (send == row.sends.end())
                {
                    if (safeModal) safeModal->setStatus("Remove a send before adding another.");
                    return false;
                }
            }
            if (send != row.sends.end()) *send = gain > 0 ? BusSend{id, gain, point} : BusSend{};
            if (output) row.outputGroup = id;
            else if (row.outputGroup == id) row.outputGroup = juce::Uuid::null();
            view->updateRow(index);
            return true;
        };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = tr("Bus connection");
        options.dialogBackgroundColour = panel;
        options.componentToCentreAround = this;
        options.content.setOwned(modal.release());
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.launchAsync();
    }

    static constexpr int sourceWidth = 180, columnWidth = 112, keyWidth = 144;
    std::vector<Track> draft;
    std::vector<std::pair<juce::Uuid, juce::String>> columns;
    juce::Label sourceTitle, keyTitle;
    juce::OwnedArray<juce::Label> headers;
    std::vector<std::unique_ptr<Row>> rows;
};
}
