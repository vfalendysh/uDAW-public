#include "ClipLauncher.h"

namespace studio
{
namespace
{
template<typename Grid>
auto sceneIn(Grid& grid, const juce::Uuid& scene)
{
    return std::find_if(grid.scenes.begin(), grid.scenes.end(), [&](const auto& item) { return item.id == scene; });
}

template<typename Scene>
auto cellIn(Scene& scene, const juce::Uuid& track)
{
    return std::find_if(scene.cells.begin(), scene.cells.end(), [&](const auto& item) { return item.track == track; });
}

void pruneSources(ClipLauncherGrid& grid)
{
    std::set<juce::Uuid> inUse;
    for (const auto& scene : grid.scenes)
        for (const auto& cell : scene.cells)
            if (!cell.source.isNull()) inUse.insert(cell.source);
    std::erase_if(grid.sources, [&](const auto& item) { return !inUse.contains(item.first); });
}

std::shared_ptr<ClipLauncherGrid> draftGrid(const Arrangement& project)
{
    return project.clipLauncher ? std::make_shared<ClipLauncherGrid>(*project.clipLauncher)
                                : std::make_shared<ClipLauncherGrid>();
}
}

const LauncherScene* findLauncherScene(const ClipLauncherGrid& grid, const juce::Uuid& scene)
{
    const auto found = sceneIn(grid, scene);
    return found == grid.scenes.end() ? nullptr : &*found;
}

const LauncherCell* findLauncherCell(const LauncherScene& scene, const juce::Uuid& track)
{
    const auto found = cellIn(scene, track);
    return found == scene.cells.end() ? nullptr : &*found;
}

const LauncherSource* findLauncherSource(const ClipLauncherGrid& grid, const LauncherCell& cell)
{
    const auto found = grid.sources.find(cell.source);
    return found == grid.sources.end() ? nullptr : found->second.get();
}

bool launcherSourceAvailable(const LauncherSource& source)
{
    if (const auto* audio = std::get_if<LauncherAudio>(&source)) return audio->clip.source != nullptr;
    return std::get<MidiClip>(source).pattern != nullptr;
}

bool launcherTrackAccepts(const Track& track, bool midi)
{
    return !track.frozen && !track.isGroup && track.isMidi == midi;
}

LauncherAudio makeLauncherAudio(Clip clip)
{
    clip.name.clear();
    clip.track = clip.lane = 0;
    clip.start = 0;
    clip.muted = false;
    clip.syncPoint.reset();
    clip.offlineFx.reset();
    clip.compound.reset();
    clip.processHistory.reset();
    clip.compSource.reset();
    clip.clipGroup = juce::Uuid::null();
    clip.editLock = EditLock::none;
    clip.starred = false;
    clip.launcherSource = juce::Uuid::null();
    clip.normalizeFades();
    const auto source = clip.source;
    return {std::move(clip), source->id, source->name, {}, source->externalFile,
            source->rate, source->frameCount(), source->disk != nullptr};
}

void normalizeLauncherMidi(MidiClip& clip)
{
    clip.id = clip.track = juce::Uuid::null();
    clip.name.clear();
    clip.muted = false;
    clip.takeLane = 0;
    clip.clipGroup = clip.patternLink = juce::Uuid::null();
    clip.editLock = EditLock::none;
    clip.compSource.reset();
    clip.starred = false;
    clip.launcherSource = juce::Uuid::null();
    clip.drummer.reset();
    clip.steps.reset();
    clip.band.reset();
}

juce::String assignLauncherSource(ClipLauncherGrid& grid, LauncherScene& scene, const juce::Uuid& track,
                                  LauncherSource media, const juce::String& label, bool& changed)
{
    auto cell = cellIn(scene, track);
    if (cell == scene.cells.end())
    {
        scene.cells.push_back({juce::Uuid(), track, juce::Uuid::null(), label});
        cell = std::prev(scene.cells.end());
    }
    else if (cell->name.isEmpty())
        cell->name = label;
    const auto identical = [&](const auto& item) {
        if (const auto* midi = std::get_if<MidiClip>(&media))
        {
            const auto* existing = std::get_if<MidiClip>(item.second.get());
            return existing && *existing == *midi;
        }
        const auto* audio = std::get_if<LauncherAudio>(item.second.get());
        return audio && audio->clip == std::get<LauncherAudio>(media).clip;
    };
    const auto existing = std::find_if(grid.sources.begin(), grid.sources.end(), identical);
    changed = existing == grid.sources.end() || cell->source != existing->first;
    if (!changed) return {};
    if (existing != grid.sources.end())
    {
        cell->source = existing->first;
        pruneSources(grid);
    }
    else
    {
        cell->source = juce::Uuid::null();
        pruneSources(grid);
        if (grid.sources.size() >= ClipLauncherGrid::maxSources)
            return "The clip launcher supports up to 512 distinct sources.";
        const juce::Uuid id;
        grid.sources.emplace(id, std::make_shared<const LauncherSource>(std::move(media)));
        cell->source = id;
    }
    return {};
}

void removeLauncherTrack(Arrangement& project, const juce::Uuid& track)
{
    if (!project.clipLauncher || std::none_of(project.clipLauncher->scenes.begin(), project.clipLauncher->scenes.end(),
        [&](const auto& scene) { return findLauncherCell(scene, track) != nullptr; }))
        return;
    auto updated = draftGrid(project);
    for (auto& scene : updated->scenes)
        std::erase_if(scene.cells, [&](const auto& cell) { return cell.track == track; });
    pruneSources(*updated);
    project.clipLauncher = std::move(updated);
}
}

juce::String Session::addLauncherScene(const juce::String& name, uint64_t expectedRevision, juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return "The project changed before the scene could be added.";
    if (state.clipLauncher && state.clipLauncher->scenes.size() >= studio::ClipLauncherGrid::maxScenes)
        return "The clip launcher supports up to 32 scenes.";
    const auto title = name.trim().substring(0, 120);
    if (title.isEmpty()) return "Enter a scene name.";
    auto updated = studio::draftGrid(state);
    const auto created = updated->scenes.emplace_back(studio::LauncherScene{juce::Uuid(), title}).id;
    checkpoint();
    state.clipLauncher = std::move(updated);
    id = created;
    return {};
}

juce::String Session::editLauncherScene(const juce::Uuid& id, LauncherSceneEdit action, const juce::String& name,
                                        uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !state.clipLauncher)
        return "The project changed before the scene could be edited.";
    auto updated = studio::draftGrid(state);
    const auto scene = studio::sceneIn(*updated, id);
    if (scene == updated->scenes.end()) return "The selected scene is unavailable.";
    switch (action)
    {
        case LauncherSceneEdit::rename:
        {
            const auto title = name.trim().substring(0, 120);
            if (title.isEmpty()) return "Enter a scene name.";
            if (scene->name == title) return {};
            scene->name = title;
            break;
        }
        case LauncherSceneEdit::earlier:
            if (scene == updated->scenes.begin()) return {};
            std::iter_swap(scene, std::prev(scene));
            break;
        case LauncherSceneEdit::later:
            if (std::next(scene) == updated->scenes.end()) return {};
            std::iter_swap(scene, std::next(scene));
            break;
        case LauncherSceneEdit::remove:
            for (const auto& cell : scene->cells)
                if (!cell.source.isNull() && std::any_of(state.tracks.begin(), state.tracks.end(), [&](const auto& track) {
                        return track.id == cell.track && track.editLock != EditLock::none;
                    }))
                    return "Unlock the affected tracks before removing the scene.";
            updated->scenes.erase(scene);
            studio::pruneSources(*updated);
            break;
    }
    checkpoint();
    state.clipLauncher = std::move(updated);
    return {};
}

juce::String Session::putLauncherClip(const juce::Uuid& sceneId, const juce::Uuid& trackId,
                                      const std::variant<int, juce::Uuid>& event, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !state.clipLauncher)
        return "The project changed before the clip could be added.";
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& item) { return item.id == trackId; });
    const auto isMidi = std::holds_alternative<juce::Uuid>(event);
    if (track == state.tracks.end() || !studio::launcherTrackAccepts(*track, isMidi))
        return isMidi ? "Drop MIDI clips on an instrument track." : "Drop audio clips on an editable audio track.";
    if (track->editLock != EditLock::none) return "Unlock the destination track before adding a launcher clip.";

    studio::LauncherSource media;
    juce::String label;
    if (isMidi)
    {
        const auto clip = std::find_if(state.midiClips.begin(), state.midiClips.end(),
                                       [&](const auto& item) { return item.id == std::get<juce::Uuid>(event); });
        if (clip == state.midiClips.end()) return "The MIDI clip is unavailable.";
        auto copied = sliceMidiClip(*clip, clip->beat, clip->end(), 0, true, true);
        if (!copied) return "The clip contains too many MIDI events for the launcher.";
        studio::normalizeLauncherMidi(*copied);
        label = clip->name;
        media = std::move(*copied);
    }
    else
    {
        const auto index = std::get<int>(event);
        if (!juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size())))
            return "The audio clip is unavailable.";
        auto clip = state.clips[static_cast<size_t>(index)];
        if (!clip.validSourceBounds() || clip.lane == Clip::frozenLane) return "Choose an unfrozen audio clip.";
        label = clip.displayName();
        media = studio::makeLauncherAudio(std::move(clip));
    }

    label = label.trim().substring(0, 120);
    if (label.isEmpty()) label = isMidi ? "MIDI clip" : "Audio clip";
    auto updated = studio::draftGrid(state);
    const auto scene = studio::sceneIn(*updated, sceneId);
    if (scene == updated->scenes.end()) return "The selected scene is unavailable.";
    bool changed = false;
    if (const auto error = studio::assignLauncherSource(*updated, *scene, trackId, std::move(media), label, changed);
        error.isNotEmpty()) return error;
    if (!changed) return {};
    checkpoint();
    state.clipLauncher = std::move(updated);
    return {};
}

juce::String Session::editLauncherCell(const juce::Uuid& sceneId, const juce::Uuid& trackId, const juce::String& name,
                                       bool loop, bool clear, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !state.clipLauncher)
        return "The project changed before the cell could be edited.";
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& item) { return item.id == trackId; });
    if (track == state.tracks.end()) return "The destination track is unavailable.";
    if (track->editLock != EditLock::none) return "Unlock the destination track before editing the launcher cell.";
    auto updated = studio::draftGrid(state);
    const auto scene = studio::sceneIn(*updated, sceneId);
    if (scene == updated->scenes.end()) return "The selected scene is unavailable.";
    const auto cell = studio::cellIn(*scene, trackId);
    if (cell == scene->cells.end() || cell->source.isNull()) return "Choose a cell that contains a clip.";
    if (clear)
    {
        cell->source = juce::Uuid::null();
        cell->name.clear();
        cell->loop = true;
        studio::pruneSources(*updated);
    }
    else
    {
        const auto title = name.trim().substring(0, 120);
        if (title.isEmpty()) return "Enter a clip name.";
        if (cell->name == title && cell->loop == loop) return {};
        cell->name = title;
        cell->loop = loop;
    }
    checkpoint();
    state.clipLauncher = std::move(updated);
    return {};
}
