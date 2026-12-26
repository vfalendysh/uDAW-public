#include "ProjectInternal.h"
#include "PluginStateAssets.h"
#include "../../Shared/Ui/UiLanguage.h"
#include "../Mixer.h"
#include "../ClipAudioAssets.h"
#include "../ClipNormalization.h"
#include "../AudioFileFormats.h"
#include "../DiskRecording.h"
#include "../PluginHost.h"
#include "../ProjectFiles.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

using namespace udaw::project;

juce::String Session::openProject(const juce::File& file, ProjectLoadInfo* info, const juce::File& relinkFolder,
                                  bool skipPlugins, const ProjectSaveOrigin* previousOrigin)
{
    PreparedProject project;
    auto error = prepareProject(file, project, relinkFolder);
    if (error.isEmpty())
    {
        if (previousOrigin != nullptr && file == previousProjectFile(previousOrigin->file))
            project.saveOrigin = *previousOrigin;
        error = installProject(std::move(project), skipPlugins);
    }
    if (info != nullptr) *info = std::move(project.info);
    return error;
}

juce::String Session::prepareProject(const juce::File& file, PreparedProject& project, const juce::File& relinkFolder,
                                     const ProjectLoadProgress& progress)
{
    const bool previous = file.getFileName().endsWithIgnoreCase(".previous");
    const auto primary = previous ? file.getSiblingFile(file.getFileName().dropLastCharacters(9)) : file;
    const auto primaryStamp = previous ? projectStamp(primary) : juce::String{};
    const auto error = prepareProjectManifest(file, file.getSiblingFile("Audio"), project, relinkFolder, progress);
    if (error.isEmpty() && previous && project.info.recoveryTarget == juce::File{})
        project.saveOrigin = {primary, primaryStamp};
    return error;
}

juce::String Session::openMilestone(const juce::File& project, const juce::Uuid& id, ProjectLoadInfo* info,
                                     const juce::File& relinkFolder, bool skipPlugins)
{
    ProjectSaveOrigin origin;
    {
        const std::scoped_lock guard(mutex);
        if (projectSaveOrigin.file == project) origin = projectSaveOrigin;
    }
    if (origin.file == juce::File{}) origin = readProjectSaveOrigin(project);
    PreparedProject prepared;
    auto error = prepareMilestone(project, id, prepared, relinkFolder);
    if (error.isEmpty())
    {
        prepared.saveOrigin = std::move(origin);
        error = installProject(std::move(prepared), skipPlugins);
    }
    if (info != nullptr) *info = std::move(prepared.info);
    return error;
}

juce::String Session::prepareMilestone(const juce::File& project, const juce::Uuid& id, PreparedProject& prepared,
                                      const juce::File& relinkFolder)
{
    if (project == juce::File{} || id.isNull()) return "Choose a milestone to restore.";
    const auto snapshot = milestoneManifest(project, id);
    if (!readMilestone(snapshot, readProjectManifest(snapshot))) return "This project milestone is missing or could not be read.";
    return prepareProjectManifest(snapshot, project.getSiblingFile("Audio"), prepared, relinkFolder, {});
}

juce::String Session::prepareProjectManifest(const juce::File& file, const juce::File& audio, PreparedProject& prepared,
                                             const juce::File& relinkFolder, const ProjectLoadProgress& progress,
                                             const std::function<juce::String(juce::var&)>& importFilter,
                                             std::map<juce::Uuid, juce::Uuid>* importedAudio)
{
    prepared = {};
    const auto report = [&](ProjectLoadPhase phase, double fraction = -1) { if (progress) progress(phase, fraction); };
    report(ProjectLoadPhase::manifest);
    prepared.info.manifestOrigin.file = file;
    if (!file.existsAsFile() || file.getSize() > projectSizeLimit)
    {
        if (!file.exists()) prepared.info.manifestOrigin.stamp = "missing";
        return "The project file is missing or too large.";
    }
    const auto contents = file.loadFileAsString();
    juce::var manifest;
    const auto parsed = juce::JSON::parse(contents, manifest);
    if (contents.isNotEmpty() || file.getSize() == 0)
        prepared.info.manifestOrigin.stamp = manifestStamp(contents, manifest);
    if (parsed.failed() || !manifest.isObject())
        return "This is not a readable uDAW project.";
    if (importFilter)
        if (const auto error = importFilter(manifest); error.isNotEmpty()) return error;
    const auto* root = manifest.getDynamicObject();
    const auto& version = root->getProperty("version");
    const auto revision = version.isInt() ? static_cast<int>(version) : 0;
    if (revision < 1 || revision > pluginAssetVersion)
        return "This uDAW project version is unsupported.";

    prepared.saveOrigin = prepared.info.manifestOrigin;
    auto& rates = prepared.rates;
    if (revision >= 10)
    {
        const auto* audioRates = root->getProperty("audioRates").getDynamicObject();
        if (!audioRates || !audioRates->getProperty("working").isInt() ||
            !audioRates->getProperty("recording").isInt() || !audioRates->getProperty("export").isInt())
            return "The project has invalid audio rate settings.";
        rates = {static_cast<int>(audioRates->getProperty("working")),
                 static_cast<int>(audioRates->getProperty("recording")),
                 static_cast<int>(audioRates->getProperty("export"))};
        if (revision >= recordingBitsVersion && audioRates->hasProperty("recordingBits"))
        {
            const auto bits = audioRates->getProperty("recordingBits");
            if (!bits.isInt())
                return "The project contains an invalid recording bit depth.";
            rates.recordingBits = static_cast<int>(bits);
        }
        if (!rates.isValid())
            return "The project uses an unsupported sample rate.";
    }

    std::map<juce::Uuid, std::shared_ptr<const AudioSource>> sources;
    std::map<juce::Uuid, juce::File> sourcePaths;
    std::map<juce::String, std::vector<juce::File>> candidates;
    if (relinkFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator(relinkFolder, true, "*", juce::File::findFiles,
                                                              juce::File::FollowSymlinks::no))
        {
            const auto candidate = entry.getFile();
            candidates[candidate.getFileName().toLowerCase()].push_back(candidate);
        }
    const auto directoryMatch = [&](const juce::File& expected, const juce::File& candidate) {
        int match = 0;
        auto oldFolder = expected.getParentDirectory();
        auto newFolder = candidate.getParentDirectory();
        while (newFolder != relinkFolder && !newFolder.isRoot() && !oldFolder.isRoot() &&
               newFolder.getFileName().equalsIgnoreCase(oldFolder.getFileName()))
        {
            ++match;
            oldFolder = oldFolder.getParentDirectory();
            newFolder = newFolder.getParentDirectory();
        }
        return match;
    };
    struct RelinkUse { juce::File expected; size_t references = 0; };
    std::map<juce::File, RelinkUse> resolvedPaths;
    std::vector<juce::Uuid> newSources;
    juce::File missingAudio;
    int64_t available = memoryLimit;
    int audioClips = 0;
    if (progress) visitArrangementAudioRows(root, [&](const auto&) { ++audioClips; });
    int decodedClips = 0;
    bool readingHistory = false;
    report(ProjectLoadPhase::audio, audioClips > 0 ? 0 : 1);
    const AudioAssetLoader loadAsset = [&](const juce::Uuid& id, const juce::String& name, const juce::File& external, const juce::String& localName,
                               std::shared_ptr<const AudioSource>& result, bool diskAudio, bool allowMissing) -> juce::String {
        const auto expected = external == juce::File{} ? audio.getChildFile(localName) : external;
        auto existing = sources.find(id);
        if (existing == sources.end())
        {
            auto source = std::make_shared<AudioSource>();
            auto asset = expected;
            if (!asset.existsAsFile())
            {
                const auto found = candidates.find(expected.getFileName().toLowerCase());
                if (found == candidates.end())
                {
                    if (allowMissing) return {};
                    missingAudio = expected;
                    return external == juce::File{} ? "Project audio is missing for " + name + "."
                                                    : "Linked audio is missing: " + external.getFullPathName();
                }
                int best = -1;
                bool tied = false;
                for (const auto& candidate : found->second)
                {
                    const auto match = directoryMatch(expected, candidate);
                    if (match > best)
                    {
                        best = match;
                        asset = candidate;
                        tied = false;
                    }
                    else if (match == best)
                        tied = true;
                }
                if (tied)
                {
                    if (allowMissing) return {};
                    missingAudio = expected;
                    return "Several files match " + expected.getFileName() + ". Choose a more specific folder.";
                }
            }
            if (const auto prior = resolvedPaths.find(asset); prior != resolvedPaths.end() && prior->second.expected != expected)
            {
                missingAudio = asset != expected ? expected : prior->second.expected;
                return "One file matches multiple original recordings. Locate a distinct copy of " + missingAudio.getFullPathName() + ".";
            }
            const auto audioProgress = progress && !readingHistory && audioClips > 0
                ? std::function<void(double)>{[&](double part) { report(ProjectLoadPhase::audio, (decodedClips + part) / audioClips); }}
                : std::function<void(double)>{};
            if (const auto error = diskAudio ? Session::reopenDiskAudio(asset, *source, audioProgress)
                                             : readAudio(asset, available, *source, audioProgress); error.isNotEmpty())
            {
                if (asset != expected) missingAudio = expected;
                return "Could not load project audio for " + name + ". " + error;
            }
            source->id = importedAudio ? importedAudio->try_emplace(id).first->second : id;
            source->name = name;
            source->externalFile = importedAudio ? juce::File{} : asset == expected ? external : asset;
            if (!candidates.empty())
                ++resolvedPaths.try_emplace(asset, RelinkUse{expected}).first->second.references;
            existing = sources.emplace(id, std::move(source)).first;
            sourcePaths.emplace(id, expected);
            newSources.push_back(id);
        }
        else if (sourcePaths.at(id) != expected || static_cast<bool>(existing->second->disk) != diskAudio)
            return "Clips sharing a source have different audio references.";
        result = existing->second;
        if (!readingHistory && audioClips > 0)
            report(ProjectLoadPhase::audio, static_cast<double>(++decodedClips) / audioClips);
        return {};
    };
    PluginStateAssets pluginAssets(audio);
    auto* states = revision >= pluginAssetVersion ? &pluginAssets : nullptr;
    if (const auto error = decodeArrangement(root, revision, loadAsset, states, prepared.arrangement,
                                             true, true, true, &prepared.info.recoveredDynamicsTracks); error.isNotEmpty())
    {
        prepared.info.missingAudio = missingAudio;
        if (pluginAssets.failedFile().isNotEmpty())
            return studio::trf("The project plug-in data is missing or damaged. Restore {0} in the Audio folder.",
                               {pluginAssets.failedFile()});
        return error;
    }
    if (decodedClips < audioClips) report(ProjectLoadPhase::audio, 1);

    if (file.hasFileExtension("udawpatch") && root->getProperty("patchMixOnly").isBool() &&
        static_cast<bool>(root->getProperty("patchMixOnly")))
        prepared.patchScope = TrackPatchScope::mixAndFx;
    auto& loadInfo = prepared.info;
    if (const auto title = root->getProperty("title"); title.isString())
        loadInfo.title = title.toString().trim().substring(0, 120);
    if (importFilter) return {};
    for (const auto& [id, name] : storedAssets(manifest))
        loadInfo.audioFiles.emplace(id, audio.getChildFile(name));
    readingHistory = true;
    if (revision >= 8)
    {
        loadInfo.view = decodeProjectView(root->getProperty("view"));
        const auto& target = root->getProperty("recoveryTarget");
        if (revision >= 9 && target.isString() && juce::File::isAbsolutePath(target.toString()))
        {
            const juce::File original(target.toString());
            if (studio::projectFiles::hasProjectExtension(original))
            {
                loadInfo.recoveryTarget = original;
                const auto base = root->getProperty("recoveryBaseStamp").toString();
                prepared.saveOrigin = {original, base.isNotEmpty() ? base : !original.exists() ? "missing" : juce::String{}};
            }
        }
        if (const auto* history = root->getProperty("history").getDynamicObject())
        {
            report(ProjectLoadPhase::history);
            loadInfo.historyIncomplete = static_cast<bool>(history->getProperty("trimmed"));
            const auto readStack = [&](const char* field, std::vector<Arrangement>& stack) {
                const auto* entries = history->getProperty(field).getArray();
                if (entries == nullptr || static_cast<size_t>(entries->size()) > historyLimit)
                {
                    loadInfo.historyIncomplete = true;
                    return;
                }
                for (int i = entries->size(); --i >= 0;)
                {
                    Arrangement snapshot;
                    const auto budget = available;
                    newSources.clear();
                    if (decodeArrangement(entries->getReference(i).getDynamicObject(), revision, loadAsset, states, snapshot).isNotEmpty())
                    {
                        for (const auto& id : newSources)
                        {
                            const auto used = resolvedPaths.find(sources.at(id)->backingFile);
                            if (used != resolvedPaths.end() && --used->second.references == 0)
                                resolvedPaths.erase(used);
                            sources.erase(id);
                            sourcePaths.erase(id);
                        }
                        available = budget;
                        loadInfo.historyIncomplete = true;
                        break;
                    }
                    stack.push_back(std::move(snapshot));
                }
                std::reverse(stack.begin(), stack.end());
            };
            readStack("undo", prepared.undo);
            readStack("redo", prepared.redo);
        }
    }

    for (const auto& [id, source] : sources)
        if (const auto& expected = sourcePaths.at(id); source->externalFile != juce::File{} && expected != source->externalFile)
        {
            loadInfo.relinkedAudio = true;
            loadInfo.audioFiles.insert_or_assign(id, source->externalFile);
        }

    const auto& savedMemo = root->getProperty("memo");
    prepared.memo = revision >= 8 && savedMemo.isString() ? savedMemo.toString().substring(0, 4096) : juce::String{};
    const auto& detect = root->getProperty("detectMidiKey");
    prepared.metadata.detectKey = detect.isBool() && static_cast<bool>(detect);
    const auto& midiRoot = root->getProperty("midiRoot");
    const auto& scale = root->getProperty("midiScale");
    if (!prepared.metadata.detectKey && midiRoot.isInt() && scale.isInt())
    {
        const MusicalKey key {static_cast<int>(midiRoot), static_cast<int>(scale)};
        if (key.valid() && key.root >= 0) prepared.metadata.projectKey = key;
    }
    if (const auto* tags = root->getProperty("songMetadata").getDynamicObject())
        for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
            if (const auto& entry = tags->getProperty(SongMetadata::fields[i].key); entry.isString())
                prepared.metadata.set(static_cast<SongField>(i), entry.toString());
    return {};
}

// Plug-in creation belongs on the message thread. Yield between strips
// during interactive opens. Direct imports finish the same work in one pass.
bool Session::advanceProjectPlugins(PreparedProject& prepared, double budgetMs)
{
    const auto start = juce::Time::getMillisecondCounterHiRes();
    auto& project = prepared.arrangement;
    const auto count = project.tracks.size();
    while (prepared.nextPluginTrack <= count)
    {
        const auto index = prepared.nextPluginTrack;
        auto& track = index == count ? project.master : project.tracks[index];
        if (index < count) loadSavedMidiInstrument(track, prepared.rates.working);
        PluginRuntime::loadProjectInserts(track, prepared.rates.working);
        ++prepared.nextPluginTrack;
        if (budgetMs >= 0 && juce::Time::getMillisecondCounterHiRes() - start >= budgetMs) break;
    }
    return prepared.nextPluginTrack > count;
}

juce::String Session::installProject(PreparedProject&& prepared, bool skipPlugins)
{
    const auto& rates = prepared.rates;
    const auto& view = prepared.info.view;
    if (!skipPlugins) advanceProjectPlugins(prepared, -1);
    const auto takeHistory = [](std::vector<Arrangement>& history) {
        HistoryStack stack;
        stack.reserve(history.size());
        for (auto& item : history) stack.push_back(std::make_shared<Arrangement>(std::move(item)));
        return stack;
    };
    auto undo = takeHistory(prepared.undo);
    auto redo = takeHistory(prepared.redo);
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before opening another project.";
    std::swap(state, prepared.arrangement);
    projectSaveOrigin = std::move(prepared.saveOrigin);
    skipSavedPlugins = skipPlugins;
    state.revision = ++nextRevision;
    for (auto& snapshot : undo) snapshot->revision = ++nextRevision;
    for (auto& snapshot : redo) snapshot->revision = ++nextRevision;
    past.swap(undo);
    future.swap(redo);
    memo = std::move(prepared.memo);
    projectMetadata = std::move(prepared.metadata);
    ++settingsRevision;
    playing = false;
    resetDeviceTouches();
    followClipAutomation = automationFollowNotice = false;
    faderWrite = false;
    lastFaderWrite.reset();
    previewSource.reset();
    drummerSongPreview.reset();
    resetScenePlayback();
    resetLauncherCapture();
    sceneCapturing = false;
    sceneCaptureCount = 0;
    autoLooperTake = {};
    autoLooperPlaybackTime = -1;
    loop = view.loop;
    punch = view.punch;
    auditionTrack = -1;
    monitoring.clear();
    recentAudio.clear();
    midiMonitorTracks.clear();
    recentMidi.clear();
    recentMidiTrack = juce::Uuid::null();
    frame = 0;
    publishPosition();
    const bool rateChanged = rate != rates.working;
    projectRates = rates;
    if (rateChanged) setWorkingRate(rates.working);
    else resetMixer();
    return {};
}
