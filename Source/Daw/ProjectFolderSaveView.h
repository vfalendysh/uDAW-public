#pragma once

#include "Application/AlertStyle.h"
#include "NewProjectView.h"
#include "SoundToolViews.h"

namespace studio
{
class ProjectFolderSaveView final : public SoundToolView, private juce::FileBrowserListener
{
    using Browser = juce::FileBrowserComponent;
public:
    ProjectFolderSaveView(const char* title, const juce::File& initial, const juce::File& current)
        : SoundToolView(title, "Choose a parent folder and enter a project folder name.",
                        TrackBadge::sample, "Project location", "Save"),
          browser(Browser::openMode | Browser::canSelectDirectories | Browser::filenameBoxIsReadOnly,
                  initial.getParentDirectory(), &foldersOnly, nullptr),
          currentFolder(current)
    {
        addRow(nameLabel, name, "Project name");
        name.setText(initial.getFileName(), false);
        name.onTextChange = [this] { updateDestination(); };
        name.onReturnKey = [this] { if (done.isEnabled()) done.triggerClick(); };
        setUiCaption(rename, "Rename folder...");
        setUiTooltip(rename, "Rename the selected folder (F2)");
        styleButton(rename);
        rename.onClick = [this] { beginRename(); };
        destination.setColour(juce::Label::textColourId, secondary);
        destination.setMinimumHorizontalScale(0.8f);
        for (auto* child : std::array<juce::Component*, 3>{&browser, &rename, &destination})
            panelContent.addAndMakeVisible(*child);
        browser.addListener(this);
        browser.addKeyListener(&renameKey);
        if (auto* list = dynamic_cast<juce::Component*>(browser.getDisplayComponent()))
            list->addKeyListener(&renameKey);
        layout = [this](juce::Rectangle<int> area) {
            auto commands = area.removeFromTop(SettingsPanel::rowHeight);
            rename.setBounds(commands.removeFromLeft(140));
            area.removeFromTop(SettingsPanel::padding);
            auto fields = area.removeFromBottom(55);
            placeRow(fields, nameLabel, name);
            destination.setBounds(fields);
            browser.setBounds(area.withTrimmedBottom(SettingsPanel::padding));
        };
        apply = [this] {
            if (const auto error = validate(); error.isNotEmpty())
            {
                setStatus(error);
                return false;
            }
            if (save) save(draft().file());
            return true;
        };
        setPreferredContentSize(660, 355, 355);
        updateDestination();
    }

    ~ProjectFolderSaveView() override
    {
        browser.removeKeyListener(&renameKey);
        if (auto* list = dynamic_cast<juce::Component*>(browser.getDisplayComponent()))
            list->removeKeyListener(&renameKey);
        browser.removeListener(this);
    }

    std::function<void(const juce::File&)> save;

#if defined(UDAW_ENABLE_TESTS)
    static bool testFolderRename(const juce::File& before, const juce::String& name)
    {
        return renameFolder(before, name);
    }
#endif

private:
    class RenameKey final : public juce::KeyListener
    {
    public:
        explicit RenameKey(ProjectFolderSaveView& view) : owner(view) {}
        bool keyPressed(const juce::KeyPress& key, juce::Component*) override
        {
            if (key != juce::KeyPress(juce::KeyPress::F2Key) || !owner.rename.isEnabled()) return false;
            owner.beginRename();
            return true;
        }
    private:
        ProjectFolderSaveView& owner;
    };

    NewProjectDraft draft() const { return {name.getText().trim(), browser.getRoot()}; }

    juce::String validate() const
    {
        const auto value = draft();
        if (!value.hasValidName()) return tr("Enter a valid project name.");
        if (!value.parent.isDirectory()) return tr("Choose an existing parent folder.");
        const auto folder = value.file().getParentDirectory();
        if (folder == currentFolder || folder.existsAsFile() || projectFiles::hasManifest(folder))
            return tr("That folder already contains a uDAW project. Choose a different folder.");
        return {};
    }

    void updateDestination()
    {
        const auto folder = selectedFolder();
        rename.setEnabled(folder.isDirectory() && folder != currentFolder && !currentFolder.isAChildOf(folder));
        const auto error = validate();
        done.setEnabled(error.isEmpty());
        setStatus(error);
        const auto path = draft().file().getFullPathName();
        destination.setText(path, juce::dontSendNotification);
    }

    void beginRename()
    {
        const auto folder = selectedFolder();
        if (renamePrompt || !rename.isEnabled()) return;
        auto prompt = std::make_unique<juce::AlertWindow>(tr("Rename folder"), juce::String{},
                                                        juce::MessageBoxIconType::NoIcon, this);
        prompt->addTextEditor("folder", folder.getFileName(), tr("Folder name"));
        prompt->addButton(tr("Rename"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        prompt->addButton(tr("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        layoutAlertButtons(*prompt);
        renamePrompt = prompt.get();
        const auto safe = juce::Component::SafePointer<ProjectFolderSaveView>(this);
        auto* window = prompt.release();
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, folder](int answer) {
            if (!safe) return;
            const auto name = window->getTextEditorContents("folder").trim();
            safe->renamePrompt = nullptr;
            if (answer != 1 || name == folder.getFileName()) return;
            if (!renameFolder(folder, name)) return safe->setStatus("Could not rename the folder. Choose a valid, unused name.");
            safe->browser.refresh();
            safe->updateDestination();
        }), true);
    }

    static bool renameFolder(const juce::File& folder, const juce::String& name)
    {
        const NewProjectDraft renamed{name, folder.getParentDirectory()};
        if (!renamed.hasValidName()) return false;
        const auto target = renamed.file().getParentDirectory();
        std::error_code error;
        if (!folder.isDirectory() || target.exists()) return false;
        std::filesystem::rename(std::filesystem::u8path(folder.getFullPathName().toStdString()),
                               std::filesystem::u8path(target.getFullPathName().toStdString()), error);
        return !error;
    }

    juce::File selectedFolder() const
    {
        const auto* list = browser.getDisplayComponent();
        return list && list->getNumSelectedFiles() == 1 ? list->getSelectedFile(0) : juce::File{};
    }

    void selectionChanged() override { updateDestination(); }
    void fileClicked(const juce::File&, const juce::MouseEvent&) override {}
    void fileDoubleClicked(const juce::File&) override {}
    void browserRootChanged(const juce::File&) override { updateDestination(); }

    juce::WildcardFileFilter foldersOnly {"", "*", {}};
    Browser browser;
    const juce::File currentFolder;
    juce::Label nameLabel, destination;
    SettingsTextEditor name;
    juce::TextButton rename;
    RenameKey renameKey {*this};
    juce::Component::SafePointer<juce::AlertWindow> renamePrompt;
};
}
