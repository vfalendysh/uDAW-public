#include "ProjectInternal.h"
#include "PluginStateAssets.h"
#include "../Mixer.h"
#include "../ClipAudioAssets.h"
#include "../ClipNormalization.h"
#include "../AudioFileFormats.h"
#include "../DiskRecording.h"
#include "../PluginHost.h"
#include "../ProjectFiles.h"
#include <filesystem>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <thread>

using namespace udaw::project;

#if defined(UDAW_ENABLE_TESTS)
enum class TransferChange { cancel, replace, create };

// Hold a transfer between chunks while another thread cancels or changes its destination.
// The short, poorly compressible WAV makes both staging and ZIP output observable
// while keeping the worst case bounded even if the writer stops polling.
static bool pausePartialTransfer(const juce::File& folder, const juce::File& previous, const auto& write,
                                 TransferChange change = TransferChange::cancel)
{
    juce::WaitableEvent paused, resume;
    std::atomic<bool> cancelled {false};
    bool resumed = false;
    const auto proceed = [&] {
        if (resumed || cancelled.load()) return !cancelled.load();
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false))
        {
            if (file == previous) continue;
            // Directory metadata can lag while the writer still has the file open.
            juce::FileInputStream input(file);
            char byte;
            if (!input.openedOk() || !input.setPosition(4096) || input.read(&byte, 1) != 1 ||
                !input.setPosition(768 * 1024) || input.read(&byte, 1) != 0) continue;
            paused.signal();
            resumed = resume.wait(5000);
            return resumed && !cancelled.load();
        }
        return true;
    };

    juce::String result;
    std::thread writer([&] {
        result = write(proceed);
        paused.signal(); // Fail promptly if the transfer finished without a mid-write poll.
    });
    const auto ready = paused.wait(5000);
    const auto intact = change == TransferChange::create ? !previous.exists() : previous.loadFileAsString() == "Previous ZIP";
    const auto cancel = change == TransferChange::cancel;
    // Use a separate file of the same size to exercise identity changes.
    const auto changed = cancel || (ready && intact && previous.replaceWithText("Replaced ZIP"));
    cancelled.store(cancel);
    resume.signal();
    writer.join();
    return ready && resumed && intact && changed && result == (cancel ? "Export cancelled." : archiveConflict) &&
           previous.loadFileAsString() == (cancel ? "Previous ZIP" : "Replaced ZIP");
}

// Opt in on a volume with room for a real WAV beyond the signed 32-bit boundary.
// The silent span keeps this inexpensive to compress without mocking archive I/O.
static bool largePortableTransfer(const Session& session, const juce::File& project, const juce::File& previous)
{
    const auto loops = project.getSiblingFile("Loops");
    const auto track = loops.getChildFile("Long.wav");
    constexpr juce::int64 bytes = 2200LL * 1024 * 1024;
    if (loops.createDirectory().failed() || loops.getBytesFreeOnVolume() < 3 * bytes) return false;
    {
        juce::FileOutputStream out(track);
        if (!out.openedOk() || !out.write("RIFF", 4) || !out.writeInt(static_cast<int>(bytes + 36)) ||
            !out.write("WAVEfmt ", 8) || !out.writeInt(16) || !out.writeShort(1) || !out.writeShort(2) ||
            !out.writeInt(48000) || !out.writeInt(192000) || !out.writeShort(4) || !out.writeShort(16) ||
            !out.write("data", 4) || !out.writeInt(static_cast<int>(bytes)) ||
            !out.setPosition(bytes + 40) || !out.writeInt(0x12345678)) return false;
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    if (track.getSize() != bytes + 44) return false;

    auto snapshot = session.prepareProjectSave(ProjectSaveMode::portable);
    Session::PortableArchive archive;
    archive.destination = previous;
    bool progress = false;
    snapshot.continueWriting = [&] { progress = true; return true; };
    if (archive.collect(snapshot, project, {}).isNotEmpty() || !progress) return false;
    const auto folder = previous.getParentDirectory();
    int polls = 0;
    bool stalled = false;
    const auto interrupt = [&] {
        if (++polls < 1024) return true;
        // Model backpressure during the long read, then cancel before publication.
        if (!stalled) juce::Thread::sleep(250);
        stalled = true;
        return false;
    };
    if (archive.write(interrupt) != "Export cancelled." || !stalled ||
        previous.loadFileAsString() != "Previous ZIP" ||
        folder.findChildFiles(juce::File::findFiles, true).size() != 1) return false;

    archive.destination = previous.getSiblingFile("Large.zip");
    int chunks = 0;
    if (archive.write([&] {
            if (++chunks % 256 == 0) juce::Thread::sleep(2);
            return true;
        }).isNotEmpty()) return false;
    juce::ZipFile zip(archive.destination);
    const auto* entry = zip.getEntry("Loops/Long.wav");
    if (!entry || entry->uncompressedSize != bytes + 44) return false;
    std::unique_ptr<juce::InputStream> contents(zip.createStreamForEntry(*entry));
    if (!contents || !contents->setPosition(bytes + 40) || contents->readInt() != 0x12345678) return false;
    std::printf("Portable export verified 2200 MiB WAV past 2 GiB, %d polls, cancelled at %d, old ZIP intact.\n",
                chunks, polls);
    return true;
}

static int slowPortableCancellation(const juce::File& root)
{
    const auto media = root.getChildFile("Source.wav");
    const auto project = root.getChildFile("Original/Project.udaw");
    const auto duplicate = root.getChildFile("Duplicate/Project.udaw");
    const auto zip = root.getChildFile("Exports/Project.zip");
    if (zip.getParentDirectory().createDirectory().failed() || !zip.replaceWithText("Previous ZIP")) return 1265;

    AudioSource audio;
    audio.name = "Interrupted transfer";
    audio.rate = 48000;
    audio.samples.setSize(2, 131072);
    juce::Random noise(123456);
    for (int channel = 0; channel < 2; ++channel)
        for (int frame = 0; frame < audio.samples.getNumSamples(); ++frame)
            audio.samples.setSample(channel, frame, noise.nextFloat() - .5f);
    const auto session = std::make_unique<Session>();
    if (writeAsset(audio, media).isNotEmpty() || session->importAudio(media, 0).isNotEmpty() ||
        session->saveProject(project, false).isNotEmpty()) return 1265;

    const auto snapshot = session->prepareProjectSave(ProjectSaveMode::portable);
    if (!pausePartialTransfer(duplicate.getSiblingFile("Audio"), zip, [&](const auto& proceed) {
            auto staging = snapshot;
            staging.continueWriting = proceed;
            return Session::savePreparedProject(staging, duplicate, true, {}, nullptr, ProjectSaveMode::portable, project);
        }) || !duplicate.getParentDirectory().findChildFiles(juce::File::findFiles, true).isEmpty())
        return 1266;
    Session::PortableArchive archive;
    archive.destination = zip;
    const auto folder = zip.getParentDirectory();
    const auto write = [&](const auto& proceed) { return archive.write(proceed); };
    if (archive.collect(snapshot, project, {}).isNotEmpty() || !pausePartialTransfer(folder, zip, write) ||
        folder.findChildFiles(juce::File::findFiles, true).size() != 1) return 1267;
    const auto unchanged = archiveDestinationCheck(zip);
    if (!unchanged() || !pausePartialTransfer(folder, zip, write, TransferChange::replace) || unchanged() ||
        folder.findChildFiles(juce::File::findFiles, true).size() != 1) return 1268;
    archive.destination = folder.getChildFile("New.zip");
    if (!pausePartialTransfer(folder, archive.destination, write, TransferChange::create) ||
        folder.findChildFiles(juce::File::findFiles, true).size() != 2) return 1269;
    if (juce::SystemStats::getEnvironmentVariable("UDAW_LARGE_PORTABLE_TEST", {}) == "1")
    {
        const auto large = root.getChildFile("Large export/Previous.zip");
        if (large.getParentDirectory().createDirectory().failed() || !large.replaceWithText("Previous ZIP") ||
            !largePortableTransfer(*session, project, large)) return 1270;
    }
    std::puts("Portable copy: cancelled during WAV staging and ZIP output, protected replaced and new ZIPs, no partial files.");
    return 0;
}

static int exerciseProjectRoundTrip()
{
    {
        const auto legacy = juce::JSON::parse(R"({"dynamics":{"mode":4,"threshold":-34,"ratio":4,"attack":3,"release":75,"makeup":0}})");
        DynamicsSettings dynamics;
        if (!legacy.getDynamicObject() || !decodeDynamics(*legacy.getDynamicObject(), dynamics) ||
            !dynamics[DynamicsProcessor::gate].enabled || dynamics[DynamicsProcessor::compressor].enabled ||
            dynamics[DynamicsProcessor::gate].parameters.threshold != -34)
            return 175;
    }
    const juce::TemporaryFile original(".wav"), initialMix(".wav"), restoredMix(".wav");
    const juce::TemporaryFile initialFolder(".mydaw-test"), movedFolder(".mydaw-test");
    const juce::TemporaryFile linkedFolder(".mydaw-test");
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const juce::ScopeGuard cleanup{[&] {
        for (const auto& folder : { initialFolder.getFile(), movedFolder.getFile(), linkedFolder.getFile() })
            if (folder.isAChildOf(tempRoot))
                folder.deleteRecursively();
    }};

    if (const auto error = slowPortableCancellation(linkedFolder.getFile().getChildFile("Interrupted export")))
        return error;

    {
        const auto folder = linkedFolder.getFile().getChildFile("Cancelled state");
        if (folder.createDirectory().failed()) return 1271;
        PluginStateAssets assets(folder);
        const auto block = std::make_shared<juce::MemoryBlock>(3 * 1024 * 1024, true);
        const auto key = assets.remember(block);
        const auto manifest = object({{"stateAsset", key}});
        std::vector<juce::File> created;
        int checks = 0;
        if (assets.write(manifest, created, [&] { return ++checks == 4; }) ||
            !created.empty() || folder.getNumberOfChildFiles(juce::File::findFiles) != 0) return 1271;
        if (!assets.write(manifest, created, [] { return false; }) || created.size() != 1) return 1271;
        checks = 0;
        if (assets.write(manifest, created, [&] { return ++checks == 4; }) || created.size() != 1) return 1271;
        const auto result = PluginStateAssets(folder).read(key);
        if (!result || *result != *block) return 1271;
    }

    AudioSource source;
    source.name = "Test source";
    source.rate = 44100;
    source.samples.setSize(2, 4410);
    for (int i = 0; i < source.samples.getNumSamples(); ++i)
    {
        source.samples.setSample(0, i, static_cast<float>(i % 17 - 8) / 19.0f);
        source.samples.setSample(1, i, static_cast<float>(i % 11 - 5) / 13.0f);
    }
    if (writeAsset(source, original.getFile()).isNotEmpty())
        return 11;

    {
        const auto file = linkedFolder.getFile().getChildFile("Export protection").getChildFile("Project.udaw");
        auto session = std::make_unique<Session>();
        if (session->importAudio(original.getFile(), 0).isNotEmpty() || session->saveProject(file, true).isNotEmpty())
            return 1256;
        const auto asset = Session::projectAudioFiles(file).at(session->snapshot().front().source->id);
        juce::MemoryBlock linked, collected, after;
        if (!original.getFile().loadFileAsData(linked) || !asset.loadFileAsData(collected)) return 1256;
        Session::ExportRequest request;
        const auto sidecar = asset.getSiblingFile("instrument.udawstate");
        if (!sidecar.replaceWithText("protected state")) return 1256;
        for (const auto& target : {original.getFile(), asset, file, Session::previousProjectFile(file), sidecar})
            if (!session->prepareExport(request, target, 48000, 24).contains("used by the project")) return 1256;
        const auto alias = asset.getSiblingFile("Alias.wav");
        std::error_code error;
        std::filesystem::create_hard_link(std::filesystem::u8path(asset.getFullPathName().toStdString()),
                                          std::filesystem::u8path(alias.getFullPathName().toStdString()), error);
        if (!error && !session->exportWav(alias).contains("used by the project")) return 1256;
        const auto stateAlias = asset.getSiblingFile("State alias.wav");
        Session::ExportRequest late;
        if (session->prepareExport(late, stateAlias, 48000, 24).isNotEmpty()) return 1256;
        std::filesystem::create_hard_link(std::filesystem::u8path(sidecar.getFullPathName().toStdString()),
                                          std::filesystem::u8path(stateAlias.getFullPathName().toStdString()), error);
        if ((!error && (!late.run().contains("used by the project") ||
                        !session->exportWav(stateAlias).contains("used by the project"))) ||
            sidecar.loadFileAsString() != "protected state") return 1256;
        // A new link to a new state file can appear after the render is prepared.
        const auto lateAlias = file.getSiblingFile("Late.wav");
        const auto newState = asset.getSiblingFile("new.udawstate");
        if (!session->prepareExport(late, lateAlias, 48000, 24).isEmpty() ||
            !newState.replaceWithText("another state")) return 1256;
        std::filesystem::create_hard_link(std::filesystem::u8path(newState.getFullPathName().toStdString()),
                                          std::filesystem::u8path(lateAlias.getFullPathName().toStdString()), error);
        if (!error && !late.run().contains("used by the project")) return 1256;

        // Historical manifests share the primary project's Audio directory.
        const auto history = milestonesFolder(file).getChildFile("Earlier.udaw");
        if (history.getParentDirectory().createDirectory().failed()) return 1256;
        for (const auto& snapshot : {history, Session::previousProjectFile(file)})
        {
            const auto old = asset.getSiblingFile(snapshot == history ? "Earlier.wav" : "Previous.wav");
            const auto manifest = file.loadFileAsString().replace(asset.getFileName(), old.getFileName());
            if (!asset.copyFileTo(old) || !snapshot.replaceWithText(manifest) ||
                !session->prepareExport(request, old, 48000, 24).contains("used by the project")) return 1256;
        }
        const auto mix = file.getSiblingFile("Output.wav");
        if (!mix.replaceWithText("unrelated") || session->exportWav(mix).isNotEmpty() || mix.getSize() <= 44 ||
            session->openProject(file).isNotEmpty() || !original.getFile().loadFileAsData(after) || after != linked)
            return 1256;
        after.reset();
        if (!asset.loadFileAsData(after) || after != collected ||
            !session->exportWav(asset).contains("used by the project")) return 1256;
    }

    {
        const auto folder = juce::File::createTempFile(".udaw-recording-test");
        const juce::ScopeGuard removeFolder{[&] { if (folder.isAChildOf(tempRoot)) folder.deleteRecursively(); }};
        if (folder.createDirectory().failed()) return 1231;
        const auto recording = folder.getChildFile("Take.wav");
        const auto file = folder.getChildFile("Streamed.udaw");
        if (writeAsset(source, recording).isNotEmpty()) return 1232;
        auto streamed = std::make_shared<AudioSource>();
        streamed->name = "Streamed take";
        if (Session::reopenDiskAudio(recording, *streamed).isNotEmpty() ||
            streamed->frameCount() != source.frameCount() || streamed->channels() != 2 ||
            streamed->samples.getNumSamples() != 0 || streamed->peaks.empty()) return 1233;
        streamed->temporaryRecording = true;
        PreparedProject fixture;
        fixture.arrangement.tracks.emplace_back();
        fixture.arrangement.clips.push_back({streamed, 0, 100 / source.rate, 2100 / source.rate});
        Session session;
        if (session.installProject(std::move(fixture), true).isNotEmpty() || session.saveProject(file).isNotEmpty()) return 1234;
        Session restored;
        if (restored.openProject(file).isNotEmpty()) return 1235;
        const auto clips = restored.snapshot();
        if (clips.size() != 1 || !clips[0].source->disk || clips[0].source->samples.getNumSamples() != 0)
            return 1236;
        if (std::abs(clips[0].in - 100 / source.rate) > 1e-12) return 1239;
        juce::AudioBuffer<float> mixed(2, 128);
        mixed.clear();
        Mixer::renderClip(clips[0], mixed.getWritePointer(0), mixed.getWritePointer(1), 128, 0, source.rate);
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < mixed.getNumSamples(); ++i)
                if (std::abs(mixed.getSample(channel, i) - source.samples.getSample(channel, 100 + i)) > 1e-6f)
                    return 1237;
        const auto independent = folder.getChildFile("Independent").getChildFile("Project.udaw");
        if (session.savePortableProject(file, independent, {}).isNotEmpty()) return 1251;
        const auto firstAsset = Session::projectAudioFiles(file).at(streamed->id);
        const auto independentAsset = Session::projectAudioFiles(independent).at(streamed->id);
        std::error_code identityError;
        if (std::filesystem::equivalent(std::filesystem::u8path(firstAsset.getFullPathName().toStdString()),
                std::filesystem::u8path(independentAsset.getFullPathName().toStdString()), identityError) || identityError)
            return 1251;

        const auto offlineProject = folder.getChildFile("Offline").getChildFile("Project.udaw");
        ProjectSaveSnapshot offline;
        offline.project.tracks.emplace_back();
        auto rendered = std::make_shared<AudioSource>(source);
        auto& wet = offline.project.clips.emplace_back(Clip{rendered, 0, 0, .04});
        wet.offlineFx = std::make_shared<const OfflineFxTake>(OfflineFxTake{clips.front(), {}});
        if (Session::savePreparedProject(offline, offlineProject, true, {}, nullptr, ProjectSaveMode::regular, {}).isNotEmpty())
            return 1252;
        auto nestedManifest = juce::JSON::parse(offlineProject);
        if (static_cast<int>(nestedManifest.getProperty("version", {})) != streamedAudioVersion) return 1252;
        const auto streamedDryLoads = [&] {
            PreparedProject parsed;
            if (Session::prepareProject(offlineProject, parsed).isNotEmpty() || parsed.arrangement.clips.size() != 1)
                return false;
            const auto take = parsed.arrangement.clips.front().offlineFx;
            return take && take->dry.source->disk;
        };
        if (!streamedDryLoads()) return 1252;
        nestedManifest.getDynamicObject()->setProperty("version", offlineFxVersion);
        if (!offlineProject.replaceWithText(juce::JSON::toString(nestedManifest)) || !streamedDryLoads()) return 1252;

        const auto recoveryFolder = folder.getChildFile("Recovery");
        const auto autosave = recoveryFolder.getChildFile("Autosave.udaw");
        {
            auto recovered = std::make_unique<Session>();
            if (restored.saveProject(autosave, true, {}, nullptr, file).isNotEmpty() ||
                recovered->openProject(autosave).isNotEmpty() || recovered->saveProject(file).isNotEmpty() ||
                !recoveryFolder.deleteRecursively() || recovered->snapshot().front().source->backingFile.exists())
                return 1245;
            recovered->updateProjectSettings("Saved after streamed recovery", false);
            const auto separate = folder.getChildFile("Copy").getChildFile("Project.udaw");
            if (recovered->saveProject(file).isNotEmpty() || recovered->savePortableProject(file, separate, {}).isNotEmpty())
                return 1245;
            if (restored.openProject(separate).isNotEmpty() || restored.projectMemo() != "Saved after streamed recovery")
                return 1245;
        }
        const auto mix = folder.getChildFile("Mix.wav");
        if (restored.openProject(file).isNotEmpty() || restored.exportWav(mix).isNotEmpty()) return 1238;
        const auto damagedSource = restored.snapshot().front();
        juce::MemoryBlock originalMix, finalMix;
        if (!mix.loadFileAsData(originalMix)) return 1240;
        {
            // Keep the header readable but truncate samples from an already open take.
            auto out = damagedSource.source->backingFile.createOutputStream();
            if (!out || !out->setPosition(256) || out->truncate().failed()) return 1240;
        }
        if (!restored.exportWav(mix).contains("Could not read all recorded audio") ||
            !mix.loadFileAsData(finalMix) || originalMix != finalMix ||
            !restored.freezeTrack(0).contains("Could not read all recorded audio") ||
            restored.arrangement().tracks.front().frozen)
            return 1240;
        Session damagedImport;
        if (DiskRecording::open(damagedSource.source->backingFile) ||
            damagedImport.importAudio(damagedSource.source->backingFile, 0).isEmpty() || !damagedImport.snapshot().empty())
            return 1253;
        auto analysisClip = damagedSource;
        if (studio::normalizeClipPeak(analysisClip, -1, {120, {}, {}}).isEmpty() ||
            analysisClip.gain != damagedSource.gain)
            return 1254;
        Clip joined, withGain = damagedSource;
        withGain.gainEnvelope = {{0, 0.5f}};
        if (!Session::renderConsolidation({damagedSource, damagedSource}, source.rate, 1 << 20, joined).contains("Could not read") ||
            joined.source || !Session::bakeClipGainEnvelope(withGain, 1 << 20, {120, {}, {}}).contains("Could not read") ||
            withGain.source != damagedSource.source)
            return 1246;
    }

    {
        ProjectSaveSnapshot snapshot;
        auto& track = snapshot.project.tracks.emplace_back();
        track.name = "Audio alternatives";
        auto shared = std::make_shared<const AudioSource>(source);
        snapshot.project.clips.push_back({shared, 0, 0, source.duration()});
        auto& alternatives = snapshot.project.trackAlternatives[track.id];
        alternatives.activeName = "Current";
        alternatives.stored.push_back({"Alternate", std::make_shared<const AlternativeContent>(
            AlternativeContent{snapshot.project.clips, {}})});
        const auto file = linkedFolder.getFile().getChildFile("Alternative audio progress.udaw");
        if (Session::savePreparedProject(snapshot, file, false, {}, nullptr, ProjectSaveMode::regular, {}).isNotEmpty()) return 1229;
        std::vector<double> audioProgress;
        PreparedProject reopened;
        if (Session::prepareProject(file, reopened, {}, [&](ProjectLoadPhase phase, double fraction) {
            if (phase == ProjectLoadPhase::audio) audioProgress.push_back(fraction);
        }).isNotEmpty()) return 1230;
        if (audioProgress.empty() || audioProgress.front() != 0 || audioProgress.back() != 1 ||
            !std::is_sorted(audioProgress.begin(), audioProgress.end()) ||
            std::find(audioProgress.begin(), audioProgress.end(), 0.5) == audioProgress.end()) return 1231;
    }

    {
        const auto file = initialFolder.getFile().getChildFile("Silent tail").getChildFile("Project.udaw");
        auto audio = std::make_shared<AudioSource>(source);
        audio->samples.clear(512, audio->frameCount() - 512);
        ProjectSaveSnapshot snapshot;
        snapshot.project.tracks.emplace_back();
        snapshot.project.clips.push_back({audio, 0, 0, audio->duration()});
        if (Session::savePreparedProject(snapshot, file, true, {}, nullptr, ProjectSaveMode::regular, {}).isNotEmpty()) return 1255;
        auto open = std::make_unique<Session>();
        if (open->openProject(file).isNotEmpty()) return 1255;
        const auto asset = Session::projectAudioFiles(file).at(audio->id);
        {
            auto output = asset.createOutputStream();
            if (!output || !output->setPosition(asset.getSize() - 512 * 2 * sizeof(float)) || output->truncate().failed())
                return 1255;
        }
        if (open->saveProject(file).isNotEmpty()) return 1255;
        for (const auto& manifest : {file, Session::previousProjectFile(file)})
        {
            if (open->openProject(manifest).isNotEmpty()) return 1255;
            const auto clips = open->snapshot();
            if (clips.size() != 1 || clips.front().source->frameCount() != audio->frameCount()) return 1255;
        }
    }

    const auto project = initialFolder.getFile().getChildFile("Project.mydaw");
    const auto moved = movedFolder.getFile().getChildFile("Project.mydaw");
    {
        ProjectSaveSnapshot snapshot;
        auto& track = snapshot.project.tracks.emplace_back();
        track.name = "MIDI alternatives";
        track.isMidi = true;
        MidiClip first;
        first.track = track.id;
        first.pattern = std::make_shared<const MidiPattern>();
        first.band = BandDesign{};
        auto second = first;
        second.id = juce::Uuid();
        second.beat = first.end();
        second.band.reset();
        second.drummer = DrummerRegion{};
        second.drummer->rhythm = track.id;
        second.drummer->attacks = {0, 960};
        const std::vector clips{first, second};
        auto& alternatives = snapshot.project.trackAlternatives[track.id];
        alternatives.activeName = "Empty";
        alternatives.stored.push_back({"Ideas", std::make_shared<const AlternativeContent>(AlternativeContent{{}, clips})});
        const auto file = linkedFolder.getFile().getChildFile("Band alternative.udaw");
        if (Session::savePreparedProject(snapshot, file, false, {}, nullptr, ProjectSaveMode::regular, {}).isNotEmpty()) return 1226;
        PreparedProject reopened;
        if (Session::prepareProject(file, reopened).isNotEmpty()) return 1227;
        const auto& saved = reopened.arrangement.trackAlternatives.at(track.id).stored.front().content->midi;
        if (saved != clips) return 1228;
    }
    const auto linked = linkedFolder.getFile().getChildFile("Linked.mydaw");
    const auto packaged = linkedFolder.getFile().getChildFile("Packaged.mydaw");
    {
        const auto folder = linkedFolder.getFile().getChildFile("Large recovery project");
        const auto mainFile = folder.getChildFile(studio::projectFiles::manifest);
        const auto autosave = folder.getChildFile(studio::projectFiles::autosave);
        constexpr int trackCount = 32, clipsPerTrack = 48;
        auto recording = std::make_unique<Session>();
        auto recovered = std::make_unique<Session>();
        PreparedProject initial;
        initial.arrangement = recording->arrangement();
        initial.arrangement.tracks.resize(trackCount);
        auto sharedAudio = std::make_shared<AudioSource>(source);
        Session::buildPeaks(*sharedAudio);
        for (int track = 0; track < trackCount; ++track)
        {
            initial.arrangement.tracks[static_cast<size_t>(track)].name = "Recovery track " + juce::String(track + 1);
            for (int clip = 0; clip < clipsPerTrack; ++clip)
            {
                Clip take {sharedAudio, clip * 0.5, 0, sharedAudio->duration()};
                take.track = track;
                initial.arrangement.clips.push_back(std::move(take));
            }
        }
        juce::PluginDescription missing;
        missing.name = "Unavailable recovery insert";
        missing.pluginFormatName = "VST3";
        missing.fileOrIdentifier = folder.getChildFile("Missing.vst3").getFullPathName();
        const std::array<uint8_t, 4> preset {0xf0, 0x03, 0x01, 0x09};
        auto& insert = initial.arrangement.tracks.back().plugins.emplace_back();
        insert.name = missing.name;
        insert.description = missing.createXml()->toString();
        insert.savedState = std::make_shared<juce::MemoryBlock>(preset.data(), preset.size());
        insert.sidechainSource = initial.arrangement.tracks.front().id;
        insert.automation.push_back({"gain", {{0.0, 0.25f}, {12.0, 0.75f}}});
        const auto expected = insert;
        if (recording->installProject(std::move(initial), true).isNotEmpty() || recording->saveProject(mainFile).isNotEmpty()) return 1222;
        auto lastClip = recording->snapshot().back();
        const auto originalStart = lastClip.start;
        lastClip.start = 30;
        recording->edit(trackCount * clipsPerTrack - 1, lastClip);
        ProjectLoadInfo info;
        if (recording->saveProject(autosave, true, {}, nullptr, mainFile).isNotEmpty() ||
            !mainFile.replaceWithText("Incomplete write fixture") ||
            recovered->openProject(autosave, &info, {}, true).isNotEmpty() || info.recoveryTarget != mainFile || info.historyIncomplete)
            return 1223;
        const auto restored = recovered->arrangement();
        if (restored.tracks.size() != trackCount || restored.clips.size() != trackCount * clipsPerTrack ||
            restored.clips.back().start != 30 || restored.clips.front().source != restored.clips.back().source ||
            restored.tracks.back().plugins.size() != 1) return 1224;
        const auto& slot = restored.tracks.back().plugins.front();
        if (slot.live || !slot.savedState || *slot.savedState != *expected.savedState || slot.automation != expected.automation ||
            slot.sidechainSource != expected.sidechainSource || recovered->openProject(mainFile).isEmpty() ||
            recovered->snapshot().back().start != 30 || !recovered->undo() || recovered->snapshot().back().start != originalStart)
            return 1225;
    }
    {
        Session originalSession, recovered;
        const auto folder = linkedFolder.getFile().getChildFile("Recovery extensions");
        const auto autosave = folder.getChildFile(studio::projectFiles::autosave);
        for (const auto& target : studio::projectFiles::manifests(folder))
        {
            ProjectLoadInfo info;
            if (originalSession.saveProject(target).isNotEmpty() ||
                originalSession.saveProject(autosave, true, {}, nullptr, target).isNotEmpty() ||
                recovered.openProject(autosave, &info).isNotEmpty() || info.recoveryTarget != target)
                return 163;
        }
    }
    {
        const auto working = linkedFolder.getFile().getChildFile("Milestone Test").getChildFile("Project.mydaw");
        const auto linkedSource = linkedFolder.getFile().getChildFile("Source.wav");
        if (!linkedSource.getParentDirectory().createDirectory().wasOk() || !original.getFile().copyFileTo(linkedSource)) return 140;
        Session recording, reopened;
        if (recording.importAudio(linkedSource, 0).isNotEmpty() || recording.saveProject(working, false).isNotEmpty())
            return 141;
        const auto originalManifest = working.loadFileAsString();
        auto clip = recording.snapshot().front();
        clip.start = 2;
        recording.edit(0, clip);
        ProjectMilestone first;
        first.name = "Vocals comped";
        first.note = "Keep both takes";
        ProjectView view;
        view.showMixer = true;
        view.playhead = 2.05;
        if (recording.saveMilestone(working, view, first).isNotEmpty() || first.id.isNull() ||
            working.loadFileAsString() != originalManifest || !linkedSource.existsAsFile())
            return 142;
        const auto firstManifest = milestoneManifest(working, first.id);
        if (!firstManifest.hasFileExtension(".udaw") || !firstManifest.moveFileTo(firstManifest.withFileExtension(".mydaw")) ||
            recording.savePortableProject(working, working.getSiblingFile(studio::projectFiles::manifest), view).isEmpty())
            return 142;
        clip.start = 8;
        recording.edit(0, clip);
        ProjectMilestone second;
        second.name = "New arrangement";
        second.parent = first.id;
        if (recording.saveMilestone(working, {}, second).isNotEmpty()) return 143;
        auto versions = Session::projectMilestones(working);
        const auto found = std::find_if(versions.begin(), versions.end(), [&](const auto& entry) { return entry.id == second.id; });
        const auto assets = working.getSiblingFile("Audio").findChildFiles(juce::File::findFiles, false, "*.wav");
        if (versions.size() != 2 || found == versions.end() || found->parent != first.id || found->audioClips != 1 || assets.size() != 1 ||
            !assets[0].hasIdenticalContentTo(linkedSource))
            return 144;
        const auto portable = working.getSiblingFile("Portable").getChildFile(studio::projectFiles::manifest);
        if (recording.savePortableProject(working, portable, view).isNotEmpty() || Session::projectMilestones(portable).size() != 2 ||
            reopened.openProject(portable).isNotEmpty() || reopened.snapshot().front().start != 8 ||
            reopened.openMilestone(portable, first.id).isNotEmpty() || reopened.snapshot().front().start != 2)
            return 148;
        const auto loopFile = working.getSiblingFile("Loops").getChildFile(juce::String::fromUTF8("Practice/Audio/Tak\xc3\xa9.wav"));
        if (loopFile.getParentDirectory().createDirectory().failed() || !linkedSource.copyFileTo(loopFile) ||
            Session::renameProject(working, "Portable project name").isNotEmpty())
            return 560;
        Session::PortableArchive package;
        package.destination = portable.getSiblingFile("Moved project.zip");
        {
            Session::PortableArchive cancelled;
            cancelled.destination = package.destination;
            auto snapshot = recording.prepareProjectSave(ProjectSaveMode::portable);
            int polls = 0;
            snapshot.continueWriting = [&] { return ++polls < 4; };
            if (!cancelled.destination.replaceWithText("Before staging") ||
                cancelled.collect(snapshot, working, view) != "Export cancelled." || polls < 4 ||
                cancelled.destination.loadFileAsString() != "Before staging") return 1258;
        }
        {
            const auto folder = working.getSiblingFile("Interrupted duplicate");
            const auto target = folder.getChildFile(studio::projectFiles::manifest);
            auto snapshot = recording.prepareProjectSave(ProjectSaveMode::portable);
            int polls = 0;
            snapshot.continueWriting = [&] { return ++polls < 4; };
            if (Session::savePreparedProject(snapshot, target, true, view, nullptr, ProjectSaveMode::portable, working)
                    != "Export cancelled." || !folder.findChildFiles(juce::File::findFiles, true).isEmpty()) return 1259;
            // Simulate a project created in the target folder after staging began.
            // The first cancellation check is before any staging or directory creation.
            polls = 0;
            snapshot.continueWriting = [&] { return ++polls != 2 || target.replaceWithText("Another project"); };
            if (Session::savePreparedProject(snapshot, target, true, view, nullptr, ProjectSaveMode::portable, working).isEmpty() ||
                target.loadFileAsString() != "Another project" ||
                folder.findChildFiles(juce::File::findFiles, true).size() != 1) return 1264;
        }
        if (package.collect(recording, working, view).isNotEmpty() || package.historyTrimmed ||
            !package.destination.replaceWithText("Existing destination") || package.write([] { return false; }).isEmpty() ||
            package.destination.loadFileAsString() != "Existing destination" || package.write().isNotEmpty())
            return 561;
        const auto extracted = portable.getSiblingFile("Extracted ZIP");
        juce::ZipFile zip(package.destination);
        if (zip.uncompressTo(extracted, false).failed() ||
            !loopFile.hasIdenticalContentTo(extracted.getChildFile("Loops").getChildFile(loopFile.getRelativePathFrom(working.getSiblingFile("Loops")))))
            return 562;
        if (!linkedSource.moveFileTo(linkedSource.getSiblingFile("Source moved.wav"))) return 145;
        const auto archivedProject = extracted.getChildFile(studio::projectFiles::manifest);
        ProjectLoadInfo archiveInfo;
        if (reopened.openProject(archivedProject, &archiveInfo).isNotEmpty() || archiveInfo.title != "Portable project name" ||
            reopened.snapshot().front().start != 8 || !reopened.undo() || reopened.snapshot().front().start != 2 ||
            Session::projectMilestones(archivedProject).size() != 2 ||
            reopened.openMilestone(archivedProject, first.id).isNotEmpty() || reopened.snapshot().front().start != 2)
            return 563;
        ProjectLoadInfo restored;
        if (reopened.openMilestone(working, first.id, &restored).isNotEmpty() || restored.view != view ||
            restored.audioFiles.at(clip.source->id) != assets[0] || reopened.snapshot().front().start != 2 ||
            reopened.openMilestone(working, second.id).isNotEmpty() || reopened.snapshot().front().start != 8 ||
            reopened.saveProject(working).isNotEmpty() || Session::projectAudioFiles(working).at(clip.source->id) != assets[0])
            return 146;
        if (!assets[0].moveFileTo(assets[0].getSiblingFile("Source moved.wav")) ||
            reopened.openMilestone(working, first.id).isEmpty() || reopened.snapshot().front().start != 8)
            return 147;
    }
    {
        Session recording, verify;
        if (recording.importAudio(original.getFile(), 0).isNotEmpty())
            return 21;
        recording.setTimeSignature({7, 8});
        const auto asset = packaged.getSiblingFile("Audio").getChildFile(original.getFile().getFileName());
        if (recording.saveProject(linked, false).isNotEmpty() || asset.exists() || verify.openProject(linked).isNotEmpty() ||
            verify.snapshot().front().source->externalFile != original.getFile() || verify.arrangement().signature != TimeSignature{7, 8})
            return 22;
        if (verify.saveProject(packaged, false, {}, nullptr, {}, ProjectSaveMode::portable).isNotEmpty() || !asset.existsAsFile() ||
            verify.saveProject(packaged, false, {}, nullptr, {}, ProjectSaveMode::portable).isEmpty())
            return 23;
        if (Session::renameProject(packaged, "Named copy").isNotEmpty() || verify.openProject(packaged).isNotEmpty() ||
            verify.saveProject(packaged).isNotEmpty())
            return 34;
        const auto summary = Session::inspectProject(packaged);
        ProjectLoadInfo info;
        if (!summary || summary->title != "Named copy" || summary->tracks != 1 ||
            verify.openProject(packaged, &info).isNotEmpty() || info.title != summary->title)
            return 35;
        const auto previous = Session::previousProjectFile(packaged);
        if (!previous.existsAsFile() || !packaged.replaceWithText("damaged manifest") ||
            verify.openProject(packaged).isEmpty() || verify.openProject(previous, &info).isNotEmpty() ||
            info.title != "Named copy" || verify.saveProject(packaged, true, info.view, nullptr, {}, ProjectSaveMode::recoverPrevious).isNotEmpty() ||
            verify.openProject(packaged).isNotEmpty() || verify.openProject(previous).isNotEmpty())
            return 36;
    }
    {
        const auto folder = linkedFolder.getFile().getChildFile("Moved Sources");
        if (folder.createDirectory().failed())
            return 37;
        const auto wavFile = folder.getChildFile("Moved.wav");
        const auto flacFile = folder.getChildFile("Compressed.flac");
        {
            juce::FlacAudioFormat flac;
            std::unique_ptr<juce::OutputStream> stream = flacFile.createOutputStream();
            const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(source.rate).withNumChannels(2).withBitsPerSample(24);
            auto writer = flac.createWriterFor(stream, options);
            if (!writer || !writer->writeFromAudioSampleBuffer(source.samples, 0, source.samples.getNumSamples()) ||
                !original.getFile().copyFileTo(wavFile))
                return 37;
        }
        const auto manifest = folder.getChildFile("Project.mydaw");
        Session recorded, opened;
        if (recorded.importAudio(wavFile, 0).isNotEmpty() ||
            recorded.importAudio(flacFile, 0.1).isNotEmpty() ||
            recorded.importAudio(original.getFile(), 0.2).isNotEmpty() || recorded.saveProject(manifest, false).isNotEmpty() ||
            opened.openProject(manifest).isNotEmpty())
            return 38;
        const auto linkedClips = opened.snapshot();
        if (linkedClips.size() != 3 || linkedClips[0].source->externalFile != wavFile || linkedClips[1].source->externalFile != flacFile ||
            linkedClips[2].source->externalFile != original.getFile())
            return 38;
        const auto preserved = folder.getChildFile("Preserved").getChildFile("Project.mydaw");
        if (opened.savePortableProject(manifest, preserved, {}).isNotEmpty() || recorded.openProject(preserved).isNotEmpty() ||
            !preserved.getSiblingFile("Audio").getChildFile(flacFile.getFileName()).hasIdenticalContentTo(flacFile))
            return 149;
        if (!wavFile.moveFileTo(folder.getChildFile("Renamed.wav")) ||
            !flacFile.moveFileTo(folder.getChildFile("Renamed.flac")) || opened.saveProject(manifest, false).isNotEmpty())
            return 39;
        ProjectLoadInfo info;
        if (recorded.openProject(manifest, &info).isNotEmpty() || info.historyIncomplete)
            return 40;
        const auto restored = recorded.snapshot();
        const auto assets = Session::projectAudioFiles(manifest);
        if (restored.size() != 3 || restored[0].source->externalFile != juce::File{} ||
            restored[1].source->externalFile != juce::File{} || restored[2].source->externalFile != original.getFile() ||
            assets.size() != 2)
            return 40;
        for (size_t i = 0; i < 2; ++i)
        {
            const auto& originalAudio = *linkedClips[i].source;
            const auto& restoredAudio = *restored[i].source;
            if (originalAudio.id != restoredAudio.id || !assets.contains(restoredAudio.id) || !assets.at(restoredAudio.id).hasFileExtension("wav") ||
                originalAudio.samples.getSample(0, 100) != restoredAudio.samples.getSample(0, 100))
                return 40;
        }
    }
    {
        const auto historyFile = linkedFolder.getFile().getChildFile("History.mydaw");
        Session edited, reopened;
        if (edited.importAudio(original.getFile(), 1).isNotEmpty())
            return 25;
        const auto trackId = edited.arrangement().tracks.front().id;
        edited.setTrackBadge(0, TrackBadge::electricGuitar);
        const auto beforeAppend = edited.revision();
        if (edited.appendAudio(original.getFile(), 0).isNotEmpty())
            return 26;
        const auto redoId = edited.snapshot().back().source->id;
        ProjectView view;
        view.trackHeights = {217};
        view.zoom = 215;
        view.scrollTime = 0.5;
        view.playhead = 1.25;
        view.selectedClip = 0;
        ProjectLoadInfo loaded;
        if (!edited.updateProjectSettings("Original project memo", false) ||
            !edited.undo() || edited.revision() == beforeAppend || edited.saveProject(historyFile, true, view).isNotEmpty() ||
            reopened.openProject(historyFile, &loaded).isNotEmpty() || loaded.historyIncomplete ||
            reopened.projectMemo() != "Original project memo" ||
            loaded.view.trackHeights != view.trackHeights || loaded.view.usesCompactTrackLayout || loaded.view.zoom != view.zoom ||
            loaded.view.scrollTime != view.scrollTime || loaded.view.playhead != view.playhead || loaded.view.selectedClip != 0 ||
            reopened.arrangement().tracks.front().badge != TrackBadge::electricGuitar || reopened.arrangement().tracks.front().id != trackId)
            return 27;
        if (!reopened.redo() || reopened.snapshot().size() != 2 || !reopened.undo() || !reopened.undo() ||
            reopened.projectMemo() != "Original project memo" ||
            reopened.arrangement().tracks.front().id != trackId || reopened.arrangement().tracks.front().badge != TrackBadge::initial)
            return 28;
        const auto historyAssets = Session::projectAudioFiles(historyFile);
        if (!historyAssets.contains(redoId) || !historyAssets.at(redoId).deleteFile() ||
            reopened.openProject(historyFile, &loaded).isNotEmpty() || !loaded.historyIncomplete ||
            !reopened.canUndo() || reopened.canRedo() || reopened.snapshot().size() != 1)
            return 29;
        if (!reopened.undo() || !reopened.canUndo() || !reopened.canRedo())
            return 30;
        const auto revision = reopened.revision();
        const auto metadataRevision = reopened.projectSettingsRevision();
        if (!reopened.updateProjectSettings("Updated project memo", true) ||
            reopened.revision() != revision || reopened.projectSettingsRevision() == metadataRevision ||
            reopened.canUndo() || reopened.canRedo() || reopened.snapshot().size() != 1 ||
            reopened.saveProject(historyFile, true, view).isNotEmpty() ||
            edited.openProject(historyFile, &loaded).isNotEmpty() || loaded.historyIncomplete ||
            edited.projectMemo() != "Updated project memo" || edited.canUndo() || edited.canRedo())
            return 31;
    }
    {
        auto writerStorage = std::make_unique<Session>();
        auto staleStorage = std::make_unique<Session>();
        auto recoveredStorage = std::make_unique<Session>();
        auto& writer = *writerStorage;
        auto& stale = *staleStorage;
        auto& recovered = *recoveredStorage;
        const auto folder = linkedFolder.getFile().getChildFile("Save conflict");
        const auto file = folder.getChildFile("Project.udaw");
        const auto autosave = folder.getChildFile("Recovery").getChildFile("Autosave.udaw");
        if (writer.saveProject(file).isNotEmpty()) return 1241;
        writer.updateProjectSettings("Original save", false);
        ProjectMilestone milestone;
        milestone.name = "Older milestone";
        if (writer.saveProject(file).isNotEmpty() || writer.saveMilestone(file, {}, milestone).isNotEmpty() ||
            stale.openProject(file).isNotEmpty()) return 1241;
        stale.updateProjectSettings("Unsaved edits", false);
        if (stale.saveProject(autosave, true, {}, nullptr, file).isNotEmpty()) return 1242;
        writer.updateProjectSettings("Newer save", false);
        if (writer.saveProject(file).isNotEmpty()) return 1242;
        const auto previous = Session::previousProjectFile(file);
        const auto latestBytes = file.loadFileAsString();
        const auto previousBytes = previous.loadFileAsString();
        if (recovered.openProject(autosave).isNotEmpty() || recovered.projectMemo() != "Unsaved edits" ||
            stale.saveProject(file).isEmpty() || recovered.saveProject(file).isEmpty() ||
            file.loadFileAsString() != latestBytes || previous.loadFileAsString() != previousBytes)
            return 1243;
        if (stale.openMilestone(file, milestone.id).isNotEmpty() || stale.saveProject(file).isEmpty() ||
            file.loadFileAsString() != latestBytes || previous.loadFileAsString() != previousBytes)
            return 1247;
        ProjectLoadInfo failed;
        if (!file.replaceWithText("Broken project before prompt") || stale.openProject(file, &failed).isEmpty() ||
            !file.replaceWithText(latestBytes) || stale.openProject(previous, nullptr, {}, true, &failed.manifestOrigin).isNotEmpty() ||
            stale.saveProject(file, true, {}, nullptr, {}, ProjectSaveMode::recoverPrevious).isEmpty() ||
            file.loadFileAsString() != latestBytes || previous.loadFileAsString() != previousBytes)
            return 1248;
        const auto copy = folder.getChildFile("Saved separately").getChildFile("Project.udaw");
        if (recovered.savePortableProject(file, copy, {}).isNotEmpty() || recovered.openProject(copy).isNotEmpty() ||
            recovered.projectMemo() != "Unsaved edits")
            return 1244;
    }
    {
        const auto file = linkedFolder.getFile().getChildFile("Unstamped edit").getChildFile("Project.udaw");
        auto editor = std::make_unique<Session>();
        if (editor->addTrack() < 0 || editor->saveProject(file).isNotEmpty() ||
            Session::renameProject(file, "Browser title").isNotEmpty() || editor->saveProject(file).isNotEmpty())
            return 1257;
        const auto previous = Session::previousProjectFile(file);
        const auto backup = previous.loadFileAsString();
        auto manifest = juce::JSON::parse(file);
        auto* tracks = manifest.getProperty("tracks", {}).getArray();
        if (!tracks || tracks->isEmpty() || manifest.getProperty("title", {}).toString() != "Browser title") return 1257;
        tracks->getReference(0).getDynamicObject()->setProperty("name", "External edit");
        const auto changed = juce::JSON::toString(manifest, compactJson);
        if (!file.replaceWithText(changed)) return 1257;
        editor->updateProjectSettings("Local edit", false);
        if (!editor->saveProject(file).contains("Save As") || file.loadFileAsString() != changed ||
            previous.loadFileAsString() != backup || editor->projectMemo() != "Local edit" ||
            editor->openProject(file).isNotEmpty() || editor->arrangement().tracks.front().name != "External edit")
            return 1257;
    }
    juce::String missingAsset;
    {
        Session session;
        if (session.importAudio(original.getFile(), 0).isNotEmpty() ||
            session.importAudio(original.getFile(), 0.05).isNotEmpty() ||
            !original.getFile().deleteFile() || session.saveProject(project).isNotEmpty())
            return 12;
        auto clips = session.snapshot();
        clips[0].start = 0.025;
        clips[0].in = 0.0125;
        clips[0].out = 0.073;
        clips[0].gain = 0.625f;
        clips[1].muted = true;
        session.edit(0, clips[0]);
        session.edit(1, clips[1]);
        if (session.saveProject(project).isNotEmpty() || session.exportWav(initialMix.getFile()).isNotEmpty())
            return 13;
        const auto audioFiles = Session::projectAudioFiles(project);
        if (!audioFiles.contains(clips[0].source->id) || !audioFiles.contains(clips[1].source->id) ||
            audioFiles.at(clips[0].source->id).getFileName() != original.getFile().getFileName())
            return 32;
        missingAsset = audioFiles.at(clips[1].source->id).getFileName();
        if (missingAsset != original.getFile().getFileNameWithoutExtension() + " (2).wav")
            return 33;
    }

    // A short-lived Windows file handle can prevent moving the fixture directory.
    for (int attempt = 0; ; ++attempt)
    {
        if (initialFolder.getFile().moveFileTo(movedFolder.getFile())) break;
        if (attempt == 20) return 14;
        juce::Thread::sleep(25);
    }
    Session reopened;
    if (reopened.openProject(packaged).isNotEmpty() || reopened.snapshot().front().source->externalFile != juce::File{} ||
        !reopened.openProject(linked).startsWith("Linked audio is missing"))
        return 24;
    if (reopened.openProject(moved).isNotEmpty())
        return 15;
    const auto restored = reopened.snapshot();
    if (restored.size() != 2 || restored[0].start != 0.025 || restored[0].in != 0.0125 ||
        restored[0].out != 0.073 || restored[0].gain != 0.625f || !restored[1].muted ||
        restored[0].source->name != original.getFile().getFileNameWithoutExtension())
        return 16;
    if (reopened.exportWav(restoredMix.getFile()).isNotEmpty())
        return 17;
    juce::MemoryBlock before, after;
    if (!initialMix.getFile().loadFileAsData(before) || !restoredMix.getFile().loadFileAsData(after) || before != after)
        return 18;

    const auto expected = moved.getSiblingFile("Audio").getChildFile(missingAsset);
    const auto relinkFolder = linkedFolder.getFile().getChildFile("Relink");
    const auto candidate = relinkFolder.getChildFile(missingAsset);
    ProjectLoadInfo missing;
    if (relinkFolder.createDirectory().failed() || !expected.moveFileTo(candidate) ||
        reopened.openProject(moved, &missing).isEmpty() || missing.missingAudio != expected)
        return 19;
    const auto stillOpen = reopened.snapshot();
    if (stillOpen.size() != 2 || stillOpen[0].source != restored[0].source)
        return 20;
    const auto secondFolder = relinkFolder.getChildFile("Duplicates");
    const auto duplicate = secondFolder.getChildFile(missingAsset);
    if (secondFolder.createDirectory().failed() || !candidate.copyFileTo(duplicate) ||
        !reopened.openProject(moved, &missing, relinkFolder).startsWith("Several files match") || !duplicate.deleteFile())
        return 45;
    ProjectLoadInfo relinked;
    if (reopened.openProject(moved, &relinked, relinkFolder).isNotEmpty() || !relinked.relinkedAudio ||
        reopened.snapshot()[1].source->externalFile != candidate || reopened.saveProject(moved).isNotEmpty() ||
        !candidate.existsAsFile() || !expected.existsAsFile() || reopened.openProject(moved).isNotEmpty())
        return 46;
    {
        const auto folder = linkedFolder.getFile().getChildFile("Distinct recordings");
        const auto project = folder.getChildFile("Session.udaw");
        const auto first = folder.getChildFile("Original/A/Take.wav");
        const auto second = folder.getChildFile("Original/B/Take.wav");
        const auto replacements = folder.getChildFile("Moved");
        const auto movedFirst = replacements.getChildFile("A/Take.wav");
        const auto movedSecond = replacements.getChildFile("B/Take.wav");
        const auto stagedSecond = folder.getChildFile("Take.wav");
        AudioSource different;
        different.rate = source.rate;
        different.samples.makeCopyOf(source.samples);
        different.samples.applyGain(-1.f);
        if (first.getParentDirectory().createDirectory().failed() || second.getParentDirectory().createDirectory().failed() ||
            movedFirst.getParentDirectory().createDirectory().failed() || movedSecond.getParentDirectory().createDirectory().failed() ||
            writeAsset(source, first).isNotEmpty() || writeAsset(different, second).isNotEmpty())
            return 1258;
        {
            const auto editor = std::make_unique<Session>();
            if (editor->importAudio(first, 0).isNotEmpty() || editor->importAudio(second, 0.2).isNotEmpty() ||
                editor->saveProject(project, false).isNotEmpty())
                return 1258;
        }
        const auto beforeRelink = reopened.snapshot().front().source;
        if (!first.moveFileTo(movedFirst) || !second.moveFileTo(stagedSecond) ||
            !reopened.openProject(project, &missing, replacements).startsWith("One file matches multiple original recordings"))
            return 1259;
        const auto afterRelink = reopened.snapshot();
        if (afterRelink.empty() || afterRelink.front().source != beforeRelink)
            return 1259;
        PreparedProject bothRelinked;
        if (!stagedSecond.moveFileTo(movedSecond) || Session::prepareProject(project, bothRelinked, replacements).isNotEmpty())
            return 1260;
        const auto& clips = bothRelinked.arrangement.clips;
        if (!bothRelinked.info.relinkedAudio || clips.size() != 2 ||
            clips[0].source->backingFile != movedFirst || clips[1].source->backingFile != movedSecond ||
            clips[0].source->samples.getSample(0, 100) != -clips[1].source->samples.getSample(0, 100))
            return 1260;
    }
    {
        const auto originalClips = reopened.snapshot();
        const auto damaged = originalClips[0].source->backingFile;
        const auto id = originalClips[0].source->id;
        AudioSource replacement;
        replacement.rate = originalClips[0].source->rate;
        replacement.samples.setSize(1, 120);
        replacement.samples.clear();
        juce::MemoryBlock replacedBytes, remainingBytes;
        if (writeAsset(replacement, damaged).isNotEmpty() || !damaged.loadFileAsData(replacedBytes) ||
            !reopened.updateProjectSettings("Save after replacing a collected asset", false) ||
            reopened.saveProject(moved).isNotEmpty())
            return 151;
        const auto current = Session::projectAudioFiles(moved);
        const auto previous = Session::previousProjectFile(moved);
        const auto backup = Session::projectAudioFiles(previous);
        ProjectLoadInfo info;
        if (!current.contains(id) || current.at(id) == damaged || !backup.contains(id) || backup.at(id) != current.at(id) ||
            !damaged.loadFileAsData(remainingBytes) || replacedBytes != remainingBytes ||
            reopened.saveProject(moved).isNotEmpty() || Session::projectAudioFiles(moved) != current ||
            Session::projectAudioFiles(previous) != current ||
            reopened.openProject(previous, &info).isNotEmpty() || info.historyIncomplete ||
            reopened.openProject(moved, &info).isNotEmpty() || info.historyIncomplete ||
            reopened.snapshot()[0].source->samples.getSample(0, 100) != originalClips[0].source->samples.getSample(0, 100))
            return 152;
    }
    return 0;
}

int runProjectTest()
{
    const auto result = exerciseProjectRoundTrip();
    if (result != 0)
        std::fprintf(stderr, "Project round-trip check %d failed.\n", result);
    return result;
}
#endif
