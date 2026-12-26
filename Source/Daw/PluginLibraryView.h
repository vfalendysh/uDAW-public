#pragma once

#include "SoundLibrary.h"
#include "SoundToolViews.h"

namespace studio
{
class PluginLibraryView final : public SoundToolView, public juce::DragAndDropContainer, private juce::ListBoxModel
{
public:
    struct BuiltIn { int id; };
    using Item = std::variant<juce::PluginDescription, TrackPatchEntry, BuiltIn>;

    PluginLibraryView(const juce::Array<juce::PluginDescription>& plugins, std::vector<TrackPatchEntry> patches,
                      bool instruments, bool audioOrMidi, bool allowEffects) :
        SoundToolView("Plug-In and Preset Library", "Find effects, instruments and track patches for the selected channel.",
                      TrackBadge::effects, "Library", "Use")
    {
        setUiTitle(search, "Search library");
        search.setTextToShowWhenEmpty(tr("Search library"), secondary);
        search.onTextChange = [this] { filter(); };
        search.onReturnKey = [this] { if (done.isEnabled()) done.onClick(); };
        styleButton(category);
        setUiTitle(category, "Library category");
        setUiTooltip(category, "Library category");
        setUiCaption(category, categories.front());
        category.setWantsKeyboardFocus(true);
        category.setMouseClickGrabsKeyboardFocus(true);
        category.onClick = [this] {
            UiMenu menu;
            for (size_t i = 0; i < categories.size(); ++i)
                menu.addItem(static_cast<int>(i) + 1, categories[i], true, categoryIndex == static_cast<int>(i));
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(category).withMinimumWidth(category.getWidth()),
                [safe = juce::Component::SafePointer<PluginLibraryView>(this)](int choice) {
                    if (!safe || safe->loading) return;
                    if (choice > 0 && choice <= static_cast<int>(categories.size()))
                    {
                        safe->categoryIndex = choice - 1;
                        setUiCaption(safe->category, categories[static_cast<size_t>(choice - 1)]);
                        safe->filter();
                    }
                    if (safe && safe->category.isShowing()) safe->category.grabKeyboardFocus();
                });
        };
        list.setModel(this);
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, background);
        setUiTitle(list, "Library results");
        setUiTooltip(list, "Drag an effect to an insert rack or track header.");
        for (auto* control : std::array<juce::Component*, 3>{&search, &category, &list})
            panelContent.addAndMakeVisible(*control);
        for (const auto& plugin : plugins)
            if (plugin.isInstrument ? instruments : allowEffects)
                entries.push_back({plugin.name, plugin.manufacturerName + " " + plugin.category, plugin.isInstrument ? 2 : 1, plugin});
        if (instruments)
        {
            int id = 3;
            for (const auto* title : {"Built-In Keys", "Analog Synth", "Drum Kit"})
                entries.push_back({tr(title), tr("Built-in"), 2, BuiltIn{id++}});
        }
        for (auto& patch : patches)
            if (patch.supports(audioOrMidi))
                entries.push_back({patch.name, patch.group + " " + patch.description, 3, std::move(patch)});
        std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
            return a.name.compareNatural(b.name) < 0;
        });
        layout = [this](auto area) {
            auto row = SettingsPanel::nextRow(area);
            category.setBounds(row.removeFromRight(162));
            search.setBounds(row.withTrimmedRight(SettingsPanel::padding));
            list.setBounds(area);
        };
        apply = [this] {
            if (const auto row = list.getSelectedRow(); juce::isPositiveAndBelow(row, visible.size()) && choose)
                choose(entries[visible[row]].item);
            return false;
        };
        setPreferredContentSize(640, 290, 290);
        filter();
    }

    ~PluginLibraryView() override { list.setModel(nullptr); }

    void setBusy(bool busy)
    {
        loading = busy;
        for (auto* control : std::array<juce::Component*, 3>{&search, &category, &list}) control->setEnabled(!busy);
        selectedRowsChanged(list.getSelectedRow());
    }

    void complete(const juce::String& error)
    {
        if (error.isEmpty()) close();
        else
        {
            setBusy(false);
            setStatus(error);
        }
    }

    std::function<void(Item)> choose;
    std::function<juce::var(const juce::PluginDescription&)> deviceDrag;

private:
    struct Entry { juce::String name, detail; int category; Item item; };

    void filter()
    {
        visible.clear();
        const auto filterCategory = categoryIndex;
        const auto words = juce::StringArray::fromTokens(search.getText().trim(), false);
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& entry = entries[i];
            const auto searchable = entry.name + " " + entry.detail;
            if ((filterCategory <= 0 || filterCategory == entry.category) &&
                std::all_of(words.begin(), words.end(), [&](const auto& word) { return searchable.containsIgnoreCase(word); }))
                visible.push_back(i);
        }
        list.deselectAllRows();
        list.updateContent();
        if (!visible.empty()) list.selectRow(0);
        selectedRowsChanged(list.getSelectedRow());
        list.repaint();
    }

    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override
    {
        if (loading || !deviceDrag || rows.size() != 1 || !juce::isPositiveAndBelow(rows[0], visible.size()))
            return {};
        const auto& item = entries[visible[static_cast<size_t>(rows[0])]].item;
        if (const auto* plugin = std::get_if<juce::PluginDescription>(&item)) return deviceDrag(*plugin);
        return {};
    }

    int getNumRows() override { return static_cast<int>(visible.size()); }
    void selectedRowsChanged(int row) override { done.setEnabled(!loading && juce::isPositiveAndBelow(row, visible.size())); }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { if (done.isEnabled()) done.onClick(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, visible.size())) return;
        const auto& entry = entries[visible[row]];
        if (selected) g.fillAll(accent.withAlpha(0.2f));
        auto area = juce::Rectangle<int>{0, 0, width, height}.reduced(8, 0);
        g.setFont(juce::FontOptions(12.0f));
        g.setColour(text);
        g.drawFittedText(entry.name, area.removeFromLeft(area.getWidth() * 3 / 5), juce::Justification::centredLeft, 1);
        g.setColour(secondary);
        const auto label = std::array{"Effect", "Instrument", "Track patch"}[entry.category - 1];
        g.drawFittedText(tr(label), area, juce::Justification::centredRight, 1);
    }

    SettingsTextEditor search;
    static constexpr std::array categories {"All types", "Effects", "Instruments", "Track patches"};
    class CategoryButton final : public juce::TextButton
    {
        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            auto& look = getLookAndFeel();
            look.drawButtonBackground(g, *this, findColour(buttonColourId), highlighted, down);
            auto area = getLocalBounds().reduced(SettingsPanel::padding, 0);
            const auto cue = area.removeFromRight(10).toFloat().getCentre();
            g.setColour(findColour(textColourOffId).withMultipliedAlpha(isEnabled() ? 1.0f : 0.55f));
            g.setFont(look.getTextButtonFont(*this, getHeight()));
            g.drawFittedText(getButtonText(), area.withTrimmedRight(SettingsPanel::padding),
                             juce::Justification::centred, 1);
            juce::Path chevron;
            chevron.startNewSubPath(cue.x - 4, cue.y - 2);
            chevron.lineTo(cue.x, cue.y + 2);
            chevron.lineTo(cue.x + 4, cue.y - 2);
            g.strokePath(chevron, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    };
    CategoryButton category;
    int categoryIndex = 0;
    juce::ListBox list;
    std::vector<Entry> entries;
    std::vector<size_t> visible;
    bool loading = false;
};
}
