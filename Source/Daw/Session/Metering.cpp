#include "../Session.h"
#include "../Mixer.h"
#include "SessionDetail.h"

#include <set>

using SessionDetail::toFrame;

Meters Session::meters() const
{
    const std::scoped_lock guard(mutex);
    auto result = mixer->levels();
    collectStereoMeterModes(result.tracks);
    collectInputMeterLevels(result.tracks);
    return result;
}

void Session::collectStereoMeterModes(std::span<TrackLevels> levels) const
{
    for (size_t i = 0; i < state.tracks.size(); ++i)
        levels[i].stereo = !state.tracks[i].acceptsAudio() || state.tracks[i].stereoInput;
    for (const auto& clip : state.clips)
    {
        if (clip.source->channels() != 2)
            continue;
        const auto index = static_cast<size_t>(clip.track);
        const auto lane = state.tracks[index].frozen ? Clip::frozenLane : clip.track == auditionTrack ? auditionLane : 0;
        if (clip.lane == lane)
            levels[index].stereo = true;
    }
}

void Session::collectInputMeterLevels(std::span<TrackLevels> levels) const
{
    if (capturing)
        for (const auto& take : takes)
        {
            auto& level = levels[static_cast<size_t>(take.route.track)];
            level.peaks = take.peaks;
            if (!take.route.stereo)
                level.peaks[1] = level.peaks[0];
            if (take.route.stereo)
                level.stereo = true;
        }
    for (size_t i = 0; i < monitoring.size(); ++i)
    {
        const auto& route = monitoring[i];
        if (!route.meterInput || route.midi || !juce::isPositiveAndBelow(route.track, static_cast<int>(levels.size())))
            continue;
        const auto channels = monitorChannels[i];
        levels[static_cast<size_t>(route.track)] = {{monitorPeaks[channels[0]], monitorPeaks[channels[1]]}, route.stereo};
    }
}

void Session::publishMeterLevels()
{
    const std::unique_lock reader(meterReadMutex, std::try_to_lock);
    if (!reader.owns_lock()) return;
    auto& published = publishedMeters;
    published.count = state.tracks.size();
    auto tracks = std::span(published.tracks).first(published.count);
    if (!meterModesValid || meterModesRevision != state.revision ||
        meterModesAuditionTrack != auditionTrack || meterModesAuditionLane != auditionLane)
    {
        collectStereoMeterModes(tracks);
        for (size_t i = 0; i < tracks.size(); ++i) stereoMeterModes[i] = tracks[i].stereo;
        meterModesValid = true;
        meterModesRevision = state.revision;
        meterModesAuditionTrack = auditionTrack;
        meterModesAuditionLane = auditionLane;
    }
    for (size_t i = 0; i < tracks.size(); ++i) tracks[i].stereo = stereoMeterModes[i];
    mixer->copyLevels(tracks, published.master, published.clipped);
    collectInputMeterLevels(tracks);
    auto& previews = publishedRecordingPreviews;
    previews.count = 0;
    if (!looperOnly && capturing && countInRemaining == 0 && captured > 0)
    {
        const auto loopEnd = captureRange.valid() ? toFrame(captureRange.end, rate) : toFrame(maxTime, rate);
        const auto loopLength = loopEnd - captureStart;
        const auto range = [this](int64_t from, int64_t to) { return TimeRange{from / rate, to / rate}; };
        for (const auto& take : takes)
        {
            if (!take.aligned) continue;
            const auto& track = state.tracks[static_cast<size_t>(take.route.track)];
            const auto start = take.start + (take.route.midi ? 0 : toFrame(track.recordingOffset, rate));
            const auto begin = std::max<int64_t>(start, captureRange.valid() ? captureStart : 0);
            const auto count = requestedStop < 0 ? captured
                : std::clamp<int64_t>(requestedStop - take.start, 0, captured);
            const auto end = recordPasses ? start + count : std::min(start + count, loopEnd);
            if (end <= begin) continue;
            auto& preview = previews.tracks[previews.count++];
            preview = {};
            preview.track = take.route.track;
            preview.firstLane = take.previewFirstLane;
            preview.midi = take.route.midi;
            preview.peak = std::max(take.peaks[0], take.peaks[1]);
            if (!recordPasses || loopLength <= 0)
            {
                preview.first = range(begin, end);
                continue;
            }
            const auto within = (begin - captureStart) % loopLength;
            const auto firstFrames = std::min(end - begin, loopLength - within);
            const auto remaining = end - begin - firstFrames;
            preview.first = range(captureStart + within, captureStart + within + firstFrames);
            if (remaining > 0)
            {
                if (preview.firstLane == 0)
                {
                    preview.first = range(captureStart, loopEnd);
                    continue;
                }
                const auto room = Clip::maxTakeLane - preview.firstLane;
                preview.loop = range(captureStart, loopEnd);
                preview.completePasses = static_cast<int>(std::min<int64_t>(remaining / loopLength, room));
                if (preview.completePasses < room && remaining % loopLength != 0)
                    preview.tail = range(captureStart, captureStart + remaining % loopLength);
            }
        }
    }
    meterRefreshNeeded.store(false, std::memory_order_relaxed);
}

Meters Session::publishedMeterLevels(RecordingPreviews* previews)
{
    // A topology edit can precede the first device callback, or happen with no device open.
    if (meterRefreshNeeded.load(std::memory_order_relaxed))
    {
        const std::scoped_lock engine(mutex);
        if (meterRefreshNeeded.load(std::memory_order_relaxed))
            publishMeterLevels();
    }
    MeterFrame frameLevels;
    {
        const std::scoped_lock reader(meterReadMutex);
        frameLevels = publishedMeters;
        if (previews)
        {
            *previews = publishedRecordingPreviews;
            if (!captureClockActive.load(std::memory_order_relaxed)) previews->count = 0;
        }
    }
    return {std::vector<TrackLevels>(frameLevels.tracks.begin(), frameLevels.tracks.begin() + frameLevels.count),
            frameLevels.master, frameLevels.clipped};
}
void Session::clearPeak()
{
    const std::scoped_lock guard(mutex);
    mixer->clearPeak();
    const std::scoped_lock reader(meterReadMutex);
    publishedMeters.clipped = false;
}

void Session::enableMasterSpectrum(bool enabled)
{
    const std::scoped_lock guard(mutex);
    if (spectrumEnabled != enabled)
    {
        spectrumEnabled = enabled;
        spectrum.clear();
        resetMasterPeakHold();
        spectrumFrames = 0;
        const std::scoped_lock reader(spectrumReadMutex);
        *publishedSpectrum = {};
    }
}

MasterSpectrum::Snapshot Session::masterSpectrum() const
{
    const std::scoped_lock reader(spectrumReadMutex);
    auto snapshot = *publishedSpectrum;
    for (size_t lane = 0; lane < masterIntervalPeaks.size(); ++lane)
        snapshot.intervalPeaks[lane] = masterIntervalPeaks[lane].exchange(0, std::memory_order_relaxed);
    return snapshot;
}

void Session::resetMasterPeakHold()
{
    for (auto& peak : masterIntervalPeaks) peak.store(0, std::memory_order_relaxed);
}

void Session::setTrackSpectrumTargets(const std::set<juce::Uuid>& targets)
{
    decltype(publishedTrackSpectra) snapshots;
    snapshots.reserve(targets.size());
    for (const auto& id : targets) snapshots.emplace_back(id, MasterSpectrum::Snapshot{});
    const std::scoped_lock guard(mutex);
    trackSpectrumTargets = targets;
    for (size_t i = 0; i < state.tracks.size(); ++i)
        mixer->enableTrackSpectrum(i, targets.contains(state.tracks[i].id));
    const std::scoped_lock reader(trackSpectrumReadMutex);
    snapshots.swap(publishedTrackSpectra);
    trackSpectrumFrames = 0;
}

MasterSpectrum::Snapshot Session::trackSpectrum(const juce::Uuid& id) const
{
    if (!isPlaying() || captureClockActive.load(std::memory_order_relaxed)) return {};
    const std::scoped_lock reader(trackSpectrumReadMutex);
    const auto found = std::find_if(publishedTrackSpectra.begin(), publishedTrackSpectra.end(),
                                    [&id](const auto& entry) { return entry.first == id; });
    return found == publishedTrackSpectra.end() ? MasterSpectrum::Snapshot{} : found->second;
}

void Session::publishTrackSpectra(int frames)
{
    if ((trackSpectrumTargets.empty() && publishedAnalysis.empty()) || (!playing && !capturing))
    {
        trackSpectrumFrames = 0;
        return;
    }
    trackSpectrumFrames += frames;
    if (trackSpectrumFrames < deviceRate / 15.0) return;
    const std::unique_lock reader(trackSpectrumReadMutex, std::try_to_lock);
    if (!reader.owns_lock()) return;
    trackSpectrumFrames = 0;
    if (playing && !capturing)
        for (auto& [id, snapshot] : publishedTrackSpectra)
        {
            const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&id](const Track& item) { return item.id == id; });
            snapshot = track == state.tracks.end() ? MasterSpectrum::Snapshot{}
                : mixer->trackSpectrum(static_cast<size_t>(track - state.tracks.begin()));
        }
    for (auto& [id, snapshot] : publishedAnalysis)
    {
        const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&id](const Track& item) { return item.id == id; });
        if (id.isNull()) mixer->readTrackAnalysis(-1, snapshot);
        else if (track != state.tracks.end()) mixer->readTrackAnalysis(static_cast<int>(track - state.tracks.begin()), snapshot);
        else snapshot = {};
    }
}

void Session::setAnalysisTargets(const std::set<juce::Uuid>& targets, bool master)
{
    decltype(publishedAnalysis) snapshots;
    snapshots.reserve(targets.size() + (master ? 1 : 0));
    for (const auto& id : targets) snapshots.emplace_back(id, studio::TrackAnalysisSnapshot{});
    if (master) snapshots.emplace_back(juce::Uuid::null(), studio::TrackAnalysisSnapshot{});
    const std::scoped_lock guard(mutex);
    analysisTargets = targets;
    masterAnalysisTarget = master;
    for (size_t i = 0; i < state.tracks.size(); ++i)
        mixer->enableTrackAnalysis(static_cast<int>(i), targets.contains(state.tracks[i].id));
    mixer->enableTrackAnalysis(-1, master);
    const std::scoped_lock reader(trackSpectrumReadMutex);
    for (auto& entry : snapshots)
        if (const auto old = std::find_if(publishedAnalysis.begin(), publishedAnalysis.end(),
                [&](const auto& prior) { return prior.first == entry.first; }); old != publishedAnalysis.end())
            entry.second = old->second;
    snapshots.swap(publishedAnalysis);
}

studio::TrackAnalysisSnapshot Session::analysis(const juce::Uuid& id) const
{
    if (!isPlaying() && !captureClockActive.load(std::memory_order_relaxed)) return {};
    const std::scoped_lock reader(trackSpectrumReadMutex);
    const auto found = std::find_if(publishedAnalysis.begin(), publishedAnalysis.end(),
                                    [&id](const auto& entry) { return entry.first == id; });
    return found == publishedAnalysis.end() ? studio::TrackAnalysisSnapshot{} : found->second;
}

void Session::resetAnalysis(const juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&id](const Track& item) { return item.id == id; });
    if (id.isNull() || track != state.tracks.end())
        mixer->resetTrackAnalysis(id.isNull() ? -1 : static_cast<int>(track - state.tracks.begin()));
    const std::scoped_lock reader(trackSpectrumReadMutex);
    for (auto& [channel, snapshot] : publishedAnalysis)
        if (channel == id) snapshot = {};
}
