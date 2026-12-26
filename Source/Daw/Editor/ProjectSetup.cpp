#include "Editor.h"
#include "../Application/AlertStyle.h"
#include "../../Shared/UserWorkspace.h"
#include "EditorProjectJobs.h"
#include "../ProjectExchange.h"
#include "../InitialSetupView.h"
#include "../NewProjectView.h"
#include "../ProjectBrowser.h"
#include "../ProjectFiles.h"
#include "../UserWorkspaceView.h"

namespace studio::app
{
void Editor::showProjectBrowser()
{
    auto recent = preferences.read().recentProjects;
    const auto initial = userWorkspace::folder(userWorkspace::projects);
    auto browser = std::make_unique<ProjectBrowser>(std::move(recent), initial);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    browser->onOpen = [safe](const juce::File& file) {
        if (auto* editor = safe.getComponent()) editor->requestOpenProject(file);
    };
    browser->onRename = [safe](const juce::File& file, const juce::String& title) {
        if (auto* editor = safe.getComponent(); editor && editor->projectFile == file)
        {
            editor->projectDisplayName = title;
            editor->refreshDirty();
        }
    };
    browser->onDuplicate = [safe](const juce::File& source, const juce::File& destination, auto complete) {
        if (safe) safe->beginProjectCopy(source, destination, false, std::move(complete));
    };
    browser->cancelDuplicate = [safe] {
        if (safe && safe->exportJob && safe->exportJob->projectCopy && safe->exportJob->projectCopy->complete)
            safe->exportJob->cancelled.store(true, std::memory_order_relaxed);
    };
    projectBrowserWindow = launchSettingsDialog(std::move(browser), *this, tr("Project Browser"));
}

void Editor::chooseProjectToOpen(bool skipPlugins)
{
    using Browser = juce::FileBrowserComponent;
    const auto filter = skipPlugins ? juce::String(projectFiles::filter) : juce::String(projectFiles::filter) + ";" + projectExchange::filter;
    choosePath("Open project", projectFile == juce::File{} ? userWorkspace::folder(userWorkspace::projects) : projectFile.getParentDirectory(),
               filter, Browser::openMode | Browser::canSelectFiles,
               [skipPlugins](Editor& editor, const juce::File& file)
               {
                   editor.requestOpenProject(file, skipPlugins);
               });
}

void Editor::chooseProjectExchange(bool exporting, projectExchange::Format format)
{
    using Browser = juce::FileBrowserComponent;
    const auto extension = juce::String(projectExchange::extension(format));
    const auto formatName = juce::String(projectExchange::name(format));
    const FileAction open = [](Editor& editor, const juce::File& file) { editor.requestOpenProject(file); };
   #if defined(UDAW_ENABLE_TESTS) && JUCE_WINDOWS
    if (!exporting && exchangeChoiceForTest != juce::File{})
    {
        open(*this, std::exchange(exchangeChoiceForTest, {}));
        return;
    }
   #endif
    auto initial = exporting ? userWorkspace::folder(userWorkspace::exports) :
        (projectFile == juce::File{} ? userWorkspace::folder(userWorkspace::projects) : projectFile.getParentDirectory());
    if (exporting)
    {
        const auto title = projectDisplayName.isNotEmpty() ? projectDisplayName : juce::String("uDAW Project");
        initial = initial.getChildFile(juce::File::createLegalFileName(title) + extension);
    }
    const auto mode = exporting ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode;
    choosePath((exporting ? "Export " : "Import ") + formatName, initial, "*" + extension,
               mode | Browser::canSelectFiles, [exporting, format, extension, open](Editor& editor, const juce::File& file) {
        if (!exporting)
        {
            open(editor, file);
            return;
        }
        if (!editor.enabledCommand(fileExportDawProject)) return;
        if (!file.hasFileExtension(extension))
        {
            editor.setStatus(trf("Choose a destination with the {0} extension.", {extension}));
            return;
        }
        try
        {
            auto job = std::make_unique<ExportJob>();
            job->exchangePath = file;
            const auto title = editor.projectDisplayName.isNotEmpty() ? editor.projectDisplayName : file.getFileNameWithoutExtension();
            if (format == projectExchange::Format::dawproject)
                job->exchange = dawProject::prepareExport(editor.session, title);
            else
                job->exchange = dawProject::Export{editor.session.arrangement(), {}, title};
            editor.launchExport(std::move(job));
        }
        catch (const std::exception&)
        {
            editor.setStatus("Could not prepare the project exchange export.");
        }
    });
}

void Editor::showExchangeReport(const juce::String& heading, const juce::String& details,
                        const juce::StringArray& warnings, bool failed, const juce::File& exported)
{
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto confirmExport = [safe, exported] {
        if (safe) safe->showFileSaved(trf("Exported {0}", {exported.getFileName()}), exported);
    };
    if (exported == juce::File{}) setStatus(heading);
    else if (warnings.isEmpty()) confirmExport();
    if (!failed && warnings.isEmpty()) return;
    if (failed)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, tr(heading), tr(details), {}, this);
        return;
    }
    juce::StringArray report;
    for (const auto& warning : warnings)
        report.add(tr(warning));
    auto* dialog = new juce::AlertWindow(tr(heading), tr(details), juce::MessageBoxIconType::InfoIcon, this);
    dialog->addTextBlock(report.joinIntoString("\n\n"));
    dialog->addButton(tr("OK"), 1, juce::KeyPress(juce::KeyPress::returnKey), juce::KeyPress(juce::KeyPress::escapeKey));
    layoutAlertButtons(*dialog);
    dialog->enterModalState(true, exported == juce::File{} ? nullptr
        : juce::ModalCallbackFunction::create([confirmExport](int) { confirmExport(); }), true);
}

juce::StringArray Editor::probeRecordingInput(const juce::String& route)
{
    auto* playback = devices.getCurrentAudioDevice();
    inputCatalog = captureDevices.scan(playback);
    if (const auto* input = inputCatalog.find(route); input && !input->inspected)
        captureDevices.inspectAsioInputs(inputCatalog, juce::StringArray{input->name}, playback);
    if (const auto* input = inputCatalog.find(route)) return input->channels;
    return {};
}

juce::String Editor::saveInitialSetup(const InitialSetupDraft& form)
{
    auto draft = preferences.read().settings;
    draft.enabledInputs = appPreferences.enabledInputs;
    draft.initialSetupComplete = true;
    draft.defaultMetadata.set(SongField::artist, form.artist);
    draft.defaultRecordingInput = form.input;
    draft.useDefaultRecordingInput = form.useDefaultRecordingInput;
    probeRecordingInput(form.input.device);
    enablePreferredInput(draft.enabledInputs, inputCatalog, form.input.device);

    const auto workspace = userWorkspace::settingsFile();
    const auto hadWorkspace = workspace.existsAsFile();
    juce::MemoryBlock previousWorkspace;
    if (hadWorkspace && !workspace.loadFileAsData(previousWorkspace))
        return tr("Could not read the current workspace location.");

    const auto previousType = devices.getCurrentAudioDeviceType();
    const auto previousPlayback = devices.getAudioDeviceSetup();
    bool saved = false;
    const auto restoreAudio = juce::ScopeGuard{[&] {
        if (saved) return;
        if (devices.getCurrentAudioDeviceType() != previousType && previousType.isNotEmpty())
            devices.setCurrentAudioDeviceType(previousType, true);
        if (devices.getAudioDeviceSetup() != previousPlayback ||
            (!devices.getCurrentAudioDevice() && previousPlayback.outputDeviceName.isNotEmpty()))
            devices.setAudioDeviceSetup(previousPlayback, true);
        updateOutputDeviceLabel();
    }};
    stopMonitoring();
    if (form.output.name.isNotEmpty() && (form.output.type != previousType ||
        form.output.name != previousPlayback.outputDeviceName || !devices.getCurrentAudioDevice()))
    {
        if (form.output.type != previousType) devices.setCurrentAudioDeviceType(form.output.type, true);
        auto requested = devices.getAudioDeviceSetup();
        requested.outputDeviceName = form.output.name;
        requested.inputDeviceName.clear();
        requested.inputChannels.clear();
        requested.useDefaultInputChannels = false;
        requested.useDefaultOutputChannels = true;
        requested.sampleRate = 0;
        requested.bufferSize = 0;
        if (const auto message = devices.setAudioDeviceSetup(requested, true); message.isNotEmpty()) return tr(message);
        if (!devices.getCurrentAudioDevice()) return tr("Could not open the selected playback device.");
    }
    if (const auto message = devices.configureCapture(draft.enabledInputs); message.isNotEmpty()) return tr(message);
    if (const auto message = userWorkspace::initialize(form.folder, workspace); message.isNotEmpty()) return tr(message);
    draft.playbackSetup = playbackSetupXml();
    saved = preferences.saveSettings(draft);
    if (!saved)
    {
        const auto restored = hadWorkspace ? workspace.replaceWithData(previousWorkspace.getData(), previousWorkspace.getSize())
                                           : workspace.deleteFile();
        return tr(restored ? "Could not save settings." : "Could not save settings or restore the previous workspace location.");
    }

    appPreferences = std::move(draft);
    inputPlaybackGeneration = session.playbackGeneration();
    probeRecordingInput(form.input.device);
    pluginCatalog->open();
    updateOutputDeviceLabel();
    updateControls();
    setStatus(tr("Initial setup saved."));
    return {};
}

void Editor::showInitialSetup(std::function<void()> finished)
{
    if (!enabledCommand(fileInitialSetup))
    {
        if (finished) finished();
        return;
    }
    captureDevices.refreshAsioDrivers();
    probeRecordingInput(appPreferences.defaultRecordingInput.device);
    const auto playback = devices.getAudioDeviceSetup();
    InitialSetupDraft initial{userWorkspace::root(), appPreferences.defaultMetadata[SongField::artist],
        appPreferences.defaultRecordingInput, {devices.getCurrentAudioDeviceType(), playback.outputDeviceName},
        appPreferences.useDefaultRecordingInput};
    std::vector<InitialSetupDraft::Playback> outputs;
    for (const auto* type : devices.getAvailableDeviceTypes())
        for (const auto& name : type->getDeviceNames(false)) outputs.push_back({type->getTypeName(), name});
    auto form = std::make_unique<InitialSetupView>(initial, inputCatalog, outputs,
        [this](const juce::String& route) { return probeRecordingInput(route); });
    form->save = [safe = juce::Component::SafePointer<Editor>(this)](const InitialSetupDraft& draft) {
        return safe ? safe->saveInitialSetup(draft) : tr("Could not save settings.");
    };
    initialSetupWindow = launchSettingsDialog(std::move(form), *this, tr("uDAW Initial Setup"));
    juce::ModalComponentManager::getInstance()->attachCallback(initialSetupWindow,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), finish = std::move(finished)](int result) {
            if (!safe) return;
            if (finish) finish();
            if (safe && result == InitialSetupView::startProject) safe->showNewProject();
        }));
}

void Editor::showWorkspaceOptions()
{
    if (!enabledCommand(fileInitializeEnvironment)) return;
    auto form = std::make_unique<UserWorkspaceView>(userWorkspace::settingsFile());
    form->onInitialized = [safe = juce::Component::SafePointer<Editor>(this)](const juce::File& folder) {
        if (!safe) return;
        safe->pluginCatalog->open();
        safe->setStatus(trf("uDAW workspace set to {0}.", {folder.getFullPathName()}));
    };
    workspaceWindow = launchSettingsDialog(std::move(form), *this, tr("Initialize uDAW environment"));
}

void Editor::chooseProjectTemplate()
{
    #if defined(UDAW_ENABLE_TESTS) && JUCE_WINDOWS
    if (templateChoiceForTest)
    {
        const auto [source, parent] = *std::exchange(templateChoiceForTest, {});
        showNewProject(source, parent);
        return;
    }
    #endif
    using Browser = juce::FileBrowserComponent;
    choosePath("Choose a uDAW project template", userWorkspace::folder(userWorkspace::templates),
        projectFiles::filter, Browser::openMode | Browser::canSelectFiles,
        [](Editor& editor, const juce::File& file) { editor.showNewProject(file); });
}

juce::String Editor::createAndOpenProject(const NewProjectDraft& draft)
{
    if (const auto error = draft.create(); error.isNotEmpty())
        return error;
    return openProject(draft.file()) ? juce::String{} : tr("The project was created, but could not be reopened.");
}

void Editor::showNewProject(const juce::File& projectTemplate, const juce::File& initialFolder)
{
    if (!enabledCommand(fileNewProject))
        return;
    confirmBeforeReplacing([projectTemplate, initialFolder](Editor& editor) {
        const auto folder = initialFolder == juce::File{} ? userWorkspace::folder(userWorkspace::projects) : initialFolder;
        auto form = std::make_unique<NewProjectView>(folder, projectTemplate,
            editor.devices.getCurrentAudioDevice() ? editor.session.playbackDeviceRate() : 0.0,
            editor.appPreferences.defaultMetadata, projectTemplate == juce::File{} ? editor.newAudioTrackInput() : RecordingInput{});
        form->createProject = [safe = juce::Component::SafePointer<Editor>(&editor),
                               view = juce::Component::SafePointer<NewProjectView>(form.get()),
                               opening = editor.replacementState()](const NewProjectDraft& draft) {
            if (!safe || safe->session.hasRecording() || safe->takeFinishThread.joinable() ||
                safe->projectOpenJob || safe->writingProject || safe->confirming) return;
            const auto create = [view, draft](Editor& target) {
                if (!view || !view->isShowing() || target.session.hasRecording() || target.takeFinishThread.joinable()) return;
                const auto error = target.createAndOpenProject(draft);
                if (view) view->finishCreation(error);
            };
            if (safe->replacementState() != opening) safe->confirmBeforeReplacing(create);
            else create(*safe);
        };
        editor.newProjectWindow = launchSettingsDialog(std::move(form), editor, tr(projectTemplate == juce::File{} ? "New Project" : "New from Template"));
    });
}
}
