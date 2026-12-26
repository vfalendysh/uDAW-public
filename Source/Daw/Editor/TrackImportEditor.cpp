#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../ProjectFiles.h"
#include "../TrackImportView.h"

namespace studio::app
{
void Editor::chooseTrackImport()
{
    if (!enabledCommand(fileImportTracks)) return;
    using Browser = juce::FileBrowserComponent;
    choosePath("Import selected tracks", projectFile == juce::File{} ? userWorkspace::folder(userWorkspace::projects) : projectFile.getParentDirectory(),
        projectFiles::filter, Browser::openMode | Browser::canSelectFiles,
        [](Editor& editor, const juce::File& file) {
            if (file == editor.projectFile) { editor.setStatus("Choose a different source project."); return; }
            const auto safe = juce::Component::SafePointer<Editor>(&editor);
            const auto opening = editor.projectFile;
            editor.setStatus("Reading source tracks...");
            if (!juce::Thread::launch([safe, file, opening] {
                auto catalog = std::make_shared<TrackImportCatalog>();
                juce::String error;
                try { error = Session::inspectTrackImport(file, *catalog); }
                catch (const std::exception&) { error = "Could not read the source tracks."; }
                juce::MessageManager::callAsync([safe, opening, catalog = std::move(catalog), error] {
                    if (!safe || safe->projectFile != opening || safe->projectOpenJob) return;
                    if (error.isNotEmpty()) { safe->setStatus(error); return; }
                    safe->presentTrackImport(catalog);
                });
            })) editor.setStatus("Could not start reading the source project.");
        });
}

void Editor::presentTrackImport(std::shared_ptr<const TrackImportCatalog> catalog)
{
    if (!catalog || !enabledCommand(fileImportTracks)) return;
    const auto destination = std::make_shared<const Arrangement>(session.arrangement());
    const auto rate = session.sampleRate();
    const auto project = projectFile;
    auto form = std::make_unique<TrackImportView>(catalog, destination);
    const auto view = juce::Component::SafePointer<TrackImportView>(form.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->submit = [safe, view, catalog, destination, project, rate](TrackImportPlan plan) {
        if (!safe || !view || safe->projectFile != project || safe->session.revision() != destination->revision) return false;
        return juce::Thread::launch([safe, view, catalog, destination, project, rate, plan = std::move(plan)] {
            auto staged = std::make_shared<TrackImportResult>();
            const auto error = prepareTrackImport(*staged, *catalog, *destination, plan, rate);
            juce::MessageManager::callAsync([safe, view, staged = std::move(staged), project, error] {
                if (!safe || !view || !view->isShowing() || safe->projectFile != project || safe->projectOpenJob) return;
                if (error.isNotEmpty()) { view->finished(error); return; }
                if (const auto failure = safe->session.installTrackImport(std::move(*staged)); failure.isNotEmpty())
                {
                    view->finished(failure);
                    return;
                }
                safe->midiEdited();
                safe->timeline.selectTracks(staged->inserted);
                if (safe->timeline.selectedTrack >= 0) safe->scrollTrackIntoView(safe->timeline.selectedTrack);
                view->finished({}, staged->warnings);
            });
        });
    };
    auto* window = launchSettingsDialog(std::move(form), *this, tr("Import selected tracks"));
    window->setComponentID("selected-track-import-window");
}
}
