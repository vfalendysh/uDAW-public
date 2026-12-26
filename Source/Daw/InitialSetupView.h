#pragma once

#include "RecordingInputView.h"

namespace studio
{
struct InitialSetupDraft
{
    struct Playback
    {
        juce::String type, name;
        bool operator==(const Playback&) const = default;
    };

    juce::File folder;
    juce::String artist;
    RecordingInput input;
    Playback output;
    bool useDefaultRecordingInput = false;
};

class InitialSetupView final : public juce::Component
{
    using Grid = SettingsPanel;

public:
    enum Result { dismissed = 0, saved, startProject };

    InitialSetupView(const InitialSetupDraft& initial, const RecordingDevices::Catalog& catalog,
                     const std::vector<InitialSetupDraft::Playback>& outputs, RecordingInputView::Probe probe = {})
        : input(initial.input, initial.useDefaultRecordingInput, catalog, std::move(probe)), outputs(outputs)
    {
        for (auto* page : {&welcome, &workspace, &devices}) addChildComponent(*page);
        workspace.addAndMakeVisible(defaults);
        devices.addAndMakeVisible(input);
        devices.addAndMakeVisible(playback);
        devices.addAndMakeVisible(newProject);
        setUiCaption(newProject, "Start a new project after setup");
        setUiTitle(newProject, "Start a new project after setup");
        newProject.setColour(juce::ToggleButton::textColourId, text);
        newProject.setColour(juce::ToggleButton::tickColourId, accent);
        Grid::styleLabel(folderLabel, "Workspace folder");
        Grid::styleLabel(artistLabel, "Artist / author");
        Grid::styleLabel(outputLabel, "Playback device");
        Grid::styleChoice(output, "Playback device");
        setUiTitle(folder, "Workspace folder");
        setUiTitle(artist, "Artist / author");
        setUiCaption(browse, "Browse...");
        setUiCaption(back, "Back");
        setUiTitle(back, "Back");
        styleButton(browse);
        styleButton(back);
        styleButton(next);
        next.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        addAndMakeVisible(back);
        addAndMakeVisible(next);
        addAndMakeVisible(status);
        status.setColour(juce::Label::textColourId, red);
        status.setBorderSize({});
        for (auto* child : std::array<juce::Component*, 5>{&folderLabel, &folder, &artistLabel, &artist, &browse})
            defaults.addAndMakeVisible(*child);
        playback.addAndMakeVisible(outputLabel);
        playback.addAndMakeVisible(output);
        folder.setText(initial.folder.getFullPathName(), false);
        folder.setCaretPosition(0);
        folder.onTextChange = [this] { error({}); };
        artist.setText(initial.artist, false);
        artist.setTextToShowWhenEmpty(tr("Optional"), secondary);
        juce::String lastType;
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            const auto& device = outputs[i];
            if (device.type != lastType)
            {
                output.addSectionHeading(device.type);
                lastType = device.type;
            }
            output.addItem(device.name, static_cast<int>(i) + 1);
        }
        const auto selected = std::find(outputs.begin(), outputs.end(), initial.output);
        if (selected != outputs.end())
            output.setSelectedId(static_cast<int>(selected - outputs.begin()) + 1, juce::dontSendNotification);
        else if (!outputs.empty())
            output.setSelectedId(1, juce::dontSendNotification);
        else
        {
            output.setTextWhenNothingSelected(tr("No playback devices found"));
            output.setEnabled(false);
        }
        workspace.layout = [this](juce::Rectangle<int> area) {
            defaults.setBounds(area.removeFromTop(Grid::heightForRows(2)));
            auto rows = defaults.contentBounds();
            auto location = Grid::fieldBounds(Grid::nextRow(rows), folderLabel);
            browse.setBounds(location.removeFromRight(90));
            folder.setBounds(location.withTrimmedRight(Grid::padding));
            artist.setBounds(Grid::fieldBounds(Grid::nextRow(rows), artistLabel));
        };
        devices.layout = [this](juce::Rectangle<int> area) {
            input.setBounds(area.removeFromTop(RecordingInputView::preferredHeight));
            area.removeFromTop(Grid::padding);
            playback.setBounds(area.removeFromTop(Grid::heightForRows(1)));
            auto rows = playback.contentBounds();
            output.setBounds(Grid::fieldBounds(Grid::nextRow(rows), outputLabel));
            area.removeFromTop(Grid::padding);
            newProject.setBounds(Grid::nextRow(area));
        };
        browse.onClick = [this] { chooseFolder(); };
        back.onClick = [this] { showStep(step == 2 ? 1 : 0); };
        next.onClick = [this] { advance(); };
        showStep(0);
        setSize(620, SettingsPage::headerHeight + RecordingInputView::preferredHeight + Grid::heightForRows(1) +
                         Grid::rowHeight + settingsFooterHeight + 5 * Grid::padding);
    }

    std::function<juce::String(const InitialSetupDraft&)> save;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding).reduced(Grid::padding, 0)
                          .withTrimmedBottom(Grid::padding);
        status.setBounds(layoutSettingsFooter(footer, back, next));
        for (auto* page : {&welcome, &workspace, &devices}) page->setBounds(area);
    }

private:
    void showStep(int index)
    {
        step = index;
        welcome.setVisible(index == 0);
        workspace.setVisible(index == 1);
        devices.setVisible(index == 2);
        back.setVisible(index != 0);
        setUiCaption(next, index == 2 ? "Save" : "Next");
        setUiTitle(next, index == 2 ? "Save" : "Next");
        error({});
        if (next.isShowing()) next.grabKeyboardFocus();
    }

    void error(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    juce::File workspaceFolder() const
    {
        const auto path = folder.getText().trim();
        return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
    }

    void advance()
    {
        if (step == 0) { showStep(1); return; }
        const auto location = workspaceFolder();
        if (location == juce::File{}) { error(tr("Choose an absolute path for the uDAW workspace.")); return; }
        if (step == 1) { showStep(2); return; }
        if (!save) return;
        const auto index = output.getSelectedId() - 1;
        const auto playbackDevice = juce::isPositiveAndBelow(index, static_cast<int>(outputs.size()))
            ? outputs[static_cast<size_t>(index)] : InitialSetupDraft::Playback{};
        const auto message = save({location, artist.getText().trim(), input.value(), playbackDevice, input.appliesToNewTracks()});
        if (message.isNotEmpty()) { error(message); return; }
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
        {
            dialog->exitModalState(newProject.getToggleState() ? startProject : saved);
            dialog->setVisible(false);
        }
    }

    void chooseFolder()
    {
        if (chooser) return;
        using Browser = juce::FileBrowserComponent;
        chooser = std::make_unique<juce::FileChooser>(tr("Choose the uDAW workspace folder"), workspaceFolder(), "", true, false, this);
        chooser->launchAsync(Browser::openMode | Browser::canSelectDirectories,
            [safe = juce::Component::SafePointer<InitialSetupView>(this)](const juce::FileChooser& picker) {
                if (!safe) return;
                const auto chosen = picker.getResult();
                safe->chooser.reset();
                if (chosen.isDirectory())
                {
                    safe->folder.setText(chosen.getFullPathName(), false);
                    safe->error({});
                }
            });
    }

    int step = 0;
    SettingsPage welcome {"Welcome to uDAW", "Set up your workspace and audio devices in a few steps.", TrackBadge::waveform, 3},
        workspace {"Workspace and defaults", "Choose where uDAW stores your files and how to credit new projects.", TrackBadge::sample, 5},
        devices {"Audio devices", "Choose where to record from and where to listen.", TrackBadge::microphone, 1};
    SettingsPanel defaults {"Workspace and project defaults"}, playback {"Default playback output"};
    RecordingInputView input;
    std::vector<InitialSetupDraft::Playback> outputs;
    juce::Label folderLabel, artistLabel, outputLabel, status;
    SettingsTextEditor folder, artist;
    juce::ComboBox output;
    juce::ToggleButton newProject;
    juce::TextButton browse, back, next;
    std::unique_ptr<juce::FileChooser> chooser;
};
}
