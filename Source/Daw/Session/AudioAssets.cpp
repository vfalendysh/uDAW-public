#include "../Session.h"
#include "../ClipAutomation.h"
#include "../Mixer.h"
#include "../AudioFileFormats.h"
#include "../ClipAudioAssets.h"
#include "../ClipLauncher.h"
#include "../ClipGrouping.h"
#include "../DiskRecording.h"
#include "../EditLockChecks.h"
#include "../SamplerZones.h"
#include "SessionDetail.h"

#include <map>
#include <new>
#include <set>

using SessionDetail::nextTrackColour;

namespace
{
int64_t bytes(const AudioSource& source)
{
    return static_cast<int64_t>(source.samples.getNumSamples()) *
           source.samples.getNumChannels() * static_cast<int64_t>(sizeof(float));
}
}

int AudioSource::frameCount() const { return disk ? disk->length() : samples.getNumSamples(); }
int AudioSource::channels() const { return disk ? disk->numChannels() : samples.getNumChannels(); }

bool AudioSource::readSamples(juce::AudioBuffer<float>& output, int destination, int from, int count) const
{
    if (disk) return disk->read(output, destination, from, count);
    for (int channel = 0; channel < std::min(output.getNumChannels(), channels()); ++channel)
        output.copyFrom(channel, destination, samples, channel, from, count);
    return true;
}

juce::String Session::readAudio(const juce::File& file, int64_t& available, AudioSource& source,
                                const std::function<void(double)>& progress) try
{
    if (!AudioFileFormats::canImport(file) || !file.existsAsFile())
        return "Choose a readable audio file in a supported format.";
    source.backingFile = file;
    source.backingSize = file.getSize();
    source.backingModified = file.getLastModificationTime();
    auto reader = DiskRecording::CheckedReader::open(file, false);
    if (!reader)
    {
        if (const auto error = AudioFileFormats::decodeFallback(file, available, source); error.isNotEmpty())
            return error;
        buildPeaks(source);
        available -= bytes(source);
        return {};
    }
    if (const auto error = AudioFileFormats::validateLength(reader->length(), reader->sampleRate(),
                                                            static_cast<int>(reader->channels()), available);
        error.isNotEmpty())
        return error;

    source.rate = reader->sampleRate();
    source.format = reader->format();
    source.bitDepth = source.format.containsIgnoreCase("Vorbis") ? 0 : static_cast<int>(reader->bitDepth());
    source.floatingPoint = reader->floatingPoint();
    const auto count = static_cast<int>(reader->length());
    if (source.format.startsWithIgnoreCase("WAV") && !reader->hasLastFrame())
        return "Could not decode " + file.getFileName() + ".";
    source.samples.setSize(static_cast<int>(reader->channels()), count);
    constexpr int readBlock = 65536;
    for (int offset = 0; offset < count;)
    {
        const auto size = std::min(readBlock, count - offset);
        if (!reader->read(source.samples, offset, offset, size))
            return "Could not decode " + file.getFileName() + ".";
        offset += size;
        if (progress && offset < count) progress(static_cast<double>(offset) / count);
    }

    buildPeaks(source);
    available -= bytes(source);
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate enough memory to load " + file.getFileName() + ".";
}

void Session::cacheDiskPeaks(const juce::File& file, const AudioSource& source)
{
    if (!source.disk || source.peaks.empty()) return;
    juce::TemporaryFile temporary(file.getSiblingFile(file.getFileName() + ".udawpeaks"));
    auto output = temporary.getFile().createOutputStream();
    if (!output || !output->writeInt(0x55445031) || !output->writeInt64(file.getSize()) ||
        !output->writeInt64(file.getLastModificationTime().toMilliseconds()) ||
        !output->writeInt(source.frameCount()) || !output->writeInt(static_cast<int>(source.peaks.size())))
        return;
    for (const auto& peak : source.peaks)
        for (size_t channel = 0; channel < 2; ++channel)
            if (!output->writeFloat(peak.low[channel]) || !output->writeFloat(peak.high[channel])) return;
    output->flush();
    if (output->getStatus().failed()) return;
    output.reset();
    temporary.overwriteTargetFileWithTemporary();
}

juce::String Session::reopenDiskAudio(const juce::File& file, AudioSource& source, const std::function<void(double)>& progress)
{
    source.disk = DiskRecording::open(file);
    if (!source.disk || !std::isfinite(source.disk->sampleRate()) || source.disk->sampleRate() <= 0 ||
        source.disk->length() / source.disk->sampleRate() > maxTime + 1)
        return "Could not reopen the disk-backed WAV.";
    source.backingFile = file;
    source.backingSize = file.getSize();
    source.backingModified = file.getLastModificationTime();
    source.rate = source.disk->sampleRate();
    source.bitDepth = source.disk->bitDepth();
    source.floatingPoint = source.disk->floatingPoint();

    const auto frames = source.frameCount();
    const auto bins = std::min(4096, frames);
    source.peaks.assign(static_cast<size_t>(bins), {});
    const auto sidecar = file.getSiblingFile(file.getFileName() + ".udawpeaks");
    if (auto input = sidecar.createInputStream(); input && input->getTotalLength() == 28 + static_cast<int64_t>(bins) * 16 &&
        input->readInt() == 0x55445031 && input->readInt64() == source.backingSize &&
        input->readInt64() == source.backingModified.toMilliseconds() && input->readInt() == frames && input->readInt() == bins)
    {
        for (auto& peak : source.peaks)
            for (size_t channel = 0; channel < 2; ++channel)
            {
                peak.low[channel] = input->readFloat();
                peak.high[channel] = input->readFloat();
            }
        return {};
    }

    juce::AudioBuffer<float> block(source.channels(), 65536);
    for (int bin = 0; bin < bins; ++bin)
    {
        auto offset = static_cast<int>(static_cast<int64_t>(bin) * frames / bins);
        const auto last = static_cast<int>(static_cast<int64_t>(bin + 1) * frames / bins);
        while (offset < last)
        {
            const auto count = std::min(block.getNumSamples(), last - offset);
            if (!source.readSamples(block, 0, offset, count)) return "Could not read the recorded WAV.";
            source.peaks[static_cast<size_t>(bin)].include(block, 0, count);
            offset += count;
        }
        if (progress && bin % 32 == 0) progress(static_cast<double>(bin) / bins);
    }
    cacheDiskPeaks(file, source);
    return {};
}

void Session::buildPeaks(AudioSource& source)
{
    const auto count = source.samples.getNumSamples();
    const auto bins = juce::jmin(4096, count);
    source.peaks.assign(static_cast<size_t>(bins), {});
    for (int bin = 0; bin < bins; ++bin)
    {
        const auto first = static_cast<int>(static_cast<int64_t>(bin) * count / bins);
        const auto last = static_cast<int>(static_cast<int64_t>(bin + 1) * count / bins);
        source.peaks[static_cast<size_t>(bin)].include(source.samples, first, last - first);
    }
}

int64_t Session::availableMemory(const Arrangement* adding) const
{
    std::set<const AudioSource*> seen;
    auto available = memoryLimit;
    const auto count = [&](const Arrangement& value) {
        const auto countClips = [&](const auto& clips) {
            for (const auto& clip : clips)
                studio::visitClipAudioAssets(clip, [&](const auto& source) {
                    if (seen.insert(source.get()).second) available -= bytes(*source);
                });
        };
        countClips(value.clips);
        studio::visitLauncherAudioAssets(value, [&](const auto& source) {
            if (seen.insert(source.get()).second) available -= bytes(*source);
        });
        for (const auto& [id, alternatives] : value.trackAlternatives)
            for (const auto& alternative : alternatives.stored) countClips(alternative.content->audio);
        for (const auto& track : value.tracks)
            if (track.sampleInstrument)
                studio::visitSamplerAudioAssets(*track.sampleInstrument, [&](const auto& source) {
                    if (seen.insert(source.get()).second) available -= bytes(*source);
                });
    };
    count(state);
    for (const auto& old : past) count(*old);
    for (const auto& next : future) count(*next);
    if (adding) count(*adding);
    const auto countTake = [&](const AutoLooperTake& take) {
        const auto countSource = [&](const auto& source) {
            if (seen.insert(source.get()).second) available -= bytes(*source);
        };
        for (const auto& clip : take.clips) countSource(clip.source);
        for (const auto& [_, source] : take.drySources) countSource(source);
        if (take.backingMix) countSource(take.backingMix->source);
    };
    countTake(autoLooperTake);
    if (originalAutoLooperTake) countTake(*originalAutoLooperTake);
    if (autoLooperOpeningTake) countTake(*autoLooperOpeningTake);
    if (liveAutoLooperMix && seen.insert(liveAutoLooperMix.get()).second) available -= bytes(*liveAutoLooperMix);
    return available;
}

juce::String Session::importAudio(const juce::File& file, double start)
{
    return editAudio(file, AudioEdit::import, -1, start);
}

juce::String Session::appendAudio(const juce::File& file, int track)
{
    return editAudio(file, AudioEdit::append, track, 0);
}

juce::String Session::replaceClipAudio(const juce::File& file, int clip)
{
    return editAudio(file, AudioEdit::replace, clip, 0);
}

juce::String Session::editAudio(const juce::File& file, AudioEdit operation, int index, double start)
{
    if (file.getSize() > audioImportLimit)
        return "Choose an audio file up to 1 GiB on disk.";
    int64_t available = 0;
    uint64_t revision = 0;
    Clip clip;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty())
            return "Stop recording before changing project audio.";
        if (operation == AudioEdit::import)
        {
            if (state.tracks.size() >= 64)
                return "The project supports up to 64 tracks.";
            clip.track = static_cast<int>(state.tracks.size());
            clip.start = start;
        }
        else if (operation == AudioEdit::append)
        {
            if (!juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())))
                return "The destination track is unavailable.";
            clip.track = index;
            for (const auto& previous : state.clips)
                if (previous.track == index && previous.lane == 0)
                    clip.start = std::max(clip.start, previous.end());
        }
        else
        {
            if (!juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size())))
                return "The clip to replace is unavailable.";
            clip = state.clips[static_cast<size_t>(index)];
        }
        if (operation != AudioEdit::import && state.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze this track before editing its audio.";
        if (operation != AudioEdit::import && studio::lockedClip(state, clip))
            return studio::unlockPositionMessage;
        if (operation != AudioEdit::import && !state.tracks[static_cast<size_t>(clip.track)].acceptsAudio())
            return "Choose an audio track for audio clips.";
        revision = state.revision;
        available = availableMemory();
    }
    auto source = std::make_shared<AudioSource>();
    if (const auto error = readAudio(file, available, *source); error.isNotEmpty())
        return error;
    const auto duration = source->duration();
    source->name = file.getFileNameWithoutExtension();
    source->externalFile = file;
    const auto preserveTrim = clip.source && !clip.loop && (clip.in > 0 || clip.out < clip.source->duration()) && clip.in < duration;
    clip.in = preserveTrim ? clip.in : 0;
    clip.out = preserveTrim ? std::min(clip.out, duration) : duration;
    clip.source = source;
    clip.syncPoint.reset();
    clip.loop.reset();
    clip.offlineFx.reset();
    clip.processHistory.reset();
    clip.compound.reset();
    clip.normalizeFades();
    if (clip.end() > maxTime)
        return "The clip would exceed the one-hour timeline.";

    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision)
        return "The project changed while reading the audio file.";
    checkpoint();
    if (operation == AudioEdit::import)
    {
        const auto colour = nextTrackColour(state.tracks);
        state.tracks.push_back({source->name, {}, {}, 0, {}});
        state.tracks.back().colourIndex = colour;
    }
    if (operation == AudioEdit::replace)
        state.clips[static_cast<size_t>(index)] = std::move(clip);
    else
        state.clips.push_back(std::move(clip));
    resetMixer();
    return {};
}

bool Session::preparePastedAudio(std::vector<Clip>& clips) const
{
    std::map<juce::Uuid, std::shared_ptr<const AudioSource>> known;
    const auto collectClip = [&](const Clip& clip) {
        studio::visitClipAudioAssets(clip, [&](const auto& source) { known.try_emplace(source->id, source); });
    };
    const auto collect = [&](const Arrangement& arrangement) {
        for (const auto& clip : arrangement.clips) collectClip(clip);
        studio::visitLauncherAudioAssets(arrangement, [&](const auto& source) { known.try_emplace(source->id, source); });
        for (const auto& [id, alternatives] : arrangement.trackAlternatives)
            for (const auto& alternative : alternatives.stored)
                for (const auto& clip : alternative.content->audio) collectClip(clip);
        for (const auto& track : arrangement.tracks)
            if (track.sampleInstrument)
                studio::visitSamplerAudioAssets(*track.sampleInstrument, [&](const auto& source) {
                    known.try_emplace(source->id, source);
                });
    };
    collect(state);
    for (const auto& snapshot : past) collect(*snapshot);
    for (const auto& snapshot : future) collect(*snapshot);
    for (const auto& clip : autoLooperTake.clips)
        known.try_emplace(clip.source->id, clip.source);

    auto available = availableMemory();
    const auto reuse = [&](std::shared_ptr<const AudioSource>& source) {
        const auto [existing, inserted] = known.try_emplace(source->id, source);
        if (inserted) available -= bytes(*source);
        source = existing->second;
    };
    const auto reuseProcessSource = [&](Clip& clip) {
        if (!clip.hasProcessHistory()) return;
        auto raw = clip.processHistory->original;
        reuse(raw);
        if (raw == clip.processHistory->original) return;
        auto history = std::make_shared<studio::ClipProcessHistory>(*clip.processHistory);
        history->original = std::move(raw);
        clip.processHistory = std::move(history);
    };
    const auto remap = [&](const auto& self, Clip& clip) -> bool {
        if (!clip.validSourceBounds()) return false;
        const auto original = clip.source;
        reuse(clip.source);
        reuseProcessSource(clip);
        if (clip.offlineFx)
        {
            auto dry = clip.offlineFx->dry;
            reuse(dry.source);
            reuseProcessSource(dry);
            auto previous = clip.offlineFx->beforeEdit;
            if (previous) reuse(previous);
            if (dry.source != clip.offlineFx->dry.source || dry.processHistory != clip.offlineFx->dry.processHistory || previous != clip.offlineFx->beforeEdit)
            {
                auto effects = std::make_shared<OfflineFxTake>(*clip.offlineFx);
                effects->dry = std::move(dry);
                effects->beforeEdit = std::move(previous);
                clip.offlineFx = std::move(effects);
            }
        }
        if (clip.compound)
        {
            auto events = clip.compound->events;
            for (auto& event : events)
                if (!self(self, event)) return false;
            if (events != clip.compound->events)
                clip.compound = std::make_shared<const CompoundAudioClip>(CompoundAudioClip{clip.compound->origin, std::move(events)});
        }
        return available >= 0 && (original == clip.source || clip.validSourceBounds());
    };
    return std::all_of(clips.begin(), clips.end(), [&](Clip& clip) { return remap(remap, clip); });
}

juce::String Session::pasteClip(Clip clip, int track, double start, int& index)
{
    std::vector<int> pasted;
    const auto error = pasteClips({std::move(clip)}, track, start, pasted);
    if (error.isEmpty())
        index = pasted.front();
    return error;
}

juce::String Session::pasteClips(std::vector<Clip> inserted, int track, double start, std::vector<int>& indices, bool fromSelection)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before pasting clips.";
    if (inserted.empty())
        return "Copy one or more clips first.";
    if (track < 0 || track > static_cast<int>(state.tracks.size()))
        return "Choose a destination track.";
    const auto firstTime = std::min_element(inserted.begin(), inserted.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; })->start;
    const auto firstTrack = std::min_element(inserted.begin(), inserted.end(), [](const Clip& a, const Clip& b) { return a.track < b.track; })->track;
    if (state.tracks.empty()) track = 0;
    auto requiredTracks = static_cast<int>(state.tracks.size());
    std::vector<std::pair<size_t, studio::ClipAutomationTransfer>> pendingAutomation;
    for (auto& clip : inserted)
    {
        const auto current = followClipAutomation && fromSelection &&
            std::find(state.clips.begin(), state.clips.end(), clip) != state.clips.end();
        const auto previous = current ? studio::clipAutomationSpan(state, clip) : AutomationClipSpan{};
        clip.start = start + (clip.start - firstTime);
        clip.track = track + (clip.track - firstTrack);
        clip.lane = 0;
        if (!std::isfinite(clip.start) || clip.start < 0 || clip.end() > maxTime || clip.track < 0 || clip.track >= 64)
            return "The pasted clips would exceed the timeline or track limit.";
        if (previous.interval.valid())
            pendingAutomation.push_back({static_cast<size_t>(clip.track),
                {previous.track, previous.interval, clip.start - previous.interval.start, false, true}});
        if (juce::isPositiveAndBelow(clip.track, static_cast<int>(state.tracks.size())))
        {
            const auto& target = state.tracks[static_cast<size_t>(clip.track)];
            if (target.frozen) return "Unfreeze the destination track before pasting.";
            if (target.editLock != EditLock::none) return studio::unlockPositionMessage;
            if (!target.acceptsAudio()) return "Choose an audio track for audio clips.";
        }
        requiredTracks = std::max(requiredTracks, clip.track + 1);
    }
    if (!preparePastedAudio(inserted))
        return "The copied audio is unavailable or exceeds the project's audio memory budget.";

    const bool newTracks = requiredTracks > static_cast<int>(state.tracks.size());
    std::vector<Track> plannedTracks;
    std::span<const Track> additional;
    if (newTracks)
    {
        plannedTracks = state.tracks;
        while (requiredTracks > static_cast<int>(plannedTracks.size()))
        {
            const auto colour = nextTrackColour(plannedTracks);
            plannedTracks.push_back({inserted.size() == 1 ? inserted.front().source->name :
                                     "Audio " + juce::String(static_cast<int>(plannedTracks.size()) + 1), {}, {}, 0, {}});
            plannedTracks.back().colourIndex = colour;
        }
        additional = std::span<const Track>{plannedTracks}.subspan(state.tracks.size());
    }
    std::vector<studio::ClipAutomationTransfer> transfers;
    for (auto& [destination, transfer] : pendingAutomation)
    {
        transfer.target = (newTracks ? plannedTracks : state.tracks)[destination].id;
        transfers.push_back(std::move(transfer));
    }
    auto automation = studio::stageClipAutomation(state, transfers, additional);
    if (!automation) return "The copied automation would exceed the lane point limit.";
    auto preparedMixer = newTracks ? std::make_unique<Mixer>(rate, plannedTracks.size()) : nullptr;
    state.clips.reserve(state.clips.size() + inserted.size());
    checkpoint();
    if (newTracks) state.tracks = std::move(plannedTracks);
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    if (newTracks) resetMixer(std::move(preparedMixer));
    std::map<juce::Uuid, juce::Uuid> groups;
    for (auto& clip : inserted)
    {
        studio::assignCopiedClipGroup(clip, groups);
        clip.editLock = EditLock::none;
        indices.push_back(static_cast<int>(state.clips.size()));
        state.clips.push_back(std::move(clip));
    }
    return {};
}

bool Session::prepareSamplerAudio(SampleInstrument& sample, std::vector<Clip>& clips) const
{
    if (!sample.valid()) return false;
    const auto first = clips.size();
    const juce::ScopeGuard restoreClips{[&] { clips.resize(first); }};
    studio::visitSamplerMedia(sample, [&](const SamplerMedia& media) {
        if (media.source) clips.push_back({media.source, 0, media.in, media.out});
    });
    if (sample.source) clips.push_back({sample.source, 0, sample.in, sample.out});
    if (!preparePastedAudio(clips)) return false;

    auto position = first;
    const auto remap = [&](SamplerMedia& media) {
        if (media.source) media.source = clips[position++].source;
    };
    if (sample.keyboard)
    {
        auto keyboard = *sample.keyboard;
        for (auto& zone : keyboard.zones) remap(zone);
        if (keyboard.zones != sample.keyboard->zones)
            sample.keyboard = std::make_shared<const SamplerKeyboardMap>(std::move(keyboard));
    }
    if (sample.padBank)
    {
        auto bank = *sample.padBank;
        for (auto& pad : bank.pads)
            if (pad.media) remap(*pad.media);
        if (bank != *sample.padBank)
            sample.padBank = std::make_shared<const SamplerPadBank>(std::move(bank));
    }
    if (sample.source) sample.source = clips[first].source;
    return sample.valid();
}

juce::String Session::pasteTrack(Track track, std::vector<Clip> clips, int index)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before pasting tracks.";
    if (state.tracks.size() >= 64)
        return "The project supports up to 64 tracks.";
    if (index < 0 || index > static_cast<int>(state.tracks.size()))
        return "The destination track position is unavailable.";
    const auto prepared = track.sampleInstrument ? prepareSamplerAudio(*track.sampleInstrument, clips) : preparePastedAudio(clips);
    if (!prepared)
        return "The copied audio is unavailable or exceeds the project's audio memory budget.";
    for (auto& send : track.sends)
        if (!send.bus.isNull() && std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& bus) {
                return bus.isGroup && bus.id == send.bus;
            }))
            send = {};
    if (std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& source) {
            return source.acceptsAudio() && source.id == track.dynamicsKey;
        }))
        track.dynamicsKey = juce::Uuid::null();
    std::vector<MidiClip> midiClips;
    if (track.isMidi)
        for (const auto& clip : state.midiClips)
            if (clip.track == track.id)
                midiClips.push_back(clip);
    if (state.midiClips.size() + midiClips.size() > 4096)
        return "The project has reached its MIDI clip limit.";

    checkpoint();
    track.id = juce::Uuid();
    for (auto& slot : track.plugins) slot.id = juce::Uuid{};
    for (auto& clip : midiClips)
    {
        clip.id = juce::Uuid();
        clip.track = track.id;
        state.midiClips.push_back(std::move(clip));
    }
    state.tracks.insert(state.tracks.begin() + index, std::move(track));
    for (auto& clip : state.clips)
        if (clip.track >= index) ++clip.track;
    for (auto& clip : clips)
    {
        clip.track = index;
        state.clips.push_back(std::move(clip));
    }
    resetMixer();
    return {};
}
