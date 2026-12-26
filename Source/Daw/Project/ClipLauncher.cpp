#include "ProjectInternal.h"
#include "../ClipLauncher.h"

namespace udaw::project
{
namespace
{
std::optional<juce::Uuid> readId(const juce::var& value, bool emptyAllowed = false)
{
    if (!value.isString()) return {};
    const auto str = value.toString();
    const juce::Uuid id(str);
    return id.toString() == str && (emptyAllowed || !id.isNull()) ? std::optional{id} : std::nullopt;
}

bool readName(const juce::var& value, juce::String& destination, bool allowEmpty = false)
{
    if (!value.isString()) return false;
    destination = value.toString();
    return destination.length() <= 120 && (allowEmpty || destination.trim().isNotEmpty());
}

juce::var encodeAudio(const studio::LauncherAudio& audio, const AssetPathResolver& resolve)
{
    const auto& clip = audio.clip;
    auto result = object({{"source", audio.assetId.toString()}, {"name", audio.assetName},
                          {"rate", audio.rate}, {"frames", audio.frames}, {"in", clip.in}, {"out", clip.out}, {"gain", clip.gain},
                          {"fadeIn", clip.fadeIn}, {"fadeOut", clip.fadeOut},
                          {"fadeInOffset", clip.fadeInOffset}, {"fadeOutOffset", clip.fadeOutOffset},
                          {"fadeInShape", static_cast<int>(clip.fadeInShape)}, {"fadeOutShape", static_cast<int>(clip.fadeOutShape)},
                          {"invert", clip.invertedPolarity}, {"diskAudio", audio.diskBacked}});
    auto& row = *result.getDynamicObject();
    auto external = audio.external;
    auto name = audio.assetFile;
    if (clip.source)
    {
        const auto& path = resolve(*clip.source);
        external = path.external;
        name = path.name;
    }
    if (external == juce::File{}) row.setProperty("asset", name);
    else row.setProperty("externalAudio", external.getFullPathName());
    if (clip.loop)
        row.setProperty("loop", object({{"begin", clip.loop->begin}, {"end", clip.loop->end}, {"cycleBeats", clip.loop->cycleBeats}}));
    juce::Array<juce::var> envelope;
    for (const auto& point : clip.gainEnvelope)
        envelope.add(juce::Array<juce::var>{point.time, point.value});
    row.setProperty("gainEnvelope", envelope);
    return result;
}

bool decodeAudio(const juce::DynamicObject& row, const AudioAssetLoader& load, studio::LauncherAudio& audio)
{
    const auto id = readId(row.getProperty("source"));
    const auto& name = row.getProperty("name");
    if (!id || !name.isString() || name.toString().length() > 255) return false;
    audio.assetId = *id;
    audio.assetName = name.toString();
    const auto& frames = row.getProperty("frames");
    if (!frames.isInt() || !readNumber(row, "rate", audio.rate) || audio.rate <= 0) return false;
    audio.frames = static_cast<int>(frames);
    const auto sourceLength = audio.frames / audio.rate;
    if (audio.frames <= 0 || !std::isfinite(sourceLength) || sourceLength > Session::maxTime + 1) return false;
    if (row.hasProperty("externalAudio"))
    {
        const auto& external = row.getProperty("externalAudio");
        if (!external.isString() || !juce::File::isAbsolutePath(external.toString()) || row.hasProperty("asset")) return false;
        audio.external = juce::File(external.toString());
    }
    else
    {
        const auto& file = row.getProperty("asset");
        if (!file.isString() || !validAssetName(file.toString())) return false;
        audio.assetFile = file.toString();
    }
    auto& clip = audio.clip;
    double gain = 0;
    if (!readNumber(row, "in", clip.in) || !readNumber(row, "out", clip.out) ||
        clip.in < 0 || clip.out <= clip.in || clip.duration() > Session::maxTime ||
        !readNumber(row, "gain", gain) || gain < 0 || gain > Clip::maxGain ||
        !readNumber(row, "fadeIn", clip.fadeIn) || !readNumber(row, "fadeOut", clip.fadeOut) ||
        !readNumber(row, "fadeInOffset", clip.fadeInOffset) || !readNumber(row, "fadeOutOffset", clip.fadeOutOffset) ||
        clip.fadeIn < 0 || clip.fadeOut < 0 || clip.fadeInOffset < 0 || clip.fadeOutOffset < 0 ||
        (clip.fadeIn == 0 ? clip.fadeInOffset != 0 : clip.fadeInOffset >= clip.fadeIn) ||
        (clip.fadeOut == 0 ? clip.fadeOutOffset != 0 : clip.fadeOutOffset >= clip.fadeOut))
        return false;
    const auto& inShape = row.getProperty("fadeInShape");
    const auto& outShape = row.getProperty("fadeOutShape");
    const auto& invert = row.getProperty("invert");
    const auto& disk = row.getProperty("diskAudio");
    if (!inShape.isInt() || !outShape.isInt() || !invert.isBool() || !disk.isBool()) return false;
    clip.gain = static_cast<float>(gain);
    clip.fadeInShape = static_cast<FadeShape>(static_cast<int>(inShape));
    clip.fadeOutShape = static_cast<FadeShape>(static_cast<int>(outShape));
    clip.invertedPolarity = static_cast<bool>(invert);
    audio.diskBacked = static_cast<bool>(disk);
    if (row.hasProperty("loop"))
    {
        const auto* loop = row.getProperty("loop").getDynamicObject();
        AudioLoop playback;
        if (!loop || !readNumber(*loop, "begin", playback.begin) || !readNumber(*loop, "end", playback.end) ||
            !readNumber(*loop, "cycleBeats", playback.cycleBeats) || playback.begin < 0 || playback.end <= playback.begin ||
            playback.end > sourceLength || playback.length() < 1.0 / audio.rate || (playback.cycleBeats != 0 &&
             (playback.cycleBeats < 1.0 / 64 || playback.cycleBeats > 128)) || clip.out > Clip::maxLoopOffset + 1.e-9)
            return false;
        clip.loop = playback;
    }
    else if (clip.out > sourceLength + 1.e-9)
        return false;
    const auto* envelope = row.getProperty("gainEnvelope").getArray();
    if (!envelope || envelope->size() > static_cast<int>(Clip::maxGainPoints)) return false;
    for (const auto& point : *envelope)
    {
        std::array<double, 2> values {};
        if (!decodeNumbers(point, values) || !std::isfinite(values[1]) || values[1] < 0 || values[1] > 4) return false;
        clip.gainEnvelope.push_back({values[0], static_cast<float>(values[1])});
    }
    if (!clip.validPlaybackSettings()) return false;
    if (const auto error = load(audio.assetId, audio.assetName, audio.external, audio.assetFile, clip.source, audio.diskBacked, true);
        error.isEmpty() && clip.source && clip.validSourceBounds())
        clip.normalizeFades();
    else
        clip.source.reset(); // Keep the reference so an unavailable launcher-only asset does not prevent opening.
    return true;
}

juce::var encodeMidi(MidiClip clip, const juce::Uuid& id)
{
    clip.id = clip.track = id;
    clip.name = "Launcher MIDI";
    return encodeMidiClip(clip);
}

bool decodeMidi(const juce::var& value, const juce::Uuid& id, MidiClip& output)
{
    const auto root = object({{"midiClips", juce::Array<juce::var>{value}}});
    Arrangement isolated;
    auto& track = isolated.tracks.emplace_back();
    track.id = id;
    track.isMidi = true;
    if (!decodeMidiClips(*root.getDynamicObject(), isolated, streamedAudioVersion) || isolated.midiClips.size() != 1)
        return false;
    auto clip = std::move(isolated.midiClips.front());
    if (clip.id != id || clip.beat != 0 || clip.takeLane != 0 || clip.muted || clip.compSource || clip.drummer ||
        clip.steps || clip.band || !clip.patternLink.isNull()) return false;
    clip.id = clip.track = juce::Uuid::null();
    clip.name.clear();
    output = std::move(clip);
    return true;
}
}

juce::var encodeClipLauncher(const studio::ClipLauncherGrid& grid, const AssetPathResolver& resolve)
{
    juce::Array<juce::var> sources, scenes;
    for (const auto& [id, asset] : grid.sources)
    {
        if (const auto* audio = std::get_if<studio::LauncherAudio>(asset.get()))
            sources.add(object({{"id", id.toString()}, {"audio", encodeAudio(*audio, resolve)}}));
        else
            sources.add(object({{"id", id.toString()}, {"midi", encodeMidi(std::get<MidiClip>(*asset), id)}}));
    }
    for (const auto& scene : grid.scenes)
    {
        juce::Array<juce::var> cells;
        for (const auto& cell : scene.cells)
            cells.add(object({{"id", cell.id.toString()}, {"track", cell.track.toString()}, {"source", cell.source.toString()},
                              {"name", cell.name}, {"loop", cell.loop}}));
        scenes.add(object({{"id", scene.id.toString()}, {"name", scene.name}, {"cells", cells}}));
    }
    return object({{"version", studio::ClipLauncherGrid::schemaVersion}, {"sources", sources}, {"scenes", scenes}});
}

juce::String decodeClipLauncher(const juce::var& data, const AudioAssetLoader& load, Arrangement& project)
{
    constexpr auto invalid = "The project contains invalid clip launcher data.";
    const auto* root = data.getDynamicObject();
    if (!root) return invalid;
    const auto& version = root->getProperty("version");
    if (!version.isInt() || static_cast<int>(version) != studio::ClipLauncherGrid::schemaVersion)
        return "The project contains an unsupported clip launcher version.";
    const auto* sources = root->getProperty("sources").getArray();
    const auto* scenes = root->getProperty("scenes").getArray();
    if (!sources || !scenes || sources->size() > static_cast<int>(studio::ClipLauncherGrid::maxSources) ||
        scenes->size() > static_cast<int>(studio::ClipLauncherGrid::maxScenes)) return invalid;

    auto grid = std::make_shared<studio::ClipLauncherGrid>();
    for (const auto& entry : *sources)
    {
        const auto* row = entry.getDynamicObject();
        if (!row) return invalid;
        const auto id = readId(row->getProperty("id"));
        if (!id || grid->sources.contains(*id) || row->hasProperty("audio") == row->hasProperty("midi")) return invalid;
        studio::LauncherSource media;
        if (row->hasProperty("audio"))
        {
            studio::LauncherAudio audio;
            const auto* fields = row->getProperty("audio").getDynamicObject();
            if (!fields || !decodeAudio(*fields, load, audio)) return invalid;
            media = std::move(audio);
        }
        else
        {
            MidiClip midi;
            if (!decodeMidi(row->getProperty("midi"), *id, midi)) return invalid;
            media = std::move(midi);
        }
        grid->sources.emplace(*id, std::make_shared<const studio::LauncherSource>(std::move(media)));
    }

    std::set<juce::Uuid> sceneIds, cellIds, used;
    for (const auto& entry : *scenes)
    {
        const auto* row = entry.getDynamicObject();
        if (!row) return invalid;
        const auto id = readId(row->getProperty("id"));
        const auto* cells = row->getProperty("cells").getArray();
        studio::LauncherScene scene;
        if (!id || !sceneIds.insert(*id).second || !cells || cells->size() > 64 ||
            !readName(row->getProperty("name"), scene.name)) return invalid;
        scene.id = *id;
        std::set<juce::Uuid> destinations;
        for (const auto& element : *cells)
        {
            const auto* fields = element.getDynamicObject();
            if (!fields) return invalid;
            const auto id = readId(fields->getProperty("id"));
            const auto destination = readId(fields->getProperty("track"));
            const auto mediaId = readId(fields->getProperty("source"), true);
            const auto& loop = fields->getProperty("loop");
            studio::LauncherCell cell;
            if (!id || !destination || !mediaId || !loop.isBool() || !cellIds.insert(*id).second ||
                !destinations.insert(*destination).second || !readName(fields->getProperty("name"), cell.name, mediaId->isNull()))
                return invalid;
            const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
                                           [&](const auto& item) { return item.id == *destination; });
            if (track == project.tracks.end()) continue;
            if (track->isGroup) return invalid;
            if (!mediaId->isNull())
            {
                const auto media = grid->sources.find(*mediaId);
                if (media == grid->sources.end() || track->isMidi != std::holds_alternative<MidiClip>(*media->second))
                    return invalid;
                used.insert(*mediaId);
            }
            cell.id = *id;
            cell.track = *destination;
            cell.source = *mediaId;
            cell.loop = static_cast<bool>(loop);
            scene.cells.push_back(std::move(cell));
        }
        grid->scenes.push_back(std::move(scene));
    }
    std::erase_if(grid->sources, [&](const auto& value) { return !used.contains(value.first); });
    project.clipLauncher = std::move(grid);
    return {};
}
}
