#include "../StemSeparation.h"
#include "../EditLockChecks.h"
#include "../Mixer.h"

juce::String Session::commitSeparatedStems(int index, const Clip& original, uint64_t revision,
                                         std::span<const std::shared_ptr<const AudioSource>> audio,
                                         bool useStems, std::vector<juce::Uuid>& destinations)
{
    using namespace studio::stemSeparation;
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != revision || !juce::isPositiveAndBelow(index, state.clips.size()) ||
        state.clips[static_cast<size_t>(index)] != original)
        return "The project changed before the stems could be added.";
    if (!eligible(original) || !juce::isPositiveAndBelow(original.track, state.tracks.size()))
        return "The source clip is unavailable for stem separation.";
    const auto& track = state.tracks[static_cast<size_t>(original.track)];
    if (track.frozen || (useStems && studio::lockedClip(state, original, false)))
        return "Unlock the source clip or keep the original audible.";
    if (!supportedStemCount(audio.size()) || std::any_of(audio.begin(), audio.end(), [&](const auto& stem) {
            return !stem || stem->channels() != 2 || stem->rate != outputRate ||
                stem->frameCount() != static_cast<int64_t>(std::ceil(original.duration() * outputRate));
        }))
        return "The separated stems are incomplete or unaligned.";
    if (state.tracks.size() + audio.size() + 1 > 64) return "Make room for the stem tracks and their group.";
    auto copy = makeTracks(original, track, audio, useStems ? Commit::useStems : Commit::keepOriginal);
    if (availableMemory(&copy) < 0) return "The separated stems exceed available project audio memory.";
    const auto insertion = original.track + 1;
    TrackCopyMove moves;
    if (useStems)
    {
        auto muted = original;
        muted.muted = true;
        // insertTrackCopies expects replacement tracks in insertion-relative coordinates.
        muted.track -= insertion;
        moves.audio.emplace_back(index, std::move(muted));
    }
    return insertTrackCopies(std::move(copy), insertion, destinations, "", std::move(moves));
}
