#pragma once

#include "PluginCatalog.h"
#include "PluginLoading.h"
#include "../Shared/Ui/SettingsPanel.h"
#include <initializer_list>
#include <optional>

namespace studio
{
class PluginBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    PluginBrowser(bool instrument, int builtIn)
        : page {instrument ? "Choose an Instrument" : "Add a Plug-in",
                instrument ? "Choose from built-in tools and installed plug-ins." : "Browse installed plug-ins.",
                TrackBadge::effects, 5},
          add{instrument ? tr("Select") : tr("Add")}, instruments(instrument)
    {
        SettingsPanel::styleChoice(type, "Plug-in type");
        SettingsPanel::styleChoice(sort, "Sort by");
        SettingsPanel::styleLabel(sortLabel, "Sort by");
        setUiTooltip(type, "Filter by the category reported by the plug-in.");
        setUiTooltip(sort, "Change the order of the plug-in list.");
        setUiTitle(search, "Search plug-ins");
        setUiTooltip(search, "Search plug-in names, vendors, and types.");
        search.setTextToShowWhenEmpty(tr("Search plug-ins"), secondary);
        search.setColour(juce::TextEditor::backgroundColourId, background);
        search.setColour(juce::TextEditor::outlineColourId, grid.brighter(0.15f));
        search.setColour(juce::TextEditor::textColourId, text);
        for (const auto* name : {"Name", "Vendor", "Type"})
            sort.addItem(tr(name), sort.getNumItems() + 1);
        sort.setSelectedId(1, juce::dontSendNotification);
        type.addItem(tr("All types"), 1);
        type.setSelectedId(1, juce::dontSendNotification);
        search.onTextChange = [this] { filter(); };
        search.onReturnKey = [this] { if (list.getSelectedRow() >= 0) list.grabKeyboardFocus(); };
        type.onChange = [this] { filter(); };
        sort.onChange = [this] { ascending = true; filter(); };
        list.setModel(this);
        list.setTitle(tr("Plug-ins"));
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, background);
        columns.setLookAndFeel(&columnLook);
        columns.setTitle(tr("Sort by"));
        constexpr auto columnFlags = juce::TableHeaderComponent::visible | juce::TableHeaderComponent::sortable;
        columns.addColumn(tr("Name"), 1, 240, 1, -1, columnFlags);
        columns.addColumn(tr("Vendor"), 2, 180, 1, -1, columnFlags);
        columns.clicked = [this](int column) { sortByColumn(column); };
        empty.setColour(juce::Label::textColourId, secondary);
        empty.setJustificationType(juce::Justification::centred);
        empty.setInterceptsMouseClicks(false, false);
        for (auto* control : std::initializer_list<juce::Component*>{&search, &refresh, &type, &sortLabel, &sort, &columns, &list, &empty})
            results.addAndMakeVisible(*control);

        styleChannelTitle(detailName);
        detailName.setMinimumHorizontalScale(0.8f);
        setUiTitle(information, "Plug-in details");
        information.setColour(juce::TextEditor::backgroundColourId, background);
        information.setColour(juce::TextEditor::textColourId, text);
        information.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        information.setReadOnly(true);
        information.setMultiLine(true, true);
        information.setScrollbarsShown(true);
        information.setCaretVisible(false);
        detail.addAndMakeVisible(detailName);
        detail.addAndMakeVisible(information);
        page.addAndMakeVisible(results);
        page.addAndMakeVisible(detail);
        page.setBadgeGlyph(makePluginBadgeGlyph());
        page.layout = [this](juce::Rectangle<int> area) {
            results.setBounds(area.removeFromLeft(area.getWidth() * 3 / 5));
            area.removeFromLeft(SettingsPanel::padding);
            detail.setBounds(area);
            auto rows = results.contentBounds();
            auto searchRow = SettingsPanel::nextRow(rows);
            refresh.setBounds(searchRow.removeFromRight(126));
            search.setBounds(searchRow.withTrimmedRight(SettingsPanel::padding));
            auto filters = SettingsPanel::nextRow(rows);
            type.setBounds(filters.removeFromLeft(filters.getWidth() / 2));
            filters.removeFromLeft(SettingsPanel::padding);
            const auto labelWidth = juce::GlyphArrangement::getStringWidthInt(sortLabel.getFont(), sortLabel.getText()) + 8;
            sortLabel.setBounds(filters.removeFromLeft(labelWidth));
            sort.setBounds(filters.withTrimmedLeft(SettingsPanel::padding));
            auto heading = rows.removeFromTop(20);
            columns.setBounds(heading);
            list.setBounds(rows);
            fitColumns();
            empty.setBounds(rows.reduced(SettingsPanel::padding));
            auto info = detail.contentBounds();
            detailName.setBounds(SettingsPanel::nextRow(info));
            information.setBounds(info);
        };
        addAndMakeVisible(page);
        addChildComponent(spinner);
        setUiCaption(add, instrument ? "Select" : "Add");
        setUiCaption(cancel, "Cancel");
        styleButton(refresh);
        setUiCaption(refresh, "Manage Plug-ins");
        setUiTitle(refresh, "Manage Plug-ins");
        refresh.setWantsKeyboardFocus(true);
        setUiTooltip(refresh, "Scan folders and choose which plug-ins appear here.");
        refresh.onClick = [this] { if (managePlugins) managePlugins(); };
        for (auto* button : {&cancel, &add})
        {
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        setUiTooltip(add, "Load the selected plug-in.");
        add.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        add.onClick = [this] { accept(list.getSelectedRow()); };
        cancel.onClick = [this] {
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
        };
        if (instrument)
        {
            int id = 3;
            for (const auto* name : {"Built-In Keys", "Analog Synth", "Drum Kit"})
            {
                juce::PluginDescription description;
                description.name = tr(name);
                description.category = tr("Built-in");
                entries.push_back({std::move(description), id++});
            }
            refreshTypes();
        }
        filter();
        const auto selected = std::find_if(visible.begin(), visible.end(), [&](size_t i) { return entries[i].builtIn == builtIn; });
        if (builtIn != 0 && selected != visible.end()) list.selectRow(static_cast<int>(selected - visible.begin()));
        setSize(846, 502);
    }

    ~PluginBrowser() override { list.setModel(nullptr); columns.setLookAndFeel(nullptr); }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        constexpr auto gap = SettingsPanel::padding;
        auto area = getLocalBounds().reduced(gap);
        auto footer = area.removeFromBottom(settingsFooterHeight);
        footer = layoutSettingsFooter(footer, cancel, add);
        spinner.setBounds(footer.removeFromRight(26).withSizeKeepingCentre(20, 20));
        page.setBounds(area.expanded(gap, 0).withTop(0));
    }

    void addResults(const juce::Array<juce::PluginDescription>& found)
    {
        for (const auto& description : found)
        {
            if (!PluginRuntime::isExternalFormat(description) || description.isInstrument != instruments) continue;
            const auto existing = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
                return entry.builtIn == 0 && PluginRuntime::sameExternalClass(entry.description, description);
            });
            if (existing == entries.end()) entries.push_back({description, 0});
        }
        refreshTypes();
        filter();
    }

    void replaceCatalog(const juce::Array<juce::PluginDescription>& found)
    {
        const auto scroll = list.getViewport()->getViewPositionY();
        const auto* current = entryAt(list.getSelectedRow());
        const auto selected = current ? std::optional{*current} : std::nullopt;
        list.deselectAllRows();
        visible.clear();
        std::erase_if(entries, [](const Entry& entry) { return PluginRuntime::isExternalFormat(entry.description); });
        addResults(found);
        if (selected)
            for (size_t row = 0; row < visible.size(); ++row)
            {
                const auto& entry = entries[visible[row]];
                if (entry.builtIn == selected->builtIn &&
                    (entry.builtIn != 0 || PluginRuntime::sameExternalClass(entry.description, selected->description)))
                {
                    list.selectRow(static_cast<int>(row));
                    break;
                }
            }
        list.getViewport()->setViewPosition(0, scroll);
    }

    PluginCatalog::PickerState viewState() const
    {
        return {search.getText(), type.getSelectedId() > 1 ? type.getText() : juce::String{},
                sort.getSelectedId(), list.getViewport()->getViewPositionY(), ascending, {}};
    }

    void restoreView(const PluginCatalog::PickerState& view)
    {
        search.setText(view.search, false);
        sort.setSelectedId(view.sort, juce::dontSendNotification);
        ascending = view.ascending;
        if (view.category.isNotEmpty()) type.setText(view.category, juce::dontSendNotification);
        else type.setSelectedId(1, juce::dontSendNotification);
        filter();
        list.getViewport()->setViewPosition(0, view.scroll);
    }

    void focusSearch() { search.grabKeyboardFocus(); }

    void setLoading(bool active, const juce::String& message)
    {
        loading = active;
        updateSpinner();
        refresh.setEnabled(!loading);
        list.setEnabled(!loading);
        showStatus(message);
    }

    void showStatus(const juce::String& message)
    {
        status = message;
        updateDetails();
    }

    std::function<void()> managePlugins;
    std::function<void(juce::PluginDescription, int)> chosen;

private:
    struct Entry { juce::PluginDescription description; int builtIn; };
    static int nameWidth(int width) { return width * 3 / 5; }
    void updateSpinner() { spinner.setActive(loading); }

    juce::String category(const Entry& entry) const
    {
        const auto& description = entry.description;
        const auto typeName = description.category.replace("|", " / ").trim();
        return typeName.isNotEmpty() ? typeName : tr(description.isInstrument ? "Instrument" : "Audio effect");
    }

    void refreshTypes()
    {
        const auto previous = type.getText();
        juce::StringArray types;
        for (const auto& entry : entries)
            types.addIfNotAlreadyThere(category(entry), true);
        types.sortNatural();
        type.clear(juce::dontSendNotification);
        type.addItem(tr("All types"), 1);
        type.addItemList(types, 2);
        const auto match = types.indexOf(previous);
        type.setSelectedId(match < 0 ? 1 : match + 2, juce::dontSendNotification);
    }

    void sortByColumn(int id)
    {
        ascending = sort.getSelectedId() != id || !ascending;
        sort.setSelectedId(id, juce::dontSendNotification);
        filter();
    }

    void fitColumns()
    {
        const auto width = std::max(2, list.getViewport()->getViewWidth());
        columns.setColumnWidth(1, nameWidth(width));
        columns.setColumnWidth(2, width - nameWidth(width));
    }

    void filter()
    {
        columns.setSortColumnId(sort.getSelectedId() <= 2 ? sort.getSelectedId() : 0, ascending);
        const auto selected = list.getSelectedRow();
        const auto keep = juce::isPositiveAndBelow(selected, visible.size()) ? visible[static_cast<size_t>(selected)] : entries.size();
        const auto words = juce::StringArray::fromTokens(search.getText().trim(), false);
        const auto typeFilter = type.getSelectedId() > 1 ? type.getText() : juce::String{};
        visible.clear();
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& entry = entries[i];
            const auto kind = category(entry);
            const auto& name = entry.description;
            auto haystack = name.name + " " + name.descriptiveName + " " + name.manufacturerName + " " + kind;
            if (name.manufacturerName == "uDAW")
            {
                if (name.name == "uDAW Pitch Correction") haystack += " vocal retune autotune auto tune hard tune";
                else if (name.name == "uDAW Voice Changer") haystack += " vocal formant pitch";
                else if (name.name == "uDAW Robot Voice") haystack += " vocal vocoder ring mod radio";
            }
            if ((typeFilter.isEmpty() || kind == typeFilter) &&
                std::all_of(words.begin(), words.end(), [&](const auto& word) { return haystack.containsIgnoreCase(word); }))
                visible.push_back(i);
        }
        const auto field = [&](const Entry& entry) {
            if (sort.getSelectedId() == 2) return entry.description.manufacturerName;
            if (sort.getSelectedId() == 3) return category(entry);
            return entry.description.name;
        };
        std::stable_sort(visible.begin(), visible.end(), [&](size_t a, size_t b) {
            const auto byField = field(entries[a]).compareNatural(field(entries[b]));
            if (byField != 0) return ascending ? byField < 0 : byField > 0;
            return entries[a].description.name.compareNatural(entries[b].description.name) < 0;
        });
        list.updateContent();
        fitColumns();
        list.deselectAllRows();
        if (const auto row = std::find(visible.begin(), visible.end(), keep); row != visible.end())
            list.selectRow(static_cast<int>(row - visible.begin()));
        list.repaint();
        updateEmpty();
        updateDetails();
    }

    void updateEmpty()
    {
        empty.setVisible(visible.empty());
        empty.setText(tr(entries.empty() ? "Open Manage Plug-ins to scan for plug-ins." : "No plug-ins match your search."), juce::dontSendNotification);
    }

    const Entry* entryAt(int row) const
    {
        return juce::isPositiveAndBelow(row, visible.size()) ? &entries[visible[static_cast<size_t>(row)]] : nullptr;
    }

    void updateDetails()
    {
        const auto* entry = entryAt(list.getSelectedRow());
        add.setEnabled(entry != nullptr && !loading);
        detailName.setText(entry ? displayName(*entry) : juce::String{}, juce::dontSendNotification);
        juce::StringArray lines;
        if (entry && entry->builtIn)
            lines.add(tr("Built-in instrument"));
        else if (entry)
        {
            const auto& plugin = entry->description;
            if (plugin.manufacturerName.isNotEmpty()) lines.add(tr("Vendor") + "  " + plugin.manufacturerName);
            if (plugin.version.isNotEmpty()) lines.add(tr("Version") + "  " + plugin.version);
            lines.add(tr("Type") + "  " + category(*entry));
            lines.add(tr("Format") + "  " + plugin.pluginFormatName);
            if (juce::File::isAbsolutePath(plugin.fileOrIdentifier))
                lines.add(tr("File") + "  " + plugin.fileOrIdentifier);
            lines.add(trf("Reported audio channels: {0} in, {1} out",
                          {juce::String(plugin.numInputChannels), juce::String(plugin.numOutputChannels)}));
            lines.add(juce::String{});
            lines.add(tr("Stereo compatibility is checked when the plug-in loads."));
        }
        else
            lines.add(tr("Select a plug-in to see its details."));
        if (status.isNotEmpty())
        {
            lines.add(juce::String{});
            lines.add(status);
        }
        information.setText(lines.joinIntoString("\n"), false);
        if (status.isNotEmpty()) information.moveCaretToEnd();
    }

    int getNumRows() override { return static_cast<int>(visible.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        const auto* entry = entryAt(row);
        if (!entry) return;
        if (selected) g.fillAll(interfaceColours.active);
        else if (row % 2 != 0) g.fillAll(panel);
        auto line = juce::Rectangle<int>(0, 0, width, height);
        const auto name = line.removeFromLeft(nameWidth(width)).reduced(8, 0);
        g.setFont(juce::FontOptions(13.0f));
        g.setColour(text);
        g.drawText(displayName(*entry), name, juce::Justification::centredLeft, true);
        g.setColour(selected ? text : secondary);
        g.drawText(entry->description.manufacturerName, line.reduced(8, 0), juce::Justification::centredLeft, true);
    }

    juce::String getNameForRow(int row) override
    {
        if (const auto* entry = entryAt(row)) return displayName(*entry);
        return {};
    }

    juce::String getTooltipForRow(int row) override
    {
        if (const auto* entry = entryAt(row); entry && juce::File::isAbsolutePath(entry->description.fileOrIdentifier))
        {
            const auto& plugin = entry->description;
            return displayName(*entry) + (plugin.version.isNotEmpty() ? " " + plugin.version : juce::String{}) +
                   "\n" + plugin.fileOrIdentifier;
        }
        return getNameForRow(row);
    }
    static juce::String displayName(const Entry& entry)
    {
        return entry.description.name;
    }
    void selectedRowsChanged(int) override { updateDetails(); }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { accept(row); }
    void returnKeyPressed(int row) override { accept(row); }

    void accept(int row)
    {
        if (loading) return;
        if (const auto* entry = entryAt(row); entry && chosen)
            chosen(entry->description, entry->builtIn);
    }

    struct Headers final : juce::TableHeaderComponent, juce::TooltipClient
    {
        void columnClicked(int id, const juce::ModifierKeys&) override { if (clicked) clicked(id); }
        juce::String getTooltip() override { return tr("Sort the list. Click again to reverse the order."); }
        std::function<void(int)> clicked;
    };

    struct HeaderLook final : juce::LookAndFeel_V4
    {
        void drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header) override
        {
            g.fillAll(panel);
            g.setColour(grid);
            g.drawHorizontalLine(header.getHeight() - 1, 0.0f, static_cast<float>(header.getWidth()));
        }

        void drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name,
                                   int, int width, int height, bool over, bool down, int flags) override
        {
            if (over || down) g.fillAll(interfaceColours.active.withAlpha(down ? 0.6f : 0.3f));
            auto content = juce::Rectangle<int>(0, 0, width, height).reduced(8, 0);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            const auto forward = (flags & juce::TableHeaderComponent::sortedForwards) != 0;
            if (forward || (flags & juce::TableHeaderComponent::sortedBackwards) != 0)
            {
                g.setColour(accent);
                g.drawText(juce::String::charToString(forward ? 0x25b4 : 0x25be), content.removeFromRight(12), juce::Justification::centred);
            }
            g.setColour(text);
            g.drawText(name, content, juce::Justification::centredLeft, true);
        }
    };

    SettingsPage page;
    SettingsPanel results {"Plug-ins"}, detail {"Plug-in details"};
    juce::TextEditor search, information;
    juce::ComboBox type, sort;
    juce::Label empty, detailName, sortLabel;
    juce::ListBox list;
    juce::TextButton add, cancel, refresh {"Refresh"};
    HeaderLook columnLook;
    Headers columns;
    const bool instruments;
    std::vector<Entry> entries;
    std::vector<size_t> visible;
    juce::String status;
    bool ascending = true;
    bool loading = false;
    PluginSpinner spinner;
    juce::TooltipWindow tooltips {this, 550};
};
}
