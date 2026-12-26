#pragma once
#include "PluginCatalog.h"

#include "PluginLoading.h"
#include "SoundLibrary.h"
#include "SoundToolViews.h"
#include "../Shared/Ui/SoundPresetBrowser.h"

namespace studio
{
class TrackPatchBrowser final : public SoundToolView, private juce::ListBoxModel, private juce::KeyListener,
                                private juce::ChangeListener
{
public:
    TrackPatchBrowser(bool isMidi, LibraryPreferences initial)
        : SoundToolView("Track patches", "Select a patch to hear it on this track. Click Use to keep it.",
                        isMidi ? TrackBadge::piano : TrackBadge::waveform, "Library", "Use"),
          midi(isMidi), preferences(std::move(initial))
    {
        setUiTitle(search, "Search");
        panelContent.addAndMakeVisible(search);
        search.setTextToShowWhenEmpty(tr("Search patches"), secondary);
        SettingsPanel::styleChoice(group, "Group");
        SettingsPanel::styleChoice(type, "Patch type");
        panelContent.addAndMakeVisible(group);
        panelContent.addAndMakeVisible(type);
        search.onReturnKey = [this] { if (done.isEnabled()) done.onClick(); };
        search.onTextChange = group.onChange = type.onChange = [this] { filter(); };
        type.addItem(tr("All compatible types"), 1);
        for (size_t i = 0; i < trackPatchTypes.size(); ++i)
            if (TrackPatchEntry{{}, {}, {}, {}, static_cast<TrackPatchType>(i)}.supports(midi))
                type.addItem(tr(trackPatchTypes[i]), static_cast<int>(i) + 2);
        type.setSelectedId(1, juce::dontSendNotification);
        setUiTitle(list, "Track patches");
        list.setModel(this);
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setColour(juce::ListBox::outlineColourId, grid);
        list.setOutlineThickness(1);
        panelContent.addAndMakeVisible(list);
        for (auto* button : {&savePatch, &erasePatch, &play, &favourite})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            panelContent.addAndMakeVisible(*button);
        }
        setUiCaption(onlyFavourites, "Favourites only");
        panelContent.addAndMakeVisible(onlyFavourites);
        onlyFavourites.onClick = [this] { filter(); };
        savePatch.onClick = [this] { if (save) save(group.getSelectedId() > 1 ? group.getText() : juce::String{}); };
        erasePatch.onClick = [this] {
            if (const auto* row = selected(); row && !row->builtIn() && erase) erase(*row);
        };
        play.onClick = [this] { if (togglePlayback) updatePlaybackCaption(togglePlayback()); };
        favourite.onClick = [this] {
            if (const auto* row = selected())
            {
                const auto id = row->identity();
                if (preferences.favourites.contains(id)) preferences.favourites.removeString(id);
                else if (preferences.favourites.size() < 4096) preferences.favourites.add(id);
                if (savePreferences) savePreferences(preferences);
                filter();
            }
        };
        apply = [this] { return ready && (!keep || keep()); };
        cancel.onClick = [this] { rollback(); close(); };
        setUiTitle(spinner, "Loading patch...");
        addChildComponent(spinner);
        layout = [this](juce::Rectangle<int> area) {
            layoutPresetFilters(area, search, group, &type);
            auto buttons = SettingsPanel::nextRow(area);
            list.setBounds(area);
            for (auto* button : {&savePatch, &erasePatch, &favourite})
            {
                button->setBounds(buttons.removeFromLeft(115));
                buttons.removeFromLeft(SettingsPanel::padding);
            }
            play.setBounds(buttons.removeFromRight(115));
            buttons.removeFromRight(SettingsPanel::padding);
            onlyFavourites.setBounds(buttons);
        };
        page.layout = [this](juce::Rectangle<int> bounds) {
            frame.setBounds(bounds);
            viewport.setBounds(presetListArea(frame));
            panelContent.setSize(viewport.getWidth(), viewport.getHeight());
            layout(panelContent.getLocalBounds());
        };
        search.addKeyListener(this);
        setPreferredSize(presetBrowserWidth, presetBrowserHeight);
        updateButtons();
    }

    ~TrackPatchBrowser() override
    {
        if (pluginWatch) pluginWatch->removeChangeListener(this);
        search.removeKeyListener(this);
        list.setModel(nullptr);
        rollback();
    }

    void resized() override
    {
        SoundToolView::resized();
        page.setBounds(page.getBounds().withBottom(cancel.getY() + presetFrameFooterGap));
        auto footer = status.getBounds();
        spinner.setBounds(footer.removeFromLeft(SettingsPanel::rowHeight).withSizeKeepingCentre(SettingsPanel::rowHeight, SettingsPanel::rowHeight));
        if (loading) status.setBounds(status.getBounds().withTrimmedLeft(SettingsPanel::rowHeight + SettingsPanel::padding));
    }

    void replace(std::vector<TrackPatchEntry> catalog)
    {
        const auto id = selection;
        const auto previousGroup = group.getSelectedId() > 1 ? group.getText() : juce::String{};
        entries = std::move(catalog);
        juce::StringArray groups;
        for (const auto& row : entries)
            if (row.supports(midi)) groups.addIfNotAlreadyThere(row.group, true);
        groups.sort(true);
        group.clear(juce::dontSendNotification);
        group.addItem(tr("All groups"), 1);
        group.addItemList(groups, 2);
        const auto index = groups.indexOf(previousGroup, true);
        group.setSelectedId(index < 0 ? 1 : index + 2, juce::dontSendNotification);
        filter(id);
    }

    void finishLoading(bool success, const juce::String& message)
    {
        loading = false;
        ready = success;
        spinner.setActive(false);
        resized();
        setStatus(message);
        status.setTooltip(tr(message));
        updateButtons();
    }

    void focusResults() { list.grabKeyboardFocus(); }
    bool wants(uint64_t request) const { return generation == request && isShowing(); }
    uint64_t beginCatalogRefresh() { return ++catalogGeneration; }
    bool currentCatalogRefresh(uint64_t request) const { return catalogGeneration == request && isShowing(); }
    void accept() { restore = {}; }
    void updatePlaybackCaption(bool playing)
    {
        setUiCaption(play, playing ? "Pause" : "Play");
        setUiTitle(play, playing ? "Pause" : "Play");
    }

    std::function<void(TrackPatchEntry, uint64_t)> preview;
    std::function<void(const juce::String&)> save;
    std::function<void(TrackPatchEntry)> erase;
    std::function<void(const LibraryPreferences&)> savePreferences;
    std::function<bool()> togglePlayback, keep;
    std::function<void()> restore;
    void watchPlugins(std::shared_ptr<PluginCatalog> catalog, std::function<void()> refresh)
    {
        pluginWatch = std::move(catalog);
        refreshCatalog = std::move(refresh);
        pluginWatch->addChangeListener(this);
    }

    std::function<juce::Array<juce::PluginDescription>()> enabledPlugins;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override
    {
        if (refreshCatalog) refreshCatalog();
    }

    std::shared_ptr<PluginCatalog> pluginWatch;
    std::function<void()> refreshCatalog;
    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override
    {
        if (origin == &search && !key.getModifiers().isAnyModifierKeyDown() &&
            (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)))
            return list.keyPressed(key);
        return false;
    }

    void rollback()
    {
        ++generation;
        if (auto cancelPreview = std::exchange(restore, {})) cancelPreview();
    }

    void filter() { filter(selection); }
    void filter(const juce::String& kept)
    {
        const auto groupName = group.getSelectedId() > 1 ? group.getText() : juce::String{};
        const auto query = search.getText().trim();
        const auto category = type.getSelectedId() - 2;
        visible.clear();
        int restoreRow = -1;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& row = entries[i];
            if (!row.supports(midi) || (category >= 0 && static_cast<int>(row.type) != category) ||
                (groupName.isNotEmpty() && !row.group.equalsIgnoreCase(groupName)) ||
                (onlyFavourites.getToggleState() && !preferences.favourites.contains(row.identity())) ||
                (query.isNotEmpty() && !row.name.containsIgnoreCase(query) && !row.group.containsIgnoreCase(query) &&
                 !row.description.containsIgnoreCase(query))) continue;
            if (row.identity() == kept) restoreRow = static_cast<int>(visible.size());
            visible.push_back(i);
        }
        filtering = true;
        list.updateContent();
        list.deselectAllRows();
        if (!visible.empty() && (restoreRow >= 0 || (preview && isShowing()))) list.selectRow(std::max(0, restoreRow));
        filtering = false;
        selectedRowsChanged(list.getSelectedRow());
        list.repaint();
    }

    int getNumRows() override { return static_cast<int>(visible.size()); }
    const TrackPatchEntry* selected() const
    {
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, static_cast<int>(visible.size())) ? &entries[visible[static_cast<size_t>(row)]] : nullptr;
    }

    void selectedRowsChanged(int) override
    {
        if (filtering) return;
        const auto* row = selected();
        const auto id = row ? row->identity() : juce::String{};
        if (id != selection)
        {
            selection = id;
            const auto current = ++generation;
            if (row && preview)
            {
                ready = false;
                loading = true;
                spinner.setActive(true);
                resized();
                setStatus("Loading patch...");
                preview(*row, current);
            }
            else finishLoading(false, visible.empty() ? "No matching patches." : "");
        }
        updateButtons();
    }

    void updateButtons()
    {
        const auto* row = selected();
        done.setEnabled(ready && !loading);
        savePatch.setEnabled(!loading);
        erasePatch.setEnabled(row && !row->builtIn() && !loading);
        favourite.setEnabled(row != nullptr);
        setUiCaption(favourite, row && preferences.favourites.contains(row->identity()) ? "Unfavourite" : "Favourite");
    }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool highlighted) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
        const auto& item = entries[visible[static_cast<size_t>(row)]];
        if (highlighted) g.fillAll(interfaceColours.active.withAlpha(0.60f));
        else if (row % 2 != 0) g.fillAll(panel.withAlpha(0.5f));
        auto line = juce::Rectangle<int>{width, height}.reduced(SettingsPanel::padding, 0);
        const auto details = line.removeFromRight(line.getWidth() / 2);
        const auto starred = preferences.favourites.contains(item.identity());
        g.setColour(starred ? juce::Colour(0xffd6b775) : text);
        g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText((starred ? juce::String::fromUTF8("★ ") : juce::String{}) + item.name,
                         line, juce::Justification::centredLeft, 1);
        const auto dot = juce::String::fromUTF8(" · ");
        g.setColour(secondary);
        g.setFont(juce::FontOptions(12.0f));
        g.drawFittedText(item.group + dot + tr(trackPatchTypes[static_cast<size_t>(item.type)]) + dot +
                         tr(item.builtIn() ? "Factory patches" : "User patches"), details, juce::Justification::centredRight, 1);
    }

    juce::String getTooltipForRow(int row) override
    {
        return juce::isPositiveAndBelow(row, static_cast<int>(visible.size())) ? entries[visible[static_cast<size_t>(row)]].description : juce::String{};
    }

    bool midi;
    LibraryPreferences preferences;
    std::vector<TrackPatchEntry> entries;
    std::vector<size_t> visible;
    juce::String selection;
    uint64_t generation = 0, catalogGeneration = 0;
    bool filtering = false, loading = false, ready = false;
    SettingsTextEditor search;
    juce::ComboBox group, type;

    juce::ListBox list;
    juce::TextButton savePatch {"Save patch..."}, erasePatch {"Delete patch..."}, play {"Play"}, favourite {"Favourite"};
    juce::ToggleButton onlyFavourites;
    PluginSpinner spinner;
};
}
