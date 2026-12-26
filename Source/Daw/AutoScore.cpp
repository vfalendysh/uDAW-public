#include "AutoScore.h"
#include "Session.h"

namespace studio
{
bool validAutoScore(const AutoScore& notes)
{
    if (notes.empty() || notes.size() > maximumScoreNotes) return false;
    double end = 0;
    for (const auto& note : notes)
    {
        if (!std::isfinite(note.start) || !std::isfinite(note.end) || note.start < end ||
            note.end <= note.start || note.end > Session::maxTime || note.pitch < 0 || note.pitch > 127) return false;
        end = note.end;
    }
    return true;
}

}

bool Session::setAutoScore(const juce::Uuid& id, std::shared_ptr<const studio::AutoScore> score, uint64_t revision)
{
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != revision || (score && !studio::validAutoScore(*score))) return false;
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& row) { return row.id == id; });
    if (track == state.tracks.end() || !track->acceptsAudio() || track->autoScore == score) return false;
    checkpoint();
    track->autoScore = std::move(score);
    track->autoScoreVisible = true;
    return true;
}

bool Session::setAutoScoreVisible(const juce::Uuid& id, bool visible)
{
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& row) { return row.id == id; });
    if (!takes.empty() || track == state.tracks.end() || !track->autoScore || track->autoScoreVisible == visible) return false;
    checkpoint(false);
    track->autoScoreVisible = visible;
    return true;
}
