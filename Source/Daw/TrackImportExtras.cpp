#include "TrackImportRemap.h"
#include "ClipLauncher.h"
#include "HostModulation.h"

namespace studio
{
juce::Uuid TrackImportIds::importedTrack(const juce::Uuid& id) const
{
    const auto found = tracks.find(id);
    return found == tracks.end() ? juce::Uuid::null() : found->second;
}

std::optional<AutomationTargetId> TrackImportIds::target(const Arrangement& source, const AutomationTargetId& input) const
{
    if (input.kind == AutomationTargetKind::device)
    {
        const auto slot = locatePluginAutomation(source, {input.channel, -1, {}, input.slot});
        if (slot.track < 0) return {};
        const auto& owner = source.tracks[static_cast<size_t>(slot.track)].id;
        const auto mapped = slots.find({owner, input.slot});
        if (mapped == slots.end()) return {};
        return AutomationTargetId{input.kind, importedTrack(owner), mapped->second, input.parameter};
    }
    const auto track = importedTrack(input.channel);
    if (track.isNull()) return {};
    return AutomationTargetId{input.kind, track, juce::Uuid::null(), input.parameter};
}

void importTrackLauncher(const Arrangement& source, TrackImportResult& result, TrackImportIds& ids, bool enabled)
{
    if (!enabled || !source.clipLauncher) return;
    auto grid = result.arrangement.clipLauncher ? *result.arrangement.clipLauncher : ClipLauncherGrid{};
    for (const auto& from : source.clipLauncher->scenes)
    {
        if (grid.scenes.size() >= ClipLauncherGrid::maxScenes)
        {
            result.warnings.addIfNotAlreadyThere("Additional source scenes were skipped because the destination Clip Launcher is full.");
            break;
        }
        LauncherScene scene;
        scene.name = from.name;
        for (auto cell : from.cells)
        {
            if (const auto track = ids.importedTrack(cell.track); !track.isNull()) cell.track = track;
            else continue;
            if (!cell.source.isNull())
            {
                if (const auto id = ids.launcher.find(cell.source); id != ids.launcher.end()) cell.source = id->second;
                else
                {
                    const auto stored = source.clipLauncher->sources.find(cell.source);
                    if (grid.sources.size() >= ClipLauncherGrid::maxSources || stored == source.clipLauncher->sources.end() ||
                        !launcherSourceAvailable(*stored->second))
                    {
                        result.warnings.add("Clip Launcher / Skipped " + cell.name + " because its source is unavailable or the destination is full.");
                        continue;
                    }
                    auto asset = *stored->second;
                    if (auto* audio = std::get_if<LauncherAudio>(&asset)) audio->assetId = audio->clip.source->id;
                    const juce::Uuid fresh;
                    grid.sources.emplace(fresh, std::make_shared<const LauncherSource>(std::move(asset)));
                    ids.launcher.emplace(cell.source, fresh);
                    cell.source = fresh;
                }
            }
            cell.id = juce::Uuid{};
            scene.cells.push_back(std::move(cell));
        }
        if (!scene.cells.empty()) grid.scenes.push_back(std::move(scene));
    }
    if (!grid.scenes.empty()) result.arrangement.clipLauncher = std::make_shared<const ClipLauncherGrid>(std::move(grid));
}

void importTrackVcas(const Arrangement& source, TrackImportResult& result, const TrackImportIds& ids, bool enabled)
{
    auto& groups = result.arrangement.vcaGroups;
    for (size_t slot = 0; slot < source.vcaGroups.size(); ++slot)
    {
        const auto& from = source.vcaGroups[slot];
        auto transferred = from;
        transferred.members.clear();
        for (const auto& member : from.members)
            if (const auto id = ids.importedTrack(member); !id.isNull()) transferred.members.insert(id);
        if (transferred.members.empty()) continue;
        const auto free = std::find(groups.begin(), groups.end(), VcaGroup{});
        const auto label = "VCA " + juce::String(static_cast<int>(slot) + 1);
        if (!enabled || free == groups.end()) result.warnings.add(label + " / Source membership skipped.");
        else
        {
            *free = std::move(transferred);
            result.warnings.add(label + " / Imported into destination VCA " + juce::String(static_cast<int>(free - groups.begin()) + 1) + ".");
        }
    }
}

void importTrackModulation(const Arrangement& source, TrackImportResult& result, const TrackImportIds& ids)
{
    if (!source.hostModulation) return;
    auto graph = result.arrangement.hostModulation ? *result.arrangement.hostModulation : HostModulationGraph{};
    const auto opening = graph.sources.size();
    for (auto row : source.hostModulation->sources)
    {
        const auto assignments = row.assignments.size();
        std::erase_if(row.assignments, [&](auto& mapping) {
            if (const auto target = ids.target(source, mapping.target)) { mapping.target = *target; return false; }
            return true;
        });
        if (row.assignments.empty()) continue;
        if (row.assignments.size() != assignments)
            result.warnings.add(row.name + " / Modulation targets outside the imported tracks were skipped.");
        if (row.kind == HostModulationKind::follower)
        {
            row.followerChannel = ids.importedTrack(row.followerChannel);
            if (row.followerChannel.isNull())
            {
                result.warnings.add(row.name + " / Modulation follower skipped because its channel was not imported.");
                continue;
            }
        }
        if (graph.sources.size() >= HostModulationGraph::maxSources)
        {
            result.warnings.add(row.name + " / Modulation source skipped because the destination bank is full.");
            continue;
        }
        row.id = juce::Uuid{};
        graph.sources.push_back(std::move(row));
    }
    if (graph.sources.size() != opening) result.arrangement.hostModulation = std::make_shared<const HostModulationGraph>(std::move(graph));
}
}
