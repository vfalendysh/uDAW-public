#include "ProjectInternal.h"
#include "../ProjectFiles.h"
#include <algorithm>
#include <set>

using namespace udaw::project;

juce::String Session::saveMilestone(const juce::File& project, const ProjectView& view, ProjectMilestone& milestone) const
{
    auto snapshot = milestone;
    snapshot.name = snapshot.name.trim();
    if (snapshot.name.isEmpty() || snapshot.name.length() > 120 || snapshot.name.containsAnyOf("\r\n\t"))
        return "Enter a milestone name from 1 to 120 characters.";
    if (!project.existsAsFile()) return "Save the project before creating a milestone.";
    if (!milestonesFolder(project).createDirectory().wasOk()) return "Could not create the project history folder.";
    snapshot.note = snapshot.note.substring(0, 4096);
    snapshot.id = juce::Uuid();
    snapshot.createdAt = juce::Time::currentTimeMillis();
    const auto error = writeProjectManifest(project, milestoneManifest(project, snapshot.id), true, view, nullptr, {},
                                            ProjectSaveMode::regular, &snapshot);
    if (error.isEmpty()) milestone = std::move(snapshot);
    return error;
}

std::vector<ProjectMilestone> Session::projectMilestones(const juce::File& project)
{
    std::vector<ProjectMilestone> result;
    if (project == juce::File{}) return result;
    for (const auto& file : milestonesFolder(project).findChildFiles(juce::File::findFiles, false, studio::projectFiles::filter))
        if (auto milestone = readMilestone(file, readProjectManifest(file)))
            result.push_back(std::move(*milestone));
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        if (left.createdAt != right.createdAt) return left.createdAt > right.createdAt;
        return left.id < right.id;
    });
    return result;
}

juce::File Session::previousProjectFile(const juce::File& file)
{
    return file.getSiblingFile(file.getFileName() + ".previous");
}

std::map<juce::Uuid, juce::File> Session::projectAudioFiles(const juce::File& project)
{
    std::map<juce::Uuid, juce::File> files;
    const auto folder = project.getSiblingFile("Audio");
    for (const auto& [id, name] : storedAssets(readProjectManifest(project)))
        files.emplace(id, folder.getChildFile(name));
    return files;
}

std::optional<ProjectSummary> Session::inspectProject(const juce::File& file)
{
    const auto manifest = readProjectManifest(file);
    const auto* root = manifest.getDynamicObject();
    if (!root || !root->getProperty("version").isInt() || !root->getProperty("clips").isArray())
        return {};
    ProjectSummary summary;
    const auto title = root->getProperty("title");
    if (title.isString())
        summary.title = title.toString().trim().substring(0, 120);
    if (summary.title.isEmpty())
        summary.title = studio::projectFiles::displayName(file);
    const auto memo = root->getProperty("memo");
    if (memo.isString())
        summary.memo = memo.toString().substring(0, 4096);
    if (const auto* tracks = root->getProperty("tracks").getArray())
        summary.tracks = tracks->size();
    else
        summary.tracks = root->getProperty("clips").getArray()->size();
    readNumber(*root, "bpm", summary.tempo);
    return summary;
}

juce::String Session::renameProject(const juce::File& file, const juce::String& title)
{
    const auto name = title.trim();
    if (name.isEmpty() || name.length() > 120 || name.containsAnyOf("\r\n\t"))
        return "Enter a project name from 1 to 120 characters.";
    juce::InterProcessLock lock(audioLockName(file.getSiblingFile("Audio")));
    if (!lock.enter(1000))
        return "The project's Audio folder is busy.";
    const juce::ScopeGuard release{[&] { lock.exit(); }};
    const auto contents = file.getSize() <= projectSizeLimit ? file.loadFileAsString() : juce::String{};
    const auto manifest = juce::JSON::parse(contents);
    const auto root = manifest.getDynamicObject();
    if (root == nullptr || !root->getProperty("version").isInt() || !root->getProperty("clips").isArray())
        return "This is not a readable uDAW project.";
    root->setProperty("title", name);
    const auto json = juce::JSON::toString(manifest, compactJson);
    if (json.getNumBytesAsUTF8() > projectSizeLimit)
        return "The project file is too large to rename.";
    juce::TemporaryFile temporary(file);
    if (!writeManifest(temporary.getFile(), json) || !temporary.overwriteTargetFileWithTemporary())
        return "Could not save the project name.";
    return {};
}
