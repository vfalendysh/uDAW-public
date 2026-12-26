#include "DialogAudit.h"
#include "../../AiChatView.h"
#include "../../Application/AlertStyle.h"
#include "../../Application/AboutView.h"
#include "../../AppSettingsView.h"
#include "../../CommandPalette.h"
#include "../../ExchangeReviewView.h"
#include "../../ExportViews.h"
#include "../../InitialSetupView.h"
#include "../../NewProjectView.h"
#include "../../ProjectBrowser.h"
#include "../../ProjectExchange.h"
#include "../../ProjectFolderSaveView.h"
#include "../../ProjectHistoryView.h"
#include "../../ProjectLoadingView.h"
#include "../../ProjectSettingsView.h"
#include "../../RecordReadyView.h"
#include "../../RecordingEditDialog.h"
#include "../../RenderQueueView.h"
#include "../../SelectedRenderView.h"
#include "../../StartHubView.h"
#include "../../TrackImport.h"
#include "../../TrackImportView.h"
#include "../../UserWorkspaceView.h"

namespace studio::app
{
namespace
{
void captureProjectAlerts(DialogAudit& audit)
{
    using Icon = juce::MessageBoxIconType;
    const auto capture = [&](const char* title, const char* message, Icon icon,
                             std::initializer_list<const char*> actions) {
        juce::AlertWindow alert(tr(title), tr(message), icon);
        int result = 1;
        for (const auto* action : actions) alert.addButton(tr(action), result++);
        layoutAlertButtons(alert);
        audit.capture(title, alert);
    };

    capture("Clear the current loop?", "This clears the loop and all takes currently held in Auto Looper.",
            Icon::WarningIcon, {"Clear", "Cancel"});
    capture("Open a saved loop?", "Opening a saved loop replaces the takes currently held in the looper.",
            Icon::QuestionIcon, {"Open", "Cancel"});
    capture("Update project tempo?", "The project tempo is 98 BPM. The loop was recorded at 110 BPM.",
            Icon::QuestionIcon, {"Use loop tempo", "Keep project tempo", "Cancel"});
    capture("Software Updates - Warning", "The version checker is missing.", Icon::WarningIcon, {"OK"});
    capture("Project Exchange - Warning", "The project could not be opened.", Icon::WarningIcon, {"OK"});
    juce::AlertWindow report("Project Exchange", "Review project warnings.", Icon::InfoIcon);
    report.addTextBlock("Audio file missing.");
    report.addButton(tr("OK"), 1);
    layoutAlertButtons(report);
    audit.capture("Project Exchange - Report", report);
    capture("Recovered recording audio", "Guitar.wav", Icon::InfoIcon, {"OK"});
    capture("Unsaved Auto Looper takes", "The Auto Looper has unsaved takes. Cancel to save them, or quit and discard them.",
            Icon::WarningIcon, {"Discard and Quit", "Cancel"});
    capture("Delete automation lane?", "This removes all points in the lane. You can undo this edit.",
            Icon::WarningIcon, {"Delete", "Cancel"});
    capture("Export Track MIDI", "Choose the range to export.", Icon::QuestionIcon, {"Ruler Selection", "Whole Project", "Cancel"});
    capture("Open the previous project save?", "Open the previous save and review it. Saving it replaces the damaged project file.",
            Icon::WarningIcon, {"Open Previous Save", "Cancel"});
    capture("Locate missing audio?", "Choose a folder that contains the missing audio with its original filename.",
            Icon::WarningIcon, {"Choose Folder", "Cancel"});
    capture("Flatten comp?", "Remove the takes fully covered by the main lane? The comp and any other takes stay in place. You can undo this edit.",
            Icon::WarningIcon, {"Flatten", "Cancel"});
    capture("Delete take?", "Remove this take from the track? You can undo this edit.", Icon::WarningIcon, {"Delete", "Cancel"});
    capture("Delete selected tracks?", "Delete 2 selected tracks and their clips? You can undo this edit.",
            Icon::WarningIcon, {"Delete Tracks", "Cancel"});
    capture("Delete track?", "Delete Guitar and disconnect its sends? Any tracks routed directly to it will go to Master.",
            Icon::WarningIcon, {"Delete", "Cancel"});
    capture("Delete patch?", "Move Guitar to the Recycle Bin?", Icon::WarningIcon, {"Delete", "Cancel"});
    juce::AlertWindow rename(tr("Rename folder"), {}, Icon::NoIcon);
    rename.addTextEditor("name", "Chorus");
    rename.addButton(tr("Rename"), 1);
    rename.addButton(tr("Cancel"), 0);
    layoutAlertButtons(rename);
    audit.capture("Rename Folder", rename);
    capture("Save During Playback", "Saving while playing may briefly bypass effects or silence instruments. Pause playback to avoid this.",
            Icon::WarningIcon, {"Pause and Save", "Save Now", "Cancel"});
    capture("Unsaved Changes", "Save your changes before continuing?",
            Icon::WarningIcon, {"Save", "Discard", "Cancel"});
    capture("Recover autosave", "uDAW found a recovery snapshot. Open it to restore the unsaved project?",
            Icon::QuestionIcon, {"Recover", "Discard Snapshot", "Keep for Later"});
}
}

void captureProjects(DialogAudit& audit)
{
    const auto projectFile = audit.folder.getChildFile("Dialog Review.udaw");
    const auto workspacePreferences = audit.folder.getChildFile("dialog-preferences.xml");
    const RecordingDevices::Catalog devices;
    juce::AudioDeviceManager playback;
    AppSettingsView appSettings({}, devices, playback, [] {}, [] { return juce::String{}; });
    audit.capture("uDAW Settings", appSettings);

    AiChatView chat;
    chat.setFloating(true);
    chat.setSize(760, 540);
    audit.capture("AI Commands", chat);
    AiApiInspector inspector(ai::ApiTrace{"Example request", "Example response", 200});
    audit.capture("AI Request and Response", inspector);

    AboutView about;
    audit.capture("About uDAW", about);
    CommandPalette palette({}, [](int) { return juce::String{}; }, [](int) {});
    audit.capture("Command Palette", palette);

    NewProjectView create(audit.folder, {}, 48000);
    audit.capture("New Project", create);
    NewProjectView fromTemplate(audit.folder, projectFile, 48000);
    audit.capture("New from Template", fromTemplate);
    ProjectBrowser browser({projectFile}, audit.folder);
    audit.capture("Project Browser", browser);
    for (const auto* title : {"Save Project", "Save As", "Save copy from here..."})
    {
        ProjectFolderSaveView save(title, audit.folder.getChildFile("Dialog Review"), {});
        audit.capture(title, save);
    }

    ProjectHistoryView history;
    history.setSize(600, 440);
    audit.capture("Project History", history);
    for (auto* child : history.getChildren())
        if (auto* tab = dynamic_cast<juce::TextButton*>(child); tab && tab->getButtonText() == tr("Edit History"))
        {
            tab->onClick();
            audit.capture("Project History - Edits", history);
            break;
        }
    RecordingEditDialog milestone("Save Milestone", "Save a named snapshot in the project history.",
                                  "Name", "Mix pass", 96, {}, "Save");
    audit.capture("Save Milestone", milestone);

    ProjectSettingsView projectSettings("Mix notes", {}, true, {}, 48000);
    audit.capture("Project Settings", projectSettings);
    ProjectLoadingView projectLoading(false);
    projectLoading.begin("Dialog Review");
    projectLoading.update(ProjectLoadPhase::audio, 0.4);
    audit.capture("Project Loading", projectLoading);
    if (juce::JUCEApplication::getInstance() != nullptr)
    {
        ProjectLoadingView startup(true);
        startup.update(ProjectLoadPhase::workspace, 0.4);
        audit.capture("Startup Splash", startup);
    }

    startHub::StartHubView hub;
    audit.capture("Start Hub", hub);
    UserWorkspaceView workspace(workspacePreferences);
    audit.capture("Initialize uDAW Environment", workspace);
    InitialSetupDraft draft;
    draft.folder = audit.folder;
    InitialSetupView initial(draft, devices, {{"Windows Audio", "Default output"}});
    audit.capture("uDAW Initial Setup", initial);

    PreparedProject prepared;
    prepared.arrangement = audit.project;
    prepared.info.title = "Dialog Review";
    const auto exchangeFile = audit.folder.getChildFile("Dialog Review.dawproject");
    ExchangeReviewView exchange(exchangeFile, projectExchange::Format::dawproject, prepared);
    audit.capture("Review Project Exchange", exchange);

    ExportSettingsView exportSettings(48000, {}, false, true);
    audit.capture("Export Mix", exportSettings);
    audit.capture("Export Track WAV", exportSettings);
    ExportSettingsView stems(48000, {}, true, true);
    audit.capture("Export WAV Stems", stems);
    for (bool saved : {false, true})
    {
        StatusToast toast(saved);
        toast.show(saved ? "Saved \"Dialog Review\"" : "Recording stopped.");
        const auto size = toast.fitMessage(700);
        toast.setSize(size.x, size.y);
        audit.capture(saved ? "Saved File Notification" : "Status Notification", toast);
        const auto image = toast.createComponentSnapshot(toast.getLocalBounds());
        if (image.getPixelAt(size.x / 2, 3) != panel) ++audit.errors;
    }
    ExportProgressView progress;
    progress.setSize(370, 72);
    progress.begin();
    progress.update(0.4, ExportPhase::encoding);
    audit.capture("Export Progress", progress);
    RenderQueueView queue(audit.project, 48000);
    audit.capture("Render Queue", queue);
    RenderQueueView::TestTrackPicker selection(audit.project.tracks, {});
    audit.capture("Render Queue Track Picker", selection);
    SelectedRenderView selected(true);
    audit.capture("Render Selected Paths", selected);

    auto importCatalog = std::make_shared<TrackImportCatalog>();
    importCatalog->file = projectFile;
    importCatalog->title = "Dialog Review";
    importCatalog->project = audit.project;
    auto destination = std::make_shared<const Arrangement>(audit.project);
    TrackImportView trackImport(importCatalog, destination);
    audit.capture("Import Selected Tracks", trackImport);

    RecordReadyView record(audit.project, audit.project.tracks.front().id, {}, {},
                           "Default output", 4LL * 1024 * 1024 * 1024, true);
    audit.capture("Record Ready", record);
    captureProjectAlerts(audit);
}
}
