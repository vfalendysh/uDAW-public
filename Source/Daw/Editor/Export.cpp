#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../ProjectExchange.h"
#include "EditorProjectJobs.h"
#include "../Project/PluginCapture.h"
#include "../AudioFileFormats.h"
#include "../RenderQueueView.h"

namespace studio::app
{
void Editor::showExportSettings(bool stems, bool single)
{
    if (!enabledCommand(single ? trackExportWav : stems ? fileExportStems : fileExport))
        return;
    const auto track = single ? selectedTrackData() : std::nullopt;
    if (single && !track)
        return;
    const auto range = session.arrangement().range;
    const auto id = track ? std::optional{track->id} : std::nullopt;
    auto settings = std::make_unique<ExportSettingsView>(session.audioRates().resolvedExport(), session.projectSongMetadata(),
                                                         stems, range.valid());
    settings->onApply = [safe = juce::Component::SafePointer<Editor>(this), stems, id, range]
                        (ExportSettingsView::Options choice) {
        juce::MessageManager::callAsync([safe, stems, id, range, choice = std::move(choice)] {
            if (auto* editor = safe.getComponent())
            {
                if (stems) editor->chooseExportStems(id, choice.useRange ? range : TimeRange{}, choice);
                else editor->chooseExportMix(choice);
            }
        });
    };
    exportWindow = launchSettingsDialog(std::move(settings), *this,
        tr(single ? "Export Track WAV" : stems ? "Export WAV Stems" : "Export Mix"));
}

void Editor::showRenderQueue()
{
    if (!enabledCommand(fileRenderQueue)) return;
    const auto project = session.arrangement();
    auto settings = std::make_unique<RenderQueueView>(project, session.audioRates().resolvedExport());
    settings->onStart = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision]
                        (RenderQueuePreset preset) {
        juce::MessageManager::callAsync([safe, revision, preset = std::move(preset)]() mutable {
            if (auto* editor = safe.getComponent())
            {
                using Browser = juce::FileBrowserComponent;
                editor->choosePath("Choose a folder for the render queue",
                    userWorkspace::folder(userWorkspace::exports), "*",
                    Browser::openMode | Browser::canSelectDirectories,
                    [preset = std::move(preset), revision](Editor& owner, const juce::File& folder) mutable {
                        owner.startRenderQueue(folder, revision, std::move(preset));
                    });
            }
        });
    };
    exportWindow = launchSettingsDialog(std::move(settings), *this, tr("Render queue"));
}

void Editor::chooseExportStems(std::optional<juce::Uuid> track, TimeRange range, const ExportSettingsView::Options& choice)
{
    using Browser = juce::FileBrowserComponent;
    choosePath("Choose a folder for the WAV stems", userWorkspace::folder(userWorkspace::exports),
               "*", Browser::openMode | Browser::canSelectDirectories,
               [track, range, choice](Editor& editor, const juce::File& folder) {
        editor.startExport(folder, choice, true, track, range);
    });
}

void Editor::chooseExportMix(const ExportSettingsView::Options& choice)
{
    using Browser = juce::FileBrowserComponent;
    const auto music = userWorkspace::folder(userWorkspace::exports);
    const auto extension = juce::String(AudioFileFormats::exportExtension(choice.format));
    const auto name = projectDisplayName.isNotEmpty() ? projectDisplayName
                     : projectFile != juce::File{} ? projectFile.getFileNameWithoutExtension()
                     : tr("Untitled project");
    const auto title = juce::File::createLegalFileName(name).substring(0, 100).trimEnd();
    choosePath("Export mix", music.getChildFile((title.isNotEmpty() ? title : juce::String("uDAW Mix")) + extension), "*" + extension,
               Browser::canSelectFiles | Browser::saveMode | Browser::warnAboutOverwriting,
               [choice, extension](Editor& editor, const juce::File& file)
               {
                   if (!file.hasFileExtension(extension))
                   {
                       editor.setStatus(trf("Use the {0} extension for the mix.", {extension}));
                       return;
                   }
                   editor.startExport(file, choice);
               });
}

void Editor::startExport(const juce::File& file, const ExportSettingsView::Options& choice, bool stems,
                 std::optional<juce::Uuid> track, TimeRange range)
{
    if (exportJob) return;
    auto job = std::make_unique<ExportJob>();
    if (const auto error = session.prepareExport(job->request, file, choice.rate, choice.bits, choice.format,
                                                 stems, track, range, choice.metadata, choice.vorbisQuality);
        error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    launchExport(std::move(job));
}

void Editor::startRenderQueue(const juce::File& folder, uint64_t revision, RenderQueuePreset preset)
{
    if (exportJob) return;
    if (revision != session.revision())
    {
        setStatus("The project changed before the render queue could start.");
        return;
    }
    auto job = std::make_unique<ExportJob>();
    if (const auto error = session.prepareRenderQueue(job->queue.emplace(), folder, std::move(preset.jobs),
                                                       preset.rate, preset.bits, preset.checks);
        error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    launchExport(std::move(job));
}

void Editor::launchExport(std::unique_ptr<ExportJob> job)
{
    try
    {
        exportThread = std::thread([work = job.get()] {
            const auto done = juce::ScopeGuard{[work] { work->ready.store(true, std::memory_order_release); }};
            try
            {
                if (work->exchange)
                    work->error = projectExchange::write(*work->exchange, work->exchangePath, work->exchangeWarnings, &work->cancelled);
                else if (work->projectCopy)
                    work->error = work->projectCopy->write(work->cancelled, work->phase);
                else
                {
                    const auto update = [work](double value, ExportPhase phase) {
                        work->phase.store(phase, std::memory_order_relaxed);
                        work->progress.store(value, std::memory_order_relaxed);
                        return !work->cancelled.load(std::memory_order_relaxed);
                    };
                    work->error = work->freeze ? work->freeze->render(update) :
                        work->queue ? work->queue->run(update) : work->request.run(update);
                }
            }
            catch (const std::exception&)
            {
                work->error = "Could not complete the export.";
            }
        });
    }
    catch (const std::system_error&)
    {
        exportProgress.setVisible(false);
        if (job->projectCopy && job->projectCopy->complete)
            job->projectCopy->complete(tr("Could not start the export."));
        else setStatus("Could not start the export.");
        return;
    }
    exportJob = std::move(job);
    if (exportJob->exchange) setStatus("Exporting project exchange fileâ€¦");
    else if (!exportJob->projectCopy) exportProgress.begin();
}

void Editor::updateExport()
{
    if (!exportJob) return;
    if (auto* copy = exportJob->projectCopy.get(); copy && !exportThread.joinable())
    {
        try
        {
            if (exportJob->cancelled.load()) exportJob->error = "Export cancelled.";
            else if (copy->prepared)
            {
                if (copy->captureError) exportJob->error = copy->captureError();
                if (exportJob->error.isEmpty() && copy->prepared->captureNextPlugin()) return;
            }
        }
        catch (const udaw::project::PluginCaptureError& error)
        {
            exportJob->error = error.message;
        }
        catch (const std::exception&)
        {
            exportJob->error = "Could not prepare the portable project.";
        }
        if (exportJob->error.isEmpty()) return launchExport(std::move(exportJob));
        exportJob->ready.store(true, std::memory_order_release);
    }
    if (!exportJob->ready.load(std::memory_order_acquire))
    {
        if (!exportJob->exchange)
            exportProgress.update(exportJob->progress.load(std::memory_order_relaxed),
                                  exportJob->phase.load(std::memory_order_relaxed));
        return;
    }
    if (exportThread.joinable()) exportThread.join();
    auto job = std::move(exportJob);
    exportProgress.setVisible(false);
    if (job->freeze)
    {
        if (job->cancelled.load()) return setStatus("Render cancelled.");
        if (job->error.isNotEmpty()) return setStatus(job->error);
        if (projectOpenJob) return setStatus("The project changed while freezing the track.");
        if (auto error = session.applyFreeze(*job->freeze); error.isNotEmpty()) return setStatus(error);
        const auto& channel = job->freeze->isolated.tracks.front();
        armed.erase(channel.id);
        setStatus(trf("Froze {0}.", {channel.name}));
        clearAudition();
        refreshDirty();
        fitTimeline();
        return;
    }
    if (auto* copy = job->projectCopy.get())
    {
        if (copy->complete) copy->complete(tr(job->error));
        else if (job->error == "Export cancelled.") setStatus(job->error);
        else if (job->error.isNotEmpty()) showProjectFailure("Save Project", job->error);
        else if (!copy->archive)
        {
            const auto folder = copy->destination.getParentDirectory();
            showFileSaved(trf("Saved project template to {0}.", {folder.getFileName()}), folder);
        }
        else
        {
            showFileSaved(savedFileMessage(copy->destination.getFileName()), copy->destination);
            if (copy->historyTrimmed)
                setStatus("Some older edits were left out to fit the project file limit.");
        }
        return;
    }
    if (job->exchange)
    {
        const auto success = job->error.isEmpty();
        showExchangeReport(success ? "Project exchange exported" : "Project exchange export failed",
            success ? job->exchangePath.getFullPathName() : job->error, job->exchangeWarnings, !success,
            success ? job->exchangePath : juce::File{});
        return;
    }
    if (job->queue)
    {
        const auto& queue = *job->queue;
        if (queue.completed > 0)
            showFileSaved(trf("Rendered {0} jobs to {1}.",
                {juce::String(static_cast<int>(queue.completed)), queue.exported.getFileName()}), queue.exported);
        if (job->error.isNotEmpty()) setStatus(job->error);
        return;
    }
    if (job->error.isNotEmpty()) setStatus(job->error);
    else showFileSaved(trf(job->request.stems ? "Exported stems to {0}" : "Exported {0}",
                           {job->request.exported.getFileName()}), job->request.exported);
}
}
