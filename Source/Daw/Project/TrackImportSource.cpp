#include "ProjectInternal.h"
#include "../TrackImport.h"

namespace
{
using namespace studio;

juce::String fileLabel(const juce::DynamicObject& row)
{
    const auto linked = row.getProperty("externalAudio").toString();
    if (juce::File::isAbsolutePath(linked)) return juce::File(linked).getFileName();
    return row.getProperty("asset").toString();
}

juce::String filterManifest(juce::var& manifest, std::span<const juce::Uuid> selected, bool includeLauncher,
                            TrackImportCatalog* preview)
{
    auto* root = manifest.getDynamicObject();
    const auto* tracks = root ? root->getProperty("tracks").getArray() : nullptr;
    if (!tracks || tracks->isEmpty() || tracks->size() > 64 || static_cast<int>(root->getProperty("version")) < 8)
        return "Choose a native project with saved track identities. Open and resave an older project first.";
    std::map<juce::Uuid, size_t> rows;
    std::bitset<64> kept;
    for (int i = 0; i < tracks->size(); ++i)
    {
        auto* channel = tracks->getReference(i).getDynamicObject();
        if (!channel) return "Invalid track in the source project.";
        const auto idText = channel->getProperty("id").toString();
        const juce::Uuid id(idText);
        if (id.isNull() || id.toString() != idText || !rows.emplace(id, static_cast<size_t>(i)).second)
            return "Invalid track identity in the source project.";
        if (std::find(selected.begin(), selected.end(), id) != selected.end()) kept.set(static_cast<size_t>(i));
        if (!kept.test(static_cast<size_t>(i)))
        {
            if (preview && channel->hasProperty("sampler")) preview->media[static_cast<size_t>(i)].add("Sampler media");
            channel->removeProperty("sampler");
            if (channel->hasProperty("frozen")) channel->setProperty("frozen", false);
        }
    }
    if (kept.count() != selected.size()) return "A selected source track is no longer present.";
    const auto included = [&](const juce::var& identity) {
        const auto found = rows.find(juce::Uuid(identity.toString()));
        return found != rows.end() && kept.test(found->second);
    };
    const auto* clips = root->getProperty("clips").getArray();
    if (!clips) return "Invalid audio list in the source project.";
    juce::Array<juce::var> keptClips;
    for (const auto& value : *clips)
    {
        const auto* clip = value.getDynamicObject();
        if (!clip || !clip->getProperty("track").isInt()) return "Invalid audio track reference in the source project.";
        const auto row = static_cast<int>(clip->getProperty("track"));
        if (!juce::isPositiveAndBelow(row, tracks->size())) return "Invalid audio track reference in the source project.";
        if (kept.test(static_cast<size_t>(row))) keptClips.add(value);
        if (preview)
        {
            const auto label = fileLabel(*clip);
            preview->media[static_cast<size_t>(row)].addIfNotAlreadyThere(label.isNotEmpty() ? label : juce::String("Audio clip"));
        }
    }
    root->setProperty("clips", juce::var(std::move(keptClips)));
    if (const auto* variants = root->getProperty("trackAlternatives").getArray())
    {
        juce::Array<juce::var> keep;
        for (const auto& value : *variants)
            if (const auto* entry = value.getDynamicObject())
            {
                const auto& id = entry->getProperty("track");
                if (included(id)) keep.add(value);
                else if (preview)
                    if (const auto found = rows.find(juce::Uuid(id.toString())); found != rows.end())
                        preview->media[found->second].add("Track alternatives");
            }
        root->setProperty("trackAlternatives", juce::var(std::move(keep)));
    }
    if (auto* launcher = root->getProperty("clipLauncher").getDynamicObject())
    {
        const auto* scenes = launcher->getProperty("scenes").getArray();
        const auto* sources = launcher->getProperty("sources").getArray();
        if (!scenes || !sources) return "Invalid Clip Launcher data in the source project.";
        juce::Array<juce::var> keepScenes, keepSources;
        std::set<juce::String> media;
        for (const auto& value : *scenes)
        {
            auto* scene = value.getDynamicObject();
            const auto* cells = scene ? scene->getProperty("cells").getArray() : nullptr;
            if (!cells) return "Invalid Clip Launcher scene in the source project.";
            juce::Array<juce::var> keepCells;
            for (const auto& cellValue : *cells)
            {
                const auto* cell = cellValue.getDynamicObject();
                if (!cell) return "Invalid Clip Launcher cell in the source project.";
                const auto& id = cell->getProperty("track");
                const auto mediaId = cell->getProperty("source").toString();
                if (includeLauncher && included(id)) { keepCells.add(cellValue); media.insert(mediaId); }
                if (preview && !juce::Uuid(mediaId).isNull())
                    if (const auto found = rows.find(juce::Uuid(id.toString())); found != rows.end()) ++preview->launcherCells[found->second];
            }
            if (!keepCells.isEmpty())
            {
                scene->setProperty("cells", juce::var(std::move(keepCells)));
                keepScenes.add(value);
            }
        }
        for (const auto& value : *sources)
            if (const auto* source = value.getDynamicObject(); source && media.contains(source->getProperty("id").toString()))
                keepSources.add(value);
        if (keepScenes.isEmpty()) root->removeProperty("clipLauncher");
        else
        {
            launcher->setProperty("scenes", juce::var(std::move(keepScenes)));
            launcher->setProperty("sources", juce::var(std::move(keepSources)));
        }
    }
    return {};
}
}

juce::String Session::inspectTrackImport(const juce::File& file, studio::TrackImportCatalog& catalog)
{
    catalog = {};
    catalog.modified = file.getLastModificationTime();
    catalog.bytes = file.getSize();
    PreparedProject prepared;
    const auto filter = [&](juce::var& manifest) { return filterManifest(manifest, {}, false, &catalog); };
    if (const auto error = prepareProjectManifest(file, file.getSiblingFile("Audio"), prepared, {}, {}, filter); error.isNotEmpty())
        return error;
    if (file.getLastModificationTime() != catalog.modified || file.getSize() != catalog.bytes)
        return "The source project changed while its tracks were read.";
    catalog.project = std::move(prepared.arrangement);
    catalog.file = file;
    catalog.stamp = prepared.info.manifestOrigin.stamp;
    catalog.title = prepared.info.title.isNotEmpty() ? prepared.info.title : file.getFileNameWithoutExtension();
    return {};
}

juce::String Session::loadTrackImport(const studio::TrackImportCatalog& catalog, const studio::TrackImportPlan& plan,
                                    PreparedProject& prepared, std::map<juce::Uuid, juce::Uuid>& audioIds)
{
    const auto changed = [&] { return catalog.file.getLastModificationTime() != catalog.modified || catalog.file.getSize() != catalog.bytes; };
    if (changed()) return "The source project changed. Open the track import again.";
    const auto filter = [&](juce::var& manifest) { return filterManifest(manifest, plan.tracks, plan.launcher, nullptr); };
    if (const auto error = prepareProjectManifest(catalog.file, catalog.file.getSiblingFile("Audio"), prepared, {}, {}, filter, &audioIds);
        error.isNotEmpty()) return error;
    if (changed() || prepared.info.manifestOrigin.stamp != catalog.stamp) return "The source project changed. Open the track import again.";
    return {};
}
