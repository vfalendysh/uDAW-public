#pragma once

#include "Application/AlertStyle.h"
#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "ProjectFiles.h"
#include <set>

namespace studio
{
class ProjectBrowser final : public juce::Component, private juce::ListBoxModel
{
    using Grid = SettingsPanel;

public:
    ProjectBrowser(std::vector<juce::File> recent, juce::File initial)
        : folder(std::move(initial)), recentFiles(std::move(recent))
    {
        list.setModel(this);
        list.setRowHeight(Grid::rowHeight);
        list.setOutlineThickness(1);
        list.setColour(juce::ListBox::outlineColourId, grid);
        list.getViewport()->setScrollBarsShown(true, false);
        list.setColour(juce::ListBox::backgroundColourId, background);
        projects.addAndMakeVisible(list);
        sort.addItem(tr("Recently modified"), 1);
        sort.addItem(tr("Project name"), 2);
        sort.setSelectedId(1, juce::dontSendNotification);
        Grid::styleLabel(sortLabel, "Sort by");
        Grid::styleChoice(sort, "Sort projects");
        projects.addAndMakeVisible(sortLabel);
        sort.onChange = [this] { sortRows(selectedFile()); };
        projects.addAndMakeVisible(sort);
        details.setMultiLine(true);
        details.setReadOnly(true);
        details.setTitle(tr("Project details"));
        detailPanel.addAndMakeVisible(details);
        status.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(status);
        for (auto* button : {&browse, &rename, &duplicate, &open, &close})
            styleButton(*button);
        projects.addAndMakeVisible(browse);
        detailPanel.addAndMakeVisible(rename);
        detailPanel.addAndMakeVisible(duplicate);
        addAndMakeVisible(open);
        addAndMakeVisible(close);
        page.addAndMakeVisible(projects);
        page.addAndMakeVisible(detailPanel);
        addAndMakeVisible(page);
        page.layout = [this](juce::Rectangle<int> area) {
            projects.setBounds(area.removeFromLeft((area.getWidth() - Grid::padding) / 2));
            detailPanel.setBounds(area.withTrimmedLeft(Grid::padding));
            auto projectRows = projects.contentBounds();
            sort.setBounds(Grid::fieldBounds(Grid::nextRow(projectRows), sortLabel));
            browse.setBounds(Grid::nextRow(projectRows).removeFromRight(136));
            list.setBounds(projectRows);
            auto detailRows = detailPanel.contentBounds();
            auto actions = Grid::nextRow(detailRows);
            duplicate.setBounds(actions.removeFromRight(122));
            rename.setBounds(actions.withTrimmedRight(Grid::padding).removeFromRight(122));
            details.setBounds(detailRows);
        };
        open.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        open.onClick = [this] { openSelection(); };
        close.onClick = [this] { closeBrowser(); };
        browse.onClick = [this] { chooseFolder(false); };
        duplicate.onClick = [this] {
            if (!duplicating) chooseFolder(true);
            else if (cancelDuplicate) cancelDuplicate();
        };
        rename.onClick = [this] { renameSelection(); };
        reload({});
        setSize(820, 456);
    }

    ~ProjectBrowser() override
    {
        if (duplicating && cancelDuplicate) cancelDuplicate();
        list.setModel(nullptr);
    }

    void browseFolder(const juce::File& selected)
    {
        if (folder != selected) duplicates.clear();
        folder = selected;
        reload(selectedFile());
    }

    std::function<void(const juce::File&)> onOpen;
    std::function<void(const juce::File&, const juce::String&)> onRename;
    std::function<void(const juce::File&, const juce::File&, std::function<void(const juce::String&)>)> onDuplicate;
    std::function<void()> cancelDuplicate;

    void paint(juce::Graphics& graphics) override { graphics.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding);
        status.setBounds(layoutSettingsFooter(footer.withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0), close, open));
        page.setBounds(area);
    }

private:
    struct Row
    {
        juce::File file;
        juce::Time modified;
        int64_t size;
        std::optional<ProjectSummary> info;
        juce::String title() const
        {
            return info ? info->title : projectFiles::displayName(file);
        }
    };

    void reload(const juce::File& selection, const juce::File& changed = {})
    {
        std::set<juce::File> files(recentFiles.begin(), recentFiles.end());
        files.insert(duplicates.begin(), duplicates.end());
        if (folder.isDirectory())
        {
            for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, projectFiles::filter))
                files.insert(file);
            for (const auto& directory : folder.findChildFiles(juce::File::findDirectories, false))
                for (const auto& file : projectFiles::manifests(directory))
                    if (file.existsAsFile()) files.insert(file);
        }
        std::map<juce::File, Row> cached;
        for (auto& row : rows)
        {
            const auto key = row.file;
            cached.emplace(key, std::move(row));
        }
        rows.clear();
        for (const auto& file : files)
        {
            if (!file.existsAsFile()) continue;
            const auto modified = file.getLastModificationTime();
            const auto size = file.getSize();
            const auto old = cached.find(file);
            if (old != cached.end() && file != changed && old->second.modified == modified && old->second.size == size)
                rows.push_back(std::move(old->second));
            else
                rows.push_back({file, modified, size, Session::inspectProject(file)});
        }
        sortRows(selection);
    }

    void sortRows(const juce::File& selection)
    {
        std::sort(rows.begin(), rows.end(), [this](const Row& a, const Row& b) {
            if (sort.getSelectedId() == 1 && a.modified != b.modified)
                return a.modified > b.modified;
            const auto order = a.title().compareNatural(b.title());
            return order != 0 ? order < 0 : a.file < b.file;
        });
        const auto next = std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return row.file == selection; });
        list.updateContent();
        if (!rows.empty())
            list.selectRow(next == rows.end() ? 0 : static_cast<int>(next - rows.begin()));
        selectedRowsChanged(list.getSelectedRow());
        list.repaint();
    }

    int getNumRows() override { return static_cast<int>(rows.size()); }
    void paintListBoxItem(int row, juce::Graphics& graphics, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows()))
            return;
        graphics.fillAll(selected ? interfaceColours.active : row % 2 == 0 ? background : panel);
        graphics.setColour(text);
        graphics.setFont(juce::FontOptions(14.0f));
        graphics.drawFittedText(rows[static_cast<size_t>(row)].title(), {8, 0, width - 16, height}, juce::Justification::centredLeft, 1);
    }

    void selectedRowsChanged(int index) override
    {
        const auto valid = juce::isPositiveAndBelow(index, getNumRows());
        open.setEnabled(valid && !duplicating);
        rename.setEnabled(valid && !duplicating && rows[static_cast<size_t>(index)].info.has_value());
        duplicate.setEnabled(duplicating || rename.isEnabled());
        if (!valid)
        {
            details.setText(tr("Choose a folder to browse projects."));
            return;
        }
        const auto& row = rows[static_cast<size_t>(index)];
        auto label = row.title() + "\n" + row.modified.formatted("%x %X") + "\n" + row.file.getFullPathName();
        if (row.info)
        {
            label += "\n\n" + juce::String(row.info->tracks) + " " + tr("tracks") + "   " +
                juce::String(row.info->tempo, 1) + " BPM";
            if (row.info->memo.isNotEmpty())
                label += "\n\n" + row.info->memo;
        }
        else
            label += "\n\n" + tr("The project could not be inspected.");
        details.setText(label);
        details.setCaretPosition(0);
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { openSelection(); }
    void returnKeyPressed(int) override { openSelection(); }

    juce::File selectedFile() const
    {
        const auto index = list.getSelectedRow();
        return juce::isPositiveAndBelow(index, static_cast<int>(rows.size())) ? rows[static_cast<size_t>(index)].file : juce::File{};
    }
    void openSelection()
    {
        const auto file = selectedFile();
        if (duplicating || file == juce::File{} || !onOpen)
            return;
        auto action = onOpen;
        juce::MessageManager::callAsync([action = std::move(action), file] { action(file); });
        closeBrowser();
    }
    void closeBrowser()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }
    void chooseFolder(bool makeCopy)
    {
        if (picker)
            return;
        const auto source = selectedFile();
        picker = std::make_unique<juce::FileChooser>(tr(makeCopy ? "Choose a folder for the duplicate" : "Browse a project folder"),
                                                    folder, "*", true, false, this);
        picker->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<ProjectBrowser>(this), source, makeCopy](const juce::FileChooser& chooser) {
                auto* view = safe.getComponent();
                if (!view)
                    return;
                const auto selected = chooser.getResult();
                view->picker.reset();
                if (!selected.isDirectory())
                    return;
                if (!makeCopy)
                {
                    view->browseFolder(selected);
                    return;
                }
                if (!view->onDuplicate)
                    return;
                const auto destination = selected.getChildFile(projectFiles::manifest);
                view->setDuplicating(true);
                view->onDuplicate(source, destination, [safe, destination](const juce::String& error) {
                    if (!safe) return;
                    safe->setDuplicating(false);
                    if (error.isEmpty())
                    {
                        safe->duplicates.insert(destination);
                        safe->reload(destination, destination);
                    }
                    safe->status.setText(error.isEmpty() ? tr("Project duplicated.") : error, juce::dontSendNotification);
                });
            });
    }
    void setDuplicating(bool active)
    {
        duplicating = active;
        duplicate.setButtonText(tr(active ? "Cancel" : "Duplicate..."));
        duplicate.setTitle(duplicate.getButtonText());
        browse.setEnabled(!active);
        selectedRowsChanged(list.getSelectedRow());
        if (active) status.setText(tr("Duplicating project..."), juce::dontSendNotification);
    }
    void renameSelection()
    {
        const auto index = list.getSelectedRow();
        if (!juce::isPositiveAndBelow(index, getNumRows()))
            return;
        const auto row = rows[static_cast<size_t>(index)];
        auto* dialog = new juce::AlertWindow(tr("Rename Project"), tr("Rename the project shown in uDAW."),
                                            juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("name", row.title(), tr("Project name"));
        dialog->addButton(tr("Save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton(tr("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        layoutAlertButtons(*dialog);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<ProjectBrowser>(this), dialog, file = row.file](int result) {
                if (auto* view = safe.getComponent(); result == 1 && view != nullptr)
                {
                    const auto title = dialog->getTextEditorContents("name").trim();
                    const auto error = Session::renameProject(file, title);
                    if (error.isEmpty())
                    {
                        if (view->onRename) view->onRename(file, title);
                        view->reload(file, file);
                    }
                    view->status.setText(error.isEmpty() ? tr("Project renamed.") : error, juce::dontSendNotification);
                }
            }), true);
    }

    juce::File folder;
    const std::vector<juce::File> recentFiles;
    std::set<juce::File> duplicates;
    bool duplicating = false;
    std::vector<Row> rows;
    juce::ListBox list;
    juce::ComboBox sort;
    SettingsTextEditor details;
    SettingsPage page {"Project Browser", "Browse, open, and manage saved projects.", TrackBadge::sample, 5};
    SettingsPanel projects {"Projects"}, detailPanel {"Project details"};
    juce::Label sortLabel, status;
    juce::TextButton browse {"Browse Folder..."}, rename {"Rename..."}, duplicate {"Duplicate..."}, open {"Open"}, close {"Close"};
    std::unique_ptr<juce::FileChooser> picker;
};
}
