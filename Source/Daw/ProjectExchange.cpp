#include "ProjectExchange.h"
#include "AudioFileFormats.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>
#if defined(UDAW_ENABLE_TESTS)
 #include <thread>
#endif

namespace
{
using juce::File;
using juce::String;
using juce::var;
using projectExchange::Format;
constexpr int maxManifestBytes = 16 * 1024 * 1024;
constexpr size_t maxTracks = 64, maxClips = 4096;

var object(std::initializer_list<std::pair<const char*, var>> properties)
{
    auto value = std::make_unique<juce::DynamicObject>();
    for (const auto& [key, entry] : properties) value->setProperty(key, entry);
    return var(value.release());
}

struct Workspace
{
    juce::TemporaryFile temporary {".udaw-exchange"};
    const File dir = temporary.getFile();
    ~Workspace() { dir.deleteRecursively(); }
};

File python()
{
    const auto configured = juce::SystemStats::getEnvironmentVariable("UDAW_PROJECT_EXCHANGE_PYTHON", {});
    if (File::isAbsolutePath(configured))
    {
        const File interpreter(configured);
        return interpreter.existsAsFile() ? interpreter : File{};
    }
    const juce::FileSearchPath paths(juce::SystemStats::getEnvironmentVariable("PATH", {}));
    for (int i = 0; i < paths.getNumPaths(); ++i)
    {
        const auto path = paths[i].getFullPathName();
        if (!File::isAbsolutePath(path)) continue;
        const auto candidate = paths[i].getChildFile(JUCE_WINDOWS ? "python.exe" : "python3");
        if (candidate.existsAsFile() && !candidate.getFullPathName().containsIgnoreCase("Microsoft\\WindowsApps"))
            return candidate;
    }
    return {};
}

const File& converterScript()
{
    static const auto helper = File::getSpecialLocation(File::currentExecutableFile).getSiblingFile("project-exchange.py");
    return helper;
}

bool exchangeCancelled(const std::atomic<bool>* cancel)
{
    return cancel && cancel->load(std::memory_order_relaxed);
}

constexpr auto cancelledMessage = "The project exchange operation was cancelled.";
struct ImportCancelled {};

String convert(const Workspace& work, Format format, const char* direction, const File& input, const File& output,
               const std::atomic<bool>* cancel, const File& helper = converterScript(), const File& exportTarget = {})
{
    if (exchangeCancelled(cancel)) return cancelledMessage;
    const auto executable = python();
    if (executable == File{}) return "Project exchange needs Python 3.11 or later.";
    if (!helper.existsAsFile()) return "The project exchange converter is missing from the uDAW installation.";
    const auto errorFile = work.dir.getChildFile("error.txt");
    juce::StringArray command {executable.getFullPathName(), "-P", helper.getFullPathName(), direction,
        projectExchange::extension(format), input.getFullPathName(), output.getFullPathName(), errorFile.getFullPathName()};
    if (exportTarget != File{}) command.add(exportTarget.getFullPathName());
    juce::ChildProcess process;
    if (!process.start(command, 0)) return "Could not start the project exchange converter.";
    const auto start = juce::Time::getMillisecondCounterHiRes();
    while (!process.waitForProcessToFinish(25))
    {
        const auto cancelled = exchangeCancelled(cancel);
        if (!cancelled && juce::Time::getMillisecondCounterHiRes() - start < 120000) continue;
        process.kill();
        if (!process.waitForProcessToFinish(1000))
            return "Could not stop the project exchange converter.";
        return cancelled ? cancelledMessage : "The project exchange converter timed out.";
    }
    if (exchangeCancelled(cancel)) return cancelledMessage;
    if (process.getExitCode() == 0 && output.existsAsFile()) return {};
    if (errorFile.existsAsFile() && errorFile.getSize() <= 8192)
    {
        const auto detail = errorFile.loadFileAsString().trim();
        if (detail.isNotEmpty()) return detail;
    }
    return "The project exchange converter could not complete the operation.";
}

bool createMediaDirectory(const File& dir, const File& root, std::vector<File>& published)
{
    if (dir == root) return true;
    if (!dir.isAChildOf(root) || dir.isSymbolicLink() ||
        !createMediaDirectory(dir.getParentDirectory(), root, published)) return false;
    if (dir.isDirectory()) return true;
    if (dir.createDirectory().failed()) return false;
    published.push_back(dir);
    return true;
}

String convertExport(const Workspace& work, Format format, const File& input, const File& output,
                     const std::atomic<bool>* cancel, const File& helper = converterScript())
{
    if (exchangeCancelled(cancel)) return cancelledMessage;
    const auto parent = output.getParentDirectory();
    const auto stage = parent.getChildFile(".udaw-exchange-" + juce::Uuid().toString());
    if (stage.createDirectory().failed()) return "Could not stage the project exchange output.";
    const auto cleanStage = juce::ScopeGuard{[&] { stage.deleteRecursively(); }};
    const auto stagedOutput = stage.getChildFile(output.getFileName());
    if (const auto error = convert(work, format, "export", input, stagedOutput, cancel, helper, output); error.isNotEmpty())
        return error;

    bool committed = false;
    std::vector<File> published;
    const auto undoPublication = juce::ScopeGuard{[&] {
        if (!committed)
            for (auto file = published.rbegin(); file != published.rend(); ++file) file->deleteFile();
    }};
    for (const auto& media : stage.findChildFiles(File::findFiles, true, "*.wav", File::FollowSymlinks::no))
    {
        if (exchangeCancelled(cancel)) return cancelledMessage;
        const auto target = parent.getChildFile(media.getRelativePathFrom(stage));
        if (target.exists() || target.isSymbolicLink() ||
            !createMediaDirectory(target.getParentDirectory(), parent, published) || !media.moveFileTo(target))
            return "Could not publish the project exchange audio.";
        published.push_back(target);
    }
    if (exchangeCancelled(cancel)) return cancelledMessage;
    committed = stagedOutput.replaceFileIn(output);
    return committed ? String{} : "Could not replace the project exchange destination.";
}

bool writeMedia(const AudioSource& audio, const File& file, const Clip& clip, bool pcm,
                const std::atomic<bool>* cancel = nullptr)
{
    auto output = std::make_unique<juce::FileOutputStream>(file, 0);
    if (!output->openedOk()) return false;
    auto* fileStream = output.get();
    std::unique_ptr<juce::OutputStream> stream(std::move(output));
    auto options = juce::AudioFormatWriterOptions{}.withSampleRate(audio.rate).withNumChannels(audio.channels())
        .withBitsPerSample(pcm ? 24 : 32).withSampleFormat(pcm
            ? juce::AudioFormatWriterOptions::SampleFormat::integral
            : juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto writer = juce::WavAudioFormat().createWriterFor(stream, options);
    if (!writer) return false;
    juce::AudioBuffer<float> samples(audio.channels(), 32768);
    const auto gain = clip.gain * (clip.invertedPolarity ? -1.f : 1.f);
    for (int start = 0; start < audio.frameCount();)
    {
        if (exchangeCancelled(cancel)) return false;
        const auto frames = std::min(samples.getNumSamples(), audio.frameCount() - start);
        if (!audio.readSamples(samples, 0, start, frames)) return false;
        if (gain != 1.f) samples.applyGain(0, frames, gain);
        if (!writer->writeFromAudioSampleBuffer(samples, 0, frames)) return false;
        start += frames;
    }
    return AudioFileFormats::finishWav(writer, *fileStream, audio.frameCount());
}

bool validTime(double value) { return std::isfinite(value) && value >= 0 && value <= Session::maxTime; }

String reserveExchangeAudio(const AudioSource& audio, int64_t& remaining)
{
    if (const auto validation = AudioFileFormats::validateLength(audio.frameCount(), audio.rate, audio.channels(), Session::memoryLimit);
        validation.isNotEmpty())
        return "Could not stage project exchange audio. " + validation;
    const auto bytes = static_cast<int64_t>(audio.frameCount()) * audio.channels() * static_cast<int64_t>(sizeof(float));
    if (bytes > remaining)
        return "The export exceeds uDAW's decoded-audio budget. Bounce or trim source audio before exporting.";
    remaining -= bytes;
    return {};
}
}

const char* projectExchange::name(Format format)
{
    switch (format)
    {
        case Format::aaf: return "AAF";
        case Format::otio: return "OpenTimelineIO";
        case Format::ardour: return "Ardour Session";
        default: return "DAWproject";
    }
}

const char* projectExchange::extension(Format format)
{
    switch (format)
    {
        case Format::aaf: return ".aaf";
        case Format::otio: return ".otio";
        case Format::ardour: return ".ardour";
        default: return dawProject::extension;
    }
}

std::optional<Format> projectExchange::fromFile(const File& file)
{
    for (const auto format : {Format::dawproject, Format::aaf, Format::otio, Format::ardour})
        if (file.hasFileExtension(extension(format))) return format;
    return {};
}

String Session::prepareTimelineProject(const File& file, PreparedProject& output, const ProjectLoadProgress& progress,
                                       const std::atomic<bool>* cancel) try
{
    if (exchangeCancelled(cancel)) return cancelledMessage;
    const auto format = projectExchange::fromFile(file);
    if (!format) return "Unsupported project exchange format.";
    if (*format == Format::dawproject) return prepareDawProject(file, output, progress);
    if (!file.existsAsFile()) return "The project exchange file could not be found.";
    if (progress) progress(ProjectLoadPhase::manifest, -1);
    const Workspace work;
    if (work.dir.createDirectory().failed()) return "Could not create a temporary project exchange folder.";
    const auto manifest = work.dir.getChildFile("timeline.json");
    if (const auto error = convert(work, *format, "import", file, manifest, cancel); error.isNotEmpty()) return error;
    if (manifest.getSize() > maxManifestBytes) return "The project exchange timeline is too large.";

    PreparedProject prepared;
    const auto tree = juce::JSON::parse(manifest);
    const auto tracksValue = tree.getProperty("tracks", {});
    const auto* tracks = tracksValue.getArray();
    const auto* parsed = tree.getDynamicObject();
    if (!parsed || !tracks || tracks->size() == 0 || tracks->size() > static_cast<int>(maxTracks))
        return "The project exchange file has no supported audio tracks or exceeds the track limit.";
    prepared.info.title = tree["title"].toString().substring(0, 120);
    if (prepared.info.title.isEmpty()) prepared.info.title = file.getFileNameWithoutExtension();
    const auto rate = static_cast<double>(tree.getProperty("rate", 48000));
    if (std::isfinite(rate) && rate >= 44100 && rate <= 192000 && ProjectAudioRates::supports(static_cast<int>(rate)))
        prepared.rates.working = static_cast<int>(rate);
    if (const auto* notes = tree["warnings"].getArray())
        for (const auto& note : *notes) prepared.info.exchangeWarnings.addIfNotAlreadyThere(note.toString().substring(0, 512));
    int64_t budget = memoryLimit;
    using Asset = std::tuple<File, int, int>;
    std::map<Asset, std::shared_ptr<const AudioSource>> sources;
    size_t clipCount = 0;
    for (const auto& row : *tracks)
    {
        const auto* clips = row["clips"].getArray();
        if (!clips) return "A project exchange track is missing its audio clips.";
        Track track;
        track.name = row["name"].toString().substring(0, 120).trim();
        if (track.name.isEmpty()) track.name = "Audio " + String(static_cast<int>(prepared.arrangement.tracks.size() + 1));
        const auto trackIndex = static_cast<int>(prepared.arrangement.tracks.size());
        prepared.arrangement.tracks.push_back(std::move(track));
        for (const auto& entry : *clips)
        {
            if (exchangeCancelled(cancel)) return cancelledMessage;
            if (++clipCount > maxClips) return "The project exchange file exceeds the audio clip limit.";
            const auto path = entry["path"].toString();
            if (!File::isAbsolutePath(path)) return "A project exchange clip has an unsupported media path.";
            const File media(path);
            int left = -1, right = -1;
            if (*format == Format::ardour)
            {
                const auto* mapping = entry["channelMap"].getArray();
                if (!mapping || mapping->isEmpty() || mapping->size() > 2 ||
                    !(*mapping)[0].isInt() || (mapping->size() == 2 && !(*mapping)[1].isInt()))
                    return "An Ardour region has an invalid audio channel mapping.";
                left = static_cast<int>((*mapping)[0]);
                right = mapping->size() == 2 ? static_cast<int>((*mapping)[1]) : -1;
                if (left < 0 || (mapping->size() == 2 && right < 0))
                    return "An Ardour region has an invalid audio channel mapping.";
            }
            auto& source = sources[{media, left, right}];
            if (!source)
            {
                if (progress) progress(ProjectLoadPhase::audio, -1);
                auto decoded = std::make_shared<AudioSource>();
                const auto checkCancelled = [cancel](double) {
                    if (exchangeCancelled(cancel)) throw ImportCancelled{};
                };
                if (const auto error = readAudio(media, budget, *decoded, checkCancelled); error.isNotEmpty())
                    return "Could not read project audio " + media.getFileName() + ". " + error;
                if (exchangeCancelled(cancel)) return cancelledMessage;
                const auto channels = decoded->channels();
                if (left >= channels || right >= channels)
                    return "An Ardour region selects an audio channel that does not exist.";
                const auto selected = right >= 0 ? 2 : 1;
                const auto remap = left >= 0 && (channels != selected || left != 0 || (selected == 2 && right != 1));
                if (remap)
                {
                    const auto frames = decoded->frameCount();
                    if (const auto error = AudioFileFormats::validateLength(frames, decoded->rate, selected, budget);
                        error.isNotEmpty())
                        return "Could not map Ardour project audio. " + error;
                    juce::AudioBuffer<float> reordered(selected, frames);
                    reordered.copyFrom(0, 0, decoded->samples, left, 0, frames);
                    if (selected == 2) reordered.copyFrom(1, 0, decoded->samples, right, 0, frames);
                    decoded->samples = std::move(reordered);
                    budget -= static_cast<int64_t>(frames) * (selected - channels) * static_cast<int64_t>(sizeof(float));
                    buildPeaks(*decoded);
                }
                if (!remap && !media.isAChildOf(work.dir)) prepared.info.audioFiles[decoded->id] = media;
                else
                {
                    decoded->backingFile = File{};
                    decoded->backingSize = 0;
                    decoded->backingModified = {};
                }
                source = std::move(decoded);
            }
            const auto position = static_cast<double>(entry.getProperty("position", -1.0));
            const auto start = static_cast<double>(entry.getProperty("start", -1.0));
            const auto length = static_cast<double>(entry.getProperty("duration", -1.0));
            if (!validTime(position) || !validTime(start) || !std::isfinite(length) || length <= 0 ||
                position + length > maxTime || start + length > source->duration() + 1.0 / source->rate)
                return "A project exchange clip has an invalid audio range.";
            Clip clip{source, position, start, std::min(start + length, source->duration())};
            if (clip.duration() <= 0) return "A project exchange clip has an empty audio range.";
            clip.track = trackIndex;
            clip.name = entry["name"].toString().substring(0, 120);
            clip.muted = static_cast<bool>(entry["muted"]);
            const auto gain = static_cast<double>(entry.getProperty("gain", 1.0));
            if (std::isfinite(gain))
            {
                clip.invertedPolarity = gain < 0;
                clip.gain = static_cast<float>(std::min(std::abs(gain), static_cast<double>(Clip::maxGain)));
            }
            prepared.arrangement.clips.push_back(std::move(clip));
        }
    }
    if (prepared.arrangement.clips.empty()) return "The project exchange file contains no supported audio clips.";
    if (exchangeCancelled(cancel)) return cancelledMessage;
    output = std::move(prepared);
    return {};
}
catch (const ImportCancelled&)
{
    return cancelledMessage;
}
catch (const std::exception&)
{
    return "Could not import the project exchange file.";
}

String projectExchange::write(const dawProject::Export& job, const File& output, juce::StringArray& warnings,
                              const std::atomic<bool>* cancel) try
{
    if (exchangeCancelled(cancel)) return cancelledMessage;
    const auto format = fromFile(output);
    if (!format || !output.getParentDirectory().isDirectory()) return "Choose a valid project exchange destination.";
    if (*format == Format::dawproject) return dawProject::write(job, output, warnings);
    const Workspace work;
    if (work.dir.createDirectory().failed()) return "Could not create a temporary project exchange folder.";
    juce::Array<var> tracks;
    int mediaNumber = 0, ardourRate = 0;
    bool omittedEdits = false, mutedAudio = false;
    using Asset = std::tuple<juce::Uuid, float, bool>;
    struct StagedAudio { File path; const Clip* clip; };
    std::map<Asset, StagedAudio> media;
    int64_t remainingAudio = Session::memoryLimit;
    for (size_t i = 0; i < job.project.tracks.size(); ++i)
    {
        const auto& track = job.project.tracks[i];
        if (track.isGroup) continue;
        juce::Array<var> clips;
        for (const auto& clip : job.project.clips)
        {
            if (clip.track != static_cast<int>(i) || clip.lane != (track.frozen ? Clip::frozenLane : 0)) continue;
            if (clip.loop || clip.compound || !clip.source)
            {
                warnings.addIfNotAlreadyThere("Looped and compound clips were left out. Bounce them to audio before export.");
                continue;
            }
            if (*format == Format::ardour)
            {
                const auto rate = juce::roundToInt(clip.source->rate);
                if (ardourRate != 0 && rate != ardourRate)
                    return "Ardour export needs audio at one sample rate. Bounce the mixed-rate clips to a common rate first.";
                ardourRate = rate;
            }
            if (++mediaNumber > static_cast<int>(maxClips)) return "The project exceeds the audio clip limit.";
            const auto muted = clip.muted || track.mix.muted;
            File path;
            if (*format != Format::aaf || !muted)
            {
                const auto key = Asset{clip.source->id, clip.gain, clip.invertedPolarity};
                const auto [asset, inserted] = media.try_emplace(key);
                if (inserted)
                {
                    if (*format != Format::ardour)
                    {
                        if (const auto error = reserveExchangeAudio(*clip.source, remainingAudio); error.isNotEmpty())
                            return error;
                    }
                    asset->second = {work.dir.getChildFile("Audio " + String(mediaNumber) + ".wav"), &clip};
                }
                path = asset->second.path;
            }
            clips.add(object({{"path", path.getFullPathName()}, {"name", clip.name.isNotEmpty() ? clip.name : clip.source->name},
                {"position", clip.start}, {"start", clip.in}, {"duration", clip.duration()}, {"muted", muted},
                {"mediaRate", clip.source->rate}, {"mediaLength", clip.source->duration()}, {"channels", clip.source->channels()}}));
            omittedEdits |= clip.fadeIn > 0 || clip.fadeOut > 0 || !clip.gainEnvelope.empty();
            mutedAudio |= muted;
        }
        if (!track.isMidi || !clips.isEmpty())
            tracks.add(object({{"name", track.name}, {"clips", var(std::move(clips))}}));
    }
    if (media.empty())
        return mutedAudio ? "The AAF export has no unmuted audio clips." : "The project has no supported audio clips to export.";
    for (const auto& [key, asset] : media)
        if (!writeMedia(*asset.clip->source, asset.path, *asset.clip, *format == Format::aaf, cancel))
            return exchangeCancelled(cancel) ? cancelledMessage : "Could not write an audio asset for the project exchange file.";
    if (omittedEdits) warnings.add("Clip fades and gain envelopes were left out of the audio timeline.");
    if (*format == Format::aaf && mutedAudio) warnings.add("Muted audio was exported as silence in the AAF timeline.");
    warnings.add("This export transfers audio clips and their placement. MIDI, plug-ins, routing, and automation stay in the uDAW project.");
    const auto manifest = work.dir.getChildFile("timeline.json");
    if (!manifest.replaceWithText(juce::JSON::toString(object({{"title", job.title}, {"rate", ardourRate > 0 ? ardourRate : 48000}, {"tracks", var(std::move(tracks))}}))))
        return "Could not stage the project exchange timeline.";
    return convertExport(work, *format, manifest, output, cancel);
}
catch (const std::exception&)
{
    return "Could not export the project exchange file.";
}

#if defined(UDAW_ENABLE_TESTS)
int runTimelineExchangeTest(Format format)
{
    const auto fail = [format](const String& message) {
        std::fprintf(stderr, "%s round trip: %s\n", projectExchange::name(format), message.toRawUTF8());
        return 1;
    };
    if (python() == File{}) return fail("set UDAW_PROJECT_EXCHANGE_PYTHON to Python 3.11 or later.");
    const Workspace work;
    if (work.dir.createDirectory().failed()) return fail("create fixture directory");
    const auto silentFailure = work.dir.getChildFile("silent-converter.py");
    if (!silentFailure.replaceWithText("import pathlib, sys\npathlib.Path(sys.argv[-1]).write_text('   ')\nsys.exit(1)\n"))
        return fail("create silent converter fixture");
    const auto report = convert(work, format, "import", work.dir.getChildFile("input"), work.dir.getChildFile("output"), nullptr, silentFailure);
    if (report != "The project exchange converter could not complete the operation.")
        return fail("report a converter failure with an empty diagnostic");
    if (format == Format::otio)
    {
        const auto delayed = work.dir.getChildFile("delayed-converter.py");
        if (!delayed.replaceWithText(
            "from pathlib import Path\nimport sys, time\n"
            "signal, output = map(Path, sys.argv[3:5])\n"
            "if sys.argv[1] == 'export': (output.parent / 'partial.wav').write_text('partial')\n"
            "signal.write_text('started')\n"
            "time.sleep(1.2)\n"
            "output.write_text('late output')\n"
            "signal.write_text('still running')\n"))
            return fail("create delayed converter fixture");
        const auto importOutput = work.dir.getChildFile("cancelled-import.json");
        const auto exportOutput = work.dir.getChildFile("cancelled-export.otio");
        if (!exportOutput.replaceWithText("previous export")) return fail("create existing exchange destination");
        for (const bool exporting : {false, true})
        {
            const auto signal = work.dir.getChildFile(exporting ? "export-started" : "import-started");
            std::atomic<bool> cancelled {false};
            bool started = false;
            const auto start = juce::Time::getMillisecondCounterHiRes();
            std::jthread requestCancellation([&] {
                while (!signal.existsAsFile() && juce::Time::getMillisecondCounterHiRes() - start < 4000)
                    juce::Thread::sleep(5);
                started = signal.existsAsFile();
                cancelled.store(true, std::memory_order_relaxed);
            });
            const auto result = exporting ? convertExport(work, format, signal, exportOutput, &cancelled, delayed)
                                          : convert(work, format, "import", signal, importOutput, &cancelled, delayed);
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - start;
            requestCancellation.join();
            if (!started || result != cancelledMessage || elapsed >= 2500)
                return fail("terminate a running converter promptly on cancellation");
        }
        juce::Thread::sleep(1300);
        if (importOutput.exists() || exportOutput.loadFileAsString() != "previous export" ||
            work.dir.getChildFile("import-started").loadFileAsString() != "started" ||
            work.dir.getChildFile("export-started").loadFileAsString() != "started" ||
            !work.dir.findChildFiles(File::findDirectories, false, ".udaw-exchange-*").isEmpty())
            return fail("leave the destination intact and terminate the converter without late writes");
    }
    dawProject::Export fixture;
    fixture.title = "Audio timeline";
    fixture.project.tracks.resize(2);
    fixture.project.tracks[0].name = "Rhythm guitar";
    fixture.project.tracks[1].name = "Lead guitar";
    const auto audio = std::make_shared<AudioSource>();
    audio->name = "Stereo source";
    audio->rate = 44100;
    audio->samples.setSize(2, 4410);
    if (format == Format::aaf || format == Format::otio)
    {
        int64_t remaining = 4410 * 2 * sizeof(float);
        if (reserveExchangeAudio(*audio, remaining).isNotEmpty() || remaining != 0 ||
            !reserveExchangeAudio(*audio, remaining).contains("decoded-audio budget") || remaining != 0)
            return fail("budget for decoded float samples rather than packed media");
    }
    for (int i = 0; i < 4410; ++i)
    {
        audio->samples.setSample(0, i, .2f + .01f * std::sin(i / 16.f));
        audio->samples.setSample(1, i, -.15f);
    }
    fixture.project.clips.push_back({audio, .02, .01, .06});
    fixture.project.clips.push_back({audio, .12, .03, .08});
    fixture.project.clips.push_back({audio, .05, .01, .06, .5f, false, 1});
    for (int i = 0; i < 3; ++i) fixture.project.clips[i].name = "Part " + String(i + 1);
    fixture.project.tracks[1].frozen = true;
    fixture.project.clips[2].lane = Clip::frozenLane;
    auto& inactiveTake = fixture.project.clips.emplace_back(Clip{audio, .02, 0, .05});
    inactiveTake.lane = 1;
    fixture.project.clips.push_back({audio, .05, 0, .05, 1, false, 1});
    const auto result = work.dir.getChildFile("Audio timeline" + String(projectExchange::extension(format)));
    juce::StringArray warnings;
    if (const auto error = projectExchange::write(fixture, result, warnings); error.isNotEmpty()) return fail(error);
    if (format == Format::ardour)
    {
        if (const auto error = projectExchange::write(fixture, result, warnings); error.isNotEmpty()) return fail(error);
        const auto mediaRoots = work.dir.getChildFile("interchange").findChildFiles(juce::File::findDirectories, false);
        if (mediaRoots.size() != 1) return fail("reuse the single Ardour media folder on repeated export");

        auto names = fixture;
        names.project.tracks.resize(5);
        const std::array labels {"Bass", "Bass (3)", "Bass", "Master", "Master audio"};
        for (size_t i = 0; i < labels.size(); ++i) names.project.tracks[i].name = labels[i];
        const auto collision = work.dir.getChildFile("Duplicate names.ardour");
        if (const auto error = projectExchange::write(names, collision, warnings); error.isNotEmpty()) return fail(error);
        const auto xml = juce::XmlDocument::parse(collision);
        const auto* routes = xml ? xml->getChildByName("Routes") : nullptr;
        if (!routes || routes->getNumChildElements() != 6) return fail("retain all Ardour routes");
        juce::StringArray routeNames, portNames;
        for (const auto* route : routes->getChildIterator())
        {
            routeNames.addIfNotAlreadyThere(route->getStringAttribute("name"));
            for (const auto* io : route->getChildWithTagNameIterator("IO"))
                for (const auto* port : io->getChildWithTagNameIterator("Port"))
                    portNames.addIfNotAlreadyThere(port->getStringAttribute("name"));
        }
        if (routeNames.size() != 6 || portNames.size() != 24) return fail("unique Ardour routes and ports");

        const auto mappingMedia = work.dir.getChildFile("Distinct channels.wav");
        const auto mappingFile = work.dir.getChildFile("Channel maps.ardour");
        if (!writeMedia(*audio, mappingMedia, fixture.project.clips.front(), false))
            return fail("write distinct Ardour channels");
        const auto mappingXml = R"xml(<Session name="Channel maps" sample-rate="44100">
  <Sources>
    <Source id="left" name="Distinct channels.wav" type="audio" channel="0"/>
    <Source id="right" name="Distinct channels.wav" type="audio" channel="1"/>
  </Sources>
  <Routes><Route name="Mappings" audio-playlist="audio"/></Routes>
  <Playlists><Playlist id="audio">
    <Region name="Left" channels="1" source-0="left" start="0" length="441@0"/>
    <Region name="Right" channels="1" source-0="right" start="0" length="441@441"/>
    <Region name="Reversed" channels="2" source-0="right" source-1="left" start="0" length="441@882"/>
  </Playlist></Playlists>
</Session>)xml";
        if (!mappingFile.replaceWithText(mappingXml)) return fail("write Ardour channel mappings");
        PreparedProject mapped;
        if (const auto error = Session::prepareTimelineProject(mappingFile, mapped); error.isNotEmpty()) return fail(error);
        const auto& mappedClips = mapped.arrangement.clips;
        if (mappedClips.size() != 3 || !mapped.info.audioFiles.empty())
            return fail("retain all remapped clips as decoded media");
        const auto contains = [](const Clip& clip, std::initializer_list<float> expected) {
            const auto channels = static_cast<int>(expected.size());
            if (clip.source->channels() != channels) return false;
            juce::AudioBuffer<float> sample(channels, 1);
            if (!clip.source->readSamples(sample, 0, 0, 1)) return false;
            int channel = 0;
            for (const auto value : expected)
                if (std::abs(sample.getSample(channel++, 0) - value) >= .0001f) return false;
            return true;
        };
        if (!contains(mappedClips[0], {.2f}) || !contains(mappedClips[1], {-.15f}) ||
            !contains(mappedClips[2], {-.15f, .2f}))
            return fail("preserve left-only, right-only, and reversed stereo samples");
        if (!mappingFile.replaceWithText(String(mappingXml).replace("channel=\"1\"", "channel=\"2\"")) ||
            !Session::prepareTimelineProject(mappingFile, mapped).contains("channel that does not exist") ||
            mapped.arrangement.clips.size() != 3)
            return fail("reject an unavailable source channel without replacing the prepared project");
    }
    PreparedProject invalid;
    invalid.info.title = "Keep";
    const auto bad = work.dir.getChildFile("Invalid" + String(projectExchange::extension(format)));
    if (!bad.replaceWithText("Not a project") || Session::prepareTimelineProject(bad, invalid).isEmpty() ||
        invalid.info.title != "Keep") return fail("reject malformed input without changing the current project");
    PreparedProject roundTrip;
    if (const auto error = Session::prepareTimelineProject(result, roundTrip); error.isNotEmpty()) return fail(error);
    const auto& tracks = roundTrip.arrangement.tracks;
    const auto& clips = roundTrip.arrangement.clips;
    if (tracks.size() != 2 || clips.size() != 3 || tracks[0].name != fixture.project.tracks[0].name ||
        tracks[1].name != fixture.project.tracks[1].name) return fail("preserve the audio tracks and clip count");
    for (size_t i = 0; i < clips.size(); ++i)
    {
        const auto& expected = fixture.project.clips[i];
        const auto& resolved = clips[i];
        if (resolved.track != expected.track || std::abs(resolved.start - expected.start) > 1.0 / 44100 ||
            std::abs(resolved.in - expected.in) > 1.0 / 44100 ||
            std::abs(resolved.duration() - expected.duration()) > 1.0 / 44100 ||
            resolved.source->channels() != 2 || resolved.source->rate != 44100)
            return fail("preserve source trims, gaps, and channel count");
        juce::AudioBuffer<float> sample(2, 1);
        if (!resolved.source->readSamples(sample, 0, 0, 1) ||
            std::abs(sample.getSample(0, 0) - .2f * expected.gain) > .0001f ||
            std::abs(sample.getSample(1, 0) + .15f * expected.gain) > .0001f)
            return fail("preserve the stereo audio and clip gain");
    }
    if (format == Format::otio)
    {
        const auto fixtureFile = work.dir.getChildFile("Stack range.otio");
        const auto timeline = juce::JSON::parse(result);
        auto* stack = timeline.getProperty("tracks", {}).getDynamicObject();
        if (stack == nullptr) return fail("read exported track stack");
        const auto time = [](double seconds) {
            return object({{"OTIO_SCHEMA", "RationalTime.1"}, {"value", seconds * 48000}, {"rate", 48000}});
        };
        stack->setProperty("source_range", object({{"OTIO_SCHEMA", "TimeRange.1"},
            {"start_time", time(.035)}, {"duration", time(.120)}}));
        if (!fixtureFile.replaceWithText(juce::JSON::toString(timeline))) return fail("write trimmed stack");
        PreparedProject trimmed;
        if (const auto error = Session::prepareTimelineProject(fixtureFile, trimmed); error.isNotEmpty()) return fail(error);
        const auto& trimmedClips = trimmed.arrangement.clips;
        if (trimmedClips.size() != 3) return fail("preserve intersecting stack clips");
        const auto matches = [](const Clip& clip, double start, double sourceStart, double length) {
            constexpr double tolerance = 1.0 / 44100;
            return std::abs(clip.start - start) < tolerance && std::abs(clip.in - sourceStart) < tolerance &&
                   std::abs(clip.duration() - length) < tolerance && !clip.muted;
        };
        if (!matches(trimmedClips[0], 0, .025, .035) || !matches(trimmedClips[1], .085, .03, .035) ||
            !matches(trimmedClips[2], .015, .01, .05))
            return fail("apply both trim boundaries and retain shared track offsets");

        // The first event on this track ends before the retained range.
        const auto offline = juce::JSON::parse(result);
        auto* parent = offline.getProperty("tracks", {}).getDynamicObject();
        if (!parent) return fail("read offline stack");
        const auto rows = parent->getProperty("children");
        if (!rows.isArray() || rows.size() < 1) return fail("read offline rows");
        const auto children = rows[0].getProperty("children", {});
        if (!children.isArray() || children.size() < 2) return fail("read offline clips");
        auto* prefix = children[1].getDynamicObject();
        if (!prefix) return fail("read prefix");
        prefix->setProperty("media_reference", object({{"OTIO_SCHEMA", "MissingReference.1"}}));
        const auto offlineRange = [&](double start) {
            parent->setProperty("source_range", object({{"OTIO_SCHEMA", "TimeRange.1"},
                {"start_time", time(start)}, {"duration", time(.05)}}));
            return fixtureFile.replaceWithText(juce::JSON::toString(offline));
        };
        PreparedProject retained;
        if (!offlineRange(.12) || Session::prepareTimelineProject(fixtureFile, retained).isNotEmpty() ||
            retained.arrangement.clips.size() != 1 || std::abs(retained.arrangement.clips.front().start) > .00001)
            return fail("ignore missing references only outside the retained interval");
        if (!offlineRange(.03) || Session::prepareTimelineProject(fixtureFile, retained).isEmpty())
            return fail("reject missing references in a partially retained clip");

        stack->setProperty("enabled", false);
        if (!fixtureFile.replaceWithText(juce::JSON::toString(timeline))) return fail("write disabled stack");
        PreparedProject disabled;
        if (const auto error = Session::prepareTimelineProject(fixtureFile, disabled); error.isNotEmpty()) return fail(error);
        if (disabled.arrangement.clips.size() != 3 ||
            std::any_of(disabled.arrangement.clips.begin(), disabled.arrangement.clips.end(),
                        [](const Clip& clip) { return !clip.muted; }))
            return fail("mute clips inside a disabled track stack");
    }
    if (format == Format::aaf)
    {
        auto highRate = std::make_shared<AudioSource>();
        highRate->name = "High-rate source";
        highRate->rate = 176400;
        highRate->samples.setSize(1, 176402);
        highRate->samples.clear();
        fixture.project.tracks.resize(1);
        fixture.project.clips = {{highRate, 0, 0, highRate->duration()}};
        const auto highRateFile = work.dir.getChildFile("High-rate round trip.aaf");
        if (const auto error = projectExchange::write(fixture, highRateFile, warnings); error.isNotEmpty()) return fail(error);
        PreparedProject highRateRoundTrip;
        if (const auto error = Session::prepareTimelineProject(highRateFile, highRateRoundTrip); error.isNotEmpty()) return fail(error);
        const auto& restored = highRateRoundTrip.arrangement.clips;
        if (restored.size() != 1 || restored.front().source->rate != highRate->rate ||
            restored.front().duration() > highRate->duration() ||
            highRate->duration() - restored.front().duration() >= 1.0 / 48000)
            return fail("bound the high-rate clip to its source on the AAF edit grid");
        fixture.project.clips.front().out = 1.0 / highRate->rate;
        juce::MemoryBlock original, unchanged;
        if (!highRateFile.loadFileAsData(original) ||
            !projectExchange::write(fixture, highRateFile, warnings).contains("one frame on the AAF edit grid") ||
            !highRateFile.loadFileAsData(unchanged) || original != unchanged)
            return fail("reject a clip that rounds to zero without replacing an existing AAF file");
    }
    if (format == Format::aaf || format == Format::otio)
    {
        fixture.project.tracks.resize(1);
        fixture.project.clips.assign(maxTracks + 1, Clip{audio, 0, 0, .05});
        juce::MemoryBlock original, after;
        if (!result.loadFileAsData(original) ||
            !projectExchange::write(fixture, result, warnings).contains("more than 64 audio tracks") ||
            !result.loadFileAsData(after) || after != original)
            return fail("reject excess overlap lanes before replacing the destination");
    }
    auto imported = std::make_unique<Session>();
    const auto native = work.dir.getChildFile("Native").getChildFile("Project.udaw");
    if (imported->installProject(std::move(roundTrip), true).isNotEmpty() ||
        imported->saveProject(native).isNotEmpty()) return fail("save the imported timeline as a native project");
    imported = std::make_unique<Session>();
    if (imported->openProject(native).isNotEmpty() || imported->snapshot().size() != 3)
        return fail("reopen the saved native project with its audio");
    std::fprintf(stderr, "%s round trip retained two audio tracks, three clips, stereo media, and source trims.\n",
        projectExchange::name(format));
    return 0;
}
#endif
