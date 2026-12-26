#pragma once

#include "ProjectSettingsView.h"
#include "ProjectFiles.h"
#include "RecordingInput.h"
#include <filesystem>

namespace studio
{
enum class ProjectStarter { blank, recording, midi };

struct NewProjectDraft
{
    juce::String name;
    juce::File parent;
    double tempo = 120;
    TimeSignature signature;
    ProjectAudioRates rates;
    juce::File templateFile;
    ProjectStarter starter = ProjectStarter::blank;
    juce::String memo;
    SongMetadata metadata;
    RecordingInput recordingInput;

    juce::File file() const { return parent.getChildFile(name).getChildFile(projectFiles::manifest); }

    bool hasValidName() const
    {
        if (name.isEmpty() || name != juce::File::createLegalFileName(name) ||
            name.endsWithChar('.') || name.startsWithChar('.') ||
            name.containsAnyOf("<>:\"/\\|?*"))
            return false;
        const auto first = name.upToFirstOccurrenceOf(".", false, false).trimEnd().toUpperCase();
        const auto devicePort = (first.startsWith("COM") || first.startsWith("LPT")) && first.length() == 4 &&
            first.substring(3).containsOnly("123456789");
        return first != "CON" && first != "PRN" && first != "AUX" && first != "NUL" && !devicePort;
    }

    juce::String validate() const
    {
        if (!hasValidName()) return tr("Enter a valid project name.");
        if (parent == juce::File{} || !parent.isDirectory())
            return tr("Choose an existing parent folder.");
        if (parent.getChildFile(name).exists())
            return tr("This project folder already exists. Choose another name or folder.");
        return {};
    }

    juce::String create() const
    {
        if (const auto problem = validate(); problem.isNotEmpty())
            return problem;
        if (!std::isfinite(tempo) || tempo < 30 || tempo > 300 || !signature.isValid())
            return tr("Enter a tempo from 30 to 300 BPM.");
        if (!rates.isValid()) return tr("Choose a supported sample rate and bit depth.");
        Session project;
        ProjectLoadInfo info;
        if (templateFile != juce::File{})
        {
            if (const auto error = project.openProject(templateFile, &info); error.isNotEmpty())
                return error;
            auto tags = project.projectSongMetadata();
            for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
            {
                const auto field = static_cast<SongField>(i);
                if (tags[field].isEmpty()) tags.set(field, metadata[field]);
            }
            project.updateProjectSettings(project.projectMemo(), false, std::move(tags));
            info.view.playhead = 0;
            info.view.scrollTime = 0;
            info.view.loop = info.view.punch = false;
        }
        else
        {
            project.setAudioRates(rates);
            project.setTempo(tempo);
            project.setTimeSignature(signature);
            project.updateProjectSettings(memo, false, metadata);
            if (starter == ProjectStarter::recording)
            {
                const auto input = recordingInput.valid() ? recordingInput : RecordingInput{juce::String{}};
                if (project.addTrack(input.device, false, false, false, input.channel, input.stereo, input.duplicate) < 0)
                    return tr("Could not create the audio track.");
                info.view.selectedTrack = 0;
            }
            else if (starter == ProjectStarter::midi)
            {
                const auto index = project.addTrack({}, true);
                if (index < 0) return tr("Could not create the instrument track.");
                auto track = project.arrangement().tracks[static_cast<size_t>(index)];
                track.name = "FM Keys";
                track.synth = SynthSettings::preset(5);
                if (!project.setTrackSettings(index, track)) return tr("Could not load the starter instrument.");
                info.view.selectedTrack = 0;
            }
        }
        info.view.snap = true;
        const auto folder = parent.getChildFile(name);
        std::error_code failure;
        const auto pathText = folder.getFullPathName().toStdString();
        const auto path = std::filesystem::path(std::u8string(pathText.begin(), pathText.end()));
        if (!std::filesystem::create_directory(path, failure))
            return tr(failure ? "Could not create the project folder." : "This project folder already exists. Choose another name or folder.");
        const auto error = project.saveProject(file(), true, info.view, nullptr, {}, ProjectSaveMode::templateProject);
        if (error.isNotEmpty())
        {
            folder.getChildFile("Audio").deleteFile();
            folder.deleteFile();
        }
        return error;
    }
};

class NewProjectView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int locationHeight = Grid::heightForRows(3);
    static constexpr int setupHeight = Grid::heightForRows(3);
    static constexpr int templateHeight = Grid::heightForRows(1);
    static constexpr int metadataHeight = SongMetadataPanel::preferredHeight + Grid::padding + ProjectMemoPanel::preferredHeight;

public:
    explicit NewProjectView(const juce::File& initialFolder, juce::File projectTemplate = {}, double playbackRate = 0,
                            const SongMetadata& defaults = {}, RecordingInput input = {})
        : templateFile(std::move(projectTemplate)), recordingInput(std::move(input)),
          page(templateFile == juce::File{} ? "New Project" : "New from Template",
               templateFile == juce::File{} ? "Choose where to save your project and how to start it."
                                            : "Create a project from a saved template.",
               TrackBadge::sample, 5),
          setupPanel(templateFile == juce::File{} ? "Project setup" : "Template"), audio({}, playbackRate), metadata(defaults)
    {
        const auto fromTemplate = templateFile != juce::File{};
        for (auto* label : {&nameLabel, &locationLabel, &destinationLabel})
        {
            Grid::styleLabel(*label, label->getText());
            locationPanel.addAndMakeVisible(*label);
        }
        for (auto* label : {&starterLabel, &tempoLabel, &meterLabel, &templateLabel})
        {
            Grid::styleLabel(*label, label->getText());
            setupPanel.addAndMakeVisible(*label);
        }
        for (auto* label : {&templateName, &destination, &status})
        {
            label->setColour(juce::Label::textColourId, label == &status ? red : secondary);
            label->setBorderSize({});
        }
        setupPanel.addAndMakeVisible(templateName);
        locationPanel.addAndMakeVisible(destination);
        destination.setTitle(tr("Destination"));
        addAndMakeVisible(status);
        for (auto* field : {&name, &location})
            locationPanel.addAndMakeVisible(*field);
        setupPanel.addAndMakeVisible(tempo);
        for (auto* field : {&name, &location, &tempo})
            field->onReturnKey = [this] { submit(); };
        name.setTitle(tr("Project name"));
        name.setInputRestrictions(100);
        name.setTextToShowWhenEmpty(tr("Project name"), secondary);
        location.setTitle(tr("Parent folder"));
        setFolder(initialFolder);
        tempo.setTitle(tr("Tempo"));
        tempo.setInputRestrictions(6, "0123456789.,");
        tempo.setText("120", false);
        Grid::styleChoice(meter, "Time signature");
        for (const auto denominator : {4, 8})
            for (int beats = 1; beats <= 12; ++beats)
                meter.addItem(TimeSignature{beats, denominator}.text(), beats + (denominator == 8 ? 12 : 0));
        meter.setSelectedId(4, juce::dontSendNotification);
        setupPanel.addAndMakeVisible(meter);
        Grid::styleChoice(starter, "Project type");
        starter.addItem(tr("Empty Project"), 1);
        starter.addItem(tr("Recording Session"), 2);
        starter.addItem(tr("MIDI Project"), 3);
        starter.setSelectedId(1, juce::dontSendNotification);
        setupPanel.addAndMakeVisible(starter);
        for (auto* component : std::array<juce::Component*, 6>{&starterLabel, &starter, &tempoLabel, &tempo, &meterLabel, &meter})
            component->setVisible(!fromTemplate);
        templateLabel.setVisible(fromTemplate);
        templateName.setVisible(fromTemplate);
        if (fromTemplate)
        {
            const auto sourceName = projectFiles::displayName(templateFile);
            templateName.setText(sourceName, juce::dontSendNotification);
            templateName.setTooltip(templateFile.getFullPathName());
        }
        styleButton(browse);
        locationPanel.addAndMakeVisible(browse);
        for (auto* button : {&create, &cancel})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            addAndMakeVisible(*button);
        }
        create.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        browse.onClick = [this] { chooseFolder(); };
        create.onClick = [this] { submit(); };
        cancel.onClick = [this] { close(); };
        panels.addAndMakeVisible(locationPanel);
        panels.addAndMakeVisible(setupPanel);
        if (!fromTemplate)
        {
            panels.addAndMakeVisible(audio);
            metadataPanels.addAndMakeVisible(metadata);
            metadataPanels.addAndMakeVisible(notes);
            metadataScroll.setViewedComponent(&metadataPanels, false);
            metadataScroll.setScrollBarsShown(true, false);
            metadataPage.addAndMakeVisible(metadataScroll);
            metadataPage.layout = [this](juce::Rectangle<int> area) {
                layoutSettingsScroll(metadataScroll, metadataPanels, area, metadataHeight);
                auto contents = metadataPanels.getLocalBounds();
                metadata.setBounds(contents.removeFromTop(SongMetadataPanel::preferredHeight));
                contents.removeFromTop(Grid::padding);
                notes.setBounds(contents.removeFromTop(ProjectMemoPanel::preferredHeight));
            };
        }
        viewport.setViewedComponent(&panels, false);
        viewport.setScrollBarsShown(true, false);
        page.addAndMakeVisible(viewport);
        page.layout = [this](juce::Rectangle<int> area) { layoutPanels(area); };
        styleSettingsTabs(tabs);
        tabs.addTab(tr("General"), panel, &page, false);
        if (!fromTemplate) tabs.addTab(tr("Metadata"), panel, &metadataPage, false);
        addAndMakeVisible(tabs);
        name.onTextChange = [this] { updateDestination(); };
        location.onTextChange = [this] { updateDestination(); };
        updateDestination();
        setSize(620, settingsDialogHeight(tabs, fromTemplate ? panelsHeight() : std::max(panelsHeight(), metadataHeight)));
    }

    std::function<void(const NewProjectDraft&)> createProject;

    void finishCreation(const juce::String& error)
    {
        if (error.isNotEmpty()) showStatus(error);
        else close();
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        status.setBounds(layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, create));
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

private:
    int panelsHeight() const
    {
        return locationHeight + Grid::padding + (templateFile == juce::File{}
            ? setupHeight + ProjectAudioPanel::preferredHeight + Grid::padding
            : templateHeight);
    }

    void layoutPanels(juce::Rectangle<int> area)
    {
        const auto height = panelsHeight();
        layoutSettingsScroll(viewport, panels, area, height);
        auto bounds = panels.getLocalBounds().withHeight(height);
        locationPanel.setBounds(bounds.removeFromTop(locationHeight));
        auto fields = locationPanel.contentBounds();
        place(fields, nameLabel, name);
        auto folder = Grid::fieldBounds(Grid::nextRow(fields), locationLabel);
        browse.setBounds(folder.removeFromRight(100));
        location.setBounds(folder.withTrimmedRight(Grid::padding));
        place(fields, destinationLabel, destination);
        bounds.removeFromTop(Grid::padding);

        const auto fromTemplate = templateFile != juce::File{};
        setupPanel.setBounds(bounds.removeFromTop(fromTemplate ? templateHeight : setupHeight));
        fields = setupPanel.contentBounds();
        if (fromTemplate)
        {
            place(fields, templateLabel, templateName);
            return;
        }
        place(fields, starterLabel, starter);
        place(fields, tempoLabel, tempo);
        place(fields, meterLabel, meter);
        bounds.removeFromTop(Grid::padding);
        audio.setBounds(bounds.removeFromTop(ProjectAudioPanel::preferredHeight));
    }

    static void place(juce::Rectangle<int>& rows, juce::Label& label, juce::Component& field)
    {
        field.setBounds(Grid::fieldBounds(Grid::nextRow(rows), label));
    }

    juce::File parentFolder() const
    {
        const auto path = location.getText().trim();
        return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
    }

    NewProjectDraft draft() const
    {
        const auto selected = meter.getSelectedId();
        return {name.getText().trim(), parentFolder(),
                tempo.getText().replaceCharacter(',', '.').getDoubleValue(),
                {(selected - 1) % 12 + 1, selected > 12 ? 8 : 4}, audio.values(), templateFile,
                static_cast<ProjectStarter>(starter.getSelectedId() - 1),
                notes.value(), metadata.values(), recordingInput};
    }

    void updateDestination()
    {
        const NewProjectDraft locationDraft {name.getText().trim(), parentFolder()};
        const auto path = locationDraft.parent != juce::File{} && locationDraft.hasValidName()
            ? locationDraft.file().getFullPathName() : juce::String{};
        destination.setText(path, juce::dontSendNotification);
        destination.setTooltip(path);
        location.setTooltip(location.getText());
    }

    void submit()
    {
        const auto selection = draft();
        if (const auto problem = selection.validate(); problem.isNotEmpty())
        {
            showStatus(problem);
            return;
        }
        const auto bpm = tempo.getText().replaceCharacter(',', '.');
        if (templateFile != juce::File{} ||
            (bpm.containsOnly("0123456789.") && bpm.indexOfChar('.') == bpm.lastIndexOfChar('.') &&
             selection.tempo >= 30 && selection.tempo <= 300))
        {
            if (createProject) createProject(selection);
            return;
        }
        showStatus(tr("Enter a tempo from 30 to 300 BPM."));
    }

    void chooseFolder()
    {
        if (folderChooser)
            return;
        folderChooser = std::make_unique<juce::FileChooser>(tr("Choose a parent folder"), parentFolder(), "", true, false, this);
        folderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<NewProjectView>(this)](const juce::FileChooser& chooser) {
                if (auto* dialog = safe.getComponent())
                {
                    const auto folder = chooser.getResult();
                    if (folder.isDirectory())
                        dialog->setFolder(folder);
                    dialog->folderChooser.reset();
                }
            });
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    void showStatus(const juce::String& message)
    {
        status.setText(message, juce::dontSendNotification);
        status.setTooltip(message);
    }

    void setFolder(const juce::File& folder)
    {
        const auto path = folder.getFullPathName();
        location.setText(path, false);
        location.setCaretPosition(0);
        updateDestination();
    }

    juce::File templateFile;
    RecordingInput recordingInput;
    SettingsPage page;
    SettingsPanel locationPanel {"Project location"}, setupPanel;
    ProjectAudioPanel audio;
    ProjectMemoPanel notes;
    SettingsPage metadataPage {"Project metadata", "Save song information with the project for future exports.", TrackBadge::sample, 7};
    SongMetadataPanel metadata;
    juce::Component panels, metadataPanels;
    juce::Viewport viewport, metadataScroll;
    juce::Label status, destination, nameLabel {{}, "Project name"}, locationLabel {{}, "Parent folder"},
        starterLabel {{}, "Project type"}, tempoLabel {{}, "Tempo"}, meterLabel {{}, "Time signature"},
        templateLabel {{}, "Source project"}, templateName,
        destinationLabel {{}, "Destination"};
    SettingsTextEditor name, location, tempo;
    juce::ComboBox meter, starter;
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
    juce::TextButton browse {"Browse..."}, create {"Create"}, cancel {"Cancel"};
    std::unique_ptr<juce::FileChooser> folderChooser;
};
}
