#pragma once

#include "../Shared/Ui/SettingsPanel.h"
#include "SongMetadata.h"

namespace studio
{
class SongMetadataPanel final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int commentsHeight = 54;
    static constexpr int count = static_cast<int>(SongMetadata::fields.size());

public:
    static constexpr int preferredHeight = Grid::heightForRows(count) - Grid::rowHeight + commentsHeight;

    explicit SongMetadataPanel(const SongMetadata& metadata)
    {
        addAndMakeVisible(frame);
        frame.addAndMakeVisible(viewport);
        viewport.setViewedComponent(&fields, false);
        viewport.setScrollBarsShown(true, false);
        for (size_t i = 0; i < editors.size(); ++i)
        {
            const auto field = static_cast<SongField>(i);
            const auto& definition = SongMetadata::fields[i];
            auto& editor = editors[i];
            Grid::styleLabel(labels[i], definition.label);
            setUiTitle(editor, definition.label);
            editor.setInputRestrictions(definition.length, field == SongField::year || field == SongField::track ? "0123456789" : "");
            editor.setMultiLine(field == SongField::comments);
            editor.setReturnKeyStartsNewLine(field == SongField::comments);
            fields.addAndMakeVisible(labels[i]);
            fields.addAndMakeVisible(editor);
        }
        setValues(metadata);
    }

    void setValues(const SongMetadata& metadata)
    {
        for (size_t i = 0; i < editors.size(); ++i)
            editors[i].setText(metadata[static_cast<SongField>(i)], false);
    }

    SongMetadata values() const
    {
        SongMetadata metadata;
        for (size_t i = 0; i < editors.size(); ++i)
            metadata.set(static_cast<SongField>(i), editors[i].getText());
        return metadata;
    }

    void setReadOnly(bool lock)
    {
        for (auto& editor : editors) editor.setReadOnly(lock);
    }

    void resized() override
    {
        frame.setBounds(getLocalBounds());
        const auto area = frame.contentBounds();
        viewport.setBounds(area);
        constexpr auto fieldHeight = preferredHeight - Grid::titleHeight - 2 * Grid::padding;
        const auto gutter = area.getHeight() < fieldHeight ? viewport.getScrollBarThickness() : 0;
        fields.setSize(std::max(0, area.getWidth() - gutter), fieldHeight);
        auto rows = fields.getLocalBounds();
        for (size_t i = 0; i < editors.size(); ++i)
        {
            auto row = Grid::nextRow(rows, i + 1 == editors.size() ? commentsHeight : Grid::rowHeight);
            editors[i].setBounds(Grid::fieldBounds(row, labels[i]));
            if (i + 1 == editors.size()) labels[i].setBounds(labels[i].getBounds().withHeight(Grid::rowHeight));
        }
    }

private:
    SettingsPanel frame {"Song information"};
    juce::Component fields;
    juce::Viewport viewport;
    std::array<juce::Label, count> labels;
    std::array<SettingsTextEditor, count> editors;
};
}
