#pragma once

#include "Session.h"
#include "Project/PluginCapture.h"

namespace studio
{
struct ProjectSaveResult
{
    juce::File file;
    ProjectView view;
    uint64_t revision = 0, settingsRevision = 0, plugInChanges = 0;
    juce::String error;
    std::map<juce::Uuid, juce::File> audioPaths;
    bool historyTrimmed = false;
    ProjectSaveOrigin written;
};

inline bool startProjectSaveJob(ProjectSaveSnapshot snapshot, ProjectSaveResult result, bool copyAudio,
                                 ProjectSaveMode mode, juce::File portableSource,
                                 std::function<void(ProjectSaveResult)> completed)
{
    result.revision = snapshot.project.revision;
    result.settingsRevision = snapshot.settingsRevision;
    result.plugInChanges = snapshot.plugInChanges;
    return juce::Thread::launch([snapshot = std::move(snapshot), result = std::move(result), copyAudio, mode,
                                 portableSource = std::move(portableSource), completed = std::move(completed)]() mutable {
        try
        {
            result.error = Session::savePreparedProject(snapshot, result.file, copyAudio, result.view,
                                                         &result.historyTrimmed, mode, portableSource, &result.written);
            if (result.error.isEmpty())
                result.audioPaths = Session::projectAudioFiles(result.file);
        }
        catch (const std::exception&)
        {
            result.error = "Could not save the project file.";
        }
        juce::MessageManager::callAsync([completed = std::move(completed), result = std::move(result)]() mutable {
            completed(std::move(result));
        });
    });
}

struct ScheduledProjectSave : std::enable_shared_from_this<ScheduledProjectSave>
{
    ScheduledProjectSave(ProjectSaveSnapshot snapshot, ProjectSaveResult target, bool copy, ProjectSaveMode saveMode,
                         juce::File source, std::function<void(ProjectSaveResult)> finish, std::function<bool()> alive)
        : prepared(std::move(snapshot)), result(std::move(target)), copyAudio(copy), mode(saveMode),
          portableSource(std::move(source)), complete(std::move(finish)), isAlive(std::move(alive)) {}

    void step()
    {
        if (!isAlive()) return;
        if (captureError) result.error = captureError();
        if (result.error.isNotEmpty())
        {
            complete(std::move(result));
            return;
        }
        try
        {
            if (prepared.captureNextPlugin())
            {
                juce::Timer::callAfterDelay(16, [self = shared_from_this()] { self->step(); });
                return;
            }
            if (startProjectSaveJob(std::move(prepared.snapshot), result, copyAudio, mode, portableSource, complete)) return;
        }
        catch (const udaw::project::PluginCaptureError& error) { result.error = error.message; }
        catch (const std::exception&) {}
        if (result.error.isEmpty()) result.error = "Could not start the project save.";
        complete(std::move(result));
    }

    ProjectSavePreparation prepared;
    ProjectSaveResult result;
    bool copyAudio;
    ProjectSaveMode mode;
    juce::File portableSource;
    std::function<void(ProjectSaveResult)> complete;
    std::function<bool()> isAlive;
    std::function<juce::String()> captureError;
};

}
