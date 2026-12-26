#include "ProjectInternal.h"
#include "PluginStateAssets.h"
#include "../../Shared/Ui/UiLanguage.h"
#include "../AudioFileFormats.h"
#include "../DiskRecording.h"
#include "../ProjectFiles.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace udaw::project
{
bool validAssetName(const juce::String& name)
{
    if (name.length() < 5 || name.length() > 255 || name.containsAnyOf("\"<>|:*?\\/") || name.startsWithChar(' ') ||
        !AudioFileFormats::canImport(juce::File::getCurrentWorkingDirectory().getChildFile(name)))
        return false;
    for (auto character : name)
        if (character < 32) return false;
    const auto stem = name.upToFirstOccurrenceOf(".", false, false).trimEnd().toUpperCase();
    return stem != "CON" && stem != "PRN" && stem != "AUX" && stem != "NUL" &&
           !(stem.length() == 4 && (stem.startsWith("COM") || stem.startsWith("LPT")) &&
             juce::CharacterFunctions::isDigit(stem[3]));
}

bool unchangedBackingFile(const AudioSource& source)
{
    const auto& file = source.backingFile;
    return file.existsAsFile() && file.getSize() == source.backingSize &&
           file.getLastModificationTime() == source.backingModified;
}

bool matchesCollectedAudio(const juce::File& file, const AudioSource& source)
{
    if (!file.existsAsFile()) return false;
    if (unchangedBackingFile(source) && (!source.disk || source.disk->hasCompleteBackingFile()))
    {
        std::error_code error;
        if (file == source.backingFile || (source.disk && std::filesystem::equivalent(
                std::filesystem::u8path(file.getFullPathName().toStdString()),
                std::filesystem::u8path(source.backingFile.getFullPathName().toStdString()), error)) ||
            file.hasIdenticalContentTo(source.backingFile))
            return true;
    }
    if (source.disk)
    {
        if (source.disk->hasCompleteBackingFile() && source.backingFile.exists()) return false;
        if (source.backingFile.exists() && !unchangedBackingFile(source)) return false;
        auto collected = DiskRecording::CheckedReader::open(file);
        if (!collected || collected->length() != source.frameCount() ||
            collected->channels() != static_cast<unsigned>(source.channels()) || collected->sampleRate() != source.rate)
            return false;
        constexpr int blockSize = 8192;
        juce::AudioBuffer<float> saved(source.channels(), blockSize), original(source.channels(), blockSize);
        for (int offset = 0; offset < source.frameCount();)
        {
            const auto count = std::min(blockSize, source.frameCount() - offset);
            if (!collected->read(saved, 0, offset, count) || !source.readSamples(original, 0, offset, count)) return false;
            for (int channel = 0; channel < source.channels(); ++channel)
                if (std::memcmp(saved.getReadPointer(channel), original.getReadPointer(channel),
                                static_cast<size_t>(count) * sizeof(float)) != 0)
                    return false;
            offset += count;
        }
        return true;
    }

    auto reader = DiskRecording::CheckedReader::open(file, false);
    if (!reader || reader->sampleRate() != source.rate || reader->channels() != static_cast<unsigned>(source.samples.getNumChannels()) ||
        reader->length() != source.samples.getNumSamples() ||
        (reader->format().startsWithIgnoreCase("WAV") && !reader->hasLastFrame()))
        return false;

    // A collected PCM WAV may differ from the working samples by rounding to its sample format.
    const auto tolerance = !reader->floatingPoint() && source.externalFile == juce::File{} &&
        source.format.startsWithIgnoreCase("WAV") && !source.floatingPoint &&
        reader->bitDepth() == static_cast<unsigned>(source.bitDepth) &&
        (source.bitDepth == 16 || source.bitDepth == 24) ? std::ldexp(1.0f, 1 - source.bitDepth) : 0.0f;
    constexpr int blockSize = 8192;
    juce::AudioBuffer<float> block(source.samples.getNumChannels(), blockSize);
    for (int offset = 0; offset < source.samples.getNumSamples();)
    {
        const auto count = std::min(blockSize, source.samples.getNumSamples() - offset);
        if (!reader->read(block, 0, offset, count)) return false;
        for (int channel = 0; channel < block.getNumChannels(); ++channel)
        {
            const auto* decoded = block.getReadPointer(channel);
            const auto* original = source.samples.getReadPointer(channel, offset);
            for (int i = 0; i < count; ++i)
            {
                const auto expected = tolerance > 0 ? std::clamp(original[i], -1.0f, 1.0f) : original[i];
                if (!(std::abs(decoded[i] - expected) <= tolerance)) return false;
            }
        }
        offset += count;
    }
    return true;
}

juce::String legacyAssetName(const juce::Uuid& id) { return id.toString() + ".wav"; }

juce::var readProjectManifest(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() > projectSizeLimit)
        return {};
    return juce::JSON::parse(file);
}

// A writer outside uDAW can edit any field without advancing saveStamp.
// Only the browser title may change independently of the editing session.
juce::String manifestStamp(const juce::String& contents, const juce::var& manifest)
{
    if (const auto* root = manifest.getDynamicObject())
    {
        juce::var content(new juce::DynamicObject);
        content.getDynamicObject()->getProperties() = root->getProperties();
        content.getDynamicObject()->removeProperty("title");
        const auto normalized = juce::JSON::toString(content, compactJson);
        return "content-" + juce::String::toHexString(normalized.hashCode64());
    }
    return "legacy-" + juce::String::toHexString(contents.hashCode64());
}

juce::String projectStamp(const juce::File& file, juce::var* parsed, juce::String* original)
{
    if (!file.exists()) return "missing";
    if (!file.existsAsFile() || file.getSize() > projectSizeLimit) return {};
    const auto contents = file.loadFileAsString();
    if (contents.isEmpty() && file.getSize() != 0) return {};
    const auto manifest = juce::JSON::parse(contents);
    if (parsed != nullptr) *parsed = manifest;
    if (original != nullptr) *original = contents;
    return manifestStamp(contents, manifest);
}

juce::File milestonesFolder(const juce::File& project)
{
    return project.getSiblingFile(project.getFileName() + ".milestones");
}

juce::File milestoneManifest(const juce::File& project, const juce::Uuid& id)
{
    const auto folder = milestonesFolder(project);
    const auto current = folder.getChildFile(id.toString() + studio::projectFiles::extension);
    const auto legacy = current.withFileExtension(studio::projectFiles::legacyExtension);
    return !current.existsAsFile() && legacy.existsAsFile() ? legacy : current;
}

std::optional<ProjectMilestone> readMilestone(const juce::File& file, const juce::var& manifest)
{
    const auto* project = manifest.getDynamicObject();
    const auto* metadata = project ? project->getProperty("milestone").getDynamicObject() : nullptr;
    if (metadata == nullptr) return {};
    const auto idText = file.getFileNameWithoutExtension();
    const juce::Uuid id(idText);
    const auto label = metadata->getProperty("name");
    const auto created = metadata->getProperty("createdAt");
    if (id.isNull() || id.toString() != idText || !label.isString() || label.toString().trim().isEmpty() || !created.isInt64())
        return {};
    ProjectMilestone result;
    result.id = id;
    result.name = label.toString().substring(0, 120);
    result.note = metadata->getProperty("note").toString().substring(0, 4096);
    result.createdAt = static_cast<int64_t>(created);
    const auto parentText = metadata->getProperty("parent").toString();
    const juce::Uuid parent(parentText);
    if (parent.toString() == parentText) result.parent = parent;
    if (const auto* tracks = project->getProperty("tracks").getArray()) result.tracks = tracks->size();
    if (const auto* clips = project->getProperty("clips").getArray()) result.audioClips = clips->size();
    if (const auto* clips = project->getProperty("midiClips").getArray()) result.midiClips = clips->size();
    return result;
}

juce::String audioLockName(const juce::File& folder)
{
    return "MyDawAudio-" + juce::String(folder.getFullPathName().toLowerCase().hashCode64());
}

void visitArrangementAudioRows(const juce::DynamicObject* arrangement, const AudioRowVisitor& visit, int depth)
{
    if (arrangement == nullptr) return;
    if (const auto* clips = arrangement->getProperty("clips").getArray())
        for (const auto& entry : *clips)
            if (auto* clip = entry.getDynamicObject())
            {
                visit(*clip);
                if (const auto* process = clip->getProperty("processHistory").getDynamicObject())
                    if (auto* original = process->getProperty("original").getDynamicObject()) visit(*original);
                if (depth < 3)
                    if (const auto* fx = clip->getProperty("offlineFx").getDynamicObject())
                        visitArrangementAudioRows(fx->getProperty("dry").getDynamicObject(), visit, depth + 1);
                if (depth < 2)
                    if (const auto* compound = clip->getProperty("compoundAudio").getDynamicObject())
                        visitArrangementAudioRows(compound->getProperty("events").getDynamicObject(), visit, depth + 1);
            }
    if (const auto* tracks = arrangement->getProperty("tracks").getArray())
        for (const auto& entry : *tracks)
            if (const auto* track = entry.getDynamicObject())
                if (auto* sampler = track->getProperty("sampler").getDynamicObject())
                {
                    const auto* slots = sampler->getProperty("pads").getArray();
                    if (slots == nullptr) slots = sampler->getProperty("zones").getArray();
                    if (slots)
                    {
                        for (const auto& slot : *slots)
                            if (auto* row = slot.getDynamicObject()) visit(*row);
                    }
                    else
                        visit(*sampler);
                }
    if (const auto* launcher = arrangement->getProperty("clipLauncher").getDynamicObject())
        if (const auto* sources = launcher->getProperty("sources").getArray())
            for (const auto& source : *sources)
                if (auto* row = source.getProperty("audio", {}).getDynamicObject()) visit(*row);
    if (depth == 0)
        if (const auto* alternatives = arrangement->getProperty("trackAlternatives").getArray())
            for (const auto& entry : *alternatives)
                if (const auto* track = entry.getDynamicObject())
                    if (const auto* choices = track->getProperty("stored").getArray())
                        for (const auto& choice : *choices)
                            if (const auto* alternative = choice.getDynamicObject())
                                visitArrangementAudioRows(alternative->getProperty("content").getDynamicObject(), visit, depth + 1);
}

void visitStoredAssets(const juce::var& json, const StoredAssetVisitor& visit)
{
    const auto readSource = [&](juce::DynamicObject& row) {
        if (row.hasProperty("externalAudio") || row.hasProperty("externalWav")) return;
        const auto idText = row.getProperty("source").toString();
        const juce::Uuid id(idText);
        if (id.isNull() || id.toString() != idText) return;
        const auto name = row.hasProperty("asset") ? row.getProperty("asset").toString() : legacyAssetName(id);
        if (validAssetName(name)) visit(row, id, name);
    };
    const auto* root = json.getDynamicObject();
    visitArrangementAudioRows(root, readSource);
    if (root != nullptr)
        if (const auto* history = root->getProperty("history").getDynamicObject())
            for (const auto* stack : {"undo", "redo"})
                if (const auto* entries = history->getProperty(stack).getArray())
                    for (const auto& entry : *entries)
                        visitArrangementAudioRows(entry.getDynamicObject(), readSource);
}

std::map<juce::Uuid, juce::String> storedAssets(const juce::var& json)
{
    std::map<juce::Uuid, juce::String> names;
    visitStoredAssets(json, [&](auto&, const auto& id, const auto& name) { names.try_emplace(id, name); });
    return names;
}

bool copyProjectFile(const juce::File& from, const juce::File& to, const std::function<bool()>& proceed)
{
    if (!proceed) return from.copyFileTo(to);
    juce::FileInputStream input(from);
    juce::FileOutputStream output(to);
    if (!input.openedOk() || !output.openedOk() || output.getPosition() != 0) return false;
    juce::MemoryBlock block(256 * 1024);
    const auto size = input.getTotalLength();
    while (input.getPosition() < size)
    {
        if (!proceed()) return false;
        const auto count = input.read(block.getData(), static_cast<int>(block.getSize()));
        if (count <= 0 || !output.write(block.getData(), static_cast<size_t>(count))) return false;
    }
    output.flush();
    return input.getStatus().wasOk() && output.getStatus().wasOk() && output.getPosition() == size && proceed();
}

juce::String copyMilestones(const juce::File& source, const juce::File& destination, std::vector<juce::File>& copied,
                            const std::function<bool()>& proceed)
{
    if (source == juce::File{}) return {};
    const auto files = milestonesFolder(source).findChildFiles(juce::File::findFiles, false, studio::projectFiles::filter);
    if (files.isEmpty()) return {};
    const auto folder = milestonesFolder(destination);
    if (folder.createDirectory().failed()) return "Could not create the milestone folder.";
    const auto copy = [&copied, &proceed](const juce::File& from, const juce::File& to) {
        if (std::find(copied.begin(), copied.end(), to) != copied.end()) return true;
        if (to.exists()) return from.hasIdenticalContentTo(to);
        juce::TemporaryFile temporary(to);
        if (!copyProjectFile(from, temporary.getFile(), proceed) || !temporary.overwriteTargetFileWithTemporary()) return false;
        copied.push_back(to);
        return true;
    };
    for (const auto& file : files)
    {
        if (proceed && !proceed()) return "Export cancelled.";
        const auto manifest = readProjectManifest(file);
        const auto milestone = readMilestone(file, manifest);
        if (!milestone) return "Could not read a project milestone: " + file.getFileName();
        if (static_cast<int>(manifest.getProperty("version", 0)) >= pluginAssetVersion &&
            !PluginStateAssets::copyMilestone(manifest, source.getSiblingFile("Audio"),
                                              destination.getSiblingFile("Audio"), copied, proceed))
            return studio::trf("Could not copy plug-in data for milestone {0}.", {milestone->name});
        for (const auto& [id, name] : storedAssets(manifest))
        {
            juce::ignoreUnused(id);
            if (!copy(source.getSiblingFile("Audio").getChildFile(name), destination.getSiblingFile("Audio").getChildFile(name)))
                return "Could not copy milestone audio: " + name;
        }
        if (!copy(file, folder.getChildFile(file.getFileName()))) return "Could not copy milestone: " + milestone->name;
    }
    return {};
}

bool writeManifest(const juce::File& file, const juce::String& text)
{
    const auto bytes = text.getNumBytesAsUTF8();
    {
        juce::FileOutputStream stream(file, 0);
        if (!stream.openedOk() || !stream.write(text.toRawUTF8(), bytes)) return false;
        stream.flush();
        if (stream.getStatus().failed()) return false;
    }
    return file.getSize() == static_cast<juce::int64>(bytes);
}

juce::String writeAsset(const AudioSource& source, const juce::File& destination, const std::function<bool()>& proceed)
{
    if (source.disk && source.backingFile.exists() && !unchangedBackingFile(source))
        return "The original recording for " + source.name + " changed on disk.";
    juce::TemporaryFile temporary(destination);
    auto output = std::make_unique<juce::FileOutputStream>(temporary.getFile(), 0);
    if (!output->openedOk()) return "Could not write project audio for " + source.name + ".";
    auto* fileStream = output.get();
    std::unique_ptr<juce::OutputStream> stream(std::move(output));
    // A missing disk-backed WAV can only be recovered through decoded samples.
    const auto pcm = !source.disk && source.externalFile == juce::File{} && source.format.startsWithIgnoreCase("WAV") &&
        !source.floatingPoint && (source.bitDepth == 16 || source.bitDepth == 24);
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(source.rate)
        .withNumChannels(source.channels()).withBitsPerSample(pcm ? source.bitDepth : 32)
        .withSampleFormat(pcm ? juce::AudioFormatWriterOptions::SampleFormat::integral
                              : juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor(stream, options);
    if (!writer)
        return "Could not write project audio for " + source.name + ".";
    constexpr int writeBlock = 65536;
    const auto frames = source.frameCount();
    juce::AudioBuffer<float> streamed;
    if (source.disk) streamed.setSize(source.channels(), std::min(frames, writeBlock));
    for (int offset = 0; offset < frames;)
    {
        if (proceed && !proceed()) return "Export cancelled.";
        const auto count = std::min(writeBlock, frames - offset);
        if (source.disk && !source.readSamples(streamed, 0, offset, count))
            return "Could not read the original recording for " + source.name + ".";
        if (!writer->writeFromAudioSampleBuffer(source.disk ? streamed : source.samples, source.disk ? 0 : offset, count))
            return "Could not write project audio for " + source.name + ".";
        offset += count;
    }
    if (!AudioFileFormats::finishWav(writer, *fileStream, frames))
        return "Could not write project audio for " + source.name + ".";
    return temporary.overwriteTargetFileWithTemporary() ? juce::String{} : "Could not store project audio for " + source.name + ".";
}
}
