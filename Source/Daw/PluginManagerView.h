#pragma once

#include "PluginCatalog.h"
#include "InsertActions.h"
#include "../Shared/UserWorkspace.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class PluginManagerView final : public juce::Component, private juce::ChangeListener, private juce::ListBoxModel
{
    static constexpr int indent = 24, iconSize = 16, iconGap = 6, checkboxWidth = 24;

    struct Item
    {
        juce::String name;
        juce::File location;
        std::optional<juce::PluginDescription> plugin;
        bool standard = false;
        std::vector<Item> children;

        juce::String path() const { return plugin ? plugin->fileOrIdentifier : location.getFullPathName(); }

        Item& getFolder(const juce::File& folder, juce::String label = {}, bool standardFolder = false)
        {
            for (auto& item : children)
                if (!item.plugin && item.location == folder) return item;
            if (label.isEmpty()) label = folder.getFileName().isNotEmpty() ? folder.getFileName() : folder.getFullPathName();
            return children.emplace_back(Item{std::move(label), folder, {}, standardFolder, {}});
        }

        void addPlugin(const juce::PluginDescription& entry)
        {
            children.push_back({entry.name, juce::File(entry.fileOrIdentifier).getParentDirectory(), entry, false, {}});
        }
    };

    struct Entry
    {
        juce::String name;
        juce::File location;
        std::optional<juce::PluginDescription> plugin;
        int depth = 0;
        bool expanded = false, enabled = true, active = true;

        bool sameItem(const Entry& other) const
        {
            if (plugin && other.plugin)
                return plugin->fileOrIdentifier == other.plugin->fileOrIdentifier && PluginRuntime::sameExternalClass(*plugin, *other.plugin);
            return !plugin && !other.plugin && location == other.location;
        }
    };

    struct Columns
    {
        juce::Rectangle<int> enabled, name, directory;
    };

    static Columns columns(juce::Rectangle<int> row)
    {
        const auto directory = row.removeFromRight(row.getWidth() / 3);
        const auto enabled = row.removeFromLeft(checkboxWidth);
        row.removeFromLeft(iconGap);
        return {enabled, row.withTrimmedRight(SettingsPanel::padding), directory};
    }

    static juce::String standardFolderName(const juce::File& folder)
    {
        using File = juce::File;
        if (folder.getFileName().equalsIgnoreCase("CLAP") || folder.getFileName().equalsIgnoreCase(".clap"))
            return tr("CLAP plug-ins");
       #if JUCE_WINDOWS
        const auto user = File::getSpecialLocation(File::windowsLocalAppData);
        const auto programFiles = File::getSpecialLocation(File::globalApplicationsDirectory);
        const auto programFilesX86 = File::getSpecialLocation(File::globalApplicationsDirectoryX86);
        if (folder.isAChildOf(user)) return tr("Current user VST3 plug-ins");
        if (programFilesX86 != File{} && programFilesX86 != programFiles && folder.isAChildOf(programFilesX86))
            return tr("System VST3 plug-ins (32-bit)");
       #if JUCE_64BIT
        if (folder.isAChildOf(programFiles)) return tr("System VST3 plug-ins (64-bit)");
       #else
        if (folder.isAChildOf(programFiles)) return tr("System VST3 plug-ins (32-bit)");
       #endif
       #else
        if (folder.isAChildOf(File::getSpecialLocation(File::userHomeDirectory))) return tr("Current user VST3 plug-ins");
        if (folder.isAChildOf(File("/usr/local"))) return tr("Local system VST3 plug-ins");
       #endif
        return tr("System VST3 plug-ins");
    }

    static void drawIcon(juce::Graphics& g, juce::Rectangle<int> bounds, bool folder, bool expanded, bool active)
    {
        g.setColour(active ? text : secondary.withAlpha(0.65f));
        juce::Path icon;
        if (folder)
        {
            icon.startNewSubPath(1, 12.5f);
            icon.lineTo(1, 4);
            icon.quadraticTo(1, 2.8f, 2.2f, 2.8f);
            icon.lineTo(6, 2.8f);
            icon.lineTo(8, 5);
            icon.lineTo(13.5f, 5);
            icon.quadraticTo(14.5f, 5, 14.5f, 6);
            icon.lineTo(14.5f, expanded ? 8.0f : 12.5f);
            icon.quadraticTo(14.5f, 13.3f, 13.5f, 13.3f);
            icon.lineTo(2, 13.3f);
            icon.quadraticTo(1, 13.3f, 1, 12.5f);
            icon.closeSubPath();
            if (expanded)
            {
                icon.startNewSubPath(1.3f, 13);
                icon.lineTo(4, 8.4f);
                icon.lineTo(15, 8.4f);
                icon.lineTo(13.7f, 13);
            }
        }
        else
        {
            icon = makePluginBadgeGlyph();
            icon.scaleToFit(1, 1, 14, 14, true);
        }
        g.strokePath(icon, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                     juce::AffineTransform::translation(static_cast<float>(bounds.getX()), static_cast<float>(bounds.getY())));
    }

    struct DisclosureButton final : juce::Button
    {
        DisclosureButton() : Button(juce::String{}) {}

        void paintButton(juce::Graphics& g, bool highlighted, bool down) override
        {
            if (highlighted || down || hasKeyboardFocus(false))
            {
                g.setColour(secondary.withAlpha(down ? 0.26f : 0.15f));
                g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(0, 3), 3);
            }
        }
    };

    struct Row final : juce::Component, juce::SettableTooltipClient
    {
        explicit Row(PluginManagerView& owner) : view(owner)
        {
            for (auto* caption : {&label, &directory})
            {
                caption->setBorderSize({});
                caption->setInterceptsMouseClicks(false, false);
                addAndMakeVisible(*caption);
            }
            check.setTooltip(tr("Show this item in the plug-in picker."));
            check.onClick = [this] {
                if (entry) view.setEntryEnabled(*entry, check.getToggleState());
            };
            disclose.setTriggeredOnMouseDown(false);
            disclose.onClick = [this] {
                if (entry && !entry->plugin) view.toggleDirectory(entry->location, entry->expanded);
            };
            addAndMakeVisible(check);
            addAndMakeVisible(disclose);
            setInterceptsMouseClicks(false, true);
        }

        void bind(const Entry& item)
        {
            if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() && entry &&
                !entry->sameItem(item) && (check.isDown() || disclose.isDown()))
            {
                check.setState(juce::Button::buttonNormal);
                disclose.setState(juce::Button::buttonNormal);
            }
            entry = item;
            check.setTitle(item.name);
            check.setToggleState(item.enabled, juce::dontSendNotification);
            disclose.setVisible(!item.plugin);
            disclose.setTitle(trf(item.expanded ? "Collapse {0}" : "Expand {0}", {item.name}));
            label.setText(item.name, juce::dontSendNotification);
            label.setColour(juce::Label::textColourId, item.active ? text : secondary.withAlpha(0.7f));
            directory.setColour(juce::Label::textColourId, item.active ? secondary : secondary.withAlpha(0.6f));
            setTooltip(item.location.getFullPathName());
            resized();
            repaint();
        }

        void resized() override
        {
            const auto width = view.list.getWidth() - view.list.getViewport()->getScrollBarThickness();
            const auto positions = columns(getLocalBounds().withWidth(juce::jmax(0, width)));
            check.setBounds(positions.enabled);
            directory.setBounds(positions.directory);
            if (entry)
            {
                const auto path = entry->location.getFullPathName();
                const auto font = directory.getFont();
                const auto fits = [&](const auto& candidate) {
                    return juce::GlyphArrangement::getStringWidthInt(font, candidate) <= positions.directory.getWidth();
                };
                auto display = path;
                if (!fits(path))
                {
                    int low = 0, high = path.length();
                    while (low < high)
                    {
                        const auto length = (low + high + 1) / 2;
                        if (fits("..." + path.getLastCharacters(length))) low = length;
                        else high = length - 1;
                    }
                    display = "..." + path.getLastCharacters(low);
                }
                directory.setText(display, juce::dontSendNotification);
            }
            const auto branchOffset = juce::jmin(entry ? entry->depth * indent : 0,
                                                juce::jmax(0, positions.name.getWidth() - iconSize - iconGap - 32));
            auto title = positions.name.withTrimmedLeft(branchOffset);
            icon = title.removeFromLeft(iconSize).withSizeKeepingCentre(iconSize, iconSize);
            disclose.setBounds(icon.withY(0).withHeight(getHeight()));
            title.removeFromLeft(iconGap);
            label.setBounds(title);
        }

        void paint(juce::Graphics& g) override
        {
            if (entry) drawIcon(g, icon, !entry->plugin, entry->expanded, entry->active);
        }

        PluginManagerView& view;
        std::optional<Entry> entry;
        juce::Rectangle<int> icon;
        juce::ToggleButton check;
        DisclosureButton disclose;
        juce::Label label, directory;
    };

public:
    explicit PluginManagerView(std::shared_ptr<PluginCatalog> installed)
        : catalog(std::move(installed)), openFolders(catalog->managerOpenFolders())
    {
        addAndMakeVisible(page);
        page.setBadgeGlyph(makePluginBadgeGlyph());
        page.addAndMakeVisible(library);
        list.setModel(this);
        list.setRowHeight(SettingsPanel::rowHeight);
        list.setOutlineThickness(0);
        list.getViewport()->setScrollBarsShown(true, false);
        list.setColour(juce::ListBox::backgroundColourId, background);
        setUiTitle(list, "Plug-ins by folder");
        library.addAndMakeVisible(list);
        SettingsPanel::styleLabel(pluginsHeading, "Plugins");
        SettingsPanel::styleLabel(directoryHeading, "Directory");
        for (auto* heading : {&pluginsHeading, &directoryHeading})
        {
            heading->setBorderSize({});
            library.addAndMakeVisible(*heading);
        }
        setUiTitle(search, "Search plug-ins and folders");
        search.setTextToShowWhenEmpty(tr("Search plug-ins and folders"), secondary);
        search.setColour(juce::TextEditor::backgroundColourId, background);
        search.setColour(juce::TextEditor::outlineColourId, grid.brighter(0.15f));
        search.setColour(juce::TextEditor::textColourId, text);
        search.onTextChange = [this] { updateList(); };
        search.onEscapeKey = [this] { search.clear(); };
        SettingsPanel::styleChoice(sort, "Sort plug-ins and folders by name");
        sort.addItem(tr("Name (A-Z)"), 1);
        sort.addItem(tr("Name (Z-A)"), 2);
        sort.setSelectedId(1, juce::dontSendNotification);
        sort.onChange = [this] { updateList(); };
        library.addAndMakeVisible(search);
        library.addAndMakeVisible(sort);
        for (auto* button : {&addFolder, &addPlugin, &rescan, &close})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        addFolder.onClick = [this] { choose(false); };
        addPlugin.onClick = [this] { choose(true); };
        rescan.onClick = [this] { catalog->refresh(); };
        close.onClick = [this] {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->closeButtonPressed();
        };
        status.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(status);
        page.layout = [this](juce::Rectangle<int> area) {
            auto actions = SettingsPanel::nextRow(area);
            for (auto* button : {&addFolder, &addPlugin, &rescan})
            {
                button->setBounds(actions.removeFromLeft(120));
                actions.removeFromLeft(SettingsPanel::padding);
            }
            library.setBounds(area);
            auto controls = library.contentBounds();
            auto filters = SettingsPanel::nextRow(controls);
            sort.setBounds(filters.removeFromRight(142));
            filters.removeFromRight(SettingsPanel::padding);
            search.setBounds(filters);
            const auto headings = columns(controls.removeFromTop(SettingsPanel::rowHeight)
                .withTrimmedRight(list.getViewport()->getScrollBarThickness()));
            pluginsHeading.setBounds(headings.name);
            directoryHeading.setBounds(headings.directory);
            list.setBounds(controls);
        };
        catalog->ensureLoaded();
        catalog->addChangeListener(this);
        updateList();
        setSize(770, 525);
    }

    ~PluginManagerView() override
    {
        catalog->removeChangeListener(this);
        list.setModel(nullptr);
    }

    void paint(juce::Graphics& graphics) override { graphics.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + SettingsPanel::padding)
            .withTrimmedBottom(SettingsPanel::padding).reduced(SettingsPanel::padding, 0);
        close.setBounds(footer.removeFromRight(settingsButtonWidth));
        status.setBounds(footer.withTrimmedRight(SettingsPanel::padding));
        page.setBounds(area);
    }

#if defined(UDAW_ENABLE_TESTS)
    static bool testLocationPicker();

    static int testLayout(std::shared_ptr<PluginCatalog> testCatalog, const juce::File& screenshot)
    {
        if (!testLocationPicker()) return 5;
        auto content = std::make_unique<PluginManagerView>(testCatalog);
        auto& view = *content;
        if (view.visible.size() < static_cast<size_t>(PluginRuntime::defaultSearchLocations().getNumPaths())) return 1;
        if (std::any_of(view.visible.begin(), view.visible.end(), [](const Entry& row) { return row.depth != 0 || row.expanded; }))
            return 1;
       #if JUCE_WINDOWS
        using File = juce::File;
        const auto userVst3 = File::getSpecialLocation(File::windowsLocalAppData).getChildFile("Programs/Common/VST3");
        const auto systemVst3 = File::getSpecialLocation(File::globalApplicationsDirectory).getChildFile("Common Files/VST3");
        if (standardFolderName(userVst3) != tr("Current user VST3 plug-ins") ||
            standardFolderName(systemVst3) != tr(sizeof(void*) == 8 ? "System VST3 plug-ins (64-bit)" : "System VST3 plug-ins (32-bit)"))
            return 1;
       #endif
        Item root;
        auto& application = root.getFolder(userWorkspace::bundledInserts(), "uDAW application plug-ins");
        auto& effects = application.getFolder(application.location.getChildFile("Audio effects"));
        auto& guitar = effects.getFolder(effects.location.getChildFile("Guitar"));
        const auto add = [](Item& item, const char* name, int id) {
            juce::PluginDescription entry;
            entry.name = name;
            entry.uniqueId = id;
            entry.pluginFormatName = "VST3";
            entry.fileOrIdentifier = item.location.getChildFile(juce::String(name) + ".vst3").getFullPathName();
            item.addPlugin(entry);
        };
        add(guitar, "Clean Chorus", 5401);
        const auto guitarPath = guitar.location;
        add(effects, "Studio Delay", 5402);
        effects.getFolder(effects.location.getChildFile("Utility"));
        juce::DialogWindow frame("Plug-in manager layout", background, false);
        frame.setContentOwned(content.release(), true);
        frame.setVisible(true);
        const auto capture = [](PluginManagerView& editor, const juce::File& file) {
            if (file == juce::File{}) return true;
            auto output = file.createOutputStream();
            return output && output->setPosition(0) && output->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()), *output);
        };
        const auto collapsedScreenshot = screenshot == juce::File{} ? juce::File{} :
            screenshot.getSiblingFile(screenshot.getFileNameWithoutExtension() + "-collapsed.png");
        if (!capture(view, collapsedScreenshot)) return 3;
        view.visible.clear();
        view.appendRows(root, -1, {"Chorus"}, true, true);
        if (view.visible.size() != 4 || !view.visible.front().expanded || !view.openFolders.empty()) return 4;
        view.toggleDirectory(application.location, false);
        view.toggleDirectory(effects.location, false);
        view.toggleDirectory(guitarPath, false);
        {
            PluginManagerView reopened(testCatalog);
            reopened.visible.clear();
            reopened.appendRows(root, -1, {}, true, true);
            if (reopened.visible.size() != 6 || !reopened.visible[0].expanded || !reopened.visible[2].expanded) return 1;
        }
        for (int refresh = 0; refresh < 20; ++refresh)
        {
            view.visible.clear();
            view.appendRows(root, -1, {}, refresh % 2 != 0, true);
            view.list.updateContent();
            view.createComponentSnapshot(view.getLocalBounds());
        }
        const auto* rootRow = dynamic_cast<const Row*>(view.list.getComponentForRowNumber(0));
        const auto* folderRow = dynamic_cast<const Row*>(view.list.getComponentForRowNumber(2));
        auto* pluginRow = dynamic_cast<Row*>(view.list.getComponentForRowNumber(3));
        if (!rootRow || !folderRow || !pluginRow || pluginRow->label.getText() != "Clean Chorus" ||
            pluginRow->getTooltip() != guitarPath.getFullPathName() || !pluginRow->directory.getText().endsWith("Guitar") ||
            folderRow->check.getBounds() != pluginRow->check.getBounds() ||
            pluginRow->label.getX() - pluginRow->icon.getRight() != iconGap ||
            pluginRow->icon.getX() - folderRow->icon.getX() != indent ||
            view.pluginsHeading.getText() != tr("Plugins") || view.pluginsHeading.getY() != view.directoryHeading.getY() ||
            view.pluginsHeading.getX() - view.list.getX() != rootRow->icon.getX() ||
            view.directoryHeading.getX() - view.list.getX() != pluginRow->directory.getX()) return 2;
        if (!capture(view, screenshot)) return 3;
        view.visible.clear();
        view.appendRows(root, -1, {"Chorus"}, false, true);
        if (view.visible.size() != 4 || view.visible.back().name != "Clean Chorus") return 4;
        view.visible.clear();
        view.appendRows(root, -1, {}, false, true);
        if (view.visible.size() != 6 || view.visible[2].name != "Utility" ||
            view.visible.back().name != "Studio Delay") return 5;
        view.toggleDirectory(application.location, true);
        PluginManagerView reopened(testCatalog);
        reopened.visible.clear();
        reopened.appendRows(root, -1, {}, true, true);
        if (reopened.visible.size() != 1 || reopened.visible.front().expanded) return 1;
        return 0;
    }
#endif

private:
    int getNumRows() override { return static_cast<int>(visible.size()); }

    juce::String getNameForRow(int row) override
    {
        return juce::isPositiveAndBelow(row, getNumRows()) ? visible[static_cast<size_t>(row)].name : juce::String{};
    }

    void paintListBoxItem(int, juce::Graphics& g, int, int, bool selected) override
    {
        if (selected) g.fillAll(grid.withAlpha(0.35f));
    }

    juce::Component* refreshComponentForRow(int row, bool, juce::Component* existing) override
    {
        std::unique_ptr<Row> component(static_cast<Row*>(existing));
        if (!juce::isPositiveAndBelow(row, getNumRows())) return nullptr;
        if (!component) component = std::make_unique<Row>(*this);
        component->bind(visible[static_cast<size_t>(row)]);
        return component.release();
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { returnKeyPressed(row); }

    void returnKeyPressed(int row) override
    {
        if (juce::isPositiveAndBelow(row, getNumRows()))
        {
            const auto entry = visible[static_cast<size_t>(row)];
            if (!entry.plugin) toggleDirectory(entry.location, entry.expanded);
        }
    }

    void toggleDirectory(const juce::File& directory, bool expanded)
    {
        if (expanded) openFolders.erase(directory);
        else openFolders.insert(directory);
        const auto safe = juce::Component::SafePointer<PluginManagerView>(this);
        juce::MessageManager::callAsync([safe] { if (safe) safe->updateList(); });
    }

    void setEntryEnabled(const Entry& item, bool enabled)
    {
        const auto saved = item.plugin ? catalog->setEnabled(*item.plugin, enabled) : catalog->setFolderEnabled(item.location, enabled);
        if (!saved)
        {
            const auto safe = juce::Component::SafePointer<PluginManagerView>(this);
            juce::MessageManager::callAsync([safe] {
                if (!safe) return;
                safe->updateList();
                safe->setStatus("Could not save plug-in settings.");
            });
            return;
        }
        if (!enabled) HostedPluginWindow::closeDisabledEditors();
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i) desktop.getComponent(i)->repaint();
    }

    void choose(bool module);

    void changeListenerCallback(juce::ChangeBroadcaster*) override { updateList(); }

    void setStatus(const juce::String& value) { status.setText(tr(value), juce::dontSendNotification); }

    void appendRows(Item& item, int depth, const juce::StringArray& words, bool ascending, bool ancestorsEnabled)
    {
        const auto start = visible.size();
        const auto enabled = depth < 0 || (item.plugin ? PluginCatalog::isIndividuallyEnabled(*item.plugin) : PluginCatalog::folderEnabled(item.location));
        const auto expanded = !item.plugin && (depth < 0 || openFolders.contains(item.location));
        if (depth >= 0) visible.push_back({item.name, item.location, item.plugin, depth, expanded, enabled, enabled && ancestorsEnabled});
        const auto childrenStart = visible.size();
        if (expanded || !words.isEmpty())
        {
            std::sort(item.children.begin(), item.children.end(), [ascending](const auto& a, const auto& b) {
                if (a.plugin.has_value() != b.plugin.has_value()) return !a.plugin.has_value();
                const auto order = a.name.compareNatural(b.name);
                if (order == 0) return a.path() < b.path();
                return ascending ? order < 0 : order > 0;
            });
            for (auto& child : item.children) appendRows(child, depth + 1, words, ascending, enabled && ancestorsEnabled);
        }
        if (depth < 0 || words.isEmpty()) return;
        const auto detail = item.name + " " + item.path() + (item.plugin ? " " + item.plugin->manufacturerName : juce::String{});
        const auto matches = std::all_of(words.begin(), words.end(), [&](const auto& word) { return detail.containsIgnoreCase(word); });
        if (visible.size() > childrenStart) visible[start].expanded = true;
        else if (!matches && !item.standard) visible.pop_back();
    }

    void updateList()
    {
        const auto selectedRow = list.getSelectedRow();
        const auto selection = juce::isPositiveAndBelow(selectedRow, getNumRows())
            ? std::optional{visible[static_cast<size_t>(selectedRow)]} : std::nullopt;
        const auto scroll = list.getViewport()->getViewPositionY();
        Item root;
        const auto locations = PluginRuntime::searchLocations();
        const auto defaults = PluginRuntime::defaultSearchLocations();
        const auto bundled = userWorkspace::bundledInserts();
        const auto workspace = userWorkspace::root().getChildFile(userWorkspace::inserts);
        for (int i = 0; i < locations.getNumPaths(); ++i)
        {
            const auto folder = locations[i];
            juce::String label;
            if (folder == bundled) label = tr("uDAW application plug-ins");
            else if (folder == workspace) label = tr("Workspace plug-ins");
            else if (i < defaults.getNumPaths()) label = standardFolderName(folder);
            root.getFolder(folder, label, i < defaults.getNumPaths());
        }
        const auto& snapshot = catalog->snapshot();
        if (snapshot)
            for (const auto& entry : snapshot->entries)
            {
                const juce::File module(entry.fileOrIdentifier);
                juce::File base;
                for (int i = 0; i < locations.getNumPaths(); ++i)
                    if (const auto folder = locations[i]; module.isAChildOf(folder) && (base == juce::File{} || folder.isAChildOf(base)))
                        base = folder;
                if (base == juce::File{}) base = module.getParentDirectory();
                auto* parent = &root.getFolder(base);
                juce::Array<juce::File> subfolders;
                for (auto folder = module.getParentDirectory(); folder.isAChildOf(base); folder = folder.getParentDirectory())
                    subfolders.add(folder);
                for (int i = subfolders.size(); --i >= 0;) parent = &parent->getFolder(subfolders[i]);
                parent->addPlugin(entry);
            }
        auto words = juce::StringArray::fromTokens(search.getText(), " \t\r\n", "");
        words.removeEmptyStrings();
        visible.clear();
        appendRows(root, -1, words, sort.getSelectedId() != 2, true);
        list.deselectAllRows();
        list.updateContent();
        if (selection)
        {
            const auto found = std::find_if(visible.begin(), visible.end(), [&](const auto& entry) { return entry.sameItem(*selection); });
            if (found != visible.end()) list.selectRow(static_cast<int>(found - visible.begin()), true);
        }
        list.getViewport()->setViewPosition(0, scroll);
        list.repaint();
        rescan.setEnabled(!catalog->isScanning());
        if (catalog->isScanning()) setStatus("Scanning installed plug-ins...");
        else if (snapshot && snapshot->interrupted) setStatus("Plug-in scanning was interrupted.");
        else if (snapshot && !snapshot->saved) setStatus("Could not save the plug-in cache.");
        else if (snapshot && snapshot->failures > 0)
            setStatus(trf("Installed modules that could not be scanned: {0}", {juce::String(snapshot->failures)}));
        else setStatus("Folders and plug-ins with unchecked boxes are hidden from the picker.");
    }

    const std::shared_ptr<PluginCatalog> catalog;
    std::set<juce::File>& openFolders;
    SettingsPage page {"Manage Plug-ins", "Scan VST3 and CLAP plug-ins and choose which ones appear in the picker.", TrackBadge::effects, 5};
    SettingsPanel library {"Plug-ins by folder"};
    std::vector<Entry> visible;
    juce::ListBox list;
    juce::TextEditor search;
    juce::ComboBox sort;
    juce::Label pluginsHeading, directoryHeading;
    juce::TextButton addFolder {tr("Add folder...")}, addPlugin {tr("Add plug-in...")}, rescan {tr("Rescan")}, close {tr("Close")};
    juce::Label status;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
