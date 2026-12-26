#include "../Session.h"
#include "../AudioFileFormats.h"
#include "../EditLockChecks.h"
#include "../Mixer.h"
#include "SessionDetail.h"

#include <iterator>
#include <limits>
#include <new>
#include <set>

using SessionDetail::nextTrackColour;

std::vector<int> Session::batchSampleMatches(const Arrangement& project, int anchor,
                                             const std::vector<int>& selection, BatchSampleScope scope)
{
    if (!juce::isPositiveAndBelow(anchor, static_cast<int>(project.clips.size())))
        return {};

    const auto& reference = project.clips[static_cast<size_t>(anchor)];
    const auto eligible = [&](int index) {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
            return false;
        const auto& clip = project.clips[static_cast<size_t>(index)];
        return clip.lane != Clip::frozenLane && (scope == BatchSampleScope::selectedClips ||
               (clip.track == reference.track && clip.source->id == reference.source->id));
    };

    std::vector<int> matches;
    if (scope == BatchSampleScope::selectedClips)
    {
        std::copy_if(selection.begin(), selection.end(), std::back_inserter(matches), eligible);
        std::sort(matches.begin(), matches.end());
        matches.erase(std::unique(matches.begin(), matches.end()), matches.end());
    }
    else
        for (size_t index = 0; index < project.clips.size(); ++index)
            if (eligible(static_cast<int>(index))) matches.push_back(static_cast<int>(index));

    return matches;
}

juce::String Session::applyBatchSample(const juce::File& file, const std::vector<int>& matches,
                                      BatchSampleAction action, uint64_t expectedRevision) try
{
    if (matches.empty()) return "Choose one or more matching audio clips.";
    if (file.getSize() > audioImportLimit) return "Choose an audio file up to 1 GiB on disk.";

    const auto layer = action == BatchSampleAction::newLayer;
    std::vector<Clip> updated;
    updated.reserve(matches.size());
    double longest = 0;
    int64_t available = 0;
    Track newTrack;
    double workingRate = 0;
    size_t trackCount = 0;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty()) return "Stop recording before changing project audio.";
        if (state.revision != expectedRevision) return "The project changed. Reopen the sample batch to preview the matches.";
        if (layer && state.tracks.size() >= 64) return "The project supports up to 64 tracks.";
        std::set<int> seen;
        for (const auto index : matches)
        {
            if (!juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size())) || !seen.insert(index).second)
                return "The previewed clips are unavailable.";
            const auto& clip = state.clips[static_cast<size_t>(index)];
            const auto& track = state.tracks[static_cast<size_t>(clip.track)];
            if (clip.lane == Clip::frozenLane) return "Choose an editable audio clip.";
            if (!layer && (track.frozen || !track.acceptsAudio() || studio::lockedClip(state, clip, false)))
                return "Unfreeze or unlock the affected clips and tracks before replacing their audio.";
            auto& replacement = updated.emplace_back(clip);
            longest = std::max(longest, clip.duration());
            if (layer)
            {
                replacement.track = static_cast<int>(state.tracks.size());
                replacement.lane = 0;
                replacement.editLock = EditLock::none;
                replacement.clipGroup = juce::Uuid::null();
                replacement.name.clear();
                replacement.starred = false;
            }
        }
        if (layer) newTrack.colourIndex = nextTrackColour(state.tracks);
        trackCount = state.tracks.size();
        workingRate = rate;
        available = availableMemory();
    }

    auto source = std::make_shared<AudioSource>();
    if (const auto error = readAudio(file, available, *source); error.isNotEmpty())
        return error;
    source->name = file.getFileNameWithoutExtension();
    source->backingFile = juce::File{};
    source->backingSize = 0;
    source->backingModified = juce::Time{};
    if (source->duration() + 1e-9 < longest)
    {
        const auto minimumFrames = std::ceil(longest * source->rate);
        if (minimumFrames > std::numeric_limits<int>::max())
            return "The sample with silence padding exceeds the project's audio memory budget.";
        const auto frames = static_cast<int>(minimumFrames);
        const auto decodedBytes = static_cast<int64_t>(source->frameCount()) * source->channels() * static_cast<int64_t>(sizeof(float));
        if (const auto error = AudioFileFormats::validateLength(frames, source->rate, source->channels(),
                                                                 available + decodedBytes); error.isNotEmpty())
            return error;
        source->samples.setSize(source->channels(), frames, true, true);
        source->format = "WAV";
        source->bitDepth = 32;
        source->floatingPoint = true;
        buildPeaks(*source);
    }
    for (auto& clip : updated)
    {
        clip.source = source;
        clip.out = clip.duration();
        clip.in = 0;
        clip.syncPoint.reset();
        clip.loop.reset();
        clip.offlineFx.reset();
        clip.processHistory.reset();
        clip.compound.reset();
        clip.compSource.reset();
    }

    newTrack.name = source->name;
    auto prepared = layer ? std::make_unique<Mixer>(workingRate, trackCount + 1) : nullptr;
    std::unique_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || rate != workingRate)
        return "The project changed while reading the audio file.";
    if (layer)
    {
        state.tracks.reserve(state.tracks.size() + 1);
        state.clips.reserve(state.clips.size() + updated.size());
    }
    checkpoint();
    if (layer)
    {
        state.tracks.push_back(std::move(newTrack));
        state.clips.insert(state.clips.end(), std::make_move_iterator(updated.begin()), std::make_move_iterator(updated.end()));
        auto retired = std::move(mixer);
        resetMixer(std::move(prepared));
        guard.unlock();
    }
    else
        for (size_t index = 0; index < matches.size(); ++index)
            state.clips[static_cast<size_t>(matches[index])] = std::move(updated[index]);
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate enough memory for the sample batch.";
}
