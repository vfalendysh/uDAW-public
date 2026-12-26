#pragma once

#include "../PresetLibraryIo.h"
#include "PluginValueButton.h"
#include "SettingsPanel.h"
#include <future>
#include <set>

namespace studio
{
class PresetLibraryScanner final
{
public:
    struct Patch
    {
        juce::String name, group;
        juce::File file;
        size_t style = 0, preset = 0;
        juce::String description;
        bool isFactory() const { return file == juce::File{}; }
        bool operator==(const Patch&) const = default;
    };

    struct Locations { juce::File workspace, legacy, recent; juce::String extension; };
    struct Result { std::vector<Patch> patches; bool failed = false; };

    ~PresetLibraryScanner()
    {
        ++revision;
        if (!worker.joinable()) return;
        do
        {
            cancelPresetLibraryIo(worker);
        } while (completion.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready);
        worker.join();
    }

    void refresh(Locations locations)
    {
        ++revision;
        waiting = std::move(locations);
        if (!worker.joinable()) start();
        else cancelPresetLibraryIo(worker);
    }

    std::optional<Result> poll()
    {
        if (worker.joinable() && completion.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            worker.join();
            auto result = completion.get();
            if (!waiting) return result;
            start();
        }
        if (std::exchange(startFailed, false)) return Result{{}, true};
        return {};
    }

private:
    void start()
    {
        auto locations = std::move(*waiting);
        waiting.reset();
        const auto request = revision.load();
        startFailed = false;
        try
        {
            std::packaged_task<Result()> task([this, locations = std::move(locations), request] {
                try { return scan(locations, request); }
                catch (...) { return Result{{}, true}; }
            });
            auto result = task.get_future();
            worker = std::thread(std::move(task));
            completion = std::move(result);
        }
        catch (...) { startFailed = true; }
    }

    Result scan(const Locations& locations, uint64_t request) const
    {
        Result result;
        std::set<juce::File> seen;
        const auto readDirectory = [&](const juce::File& directory, bool recursive) {
            if (revision.load() != request || !directory.isDirectory()) return;
            for (const auto& entry : juce::RangedDirectoryIterator(directory, recursive, "*",
                     juce::File::findFilesAndDirectories, juce::File::FollowSymlinks::no))
            {
                if (revision.load() != request) return;
                const auto file = entry.getFile();
                if (!entry.isDirectory() && file.hasFileExtension(locations.extension) && seen.insert(file).second)
                {
                    const auto folder = file.getParentDirectory();
                    result.patches.push_back({file.getFileNameWithoutExtension(),
                        folder == directory ? folder.getFileName() : folder.getRelativePathFrom(directory), file});
                }
            }
        };
        readDirectory(locations.workspace, true);
        readDirectory(locations.legacy, true);
        if (locations.recent != locations.workspace && locations.recent != locations.legacy) readDirectory(locations.recent, false);
        return result;
    }

    std::atomic<uint64_t> revision {0};
    std::optional<Locations> waiting;
    bool startFailed = false;
    // The processor owns this worker and joins it before its module can unload.
    std::future<Result> completion;
    std::thread worker;
};

inline constexpr int presetBrowserWidth = 660, presetBrowserHeight = 440;
inline constexpr int presetFrameFooterGap = SettingsPanel::padding / 2;

inline juce::Rectangle<int> presetListArea(const SettingsPanel& frame)
{
    auto bounds = frame.contentBounds();
    return bounds.withBottom(bounds.getBottom() + presetFrameFooterGap);
}

inline void layoutPresetFilters(juce::Rectangle<int>& rows, juce::Component& search,
                                juce::Component& first, juce::Component* second = nullptr)
{
    search.setBounds(SettingsPanel::nextRow(rows));
    auto filters = SettingsPanel::nextRow(rows);
    if (second)
    {
        const auto width = (filters.getWidth() - SettingsPanel::padding) / 2;
        first.setBounds(filters.removeFromLeft(width));
        second->setBounds(filters.removeFromRight(width));
    }
    else
        first.setBounds(filters);
}

inline void placeInstrumentPresetWindow(juce::DialogWindow& browser, const juce::Component& owner)
{
    const auto usable = owner.getParentMonitorArea();
    const auto editor = owner.getScreenBounds();
    const auto width = browser.getWidth();
    const auto margin = SettingsPanel::padding;
    const auto right = editor.getRight() + margin;
    const auto left = editor.getX() - width - margin;
    if (right + width <= usable.getRight() || left >= usable.getX())
    {
        browser.setTopLeftPosition(right + width <= usable.getRight() ? right : left, browser.getY());
        return;
    }
    // Leave the bottom of the instrument available for its keyboard.
    const auto y = std::max(usable.getY() + margin, editor.getY() - margin);
    browser.setTopLeftPosition(browser.getX(), y);
}

class SoundPresetBrowser : public juce::Component, private juce::ListBoxModel, private juce::Timer, private juce::KeyListener
{
public:
    using Patch = PresetLibraryScanner::Patch;

    struct ViewState { juce::String query; int source = 1, style = 1; };

    struct Options
    {
        const char* title;
        const char* description;
        TrackBadge badge;
        const char* componentPrefix;
        std::vector<Patch> factory;
        std::vector<juce::String> groups;
        bool sidePanel = false, instrument = false;
        std::function<void(juce::Graphics&, juce::Rectangle<float>, size_t)> drawThumbnail {};
    };

    SoundPresetBrowser(PresetLibraryScanner& patchScanner, ViewState& state, Options options)
        : SoundPresetBrowser(state, std::move(options), &patchScanner) {}

    SoundPresetBrowser(ViewState& state, Options options, PresetLibraryScanner* patchScanner = nullptr)
        : scanner(patchScanner), viewState(state), entries(std::move(options.factory)),
          page(options.title, options.description, options.badge, 6), sidePanel(options.sidePanel), instrument(options.instrument),
          drawThumbnail(std::move(options.drawThumbnail)),
          results(sidePanel ? "Presets" : "Library")
    {
        sortEntries();

        source.setValueTitle(tr("Patch source"));
        source.setOnGlass(true);
        style.setValueTitle(tr(sidePanel ? "Type" : "Style"));
        style.setOnGlass(true);
        setUiTitle(search, "Search patches");
        const auto captionInk = instrument ? juce::Colour(0xffaac6b8) : secondary;
        search.setTextToShowWhenEmpty(tr("Search patches"), captionInk);
        source.addItem(tr("All patches"), 1);
        source.addItem(tr("Factory patches"), 2);
        source.addItem(tr("My patches"), 3);
        style.addItem(tr(sidePanel ? "All types" : "All styles"), 1);
        std::vector<std::pair<juce::String, int>> styles;
        for (size_t i = 0; i < options.groups.size(); ++i)
            styles.emplace_back(options.groups[i], static_cast<int>(i) + 2);
        std::stable_sort(styles.begin(), styles.end(), [](const auto& a, const auto& b) {
            return a.first.compareNatural(b.first) < 0;
        });
        for (const auto& [name, id] : styles) style.addItem(name, id);

        search.setText(viewState.query, false);
        source.setSelectedId(viewState.source, juce::dontSendNotification);
        style.setSelectedId(viewState.style, juce::dontSendNotification);
        source.onChange = style.onChange = search.onTextChange = [this] { filter(selectedPatch()); };
        search.onReturnKey = [this] { useSelected(std::max(0, list.getSelectedRow())); };
        for (auto* item : std::initializer_list<juce::Component*>{&search, &source, &style, &list, &empty})
            if (item != &source || scanner) results.addAndMakeVisible(*item);
        setUiTitle(list, options.title);
        list.setRowHeight(drawThumbnail ? 48 : 28);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setColour(juce::ListBox::outlineColourId, grid);
        list.setOutlineThickness(1);
        if (instrument)
        {
            const juce::Colour phosphor(0xffb2dfc4), well(0xff10231d), edge(0xff556257);
            results.useInstrumentColours();
            list.setColour(juce::ListBox::backgroundColourId, well);
            list.setColour(juce::ListBox::outlineColourId, edge);
            search.setColour(juce::TextEditor::backgroundColourId, well);
            search.setColour(juce::TextEditor::textColourId, phosphor);
            search.setColour(juce::TextEditor::outlineColourId, edge);
        }
        list.setModel(this);
        setUiCaption(empty, "No matching patches.");
        empty.setColour(juce::Label::textColourId, captionInk);
        empty.setJustificationType(juce::Justification::centred);
        empty.setInterceptsMouseClicks(false, false);
        if (sidePanel)
            addAndMakeVisible(results);
        else
        {
            addAndMakeVisible(page);
            page.addAndMakeVisible(results);
            page.layout = [this](juce::Rectangle<int> area) { layoutResults(area); };
        }
        for (auto* button : {&cancel, &use})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            if (!sidePanel) addAndMakeVisible(*button);
        }
        use.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        use.onClick = [this] { useSelected(list.getSelectedRow()); };
        cancel.onClick = [this] { close(); };
        if (sidePanel) results.addChildComponent(status);
        else addAndMakeVisible(status);
        status.setColour(juce::Label::textColourId, captionInk);
        status.setBorderSize({});
        search.setComponentID(juce::String(options.componentPrefix) + "-search");
        source.setComponentID(juce::String(options.componentPrefix) + "-source");
        style.setComponentID(juce::String(options.componentPrefix) + "-style");
        list.setComponentID(juce::String(options.componentPrefix) + "-results");
        cancel.setComponentID(juce::String(options.componentPrefix) + "-cancel");
        use.setComponentID(juce::String(options.componentPrefix) + "-use");
        filter();
        setSize(presetBrowserWidth, presetBrowserHeight);
    }

    ~SoundPresetBrowser() override
    {
        search.removeKeyListener(this);
        removeKeyListener(this);
        list.setModel(nullptr);
    }

    void startBrowsing(std::optional<size_t> initialPreset = {})
    {
        auditionMatches = true;
        addKeyListener(this);
        search.addKeyListener(this);
        auto initial = selectedPatch();
        if (initialPreset)
            for (const auto& patch : entries)
                if (patch.isFactory() && patch.preset == *initialPreset) { initial = patch; break; }
        filter(initial);
        if (sidePanel)
        {
            if (search.isShowing()) search.grabKeyboardFocus();
        }
        else list.grabKeyboardFocus();
    }
    void refreshSaved(PresetLibraryScanner::Locations locations)
    {
        if (!scanner) return;
        scanning = true;
        scanFailed = false;
        scanner->refresh(std::move(locations));
        updateStatus(list.getSelectedRow());
        startTimer(35);
    }
    std::function<juce::String(const Patch&)> onPreview;
    std::function<void(const Patch&)> onUse;
    std::function<void()> onClose;


    void paint(juce::Graphics& graphics) override { if (!instrument) graphics.fillAll(panel); }
    void resized() override
    {
        if (sidePanel)
        {
            layoutResults(getLocalBounds());
            return;
        }
        auto area = getLocalBounds().reduced(SettingsPanel::padding);
        status.setBounds(layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, use));
        page.setBounds(getLocalBounds().withBottom(area.getBottom() + presetFrameFooterGap));
    }

private:
    void layoutResults(juce::Rectangle<int> area)
    {
        results.setBounds(area);
        auto rows = sidePanel ? results.contentBounds() : presetListArea(results);
        if (scanner) layoutPresetFilters(rows, search, source, &style);
        else layoutPresetFilters(rows, search, style);
        if (sidePanel && status.isVisible())
        {
            status.setBounds(rows.removeFromBottom(SettingsPanel::rowHeight));
            rows.removeFromBottom(SettingsPanel::padding);
        }
        list.setBounds(rows);
        empty.setBounds(rows);
    }

    void sortEntries()
    {
        std::stable_sort(entries.begin(), entries.end(), [](const Patch& a, const Patch& b) {
            const auto order = a.name.compareNatural(b.name);
            return order != 0 ? order < 0 : a.isFactory() && !b.isFactory();
        });
    }

    void timerCallback() override
    {
        auto result = scanner->poll();
        if (!result) return;
        stopTimer();
        scanning = false;
        scanFailed = result->failed;
        if (result->failed)
        {
            updateStatus(list.getSelectedRow());
            return;
        }
        const auto prior = selectedPatch();
        visible.clear();
        std::erase_if(entries, [](const Patch& patch) { return !patch.isFactory(); });
        entries.insert(entries.end(), std::make_move_iterator(result->patches.begin()), std::make_move_iterator(result->patches.end()));
        sortEntries();
        filter(prior);
    }

    void filter(const std::optional<Patch>& previous = {})
    {
        viewState = {search.getText(), scanner ? source.getSelectedId() : 2, style.getSelectedId()};
        const auto savedOnly = viewState.source == 3;
        style.setEnabled(!savedOnly);
        visible.clear();
        const auto query = viewState.query.trim();
        for (const auto& patch : entries)
        {
            if ((viewState.source == 2 && !patch.isFactory()) || (savedOnly && patch.isFactory()))
                continue;
            if (!savedOnly && viewState.style > 1 && (!patch.isFactory() || viewState.style != static_cast<int>(patch.style) + 2))
                continue;
            if (query.isEmpty() || patch.name.containsIgnoreCase(query) || patch.group.containsIgnoreCase(query) ||
                patch.description.containsIgnoreCase(query))
                visible.push_back(&patch);
        }
        {
            const juce::ScopedValueSetter rebuilding(rebuildingList, true);
            list.deselectAllRows();
            list.updateContent();
            const auto prior = previous ? std::find_if(visible.begin(), visible.end(), [&](const Patch* patch) {
                return *patch == *previous;
            }) : visible.end();
            if (prior != visible.end()) list.selectRow(static_cast<int>(prior - visible.begin()));
            else if (!sidePanel && auditionMatches && !visible.empty()) list.selectRow(0);
        }
        if (!sidePanel && auditionMatches && list.getSelectedRow() >= 0)
            previewSelection(list.getSelectedRow());
        else updateStatus(list.getSelectedRow());
        empty.setVisible(visible.empty());
        list.repaint();
    }

    const Patch* patchAt(int row) const
    {
        return juce::isPositiveAndBelow(row, visible.size()) ? visible[static_cast<size_t>(row)] : nullptr;
    }

    std::optional<Patch> selectedPatch() const
    {
        if (const auto* patch = patchAt(list.getSelectedRow())) return *patch;
        return {};
    }

    int getNumRows() override { return static_cast<int>(visible.size()); }
    void selectedRowsChanged(int row) override
    {
        if (rebuildingList) return;
        if (juce::ModifierKeys::getCurrentModifiers().isPopupMenu())
        {
            previewError.clear();
            updateStatus(row);
            return;
        }
        previewSelection(row);
    }

    void previewSelection(int row)
    {
        previewError.clear();
        if (const auto* patch = patchAt(row); patch && onPreview && (sidePanel || previewed != *patch))
        {
            previewError = onPreview(*patch);
            if (previewError.isEmpty()) previewed = *patch;
            else previewed.reset();
        }
        updateStatus(row);
    }

    void updateStatus(int row)
    {
        const auto* patch = patchAt(row);
        use.setEnabled(patch && previewed == *patch);
        const auto detail = patch ? (patch->isFactory() ? patch->description : patch->file.getFullPathName()) : juce::String{};
        const auto message = patch && previewError.isNotEmpty() ? tr(previewError)
            : scanning ? tr("Searching for saved patches...")
            : scanFailed ? tr("Could not read the patch library.") : detail;
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
        if (sidePanel)
        {
            const bool hasError = (patch && previewError.isNotEmpty()) || scanFailed;
            if (status.isVisible() != hasError)
            {
                status.setVisible(hasError);
                layoutResults(getLocalBounds());
            }
        }
        setUiCaption(empty, scanning ? "Searching for saved patches..." : "No matching patches.");
    }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return;
        const auto& patch = *visible[static_cast<size_t>(row)];
        if (instrument)
        {
            if (selected) {
                g.fillAll(juce::Colour(0xff294637));
                juce::Path marker;
                marker.addTriangle(3, height*.5f-3, 3, height*.5f+3, 8, height*.5f);
                g.setColour(juce::Colour(0xffe4a054));
                g.fillPath(marker);
            }
            else if (row % 2) g.fillAll(juce::Colour(0xff172d24));
        }
        else if (selected) g.fillAll(interfaceColours.active);
        else if (row % 2 != 0) g.fillAll(panel);
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(SettingsPanel::padding, 0);
        if (drawThumbnail)
        {
            const auto tile = area.removeFromLeft(92).reduced(0, 3);
            g.setColour(juce::Colour(0xff0b1d16));
            g.fillRoundedRectangle(tile.toFloat(), 3.f);
            drawThumbnail(g, tile.toFloat().reduced(2), patch.preset);
            area.removeFromLeft(SettingsPanel::padding);
            auto title = area.removeFromTop(height / 2).withTrimmedTop(3);
            g.setColour(juce::Colour(0xffd2eddb));
            g.drawFittedText(patch.name, title, juce::Justification::centredLeft, 1);
            g.setColour(juce::Colour(0xffaac6b8));
            g.drawFittedText(patch.group, area.withTrimmedBottom(3), juce::Justification::centredLeft, 1);
            return;
        }
        auto detail = area.removeFromRight(area.getWidth() * 2 / 5);
        auto detailText = patch.group;
        if (!sidePanel)
        {
            detailText = tr(patch.isFactory() ? "Factory" : "My patches");
            if (patch.group.isNotEmpty()) detailText += "  /  " + patch.group;
        }
        g.setColour(instrument ? juce::Colour(0xffaac6b8) : (selected ? text : secondary));
        g.drawFittedText(detailText,
                         detail, juce::Justification::centredRight, 1);
        g.setColour(instrument ? juce::Colour(0xffd2eddb) : text);
        g.drawFittedText(patch.name, area.withTrimmedRight(SettingsPanel::padding), juce::Justification::centredLeft, 1);
    }
    void listBoxItemClicked(int row, const juce::MouseEvent& event) override
    {
        if (!event.mods.isPopupMenu() && (sidePanel || !use.isEnabled()) && previewError.isEmpty())
            previewSelection(row);
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()) useSelected(row);
    }
    void returnKeyPressed(int row) override { useSelected(row); }

    void useSelected(int row)
    {
        if (sidePanel) { previewSelection(row); return; }
        if (!patchAt(row) || !onUse) return;
        if (list.getSelectedRow() != row) list.selectRow(row);
        else if (!use.isEnabled()) previewSelection(row);
        if (const auto* patch = patchAt(row); patch && previewed == *patch)
        {
            onUse(*patch);
            close();
        }
    }
    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override
    {
        if (key.isKeyCode(juce::KeyPress::escapeKey))
        {
            close();
            return true;
        }
        if (origin == &search && !key.getModifiers().isAnyModifierKeyDown() &&
            (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)))
            return list.keyPressed(key);
        return false;
    }

    void close()
    {
        stopTimer();
        if (onClose) onClose();
        else if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
    }

    PresetLibraryScanner* const scanner;
    ViewState& viewState;
    std::optional<Patch> previewed;
    juce::String previewError;
    bool scanning = false, scanFailed = false, rebuildingList = false, auditionMatches = false;
    std::vector<Patch> entries;
    std::vector<const Patch*> visible;
    SettingsPage page;
    const bool sidePanel, instrument;
    const std::function<void(juce::Graphics&, juce::Rectangle<float>, size_t)> drawThumbnail;
    SettingsPanel results;
    SettingsTextEditor search;
    PluginValueButton source, style;
    juce::Label status, empty;
    juce::TextButton cancel {tr("Cancel")}, use {tr("Use")};
    juce::ListBox list;
};
}
