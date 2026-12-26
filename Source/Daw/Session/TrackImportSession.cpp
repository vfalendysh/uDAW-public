#include "../TrackImport.h"
#include "../Mixer.h"

juce::String Session::installTrackImport(studio::TrackImportResult&& imported) try
{
    auto& next = imported.arrangement;
    if (imported.inserted.empty() || next.tracks.size() > 64) return "There are no staged tracks to import.";
    auto preparedMixer = std::make_unique<Mixer>(imported.rate, next.tracks.size());
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != imported.revision || rate != imported.rate)
        return "The destination project changed. Open the track import again.";
    if (availableMemory(&next) < 0) return "The imported tracks exceed the available project audio memory.";
    checkpoint();
    next.revision = state.revision;
    state = std::move(next);
    resetMixer(std::move(preparedMixer));
    return {};
}
catch (const std::exception&) { return "Could not install the selected tracks."; }
