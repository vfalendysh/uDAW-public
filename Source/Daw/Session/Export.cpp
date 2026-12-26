#include "../Session.h"
#include "../Mixer.h"
#include "../AudioFileFormats.h"
#include "../ClipAudioAssets.h"
#include "../ClipLauncher.h"
#include "../SamplerZones.h"
#include "../PluginHost.h"
#include "../Project/ProjectInternal.h"
#include "../ProjectFiles.h"
#include "../RateBridge.h"
#include "../SidechainRender.h"
#include "../SidechainRouting.h"
#include "../HostModulation.h"
#include "SessionDetail.h"

#include <filesystem>
#include <set>

using SessionDetail::toFrame;

namespace
{
void collectAudioPaths(const Arrangement& project, std::set<juce::File>& paths)
{
    const auto add = [&](const auto& source) {
        if (!source) return;
        if (source->backingFile != juce::File{}) paths.insert(source->backingFile);
        if (source->externalFile != juce::File{}) paths.insert(source->externalFile);
    };
    for (const auto& clip : project.clips) studio::visitClipAudioAssets(clip, add);
    studio::visitLauncherAudioAssets(project, add);
    for (const auto& [id, group] : project.trackAlternatives)
        for (const auto& alternative : group.stored)
            for (const auto& clip : alternative.content->audio) studio::visitClipAudioAssets(clip, add);
    for (const auto& track : project.tracks)
        if (track.sampleInstrument) studio::visitSamplerAudioAssets(*track.sampleInstrument, add);
}

juce::String checkMixDestination(const juce::File& destination, std::span<const juce::File> paths)
{
    if (paths.empty()) return {};
    const auto exists = destination.existsAsFile();
    const auto target = std::filesystem::u8path(destination.getFullPathName().toStdString());
    const auto sameFile = [&](const juce::File& path) {
        std::error_code error;
        return destination == path || (exists && std::filesystem::equivalent(
            target, std::filesystem::u8path(path.getFullPathName().toStdString()), error));
    };
    constexpr auto conflict = "This file is used by the project. Choose a different mix destination.";
    for (const auto& path : paths)
    {
        if (sameFile(path)) return conflict;
        if (!studio::projectFiles::hasProjectExtension(path)) continue;

        // A concurrent save can publish a new asset during rendering. Recheck
        // the directory at publication, including aliases and historical files.
        const auto audio = path.getSiblingFile("Audio");
        if (destination.getParentDirectory() == audio && destination.hasFileExtension("udawstate"))
            return conflict;
        if (!exists) continue;
        const auto milestones = udaw::project::milestonesFolder(path).findChildFiles(
            juce::File::findFiles, false, studio::projectFiles::filter);
        for (const auto& snapshot : milestones)
            if (sameFile(snapshot)) return conflict;
        // Only parse history when an existing output actually names project media.
        for (const auto& entry : juce::RangedDirectoryIterator(audio, false, "*", juce::File::findFiles))
        {
            const auto file = entry.getFile();
            if (!sameFile(file)) continue;
            if (file.hasFileExtension("udawstate")) return conflict;
            const auto referenced = [&](const juce::File& manifest) {
                bool found = false;
                udaw::project::visitStoredAssets(udaw::project::readProjectManifest(manifest),
                    [&](auto&, const auto&, const auto& name) { found |= file == audio.getChildFile(name); });
                return found;
            };
            if (referenced(path) || referenced(Session::previousProjectFile(path)) ||
                std::any_of(milestones.begin(), milestones.end(), referenced)) return conflict;
        }
    }
    return {};
}

Arrangement renderSelection(const Arrangement& project, const std::bitset<64>& selected,
                            const juce::Uuid& stem = juce::Uuid::null())
{
    auto render = project;
    render.sidechainOnly.reset();
    render.tracks.clear();
    render.clips.clear();
    render.midiClips.clear();
    std::array<int, 64> rows;
    rows.fill(-1);
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (selected.test(i))
        {
            rows[i] = static_cast<int>(render.tracks.size());
            auto channel = project.tracks[i];
            if (!stem.isNull())
            {
                channel.mix.solo = channel.id == stem && channel.isGroup;
                for (auto& send : channel.sends)
                    if (send.bus != stem) send = {};
            }
            render.tracks.push_back(std::move(channel));
        }
    for (auto clip : project.clips)
        if (const auto row = rows[static_cast<size_t>(clip.track)]; row >= 0)
        {
            clip.track = row;
            render.clips.push_back(std::move(clip));
        }
    for (const auto& clip : project.midiClips)
        if (std::any_of(render.tracks.begin(), render.tracks.end(), [&](const Track& channel) { return clip.track == channel.id; }))
            render.midiClips.push_back(clip);
    studio::includeSidechainRenderSources(render, project);
    return render;
}

std::bitset<64> stemTracks(const Arrangement& project, size_t index)
{
    std::bitset<64> selected;
    const auto& id = project.tracks[index].id;
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (i == index || project.tracks[i].outputGroup == id || project.tracks[i].sendGainTo(id) > 0)
            selected.set(i);
    return selected;
}

void limitMixToTracks(Arrangement& project, std::span<const juce::Uuid> tracks)
{
    if (tracks.empty()) return;
    std::bitset<64> selected;
    const auto addBus = [&](const juce::Uuid& id) {
        if (const auto bus = studio::sidechainTrack(project.tracks, id); bus >= 0)
            selected.set(static_cast<size_t>(bus));
    };
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        if (std::find(tracks.begin(), tracks.end(), track.id) == tracks.end()) continue;
        selected.set(i);
        addBus(track.outputGroup);
        for (const auto& send : track.sends)
            if (send.gain > 0 && track.mix.effectsEnabled) addBus(send.bus);
    }
    project = renderSelection(project, selected);
}

juce::String prepareMix(Arrangement& project, int working)
{
    const auto loadInserts = [working](Track& track, bool keyOnly = false) -> juce::String {
        if (track.instrument && !track.instrument->bypassed)
        {
            auto& instrument = *track.instrument;
            if (!instrument.live)
            {
                if (!track.mix.muted && !keyOnly)
                    return "Load " + instrument.name + " on " + track.name + " before exporting.";
                instrument.live.reset();
            }
            else
            {
                juce::String error;
                instrument.live = PluginRuntime::cloneForOffline(instrument, working, error, true);
                if (!instrument.live)
                    return "Could not export with " + instrument.name + ": " + error;
            }
        }
        if (track.frozen || !track.mix.effectsEnabled)
            return {};
        for (auto& slot : track.plugins)
        {
            if (slot.bypassed)
                continue;
            if (!slot.live)
            {
                if (keyOnly) continue;
                return "Load or bypass " + slot.name + " on " + track.name + " before exporting.";
            }
            juce::String error;
            slot.live = PluginRuntime::cloneForOffline(slot, working, error);
            if (!slot.live)
                return "Could not export with " + slot.name + ": " + error;
        }
        if (PluginRuntime::chainLatency(track) > PluginRuntime::maxChainLatency)
            return "Reduce the plug-in delay on " + track.name + " before exporting.";
        return {};
    };
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (const auto error = loadInserts(project.tracks[i], project.sidechainOnly.test(i)); error.isNotEmpty())
            return error;
    return loadInserts(project.master);
}

juce::String writeMixFile(const juce::File& file, const Arrangement& project, int working, int exportRate, int bits,
                         TimeRange range, const ExportProgress& progress, ExportFormat format = ExportFormat::wav,
                         const SongMetadata& metadata = {}, int vorbisQuality = 8,
                         std::span<const juce::File> protectedAudio = {})
{
    const auto workingLength = range.valid() ? toFrame(range.end, working) : Mixer::endFrame(project, working);
    if (workingLength <= 0)
        return "Import audio before exporting.";

    // Reset the processors in this render. Other tracks in a stem request may
    // still reference the live session, and a previous render may have left tails.
    const auto reset = [](const Track& track) {
        if (track.instrument && !track.instrument->bypassed && track.instrument->live)
            track.instrument->live->requestReset();
        if (!track.frozen && track.mix.effectsEnabled)
            for (const auto& slot : track.plugins)
                if (!slot.bypassed && slot.live) slot.live->requestReset();
    };
    for (const auto& track : project.tracks) reset(track);
    reset(project.master);
    juce::TemporaryFile temporary(file);
    auto output = std::make_unique<juce::FileOutputStream>(temporary.getFile(), format == ExportFormat::wav ? 0 : 16384);
    if (!output->openedOk()) return "Could not create the audio file.";
    auto* fileStream = output.get();
    std::unique_ptr<juce::OutputStream> stream(std::move(output));
    std::unique_ptr<juce::AudioFormat> codec;
    if (format == ExportFormat::wav) codec = std::make_unique<juce::WavAudioFormat>();
    if (format == ExportFormat::flac) codec = std::make_unique<juce::FlacAudioFormat>();
    if (format == ExportFormat::aiff) codec = std::make_unique<juce::AiffAudioFormat>();
   #if JUCE_USE_OGGVORBIS
    if (format == ExportFormat::vorbis) codec = std::make_unique<juce::OggVorbisAudioFormat>();
   #endif
    if (!codec) return "This audio format is unavailable.";
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(exportRate)
        .withNumChannels(2).withBitsPerSample(bits)
        .withSampleFormat(bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                    : juce::AudioFormatWriterOptions::SampleFormat::integral)
        .withQualityOptionIndex(format == ExportFormat::vorbis ? vorbisQuality : 5)
        .withMetadataValues(AudioFileFormats::writerMetadata(format, metadata));
    auto writer = codec->createWriterFor(stream, options);
    if (!writer)
        return "Could not create the audio file.";

    juce::AudioBuffer<float> block(2, RateBridge::blockSize);
    const bool floatingPointWav = format == ExportFormat::wav && bits == 32;
    Mixer renderer(working, project.tracks.size(), !floatingPointWav);
    const bool resample = working != exportRate;
    RateBridge bridge;
    const auto length = range.valid() ? toFrame(range.end, exportRate)
                                      : toFrame(workingLength / static_cast<double>(working), exportRate);
    const auto first = range.valid() ? toFrame(range.start, exportRate) : 0;
    if (length <= first)
        return "Choose a time range at least one output sample long.";
    // A resampler can read past the last requested output frame. At an interior
    // cut it needs the same following samples it would see in a full-song render.
    const auto sourceEnd = resample && range.valid()
        ? std::max(workingLength, Mixer::endFrame(project, working)) : workingLength;
    int64_t readAt = 0;
    juce::String mediaError;
    const auto render = [&](juce::AudioBuffer<float>& buffer, int count) {
        const auto remaining = static_cast<int>(std::clamp<int64_t>(sourceEnd - readAt, 0, count));
        if (remaining > 0 && mediaError.isEmpty())
        {
            renderer.render(project, buffer.getArrayOfWritePointers(), 2, remaining, readAt);
            mediaError = renderer.mediaReadError();
        }
        else if (remaining > 0)
            buffer.clear(0, remaining);
        if (remaining < count)
            buffer.clear(remaining, count - remaining);
        readAt += remaining;
    };
    if (resample)
    {
        bridge.prepare(working, exportRate);
        bridge.process(block.getArrayOfWritePointers(), bridge.latency(), render);
    }
    for (int64_t start = 0; start < length;)
    {
        if (progress && !progress(0.99 * static_cast<double>(start) / length, ExportPhase::rendering))
            return "Export cancelled.";
        const bool preroll = start < first;
        const auto end = preroll ? first : length;
        const auto count = static_cast<int>(juce::jmin<int64_t>(end - start, block.getNumSamples()));
        if (resample) bridge.process(block.getArrayOfWritePointers(), count, render);
        else render(block, count);
        if (mediaError.isNotEmpty()) return mediaError;
        if (!preroll && !writer->writeFromAudioSampleBuffer(block, 0, count))
            return "Could not write the complete audio file.";
        start += count;
    }

    if (progress && !progress(0.99, ExportPhase::finishing))
        return "Export cancelled.";
    if (format == ExportFormat::wav)
    {
        if (!AudioFileFormats::finishWav(writer, *fileStream, length - first))
            return "Could not finish writing the audio file.";
    }
    else
    {
        writer.reset();
        const std::unique_ptr<juce::AudioFormatReader> check(codec->createReaderFor(temporary.getFile().createInputStream().release(), true));
        if (!check || check->lengthInSamples != length - first)
            return "Could not finish writing the audio file.";
    }
    if (const auto error = AudioFileFormats::writeExportMetadata(temporary.getFile(), format, metadata, progress); error.isNotEmpty())
        return error;
    if (const auto error = checkMixDestination(file, protectedAudio); error.isNotEmpty()) return error;
    return temporary.overwriteTargetFileWithTemporary() ? juce::String{} : "Could not replace the destination file.";
}
}

juce::String Session::exportWav(const juce::File& file, int requestedRate, int bits) const
{
    ExportRequest request;
    if (const auto error = prepareExport(request, file, requestedRate, bits); error.isNotEmpty())
        return error;
    return request.run();
}

juce::String Session::exportStems(const juce::File& folder, std::optional<juce::Uuid> selected, TimeRange range,
                                 int requestedRate, int bits, juce::File& exportedFolder) const
{
    exportedFolder = juce::File{};
    ExportRequest request;
    if (const auto error = prepareExport(request, folder, requestedRate, bits, ExportFormat::wav, true, selected, range);
        error.isNotEmpty())
        return error;
    const auto error = request.run();
    exportedFolder = request.exported;
    return error;
}

juce::String Session::FreezeRequest::prepareProcessors()
{
    // Clone processors on the message thread before handing work to the renderer.
    return prepareMix(isolated, static_cast<int>(renderRate));
}

juce::String Session::prepareExport(ExportRequest& result, const juce::File& destination, int requestedRate, int bits,
                                   ExportFormat format, bool stems, std::optional<juce::Uuid> selected, TimeRange range,
                                   std::optional<SongMetadata> metadata, int vorbisQuality, std::span<const juce::Uuid> filter) const
{
    if (stems && !destination.isDirectory())
        return "Choose a destination folder.";
    if (stems && format != ExportFormat::wav)
        return "Choose WAV for track stems.";
    if ((range.start != 0 || range.end != 0) &&
        (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) || range.start < 0 || range.end > maxTime))
        return "Choose a valid export range.";
    ExportRequest request;
    request.stemFolderName = result.stemFolderName;
    auto& project = request.project;
    ProjectAudioRates rates;
    juce::File manifest;
    HistoryStack history;
    const auto checkAudio = !stems && destination != juce::File{} && !destination.isDirectory();
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty())
            return "Stop recording before exporting.";
        if (studio::requiresHardwarePrint(state)) return studio::hardwareOfflineMessage;
        project = state;
        rates = projectRates;
        request.metadata = metadata.value_or(projectMetadata);
        if (checkAudio)
        {
            manifest = projectSaveOrigin.file;
            history = past;
            history.insert(history.end(), future.begin(), future.end());
        }
    }
    request.rate = requestedRate == 0 ? rates.resolvedExport() : requestedRate;
    if (!ProjectAudioRates::supports(request.rate) || !ProjectAudioRates::supportsBitDepth(bits))
        return "Choose a supported sample rate and bit depth.";
    if (format == ExportFormat::flac && bits == 32)
        return "Choose 16-bit or 24-bit FLAC.";
    if (format == ExportFormat::aiff && bits == 32)
        return "Choose 16-bit or 24-bit AIFF.";
    if (format == ExportFormat::vorbis && !juce::isPositiveAndBelow(vorbisQuality, 11))
        return "Choose a supported Ogg Vorbis quality.";
    if (format == ExportFormat::mp3 && request.rate != 44100 && request.rate != 48000)
        return "Choose 44.1 kHz or 48 kHz for MP3.";
    request.working = rates.working;
    request.bits = format == ExportFormat::vorbis ? 32 : bits;
    request.vorbisQuality = vorbisQuality;
    request.destination = destination;
    request.format = format;
    request.stems = stems;
    request.range = range;
    if (!stems)
    {
        if (checkAudio)
        {
            // Gather before filtering. Save can collect a copy without changing the live source.
            std::set<juce::File> paths;
            collectAudioPaths(project, paths);
            for (const auto& edit : history) collectAudioPaths(*edit, paths);
            if (manifest != juce::File{})
            {
                paths.insert(manifest);
                paths.insert(previousProjectFile(manifest));
            }
            request.protectedAudio.assign(paths.begin(), paths.end());
            if (const auto error = checkMixDestination(destination, request.protectedAudio); error.isNotEmpty()) return error;
        }
        limitMixToTracks(project, filter);
        if (const auto error = prepareMix(project, request.working); error.isNotEmpty()) return error;
        result = std::move(request);
        return {};
    }
    // Strip Master controls before extracting the individual stems. A null
    // channel and the explicit Master UUID are both valid Master addresses.
    const auto masterControl = [&](const auto& assignment) {
        const auto& id = assignment.target;
        return id.kind == studio::AutomationTargetKind::mixer &&
            (id.channel.isNull() || id.channel == project.master.id);
    };
    for (auto& owner : project.tracks)
        if (owner.hostMacros)
            for (auto& macro : owner.hostMacros->controls)
                std::erase_if(macro.assignments, masterControl);
    if (project.hostModulation)
    {
        auto graph = std::make_shared<studio::HostModulationGraph>(*project.hostModulation);
        for (auto& source : graph->sources)
            std::erase_if(source.assignments, masterControl);
        project.hostModulation = std::move(graph);
    }
    project.master.mix = {};
    project.master.mix.sharedReverbReturn = 0;
    project.master.mix.sharedDelayReturn = 0;
    project.master.plugins.clear();
    project.master.automation = {};
    for (auto& track : project.tracks)
        track.mix.muted = track.mix.solo = false;
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        if (selected && *selected != track.id)
            continue;
        if (!filter.empty() && std::find(filter.begin(), filter.end(), track.id) == filter.end())
            continue;
        if (!selected && track.isGroup)
            continue;
        const auto member = [&](const Track& item) {
            return item.id == track.id || item.outputGroup == track.id || item.sendGainTo(track.id) > 0;
        };
        if (std::any_of(project.clips.begin(), project.clips.end(), [&](const Clip& clip) {
                return member(project.tracks[static_cast<size_t>(clip.track)]);
            }) || std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
                return std::any_of(project.tracks.begin(), project.tracks.end(), [&](const Track& item) {
                    return clip.track == item.id && member(item);
                });
            }))
            request.tracks.push_back(i);
    }
    if (request.tracks.empty())
        return "The requested tracks have no clips to export.";
    std::bitset<64> audible, processed;
    for (const auto i : request.tracks)
    {
        const auto selected = stemTracks(project, i);
        audible |= selected;
        const auto stem = renderSelection(project, selected, project.tracks[i].id);
        for (const auto& channel : stem.tracks)
            for (size_t row = 0; row < project.tracks.size(); ++row)
                if (project.tracks[row].id == channel.id) processed.set(row);
    }
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        if (!processed.test(i)) continue;
        Arrangement stem;
        stem.sidechainOnly.set(0, !audible.test(i));
        stem.tracks.push_back(project.tracks[i]);
        if (const auto error = prepareMix(stem, request.working); error.isNotEmpty())
            return project.tracks[i].name + " — " + error;
        project.tracks[i] = std::move(stem.tracks.front());
    }
    if (!range.valid())
        range = {0, Mixer::endFrame(project, rates.working) / static_cast<double>(rates.working)};
    request.range = range;
    result = std::move(request);
    return {};
}

juce::String Session::ExportRequest::run(const ExportProgress& progress)
{
    exported = juce::File{};
    if (!stems)
    {
        if (const auto error = checkMixDestination(destination, protectedAudio); error.isNotEmpty()) return error;
        if (format == ExportFormat::mp3)
        {
            const juce::TemporaryFile rendered(destination.withFileExtension("wav"));
            const auto update = [&](double value, ExportPhase) {
                return !progress || progress(value * 0.75, ExportPhase::rendering);
            };
            if (const auto error = writeMixFile(rendered.getFile(), project, working, rate, 16, range, update); error.isNotEmpty())
                return error;
            juce::TemporaryFile compressed(destination);
            if (const auto error = AudioFileFormats::encodeMp3(rendered.getFile(), compressed.getFile(), progress); error.isNotEmpty())
                return error;
            if (const auto error = AudioFileFormats::writeExportMetadata(compressed.getFile(), format, metadata, progress); error.isNotEmpty())
                return error;
            if (const auto error = checkMixDestination(destination, protectedAudio); error.isNotEmpty()) return error;
            if (!compressed.overwriteTargetFileWithTemporary())
                return "Could not replace the destination file.";
        }
        else if (const auto error = writeMixFile(destination, project, working, rate, bits, range, progress, format,
                                                 metadata, vorbisQuality, protectedAudio); error.isNotEmpty())
            return error;
        exported = destination;
        return {};
    }
    const auto output = destination.getNonexistentChildFile(stemFolderName, {}, false);
    const auto path = output.getFullPathName().toStdString();
    std::error_code failure;
    if (!std::filesystem::create_directory(std::filesystem::path(std::u8string(path.begin(), path.end())), failure))
        return "Could not create the stems folder.";
    std::vector<juce::File> written;
    const juce::ScopeGuard cleanup{[&] {
        if (exported == juce::File{})
        {
            for (const auto& file : written) file.deleteFile();
            output.deleteFile();
        }
    }};
    for (size_t index = 0; index < tracks.size(); ++index)
    {
        const auto i = tracks[index];
        const auto& track = project.tracks[i];
        auto stem = renderSelection(project, stemTracks(project, i), track.id);
        const auto name = juce::String(static_cast<int>(i + 1)).paddedLeft('0', 2) + " " +
                          juce::File::createLegalFileName(track.name).substring(0, 100).trimEnd();
        const auto file = output.getChildFile(name.trimEnd() + ".wav");
        const auto update = [&](double fraction, ExportPhase phase) {
            return !progress || progress((index + fraction) / tracks.size(), phase);
        };
        if (const auto error = writeMixFile(file, stem, working, rate, bits, range, update, ExportFormat::wav, metadata); error.isNotEmpty())
            return error == "Export cancelled." ? error : track.name + " — " + error;
        written.push_back(file);
    }
    exported = output;
    return {};
}

juce::String Session::prepareRenderQueue(RenderQueueRequest& request, const juce::File& destination,
                                        std::vector<RenderQueueItem> items, int requestedRate, int bits) const
{
    return prepareRenderQueue(request, destination, std::move(items), requestedRate, bits, {});
}

juce::String Session::prepareRenderQueue(RenderQueueRequest& request, const juce::File& destination,
                                        std::vector<RenderQueueItem> items, int requestedRate, int bits, RenderChecks checks) const
{
    if (!destination.isDirectory()) return "Choose a destination folder.";
    std::erase_if(items, [](const RenderQueueItem& item) { return !item.mix && !item.stems; });
    if (items.empty()) return "Select at least one output to render.";
    if (std::any_of(items.begin(), items.end(), [](const RenderQueueItem& item) {
            return item.range != TimeRange{} && (!item.range.valid() || !std::isfinite(item.range.start) ||
                !std::isfinite(item.range.end) || item.range.start < 0 || item.range.end > maxTime);
        }))
        return "Choose a valid export range.";
    if (!checks.valid()) return "Choose a valid loudness target and true peak limit.";
    const auto project = arrangement();
    for (const auto& item : items)
        for (const auto& id : item.tracks)
            if (std::none_of(project.tracks.begin(), project.tracks.end(), [&](const Track& track) {
                    return !track.isGroup && track.id == id;
                }))
                return "A selected render track is unavailable.";
    RenderQueueRequest prepared;
    prepared.destination = destination;
    prepared.items = std::move(items);
    prepared.checks = checks;
    for (const auto stems : {false, true})
    {
        if (!std::any_of(prepared.items.begin(), prepared.items.end(), [stems](const RenderQueueItem& item) {
                return stems ? item.stems : item.mix;
            }))
            continue;
        auto& snapshot = (stems ? prepared.stems : prepared.mix).emplace();
        std::vector<juce::Uuid> needed;
        for (const auto& item : prepared.items)
            if (stems ? item.stems : item.mix)
            {
                if (item.tracks.empty())
                {
                    needed.clear();
                    break;
                }
                needed.insert(needed.end(), item.tracks.begin(), item.tracks.end());
            }
        if (const auto error = prepareExport(snapshot, destination, requestedRate, bits, ExportFormat::wav, stems,
                                              {}, {}, {}, 8, needed);
            error.isNotEmpty())
            return error;
    }
    if (revision() != project.revision) return "The project changed before the render queue could start.";
    request = std::move(prepared);
    return {};
}

juce::String Session::RenderQueueRequest::run(const ExportProgress& progress)
{
    completed = 0;
    exported = juce::File{};
    const auto total = std::accumulate(items.begin(), items.end(), size_t{0}, [](size_t jobs, const RenderQueueItem& item) {
        return jobs + static_cast<size_t>(item.mix) + static_cast<size_t>(item.stems);
    });
    if (total == 0) return "Select at least one output to render.";
    if (progress && !progress(0, ExportPhase::rendering)) return "Export cancelled.";
    const auto folder = destination.getNonexistentChildFile("uDAW Renders", {}, false);
    const auto path = folder.getFullPathName().toStdString();
    std::error_code failure;
    if (!std::filesystem::create_directory(std::filesystem::path(std::u8string(path.begin(), path.end())), failure))
        return "Could not create the render queue folder.";
    const juce::ScopeGuard cleanup{[&] { if (completed == 0) folder.deleteFile(); }};
    juce::String report = "uDAW Render report\n\nIntegrated loudness target: " + juce::String(checks.loudness, 1) +
        " LUFS\nTrue peak limit: " + juce::String(checks.peak, 1) + " dBTP\n\n";
    for (size_t i = 0; i < items.size(); ++i)
    {
        const auto& item = items[i];
        const auto name = juce::String(static_cast<int>(i + 1)).paddedLeft('0', 2) + " " +
                          juce::File::createLegalFileName(item.name).substring(0, 100).trim();
        for (const auto renderStems : {false, true})
        {
            if (!(renderStems ? item.stems : item.mix)) continue;
            auto job = *(renderStems ? stems : mix);
            job.destination = renderStems ? folder : folder.getChildFile(name.trimEnd() + " - Mix.wav");
            job.stemFolderName = name.trimEnd() + " - Stems";
            job.range = item.range;
            if (!item.tracks.empty())
            {
                if (renderStems)
                {
                    std::erase_if(job.tracks, [&](size_t track) {
                        const auto id = job.project.tracks[track].id;
                        return std::find(item.tracks.begin(), item.tracks.end(), id) == item.tracks.end();
                    });
                    if (job.tracks.empty()) return item.name + " — " + juce::String("The requested tracks have no clips to export.");
                }
                else limitMixToTracks(job.project, item.tracks);
            }
            if (renderStems && !job.range.valid())
                job.range = {0, Mixer::endFrame(job.project, job.working) / static_cast<double>(job.working)};
            const auto update = [&](double part, ExportPhase phase) {
                return !progress || progress((completed + part * (checks.enabled ? 0.94 : 1.0)) / total, phase);
            };
            if (const auto error = job.run(update); error.isNotEmpty())
                return error == "Export cancelled." ? error : item.name + " — " + error;
            exported = folder;
            if (checks.enabled)
            {
                const auto files = renderStems ? job.exported.findChildFiles(juce::File::findFiles, false, "*.wav")
                                              : juce::Array<juce::File>{job.exported};
                const auto reading = [&] { return !progress || progress((completed + 0.97) / total, ExportPhase::finishing); };
                for (const auto& file : files)
                {
                    const auto measured = studio::measureRenderedWav(file, reading);
                    if (!reading()) { ++completed; return "Export cancelled."; }
                    const auto name = renderStems ? job.exported.getFileName() + "/" + file.getFileName() : file.getFileName();
                    report += name + "\n";
                    if (!measured) report += "  Could not measure this file.\n\n";
                    else
                    {
                        const auto& meter = *measured;
                        report += meter.integrated
                            ? "  Integrated: " + juce::String(*meter.integrated, 2) + " LUFS (" +
                                juce::String(*meter.integrated - checks.loudness, 2) + " LU from target)\n"
                            : "  Integrated: below gate or shorter than 400 ms\n";
                        report += "  True peak (4x): " +
                            (std::isfinite(meter.truePeak) ? juce::String(meter.truePeak, 2) + " dBTP" : juce::String("silent"));
                        if (meter.truePeak > checks.peak) report += " — above limit";
                        report += "\n\n";
                    }
                }
                const juce::TemporaryFile temporary(folder.getChildFile("Render report.txt"));
                if (!temporary.getFile().replaceWithText(report) || !temporary.overwriteTargetFileWithTemporary())
                {
                    ++completed;
                    return "Could not save the render report.";
                }
            }
            ++completed;
        }
    }
    return {};
}
