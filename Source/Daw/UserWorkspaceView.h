#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "../Shared/UserWorkspace.h"

namespace studio
{
class UserWorkspaceView final : public juce::Component
{
public:
    explicit UserWorkspaceView(const juce::File& settings) : selected(userWorkspace::root(settings))
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(location);
        page.addAndMakeVisible(layout);
        Grid::styleLabel(optionLabel, "Location");
        Grid::styleLabel(pathLabel, "Workspace folder");
        Grid::styleChoice(option, "Location");
        option.addItem(tr("uDAW in my user folder"), 1);
        option.addItem(tr("uDAW in Documents"), 2);
        option.addItem(tr("Custom folder"), 3);
        setUiTitle(path, "Workspace folder");
        path.setTextToShowWhenEmpty(tr("Choose a folder"), secondary);
        const auto current = selected == userWorkspace::home() ? 1 : selected == userWorkspace::documents() ? 2 : 3;
        if (current == 3) custom = selected;
        option.setSelectedId(current, juce::dontSendNotification);
        option.onChange = [this] { updateLocation(); };
        for (juce::Component* child : std::array<juce::Component*, 5>{&optionLabel, &option, &pathLabel, &path, &browse})
            location.addAndMakeVisible(*child);
        summary.setFont(juce::FontOptions(13.0f));
        summary.setColour(juce::Label::textColourId, text);
        summary.setBorderSize({});
        setUiCaption(summary, "Projects, templates, patches, presets, insert plug-ins, impulse responses, NAM captures, samples, loops, and exports.");
        layout.addAndMakeVisible(summary);
        for (auto* button : {&browse, &cancel, &initialize}) styleButton(*button);
        setUiCaption(browse, "Browse...");
        setUiCaption(cancel, "Cancel");
        setUiCaption(initialize, "Apply");
        setUiTitle(initialize, "Apply");
        initialize.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        for (auto* button : {&cancel, &initialize}) addAndMakeVisible(*button);
        error.setColour(juce::Label::textColourId, text);
        addAndMakeVisible(error);
        browse.onClick = [this] { chooseFolder(); };
        cancel.onClick = [this] { close(); };
        initialize.onClick = [this, settings] {
            const auto value = path.getText().trim();
            if (!juce::File::isAbsolutePath(value))
            {
                error.setText(tr("Choose an absolute path for the uDAW workspace."), juce::dontSendNotification);
                return;
            }
            const juce::File folder(value);
            if (const auto message = userWorkspace::initialize(folder, settings); message.isNotEmpty())
            {
                error.setText(tr(message), juce::dontSendNotification);
                return;
            }
            if (onInitialized) onInitialized(folder);
            close();
        };
        path.onTextChange = [this] {
            if (option.getSelectedId() == 3)
            {
                const auto value = path.getText().trim();
                if (juce::File::isAbsolutePath(value)) custom = juce::File(value);
            }
        };
        page.layout = [this](juce::Rectangle<int> area) {
            location.setBounds(area.removeFromTop(Grid::heightForRows(2)));
            area.removeFromTop(Grid::padding);
            layout.setBounds(area);
            auto rows = location.contentBounds();
            option.setBounds(Grid::fieldBounds(Grid::nextRow(rows), optionLabel));
            auto field = Grid::fieldBounds(Grid::nextRow(rows), pathLabel);
            browse.setBounds(field.removeFromRight(88));
            path.setBounds(field.withTrimmedRight(Grid::padding));
            summary.setBounds(layout.contentBounds());
        };
        updateLocation();
        setSize(700, Grid::heightForRows(2) + Grid::heightForRows(2) + SettingsPage::headerHeight +
                     settingsFooterHeight + 4 * Grid::padding);
    }

    std::function<void(const juce::File&)> onInitialized;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding).withTrimmedBottom(Grid::padding);
        error.setBounds(layoutSettingsFooter(footer.reduced(Grid::padding, 0), cancel, initialize));
        page.setBounds(area);
    }

private:
    using Grid = SettingsPanel;

    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
    }

    void updateLocation()
    {
        const auto mode = option.getSelectedId();
        const auto editable = mode == 3;
        path.setReadOnly(!editable);
        browse.setEnabled(editable);
        const auto directory = mode == 1 ? userWorkspace::home() : mode == 2 ? userWorkspace::documents() : custom;
        path.setText(directory.getFullPathName(), false);
        error.setText({}, juce::dontSendNotification);
    }

    void chooseFolder()
    {
        if (picker) return;
        using Browser = juce::FileBrowserComponent;
        picker = std::make_unique<juce::FileChooser>(tr("Choose the uDAW workspace folder"),
            custom == juce::File{} ? selected.getParentDirectory() : custom, "*", true, false, this);
        picker->launchAsync(Browser::openMode | Browser::canSelectDirectories,
            [safe = juce::Component::SafePointer<UserWorkspaceView>(this)](const juce::FileChooser& dialog) {
                if (!safe) return;
                const auto choice = dialog.getResult();
                safe->picker.reset();
                if (choice == juce::File{}) return;
                safe->custom = choice;
                safe->path.setText(choice.getFullPathName(), false);
            });
    }

    juce::File selected, custom;
    SettingsPage page {"Initialize uDAW environment", "Choose the default location for your projects and reusable files.", TrackBadge::sample, 0};
    Grid location {"Folder location"}, layout {"Workspace contents"};
    SettingsTextEditor path;
    juce::ComboBox option;
    juce::Label optionLabel, pathLabel, summary, error;
    juce::TextButton browse, cancel, initialize;
    std::unique_ptr<juce::FileChooser> picker;
};
}
