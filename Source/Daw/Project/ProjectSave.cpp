#include "ProjectInternal.h"
#include "PluginStateAssets.h"
#include "PluginCapture.h"
#include "../Mixer.h"
#include "../ClipAudioAssets.h"
#include "../ClipLauncher.h"
#include "../ClipNormalization.h"
#include "../AudioFileFormats.h"
#include "../DiskRecording.h"
#include "../PluginHost.h"
#include "../ProjectFiles.h"
#include "../SamplerZones.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>

using namespace udaw::project;

juce::String Session::saveProject(const juce::File& file, bool copyAudio, const ProjectView& view,
                                  bool* historyTrimmed, const juce::File& recoveryTarget, ProjectSaveMode mode) const
{
    if (recoveryTarget != juce::File{}) mode = ProjectSaveMode::recovery;
    ProjectSaveOrigin written;
    const auto error = savePreparedProject(snapshotForSave(mode), file, copyAudio, view, historyTrimmed, mode, {}, &written, recoveryTarget);
    if (error.isEmpty() && (mode == ProjectSaveMode::regular || mode == ProjectSaveMode::recoverPrevious))
    {
        const std::scoped_lock guard(mutex);
        projectSaveOrigin = std::move(written);
    }
    return error;
}

ProjectSaveOrigin Session::readProjectSaveOrigin(const juce::File& file)
{
    return {file, projectStamp(file)};
}

void Session::adoptProjectSave(ProjectSaveOrigin origin)
{
    const std::scoped_lock guard(mutex);
    projectSaveOrigin = std::move(origin);
}

juce::String Session::writeProjectManifest(const juce::File& file, const juce::File& destination, bool copyAudio,
                                          const ProjectView& view, bool* historyTrimmed, const juce::File& recoveryTarget,
                                          ProjectSaveMode mode, const ProjectMilestone* milestone, const juce::File& portableSource,
                                          TrackPatchScope patchScope) const
{
    if (milestone != nullptr && hasRecording()) return "Stop recording before saving a milestone.";
    return writeProjectSnapshot(snapshotForSave(mode), file, destination, copyAudio, view, historyTrimmed,
                                recoveryTarget, mode, milestone, portableSource, patchScope);
}

ProjectSaveSnapshot Session::snapshotForSave(ProjectSaveMode mode) const
{
    // Reserve outside the callback lock and release it between bounded batches.
    // A concurrent edit invalidates the entire attempt, never just the remaining rows.
    ProjectSaveSnapshot snapshot;
    HistoryStack undo, redo;
    for (int attempt = 0; ; ++attempt)
    {
        std::vector<Clip> audio;
        std::vector<MidiClip> midi;
        std::unique_lock guard(mutex);
        const auto revision = state.revision;
        const auto audioCount = state.clips.size(), midiCount = state.midiClips.size();
        if (attempt == 3 || audioCount + midiCount <= 64)
        {
            // Guarantee progress if an independent editor is continuously committing changes.
            snapshot.project = state;
        }
        else
        {
            guard.unlock();
            audio.reserve(audioCount);
            midi.reserve(midiCount);
            const auto copy = [&](const auto& source, auto& destination, size_t count) {
                while (destination.size() < count)
                {
                    guard.lock();
                    if (state.revision != revision || source.size() != count) return false;
                    const auto offset = destination.size();
                    const auto end = std::min(offset + 32, count);
                    destination.insert(destination.end(), source.begin() + offset, source.begin() + end);
                    guard.unlock();
                }
                return true;
            };
            if (!copy(state.clips, audio, audioCount) || !copy(state.midiClips, midi, midiCount)) continue;
            guard.lock();
            if (state.revision != revision || state.clips.size() != audioCount || state.midiClips.size() != midiCount)
                continue;
            // Structured binding makes newly added Arrangement fields a compile-time check.
            const auto& [clips, tracks, master, bpm, signature, rev, range, markers, midiClips, chords, tempos,
                         modulation, alternatives, cues, output, hardware, folders, launcher, vcas, macros, keys, render] = state;
            snapshot.project = {std::move(audio), tracks, master, bpm, signature, rev, range, markers, std::move(midi),
                                chords, tempos, modulation, alternatives, cues, output, hardware, folders, launcher, vcas,
                                macros, keys, render};
        }
        snapshot.memo = memo;
        snapshot.rates = projectRates;
        snapshot.metadata = projectMetadata;
        snapshot.settingsRevision = settingsRevision;
        snapshot.origin = projectSaveOrigin;
        if (mode != ProjectSaveMode::templateProject)
        {
            undo = past;
            redo = future;
        }
        break;
    }
    snapshot.undo.reserve(undo.size());
    snapshot.redo.reserve(redo.size());
    for (const auto& item : undo) snapshot.undo.push_back(*item);
    for (const auto& item : redo) snapshot.redo.push_back(*item);
    return snapshot;
}

std::optional<ProjectSaveSnapshot> Session::snapshotAtEdit(int row, uint64_t revision, uint64_t settings) const
{
    const std::scoped_lock guard(mutex);
    const auto current = static_cast<int>(past.size());
    if (revision != state.revision || settings != settingsRevision || row < 0 ||
        row > current + static_cast<int>(future.size())) return std::nullopt;
    const auto& snapshot = row == current ? state : row < current ? *past[static_cast<size_t>(row)]
        : *future[future.size() - static_cast<size_t>(row - current)];
    return ProjectSaveSnapshot{snapshot, memo, projectRates, projectMetadata, {}, {}, settingsRevision};
}

ProjectSavePreparation::ProjectSavePreparation(ProjectSaveSnapshot source) : snapshot(std::move(source))
{
    std::map<const PluginRuntime*, size_t> indices;
    const auto addSlot = [&](PluginSlot& slot, bool current) {
        if (!slot.live) return;
        const auto [entry, inserted] = indices.try_emplace(slot.live.get(), plugins.size());
        if (inserted) plugins.emplace_back();
        auto& plugin = plugins[entry->second];
        plugin.slots.push_back(&slot);
        if (current) ++plugin.currentReferences;
    };
    const auto addArrangement = [&](Arrangement& project, bool current) {
        const auto addTrack = [&](Track& track) {
            if (track.instrument) addSlot(*track.instrument, current);
            for (auto& slot : track.plugins) addSlot(slot, current);
        };
        addTrack(project.master);
        for (auto& track : project.tracks) addTrack(track);
    };
    addArrangement(snapshot.project, true);
    for (auto& old : snapshot.undo) addArrangement(old, false);
    for (auto& next : snapshot.redo) addArrangement(next, false);
}

bool ProjectSavePreparation::captureNextPlugin()
{
    if (nextPlugin == plugins.size()) return false;
    const auto& plugin = plugins[nextPlugin];
    const auto& first = *plugin.slots.front();
    const auto includePreset = std::any_of(plugin.slots.begin(), plugin.slots.end(),
        [](const PluginSlot* slot) { return slot->vst3ClassId.isNotEmpty(); });
    auto capture = capturePlugin(first, includePreset);
    for (const auto* slot : plugin.slots)
        validatePluginCapture(*slot, capture);
    auto& captured = capture.data;
    auto& description = capture.description;
    auto state = std::make_shared<const juce::MemoryBlock>(std::move(captured.state));
    const auto descriptor = PluginRuntime::isExternalFormat(description) ? description.createXml()->toString() : juce::String{};
    auto preset = captured.preset.isEmpty() ? nullptr : std::make_shared<const juce::MemoryBlock>(std::move(captured.preset));
    snapshot.plugInChanges += captured.changes * plugin.currentReferences;
    for (auto* slot : plugin.slots)
    {
        slot->savedState = state;
        if (descriptor.isNotEmpty()) slot->description = descriptor;
        slot->vst3Preset = preset;
        slot->live.reset();
    }
    return ++nextPlugin < plugins.size();
}

ProjectSaveSnapshot Session::prepareProjectSave(ProjectSaveMode mode) const
{
    ProjectSavePreparation prepared(snapshotForSave(mode));
    while (prepared.captureNextPlugin()) {}
    return std::move(prepared.snapshot);
}

juce::String Session::savePreparedProject(const ProjectSaveSnapshot& snapshot, const juce::File& file, bool copyAudio,
                                          const ProjectView& view, bool* historyTrimmed, ProjectSaveMode mode,
                                          const juce::File& portableSource, ProjectSaveOrigin* written,
                                          const juce::File& recoveryTarget)
{
    return writeProjectSnapshot(snapshot, file, file, copyAudio, view, historyTrimmed, recoveryTarget, mode, nullptr,
                                portableSource, TrackPatchScope::full, written);
}

juce::String Session::writeProjectSnapshot(const ProjectSaveSnapshot& save, const juce::File& file,
                                           const juce::File& destination, bool copyAudio, const ProjectView& view,
                                           bool* historyTrimmed, const juce::File& recoveryTarget, ProjectSaveMode mode,
                                           const ProjectMilestone* milestone, const juce::File& portableSource,
                                           TrackPatchScope patchScope, ProjectSaveOrigin* writtenOrigin)
{
    const auto cancelled = [&] { return save.continueWriting && !save.continueWriting(); };
    if (cancelled()) return "Export cancelled.";
    const auto audio = file.getSiblingFile("Audio");
    if (!audio.createDirectory().wasOk())
        return "Could not create the project Audio folder.";
    juce::InterProcessLock lock(audioLockName(audio));
    if (!lock.enter(1000))
        return "The project's Audio folder is busy.";
    const juce::ScopeGuard release{[&] { lock.exit(); }};
    const auto standalone = mode == ProjectSaveMode::portable || mode == ProjectSaveMode::templateProject;
    const auto previous = previousProjectFile(file);
    const auto originalFile = mode == ProjectSaveMode::recoverPrevious ? previous : file;
    juce::var originalManifest;
    const bool checkOrigin = !standalone && mode != ProjectSaveMode::recovery && milestone == nullptr;
    const auto expected = save.origin.file == destination ? save.origin.stamp : juce::String("missing");
    constexpr auto conflict = "The project file changed on disk. Use Save As to keep your edits in a separate project.";
    juce::String originalContents;
    if (checkOrigin)
    {
        const auto current = projectStamp(destination, mode == ProjectSaveMode::regular ? &originalManifest : nullptr,
                                          &originalContents);
        if (current.isEmpty() || current != expected) return conflict;
    }
    const auto stillCurrent = [&] {
        if (!checkOrigin) return true;
        if (expected == "missing") return !destination.exists();
        return destination.existsAsFile() && destination.getSize() <= projectSizeLimit &&
               destination.loadFileAsString() == originalContents;
    };
    const auto stamp = juce::Uuid().toString();
    const auto destinationTaken = [&] {
        return ((standalone || milestone != nullptr) && destination.exists()) ||
               (standalone && studio::projectFiles::isDefaultManifest(destination) &&
                studio::projectFiles::hasManifest(destination.getParentDirectory()));
    };
    if (destinationTaken())
        return "That folder already contains a uDAW project. Choose a different folder.";
    copyAudio |= standalone;
    std::vector<juce::File> copiedMilestoneFiles;
    bool committed = false;
    const juce::ScopeGuard rollbackMilestones{[&] {
        if (!committed)
            for (auto it = copiedMilestoneFiles.rbegin(); it != copiedMilestoneFiles.rend(); ++it) it->deleteFile();
    }};
    if (const auto error = copyMilestones(portableSource, destination, copiedMilestoneFiles, save.continueWriting); error.isNotEmpty())
        return cancelled() ? juce::String("Export cancelled.") : error;

    const auto& project = save.project;
    const auto& notes = save.memo;
    const auto& rates = save.rates;
    const auto& metadata = save.metadata;
    const auto& undo = save.undo;
    const auto& redo = save.redo;

    std::map<juce::Uuid, AssetPath> paths;
    if (mode != ProjectSaveMode::regular || milestone != nullptr) originalManifest = readProjectManifest(originalFile);
    std::map<juce::Uuid, juce::String> existing;
    std::map<juce::String, std::set<juce::Uuid>> owners;
    const auto includeExistingAssets = [&](const juce::var& manifest) {
        visitStoredAssets(manifest, [&](auto&, const auto& id, const auto& name) {
            owners[name.toLowerCase()].insert(id);
            existing.try_emplace(id, name);
        });
    };
    includeExistingAssets(originalManifest);
    if (mode != ProjectSaveMode::recoverPrevious)
        includeExistingAssets(readProjectManifest(previous));
    if ((!standalone || portableSource != juce::File{}) && recoveryTarget == juce::File{})
        for (const auto& saved : milestonesFolder(file).findChildFiles(juce::File::findFiles, false, studio::projectFiles::filter))
        {
            const auto snapshot = readProjectManifest(saved);
            if (readMilestone(saved, snapshot)) includeExistingAssets(snapshot);
        }
    std::set<juce::String> reserved;
    for (const auto& asset : owners) reserved.insert(asset.first);
    const auto reserveMissingSamplerAssets = [&](const Arrangement& snapshot) {
        for (const auto& track : snapshot.tracks)
            if (track.sampleInstrument)
                studio::visitSamplerMedia(*track.sampleInstrument, [&](const SamplerMedia& media) {
                    if (media.missing && media.missing->asset.isNotEmpty())
                        reserved.insert(media.missing->asset.toLowerCase());
                });
    };
    reserveMissingSamplerAssets(project);
    for (const auto& snapshot : undo) reserveMissingSamplerAssets(snapshot);
    for (const auto& snapshot : redo) reserveMissingSamplerAssets(snapshot);
    const AssetPathResolver assetPath = [&](const AudioSource& source) -> const AssetPath& {
        const auto [entry, newSource] = paths.try_emplace(source.id);
        auto& result = entry->second;
        if (!newSource) return result;
        const auto old = existing.find(source.id);
        const auto original = source.backingFile.getFileName();
        const auto backingUnchanged = unchangedBackingFile(source) && (!source.disk || source.disk->hasCompleteBackingFile());
        const auto localName = old != existing.end() ? old->second : legacyAssetName(source.id);
        const auto localFile = audio.getChildFile(localName);
        const auto localOwners = owners.find(localName.toLowerCase());
        const auto owned = old != existing.end() && localOwners->second.size() == 1;
        if ((owned || (localOwners == owners.end() && localFile.existsAsFile())) && matchesCollectedAudio(localFile, source))
        {
            result.name = localName;
            result.reuse = true;
            reserved.insert(localName.toLowerCase());
        }
        // Restoring a missing asset at its original path also makes it available to older manifests.
        else if (owned && !localFile.exists() && (localFile.hasFileExtension("wav") ||
                 (backingUnchanged && localFile.getFileExtension().equalsIgnoreCase(source.backingFile.getFileExtension()))))
        {
            result.name = localName;
            if (backingUnchanged && localFile.getFileExtension().equalsIgnoreCase(source.backingFile.getFileExtension()))
                result.original = source.backingFile;
        }
        else if (!owned && !copyAudio && source.externalFile == source.backingFile && backingUnchanged)
            result.external = source.externalFile;
        else
        {
            if (owned) result.replacedName = localName;
            if (validAssetName(original) && backingUnchanged)
                result.original = source.backingFile;
            auto preferred = result.original != juce::File{} ? original
                : source.name.removeCharacters("\"<>|:*?\\/").trim().substring(0, 220) + ".wav";
            if (!validAssetName(preferred)) preferred = "Audio " + legacyAssetName(source.id);
            auto candidate = preferred;
            const auto extension = preferred.fromLastOccurrenceOf(".", true, false);
            const auto stem = preferred.dropLastCharacters(extension.length());
            for (int suffix = 2;; ++suffix)
            {
                const auto destination = audio.getChildFile(candidate);
                if (!reserved.contains(candidate.toLowerCase()) &&
                    (!destination.exists() || destination == result.original))
                {
                    result.name = candidate;
                    result.reuse = destination.existsAsFile();
                    reserved.insert(candidate.toLowerCase());
                    break;
                }
                candidate = stem.substring(0, 220) + " (" + juce::String(suffix) + ")" + extension;
            }
        }
        return result;
    };
    PluginStateAssets pluginAssets(audio);
    juce::var manifest;
    if (const auto error = encodeArrangement(project, assetPath, pluginAssets, manifest);
        error.isNotEmpty())
        return error;
    auto& root = *manifest.getDynamicObject();
    if (patchScope == TrackPatchScope::mixAndFx) root.setProperty("patchMixOnly", true);
    root.setProperty("version", wavProjectVersion);
    root.setProperty("saveStamp", stamp);
    root.setProperty("view", encodeProjectView(view));
    root.setProperty("memo", notes);
    if (metadata.detectKey) root.setProperty("detectMidiKey", true);
    else if (metadata.projectKey.root >= 0)
    {
        root.setProperty("midiRoot", metadata.projectKey.root);
        root.setProperty("midiScale", metadata.projectKey.scale);
    }
    auto tags = new juce::DynamicObject;
    const juce::var encodedTags(tags);
    for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
        if (const auto& value = metadata[static_cast<SongField>(i)]; value.isNotEmpty())
            tags->setProperty(SongMetadata::fields[i].key, value);
    if (tags->getProperties().size() != 0) root.setProperty("songMetadata", encodedTags);
    if (milestone != nullptr)
        root.setProperty("milestone", object({{"name", milestone->name}, {"note", milestone->note},
            {"createdAt", static_cast<juce::int64>(milestone->createdAt)}, {"parent", milestone->parent.toString()}}));
    const auto titleManifest = recoveryTarget == juce::File{} ? originalManifest : readProjectManifest(recoveryTarget);
    if (const auto* original = titleManifest.getDynamicObject())
        if (const auto title = original->getProperty("title"); title.isString() && title.toString().isNotEmpty())
            root.setProperty("title", title.toString().substring(0, 120));
    root.setProperty("audioRates", object({{"working", rates.working}, {"recording", rates.recording}, {"export", rates.exportRate}}));
    if (rates.recordingBits != 32)
        root.getProperty("audioRates").getDynamicObject()->setProperty("recordingBits", rates.recordingBits);
    if (recoveryTarget != juce::File{})
    {
        root.setProperty("recoveryTarget", recoveryTarget.getFullPathName());
        if (save.origin.file == recoveryTarget)
            root.setProperty("recoveryBaseStamp", save.origin.stamp);
    }
    auto remaining = projectSizeLimit - static_cast<int64_t>(juce::JSON::toString(manifest, compactJson).getNumBytesAsUTF8()) - 256;
    juce::Array<juce::var> undoStates, redoStates;
    bool keepUndo = true, keepRedo = true;
    bool savedGraphicEq = usesGraphicEq(project);
    bool savedMidi = usesMidi(project);
    const auto usesMidiChanceOffsets = [](const Arrangement& state) {
        return std::any_of(state.midiClips.begin(), state.midiClips.end(),
            [](const MidiClip& clip) { return clip.chanceRepeatOffset != 0; });
    };
    bool savedMidiChanceOffsets = usesMidiChanceOffsets(project);
    bool savedSynth = usesSynth(project);
    bool savedDrums = usesDrums(project);
    bool savedChords = !project.chords.empty();
    bool savedEffectsAutomation = usesEffectsAutomation(project);
    const auto inputVersion = [](const Arrangement& state) {
        int version = wavProjectVersion;
        for (const auto& track : state.tracks)
        {
            if (track.duplicateInput)
                return duplicatedInputVersion;
            if (track.stereoInput)
                version = std::max(version, track.inputDevice.isEmpty() ? recordingModeVersion : stereoInputVersion);
        }
        return version;
    };
    int savedInputVersion = inputVersion(project);
    const auto usesSharedReverb = [](const Arrangement& state) {
        return state.master.mix.sharedReverbReturn != 1 ||
            std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.mix.sharedReverbSend != 0; });
    };
    bool savedSharedReverb = usesSharedReverb(project);
    const auto usesDynamics = [](const Arrangement& state) {
        const auto hasStock = [](const PluginSlot& slot) { return PluginRuntime::isStockEffect(slot); };
        const auto uses = [&](const Track& track) {
            return track.mix.dynamics != DynamicsSettings{} || (track.instrument && PluginRuntime::isStockPlugin(*track.instrument)) ||
                std::any_of(track.plugins.begin(), track.plugins.end(), hasStock);
        };
        return uses(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), uses) ||
            std::any_of(state.clips.begin(), state.clips.end(), [&](const Clip& clip) {
                return clip.offlineFx && std::any_of(clip.offlineFx->chain.begin(), clip.offlineFx->chain.end(), hasStock);
            });
    };
    bool savedDynamics = usesDynamics(project);
    const auto usesSharedDelay = [](const Arrangement& state) {
        return state.master.mix.sharedDelayReturn != 1 ||
            std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.mix.sharedDelaySend != 0; });
    };
    bool savedSharedDelay = usesSharedDelay(project);
    const auto usesInputEffects = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.inputEffect != InputEffect::none;
        });
    };
    bool savedInputEffects = usesInputEffects(project);
    const auto usesSynthLayers = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.synth && (track.synth->transpose != 0 || track.synth->layers != SynthSettings{}.layers);
        });
    };
    bool savedSynthLayers = usesSynthLayers(project);
    const auto usesFmSynth = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.synth && track.synth->frequencyModulation;
        });
    };
    bool savedFmSynth = usesFmSynth(project);
    const auto usesGroupRouting = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(),
            [](const Track& track) { return track.isGroup || !track.outputGroup.isNull(); });
    };
    bool savedGroupRouting = usesGroupRouting(project);
    bool savedTempoMap = !project.tempoChanges.empty();
    const auto usesOverrides = [](const Arrangement& state) {
        return std::any_of(state.tempoChanges.begin(), state.tempoChanges.end(), [](const TempoChange& change) {
            return change.bar == 1 || change.overrides != SectionOverrides{};
        });
    };
    bool savedOverrides = usesOverrides(project);
    const auto usesFadeOffsets = [](const Arrangement& state) {
        return std::any_of(state.clips.begin(), state.clips.end(), [](const Clip& clip) {
            return clip.fadeInOffset != 0 || clip.fadeOutOffset != 0 ||
                   clip.fadeIn > clip.duration() || clip.fadeOut > clip.duration();
        });
    };
    bool savedFadeOffsets = usesFadeOffsets(project);
    const auto usesClipOverrides = [](const Arrangement& state) {
        return std::any_of(state.clips.begin(), state.clips.end(), [](const Clip& clip) { return clip.hasCustomFadeOrPolarity(); });
    };
    bool savedClipOverrides = usesClipOverrides(project);
    const auto usesSyncPoint = [](const Arrangement& arrangement) {
        return std::any_of(arrangement.clips.begin(), arrangement.clips.end(), [](const Clip& clip) { return clip.syncPoint.has_value(); });
    };
    bool savedClipSyncPoints = usesSyncPoint(project);
    const auto usesClipGroups = [](const Arrangement& arrangement) {
        const auto grouped = [](const auto& clip) { return !clip.clipGroup.isNull(); };
        return std::any_of(arrangement.clips.begin(), arrangement.clips.end(), grouped) ||
               std::any_of(arrangement.midiClips.begin(), arrangement.midiClips.end(), grouped);
    };
    bool savedClipGroups = usesClipGroups(project);
    const auto usesEditLocks = [](const Arrangement& arrangement) {
        const auto locked = [](const auto& item) { return item.editLock != EditLock::none; };
        return std::any_of(arrangement.clips.begin(), arrangement.clips.end(), locked) ||
               std::any_of(arrangement.midiClips.begin(), arrangement.midiClips.end(), locked) ||
               std::any_of(arrangement.tracks.begin(), arrangement.tracks.end(), locked);
    };
    bool savedEditLocks = usesEditLocks(project);
    const auto usesMidiTakes = [](const Arrangement& arrangement) {
        return std::any_of(arrangement.midiClips.begin(), arrangement.midiClips.end(), [](const auto& clip) { return clip.takeLane > 0; });
    };
    bool savedMidiTakes = usesMidiTakes(project);
    bool savedTrackAlternatives = !project.trackAlternatives.empty();
    const auto clipPlaybackFormat = [](const Arrangement& arrangement) {
        int version = 0;
        if (std::any_of(arrangement.midiClips.begin(), arrangement.midiClips.end(), [](const MidiClip& clip) { return !clip.patternLink.isNull(); }))
            version = linkedPatternVersion;
        if (std::any_of(arrangement.tracks.begin(), arrangement.tracks.end(), [](const Track& track) { return track.autoScore != nullptr; }))
            version = autoScoreVersion;
        if (arrangement.outputControl != OutputControl{})
            version = outputControlVersion;
        if (!arrangement.hardwareInsert.track.isNull())
            version = hardwareInsertVersion;
        const auto inspectMidi = [&](const std::vector<MidiClip>& clips) {
            if (std::any_of(clips.begin(), clips.end(), [](const auto& clip) { return clip.starred || clip.compSource; }))
                version = std::max(version, takeManagementVersion);
        };
        inspectMidi(arrangement.midiClips);
        const auto inspect = [&](const auto& self, const std::vector<Clip>& clips) -> void {
            for (const auto& clip : clips)
            {
                if ((clip.source && clip.source->disk) || (clip.offlineFx && clip.offlineFx->dry.source && clip.offlineFx->dry.source->disk))
                    version = std::max(version, streamedAudioVersion);
                if (!clip.gainEnvelope.empty()) version = std::max(version, clipGainEnvelopeVersion);
                if (clip.loop) version = std::max(version, clip.loop->followsTempo() ? loopTempoVersion : audioLoopVersion);
                if (clip.offlineFx) version = std::max(version, clip.offlineFx->beforeEdit ? editedOfflineTakeVersion : offlineFxVersion);
                if (clip.starred || clip.compSource ||
                    (clip.offlineFx && (clip.offlineFx->dry.starred || clip.offlineFx->dry.compSource)))
                    version = std::max(version, takeManagementVersion);
                if (clip.hasProcessHistory() || (clip.offlineFx && clip.offlineFx->dry.hasProcessHistory()))
                    version = std::max(version, clipProcessHistoryVersion);
                if (clip.compound)
                {
                    version = std::max(version, compoundAudioVersion);
                    self(self, clip.compound->events);
                }
            }
        };
        inspect(inspect, arrangement.clips);
        for (const auto& [id, alternatives] : arrangement.trackAlternatives)
        {
            if (alternatives.lastRecordingTake > 0 || alternatives.stored.size() > TrackAlternatives::legacyMaximumStored)
                version = std::max(version, recordingAlternativesVersion);
            for (const auto& choice : alternatives.stored)
            {
                inspect(inspect, choice.content->audio);
                inspectMidi(choice.content->midi);
                if (!choice.compGroup.isNull()) version = std::max(version, takeManagementVersion);
            }
        }
        return version;
    };
    auto savedClipPlaybackFormat = clipPlaybackFormat(project);
    const auto usesBusSends = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return std::any_of(track.sends.begin(), track.sends.end(), [](const BusSend& send) { return !send.bus.isNull(); });
        });
    };
    auto savedBusSends = usesBusSends(project);
    const auto usesFlexibleRouting = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return !track.dynamicsKey.isNull() || std::any_of(track.sends.begin(), track.sends.end(), [](const BusSend& send) {
                return !send.bus.isNull() && send.point != BusSend::Point::postPan;
            });
        });
    };
    auto savedFlexibleRouting = usesFlexibleRouting(project);
    const auto usesBandDesign = [](const Arrangement& state) {
        const auto containsDesign = [](const std::vector<MidiClip>& clips) {
            return std::any_of(clips.begin(), clips.end(), [](const MidiClip& clip) {
                return clip.band || (clip.drummer && !clip.drummer->rhythm.isNull());
            });
        };
        if (containsDesign(state.midiClips)) return true;
        for (const auto& [id, alternatives] : state.trackAlternatives)
            for (const auto& choice : alternatives.stored)
                if (containsDesign(choice.content->midi)) return true;
        return false;
    };
    auto savedBandDesign = usesBandDesign(project);
    const auto usesPluginAutomation = [](const Arrangement& state) {
        const auto has = [](const Track& track) {
            return (track.instrument && !track.instrument->automation.empty()) ||
                std::any_of(track.plugins.begin(), track.plugins.end(), [](const PluginSlot& slot) { return !slot.automation.empty(); });
        };
        return has(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), has);
    };
    auto savedPluginAutomation = usesPluginAutomation(project);
    const auto usesCueMix = [](const Arrangement& state) {
        return state.cueMasters != defaultCueMasters ||
            std::any_of(state.tracks.begin(), state.tracks.end(), [](const auto& track) { return track.cueSends != CueSends{}; });
    };
    auto savedCueMix = usesCueMix(project);
    const auto usesPluginSidechain = [](const Arrangement& state) {
        const auto has = [](const Track& track) {
            return std::any_of(track.plugins.begin(), track.plugins.end(),
                [](const PluginSlot& slot) { return !slot.sidechainSource.isNull(); });
        };
        return has(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), has);
    };
    auto savedPluginSidechain = usesPluginSidechain(project);
    const auto usesExtendedClipGain = [](const Arrangement& state) {
        return std::any_of(state.clips.begin(), state.clips.end(), [](const Clip& clip) { return clip.gain > Clip::legacyMaxGain; });
    };
    bool savedExtendedClipGain = usesExtendedClipGain(project);
    const auto usesRegionSettings = [](const Arrangement& state) {
        return std::any_of(state.clips.begin(), state.clips.end(), [](const Clip& clip) { return clip.name.isNotEmpty(); }) ||
               std::any_of(state.midiClips.begin(), state.midiClips.end(), [](const MidiClip& clip) { return clip.transpose != 0; }) ||
               std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.followSectionTranspose; }) ||
               std::any_of(state.tempoChanges.begin(), state.tempoChanges.end(),
                           [](const TempoChange& change) { return change.overrides.transpose != 0; });
    };
    bool savedRegionSettings = usesRegionSettings(project);
    const auto usesSoundDesign = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.guitarRig || track.patchMacros || track.sampleInstrument;
        }) || std::any_of(state.midiClips.begin(), state.midiClips.end(), [](const MidiClip& clip) {
            return clip.drummer || clip.steps || std::any_of(clip.pattern->notes.begin(), clip.pattern->notes.end(),
                [](const MidiNote& note) { return note.chance != 100 || note.chanceGroup != 0; });
        });
    };
    bool savedSoundDesign = usesSoundDesign(project);
    const auto usesRhythmStyles = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.drummerStyle >= RhythmStyles::legacyCount;
        }) || std::any_of(state.midiClips.begin(), state.midiClips.end(), [](const MidiClip& clip) {
            return clip.drummer && clip.drummer->grooveVariation >= 0;
        });
    };
    bool savedRhythmStyles = usesRhythmStyles(project);
    const auto usesExtendedRhythms = [](const Arrangement& state) {
        return std::any_of(state.midiClips.begin(), state.midiClips.end(), [](const MidiClip& clip) {
            return clip.drummer && clip.drummer->grooveVariation >= RhythmStyles::alternateVariation;
        });
    };
    bool savedExtendedRhythms = usesExtendedRhythms(project);
    const auto usesIndependentGain = [](const Arrangement& state) {
        const auto usesReference = [](const Track& track) {
            return track.mix.gainAutomationReference != 1 ||
                   (track.mix.gain != 1 && !track.automation[static_cast<size_t>(AutomationParameter::gain)].empty());
        };
        return usesReference(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), usesReference);
    };
    bool savedIndependentGain = usesIndependentGain(project);
    const auto usesLinkedEditing = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return !track.editGroup.isNull(); });
    };
    bool savedLinkedEditing = usesLinkedEditing(project);
    const auto usesDawProjectPresets = [](const Arrangement& state) {
        const auto hasDawProjectPreset = [](const Track& track) {
            return (track.instrument && track.instrument->vst3ClassId.isNotEmpty()) ||
                std::any_of(track.plugins.begin(), track.plugins.end(),
                    [](const PluginSlot& slot) { return slot.vst3ClassId.isNotEmpty(); });
        };
        return hasDawProjectPreset(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), hasDawProjectPreset);
    };
    bool savedDawProjectPresets = usesDawProjectPresets(project);
    const auto usesAutomationLanes = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) {
            return track.automationVisibility || track.hiddenAutomationLanes != 0 ||
                std::any_of(track.automationLanes.begin(), track.automationLanes.end(),
                [](const AutomationLaneSettings& settings) { return settings != AutomationLaneSettings{}; });
        });
    };
    bool savedAutomationLanes = usesAutomationLanes(project);
    const auto usesStagedAutomation = [](const Arrangement& state) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.hasStagedAutomation(); });
    };
    bool savedStagedAutomation = usesStagedAutomation(project);
    const auto usesMasterAutomation = [](const Arrangement& state) {
        for (size_t lane = 0; lane < masterAutomationLaneCount; ++lane)
            if (!state.master.automation[lane].empty() || state.master.automationLanes[lane] != AutomationLaneSettings{})
                return true;
        return state.master.automationVisibility.has_value() || state.master.hiddenAutomationLanes != 0;
    };
    bool savedMasterAutomation = usesMasterAutomation(project);
    const auto addState = [&](const Arrangement& snapshot, juce::Array<juce::var>& states, bool& keep) {
        if (!keep)
            return;
        juce::var encoded;
        if (encodeArrangement(snapshot, assetPath, pluginAssets, encoded).isNotEmpty())
        {
            keep = false;
            return;
        }
        const auto length = static_cast<int64_t>(juce::JSON::toString(encoded, compactJson).getNumBytesAsUTF8()) + 1;
        if (length > remaining)
        {
            keep = false;
            return;
        }
        remaining -= length;
        savedGraphicEq |= usesGraphicEq(snapshot);
        savedMidi |= usesMidi(snapshot);
        savedMidiChanceOffsets |= usesMidiChanceOffsets(snapshot);
        savedSynth |= usesSynth(snapshot);
        savedDrums |= usesDrums(snapshot);
        savedChords |= !snapshot.chords.empty();
        savedEffectsAutomation |= usesEffectsAutomation(snapshot);
        savedInputVersion = std::max(savedInputVersion, inputVersion(snapshot));
        savedSharedReverb |= usesSharedReverb(snapshot);
        savedDynamics |= usesDynamics(snapshot);
        savedSharedDelay |= usesSharedDelay(snapshot);
        savedInputEffects |= usesInputEffects(snapshot);
        savedSynthLayers |= usesSynthLayers(snapshot);
        savedFmSynth |= usesFmSynth(snapshot);
        savedGroupRouting |= usesGroupRouting(snapshot);
        savedTempoMap |= !snapshot.tempoChanges.empty();
        savedOverrides |= usesOverrides(snapshot);
        savedFadeOffsets |= usesFadeOffsets(snapshot);
        savedClipOverrides |= usesClipOverrides(snapshot);
        savedClipSyncPoints |= usesSyncPoint(snapshot);
        savedClipGroups |= usesClipGroups(snapshot);
        savedEditLocks |= usesEditLocks(snapshot);
        savedMidiTakes |= usesMidiTakes(snapshot);
        savedTrackAlternatives |= !snapshot.trackAlternatives.empty();
        savedClipPlaybackFormat = std::max(savedClipPlaybackFormat, clipPlaybackFormat(snapshot));
        savedBusSends |= usesBusSends(snapshot);
        savedFlexibleRouting |= usesFlexibleRouting(snapshot);
        savedBandDesign |= usesBandDesign(snapshot);
        savedPluginAutomation |= usesPluginAutomation(snapshot);
        savedCueMix |= usesCueMix(snapshot);
        savedPluginSidechain |= usesPluginSidechain(snapshot);
        savedExtendedClipGain |= usesExtendedClipGain(snapshot);
        savedRegionSettings |= usesRegionSettings(snapshot);
        savedSoundDesign |= usesSoundDesign(snapshot);
        savedRhythmStyles |= usesRhythmStyles(snapshot);
        savedExtendedRhythms |= usesExtendedRhythms(snapshot);
        savedIndependentGain |= usesIndependentGain(snapshot);
        savedLinkedEditing |= usesLinkedEditing(snapshot);
        savedDawProjectPresets |= usesDawProjectPresets(snapshot);
        savedAutomationLanes |= usesAutomationLanes(snapshot);
        savedStagedAutomation |= usesStagedAutomation(snapshot);
        savedMasterAutomation |= usesMasterAutomation(snapshot);
        states.insert(0, std::move(encoded));
    };
    for (size_t depth = 0; depth < std::max(undo.size(), redo.size()) && (keepUndo || keepRedo); ++depth)
    {
        if (depth < undo.size()) addState(undo[undo.size() - depth - 1], undoStates, keepUndo);
        if (depth < redo.size()) addState(redo[redo.size() - depth - 1], redoStates, keepRedo);
    }
    const auto savedUndo = static_cast<size_t>(undoStates.size()), savedRedo = static_cast<size_t>(redoStates.size());
    root.setProperty("history", object({{"undo", juce::var(undoStates)}, {"redo", juce::var(redoStates)},
                                        {"trimmed", savedUndo < undo.size() || savedRedo < redo.size()}}));
    if (std::any_of(paths.begin(), paths.end(), [](const auto& entry) {
            const auto& external = entry.second.external;
            return external != juce::File{} && !external.hasFileExtension("wav");
        }))
        root.setProperty("version", linkedAudioVersion);
    if (savedGraphicEq)
        root.setProperty("version", graphicEqVersion);
    if (savedMidi)
        root.setProperty("version", midiProjectVersion);
    if (savedSynth)
        root.setProperty("version", synthProjectVersion);
    if (savedDrums)
        root.setProperty("version", drumsProjectVersion);
    if (savedChords)
        root.setProperty("version", chordProjectVersion);
    if (savedEffectsAutomation)
        root.setProperty("version", effectsAutomationVersion);
    if (savedInputVersion == stereoInputVersion)
        root.setProperty("version", stereoInputVersion);
    if (savedSharedReverb)
        root.setProperty("version", sharedReverbVersion);
    if (savedInputVersion == recordingModeVersion)
        root.setProperty("version", recordingModeVersion);
    if (savedSharedDelay)
        root.setProperty("version", sharedDelayVersion);
    if (savedInputEffects)
        root.setProperty("version", inputEffectVersion);
    if (rates.recordingBits != 32)
        root.setProperty("version", recordingBitsVersion);
    if (savedSynthLayers)
        root.setProperty("version", synthLayersVersion);
    if (savedFmSynth)
        root.setProperty("version", fmSynthVersion);
    if (savedGroupRouting)
        root.setProperty("version", groupRoutingVersion);
    if (savedTempoMap)
        root.setProperty("version", tempoMapVersion);
    if (savedFadeOffsets)
        root.setProperty("version", fadeOffsetsVersion);
    if (std::any_of(paths.begin(), paths.end(), [](const auto& entry) {
            return entry.second.name.isNotEmpty() && !entry.second.name.endsWithIgnoreCase(".wav");
        }))
        root.setProperty("version", originalAssetsVersion);
    if (savedAutomationLanes)
        root.setProperty("version", automationLanesVersion);
    if (savedOverrides)
        root.setProperty("version", overrideTrackVersion);
    if (savedClipOverrides)
        root.setProperty("version", clipOverridesVersion);
    if (savedExtendedClipGain)
        root.setProperty("version", extendedClipGainVersion);
    if (savedRegionSettings)
        root.setProperty("version", regionSettingsVersion);
    if (savedSoundDesign)
        root.setProperty("version", soundDesignVersion);
    if (savedRhythmStyles)
        root.setProperty("version", rhythmStylesVersion);
    if (savedLinkedEditing)
        root.setProperty("version", linkedEditingVersion);
    if (savedDawProjectPresets)
        root.setProperty("version", dawProjectPresetVersion);
    if (savedMasterAutomation || savedMidiChanceOffsets)
        root.setProperty("version", masterAutomationAndMidiChanceVersion);
    if (savedExtendedRhythms)
        root.setProperty("version", extendedRhythmVariationVersion);
    if (savedIndependentGain)
        root.setProperty("version", independentGainVersion);
    if (savedInputVersion == duplicatedInputVersion)
        root.setProperty("version", duplicatedInputVersion);
    if (savedClipSyncPoints)
        root.setProperty("version", clipSyncPointVersion);
    if (savedClipGroups)
        root.setProperty("version", clipGroupsVersion);
    if (savedEditLocks)
        root.setProperty("version", editLockVersion);
    if (savedMidiTakes)
        root.setProperty("version", midiTakeVersion);
    if (savedTrackAlternatives)
        root.setProperty("version", trackAlternativesVersion);
    if (savedClipPlaybackFormat > 0)
        root.setProperty("version", savedClipPlaybackFormat);
    if (savedBusSends) root.setProperty("version", busSendsVersion);
    if (savedStagedAutomation) root.setProperty("version", stagedAutomationVersion);
    if (savedDynamics) root.setProperty("version", dynamicsChainVersion);
    if (savedFlexibleRouting) root.setProperty("version", flexibleRoutingVersion);
    if (savedBandDesign) root.setProperty("version", bandDesignVersion);
    if (savedPluginAutomation) root.setProperty("version", pluginAutomationVersion);
    if (savedCueMix) root.setProperty("version", cueMixVersion);
    if (savedPluginSidechain) root.setProperty("version", pluginSidechainVersion);
    if (savedClipPlaybackFormat >= editedOfflineTakeVersion) root.setProperty("version", savedClipPlaybackFormat);
    if (!pluginAssets.empty()) root.setProperty("version", pluginAssetVersion);
    const auto json = juce::JSON::toString(manifest, compactJson);
    if (json.getNumBytesAsUTF8() > projectSizeLimit)
        return "The project file exceeds the size limit.";

    std::set<juce::Uuid> written;
    std::vector<juce::File> newFiles;
    const juce::ScopeGuard cleanUp{[&] {
        if (!committed)
            for (const auto& newFile : newFiles) newFile.deleteFile();
    }};
    if (!pluginAssets.write(manifest, newFiles, cancelled))
        return cancelled() ? juce::String("Export cancelled.") : studio::tr("Could not store plug-in data in the project Audio folder.");
    const auto store = [&](const Arrangement& snapshot) -> juce::String {
        std::vector<const AudioSource*> sources;
        sources.reserve(snapshot.clips.size() + snapshot.tracks.size());
        const auto addClip = [&](const Clip& clip) {
            studio::visitClipAudioAssets(clip, [&](const auto& source) { sources.push_back(source.get()); });
        };
        for (const auto& clip : snapshot.clips) addClip(clip);
        studio::visitLauncherAudioAssets(snapshot, [&](const auto& source) { sources.push_back(source.get()); });
        for (const auto& [id, alternatives] : snapshot.trackAlternatives)
            for (const auto& alternative : alternatives.stored)
                for (const auto& clip : alternative.content->audio) addClip(clip);
        for (const auto& track : snapshot.tracks)
            if (track.sampleInstrument)
                studio::visitSamplerAudioAssets(*track.sampleInstrument, [&](const auto& source) { sources.push_back(source.get()); });
        for (const auto* item : sources)
        {
            if (cancelled()) return "Export cancelled.";
            const auto& source = *item;
            if (!written.insert(source.id).second)
                continue;
            const auto& path = paths.at(source.id);
            if (path.external == juce::File{})
            {
                if (!path.reuse)
                {
                    const auto destination = audio.getChildFile(path.name);
                    if (path.original != juce::File{})
                    {
                        juce::TemporaryFile copy(destination);
                        if (!unchangedBackingFile(source)) return "Could not preserve original audio for " + source.name + ".";
                        std::error_code linkError;
                        const auto linkRecording = source.temporaryRecording && !standalone;
                        if (linkRecording)
                            std::filesystem::create_hard_link(
                                std::filesystem::u8path(path.original.getFullPathName().toStdString()),
                                std::filesystem::u8path(copy.getFile().getFullPathName().toStdString()), linkError);
                        if (((!linkRecording || linkError) && !copyProjectFile(path.original, copy.getFile(), save.continueWriting)) ||
                            !unchangedBackingFile(source) || !copy.overwriteTargetFileWithTemporary())
                            return cancelled() ? juce::String("Export cancelled.") : "Could not preserve original audio for " + source.name + ".";
                    }
                    else if (const auto error = writeAsset(source, destination, save.continueWriting); error.isNotEmpty()) return error;
                    newFiles.push_back(destination);
                }
                if (source.disk) Session::cacheDiskPeaks(audio.getChildFile(path.name), source);
            }
            else if (!path.external.existsAsFile())
                return "The original audio file for " + source.name + " became unavailable during the save. Save again to keep the audio in this project.";
        }
        return {};
    };
    if (const auto error = store(project); error.isNotEmpty())
        return error;
    for (size_t i = undo.size() - savedUndo; i < undo.size(); ++i)
        if (const auto error = store(undo[i]); error.isNotEmpty()) return error;
    for (size_t i = redo.size() - savedRedo; i < redo.size(); ++i)
        if (const auto error = store(redo[i]); error.isNotEmpty()) return error;

    juce::TemporaryFile temporary(destination);
    if (!writeManifest(temporary.getFile(), json))
        return "Could not save the project file.";
    const auto writtenStamp = writtenOrigin ? manifestStamp(json, juce::JSON::parse(json)) : juce::String{};
    if (!stillCurrent()) return conflict;
    // A recovered fallback stays intact until a new primary has committed successfully.
    const auto rotateBackup = mode == ProjectSaveMode::regular ||
                              (mode == ProjectSaveMode::recovery && !save.keepRecoveryFallback);
    if (rotateBackup && milestone == nullptr)
        if (const auto* original = originalManifest.getDynamicObject();
            original != nullptr && original->getProperty("version").isInt() && original->getProperty("clips").isArray() &&
            static_cast<int>(original->getProperty("version")) >= 1 &&
            static_cast<int>(original->getProperty("version")) <= pluginAssetVersion)
        {
            juce::TemporaryFile backup(previous);
            std::set<juce::File> restored;
            const auto backupVersion = static_cast<int>(original->getProperty("version"));
            if (backupVersion >= 9)
                visitStoredAssets(originalManifest, [&](auto& row, const auto& id, const auto& name) {
                    const auto path = paths.find(id);
                    if (path == paths.end() || !written.contains(id) || path->second.replacedName != name ||
                        (backupVersion < originalAssetsVersion && !path->second.name.endsWithIgnoreCase(".wav"))) return;
                    row.setProperty("asset", path->second.name);
                    restored.insert(audio.getChildFile(path->second.name));
                });
            if (restored.empty())
            {
                if (!file.copyFileTo(backup.getFile())) return "Could not keep the previous project save.";
            }
            else
            {
                const auto repaired = juce::JSON::toString(originalManifest, compactJson);
                if (repaired.getNumBytesAsUTF8() > projectSizeLimit || !writeManifest(backup.getFile(), repaired))
                    return "Could not keep the previous project save.";
            }
            if (!backup.overwriteTargetFileWithTemporary()) return "Could not keep the previous project save.";
            std::erase_if(newFiles, [&](const auto& asset) { return restored.contains(asset); });
        }
    if (cancelled()) return "Export cancelled.";
    if (!stillCurrent() || destinationTaken()) return conflict;
    if (!temporary.overwriteTargetFileWithTemporary())
        return "Could not save the project file.";
    committed = true;
    if (writtenOrigin != nullptr) *writtenOrigin = {destination, writtenStamp};
    if (historyTrimmed != nullptr)
        *historyTrimmed = savedUndo < undo.size() || savedRedo < redo.size();
    return {};
}
