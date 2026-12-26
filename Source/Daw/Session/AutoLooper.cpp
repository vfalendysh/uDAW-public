#include "../Session.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "SessionDetail.h"

#include <new>

using SessionDetail::toFrame;
using SessionDetail::fitsTempoMap;

juce::String Session::startAutoLooper(const RecordRoute& route, int countInBars, int bars, int passes)
{
    TimeRange range;
    {
        const std::scoped_lock lock(mutex);
        if (route.midi || bars < 1 || bars > 64)
            return "Choose an audio input and a loop from 1 to 64 bars.";
        if (passes < 1 || passes > maxAutoLoopPasses)
            return "Choose between one and five layers.";
        if (looperOnly && autoLooperTake.hasLoop && autoLooperTake.passes + passes > maxAutoLooperLayers)
            return "The looper has reached its layer limit.";
        const auto map = state.timing();
        const auto bar = std::floor(map.barAtTime(looperOnly ? 0.0 : frame / rate) + 1.0e-8);
        range = looperOnly && autoLooperTake.hasLoop ? autoLooperTake.range
                                                     : TimeRange{map.timeAtBar(bar), map.timeAtBar(bar + bars)};
        recordingLooperBars = looperOnly && autoLooperTake.hasLoop ? autoLooperTake.bars : bars;
    }
    return startRecording({route}, countInBars, range, passes);
}

juce::String Session::queueAutoLooperOverdub(const RecordRoute& route) try
{
    TimeRange range;
    double workingRate = 0, recordingRate = 0;
    int64_t bufferBudget = 0;
    bool resume = false;
    bool prepareMix = false;
    {
        const std::scoped_lock guard(mutex);
        if (!looperOnly) return "Open the Auto Looper to overdub.";
        resume = takes.empty();
        if (resume && autoLooperTake.passes >= maxAutoLooperLayers)
            return "The looper has reached its layer limit.";
        range = resume ? autoLooperTake.range : captureRange;
        if (!range.valid() || (resume && !autoLooperTake.hasLoop))
            return "Record a loop before overdubbing.";
        workingRate = rate;
        recordingRate = resume ? projectRates.recording : captureRate;
        prepareMix = overdubMix.layers.empty();
        bufferBudget = availableMemory();
        if (!resume && (!capturing || requestedStop >= 0 || autoLoopPasses == 0))
            return "Finish the current take first.";
        if (!resume)
        {
            const auto span = toFrame(range.end, rate) - captureStart;
            const auto position = backingOffset - captureStart;
            if (position < span * (continuingLooper ? 0 : autoLoopPasses) + performanceCountInFrames ||
                (!looperOverdubs.empty() && position < looperOverdubs.back().start + span))
                return "Wait for the current loop pass to finish.";
        }
    }
    const auto span = toFrame(range.end, workingRate) - toFrame(range.start, workingRate);
    const auto samples = toFrame((span + 1) / workingRate, recordingRate);
    const auto requiredBytes = samples * 2 * int64_t(sizeof(float)) +
        (prepareMix ? span * int64_t(2 * sizeof(float) + sizeof(uint16_t)) : 0);
    if (span <= 0 || samples <= 0 || requiredBytes > bufferBudget)
        return "The looper range exceeds the recording buffer.";
    AutoLooperOverdub overdub;
    AutoLooperMix mix;
    if (prepareMix) mix.prepare(static_cast<size_t>(span));
    for (auto& channel : overdub.samples)
        channel.resize(static_cast<size_t>(samples));
    if (resume)
        return startRecording({route}, 0, range, 1, &overdub, &mix);

    const std::scoped_lock guard(mutex);
    if (takes.empty() || !capturing || requestedStop >= 0 || autoLoopPasses == 0 ||
        workingRate != rate || recordingRate != captureRate)
        return "The recording changed before the overdub could start.";
    const auto elapsed = backingOffset - captureStart;
    const auto initialPasses = continuingLooper ? 0 : autoLoopPasses;
    if (elapsed < initialPasses * span + performanceCountInFrames ||
        (!looperOverdubs.empty() && elapsed < looperOverdubs.back().start + span))
        return "Wait for the current loop pass to finish.";
    if (autoLooperTake.passes * static_cast<int>(autoLooperTake.hasLoop) + initialPasses +
        static_cast<int>(looperOverdubs.size()) >= maxAutoLooperLayers)
        return "The looper has reached its layer limit.";
    overdub.start = ((elapsed + looperPhaseOffset) / span + 1) * span - looperPhaseOffset;
    if (overdub.start + span > std::min<int64_t>(captureCapacity, captureEnd - captureStart))
        return "The looper range exceeds the recording buffer.";
    if (overdubMix.layers.empty()) overdubMix = std::move(mix);
    while (finishedOverdubBuffers < looperOverdubs.size() &&
           looperOverdubs[finishedOverdubBuffers].mixedFrames == span)
    {
        for (auto& channel : looperOverdubs[finishedOverdubBuffers].samples)
            std::vector<float>().swap(channel);
        ++finishedOverdubBuffers;
    }
    looperOverdubs.push_back(std::move(overdub));
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate the recording buffer.";
}

Session::AutoLooperProgress Session::autoLooperProgress() const
{
    const std::scoped_lock lock(mutex);
    const auto withLevels = [this](AutoLooperProgress progress) {
        progress.busPeaks = looperBusPeaks;
        return progress;
    };
    if (autoLoopPasses == 0)
    {
        AutoLooperProgress progress;
        progress.hasLoop = autoLooperTake.hasLoop;
        progress.hasPerformance = autoLooperTake.hasPerformance;
        progress.recordedBars = autoLooperTake.bars;
        if (autoLooperPlaybackTime >= 0)
        {
            progress.phase = AutoLooperPhase::auditioning;
            progress.fraction = std::fmod(autoLooperPlaybackTime, autoLooperTake.range.length()) / autoLooperTake.range.length();
            progress.elapsed = autoLooperPlaybackTime;
            progress.playingPerformance = autoLooperPlaybackTime < autoLooperTake.performanceEnd;
        }
        return withLevels(progress);
    }
    if (!capturing || requestedStop >= 0) return {AutoLooperPhase::finishing};
    const auto previousLayers = looperOnly && autoLooperTake.hasLoop ? autoLooperTake.passes : 0;
    const auto totalPasses = previousLayers + autoLoopPasses;
    if (countInRemaining > 0)
        return {AutoLooperPhase::countIn, 1.0 - static_cast<double>(countInRemaining) / countInLength,
                countInRemaining / rate, 0, previousLayers + 1, totalPasses,
                1 + static_cast<int>(std::floor((countInLength - countInRemaining + 0.5) /
                                               (countInTempo.meter.beatSeconds(countInTempo.bpm) * rate)))};
    const auto duration = toFrame(captureRange.end, rate) - captureStart;
    const auto elapsed = std::max<int64_t>(0, backingOffset - captureStart);
    const auto map = state.timing();
    const auto firstBar = std::round(map.barAtTime(captureRange.start));
    const auto bars = std::round(map.barAtTime(captureRange.end)) - firstBar;
    const auto inLoop = map.barAtTime(captureRange.start + ((elapsed + looperPhaseOffset) % duration) / rate) - firstBar;
    const auto fraction = std::clamp(inLoop / bars, 0.0, 1.0);
    const auto& peaks = takes.front().peaks;
    const auto peak = std::max(peaks[0], peaks[1]);
    const auto performanceStart = duration * (continuingLooper ? 0 : autoLoopPasses);
    if (elapsed < performanceStart)
        return withLevels({AutoLooperPhase::recordingLoop, fraction, (elapsed % duration) / rate, peak,
                           previousLayers + static_cast<int>(elapsed / duration) + 1, totalPasses});
    const auto countInElapsed = elapsed - performanceStart;
    if (countInElapsed < performanceCountInFrames)
    {
        AutoLooperProgress progress {AutoLooperPhase::performanceCountIn, fraction, 0, 0, totalPasses, totalPasses};
        progress.hasLoop = true;
        progress.countInBeat = 1 + static_cast<int>(std::floor((countInElapsed + 0.5) /
            (countInTempo.meter.beatSeconds(countInTempo.bpm) * rate)));
        progress.performanceCountInFraction = static_cast<double>(countInElapsed) / performanceCountInFrames;
        return withLevels(progress);
    }
    const auto firstPerformance = performanceStart + performanceCountInFrames;
    AutoLooperProgress progress {AutoLooperPhase::recordingPerformance, fraction,
                                 (elapsed - firstPerformance) / rate, peak, totalPasses, totalPasses};
    progress.hasLoop = looperOnly && (autoLooperTake.hasLoop || elapsed >= duration);
    if (!looperOverdubs.empty())
    {
        const auto start = looperOverdubs.back().start;
        progress.overdubPending = elapsed < start;
        progress.overdubbing = elapsed >= start && elapsed < start + duration;
        progress.pass = previousLayers + (continuingLooper ? 0 : autoLoopPasses) + static_cast<int>(looperOverdubs.size());
        if (progress.overdubbing)
        {
            progress.phase = AutoLooperPhase::recordingLoop;
            progress.elapsed = (elapsed - start) / rate;
        }
        else
        {
            const auto size = looperOverdubs.size();
            const auto previousEnd = progress.overdubPending
                ? (size > 1 ? looperOverdubs[size - 2].start + duration : firstPerformance) : start + duration;
            progress.elapsed = (elapsed - previousEnd) / rate;
        }
    }
    return withLevels(progress);
}
TimeRange Session::activeLooperRange() const
{
    const std::scoped_lock guard(mutex);
    return loopOverdub || autoLoopPasses > 0 ? captureRange : TimeRange{};
}

juce::String Session::addAutoLooperToTracks(bool includeLoop, bool includePerformance, std::vector<int>& destinations,
                                          Session* destination, bool* unloadedInserts, bool updateProjectTempo)
{
    AutoLooperTake capturedTake;
    Track looperTrack;
    std::array<float, 2> gains;
    double looperTempo;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty()) return "Finish the current take first.";
        capturedTake = autoLooperTake;
        gains = looperGains;
        looperTempo = state.bpm;
        if (looperOnly && !state.tracks.empty()) looperTrack = state.tracks.front();
    }
    auto& target = destination ? *destination : *this;
    size_t firstTrack = 0;
    double targetRate = 0;
    uint64_t targetRevision = 0;
    {
        const std::scoped_lock guard(target.mutex);
        if (!target.takes.empty()) return "Finish the current take first.";
        firstTrack = target.state.tracks.size();
        targetRate = target.rate;
        targetRevision = target.state.revision;
    }
    const auto& [clips, drySources, region, passes, badge, hasLoop, hasPerformance, performanceEnd, bars, backingMix,
                 layerOffsets, performanceOffset] = capturedTake;
    const auto include = [&](const Clip& clip) { return clip.track < passes ? includeLoop : includePerformance; };
    const auto count = static_cast<size_t>(std::count_if(clips.begin(), clips.end(),
        [passes, includeLoop](const Clip& clip) { return includeLoop && clip.track < passes; }));
    std::array<bool, 2> performanceTypes {};
    if (includePerformance)
        for (const auto& clip : clips)
            if (clip.track >= passes)
                performanceTypes[drySources.contains(clip.source->id)] = true;
    const auto needed = count + performanceTypes[0] + performanceTypes[1];
    if (needed == 0) return "There are no Auto Looper takes to add.";
    if (firstTrack + needed > 64) return "The project does not have room for the selected takes.";
    if (!drySources.empty())
        for (auto& slot : looperTrack.plugins)
            if (slot.live)
                slot.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
    std::vector<Clip> kept;
    std::vector<Track> added;
    std::vector<int> indices;
    auto last = region.end;
    std::array<int, 2> performanceTrack {-1, -1};
    bool unloaded = false;
    if (includeLoop && includePerformance && hasPerformance)
        last = region.start + (looperOnly ? performanceOffset : passes * region.length()) + performanceEnd;
    for (auto clip : clips)
    {
        if (!include(clip)) continue;
        const bool backing = clip.track < passes;
        const auto dry = drySources.find(clip.source->id);
        const auto useDry = dry != drySources.end();
        if (useDry) clip.source = dry->second;
        if (looperOnly && includeLoop && includePerformance && hasPerformance)
        {
            const auto offset = backing ? layerOffsets[static_cast<size_t>(clip.track)] : performanceOffset;
            clip.start = clip.start - clip.track * region.length() + offset;
        }
        else if ((backing && !(includePerformance && hasPerformance)) || (!backing && destination && !includeLoop))
            clip.start = std::max(region.start, clip.start - clip.track * region.length());
        if (backing || performanceTrack[useDry] < 0)
        {
            clip.track = static_cast<int>(firstTrack + added.size());
            Track track = useDry ? looperTrack : Track{};
            track.id = juce::Uuid{};
            track.name = clip.source->name;
            if (!backing && !useDry && performanceTypes[1]) track.name += " (FX)";
            track.badge = backing ? TrackBadge::loop : TrackBadge::performance;
            track.colourIndex = clip.track;
            track.mix.gain = std::min(2.0f, track.mix.gain * gains[backing ? 0 : 1]);
            for (auto& slot : track.plugins)
            {
                if (slot.live)
                {
                    juce::String error;
                    slot.live = PluginRuntime::load(slot, targetRate, false, error);
                }
                unloaded |= !slot.live && !slot.bypassed;
            }
            added.push_back(std::move(track));
            indices.push_back(clip.track);
            if (!backing) performanceTrack[useDry] = clip.track;
        }
        else
            clip.track = performanceTrack[useDry];
        kept.push_back(clip);
        if (backing)
            for (auto start = clip.start + region.length(); start < last; start += region.length())
            {
                const auto duration = std::min(clip.duration(), last - start);
                if (duration <= 0.5 / targetRate) break;
                auto repeat = clip;
                repeat.start = start;
                repeat.out = repeat.in + duration;
                kept.push_back(std::move(repeat));
            }
    }
    const std::scoped_lock guard(target.mutex);
    if (!target.takes.empty()) return "Finish the current take first.";
    if (target.state.revision != targetRevision || target.rate != targetRate)
        return "The project changed before the takes could be added.";
    if (updateProjectTempo && target.state.bpm != looperTempo &&
        !fitsTempoMap(target.state, {looperTempo, target.state.signature, target.state.tempoChanges}))
        return "The loop tempo would put MIDI or a tempo change beyond the timeline.";
    if (destination)
        for (auto& clip : kept)
        {
            clip.start = target.frame / target.rate + std::max(0.0, clip.start - region.start);
            if (clip.end() > maxTime) return "The selected takes exceed the project time limit.";
        }
    if (!target.preparePastedAudio(kept)) return "The timeline or audio memory is full.";
    target.state.tracks.reserve(target.state.tracks.size() + added.size());
    target.state.clips.reserve(target.state.clips.size() + kept.size());
    target.checkpoint();
    if (updateProjectTempo) target.state.bpm = looperTempo;
    target.state.tracks.insert(target.state.tracks.end(), std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
    target.state.clips.insert(target.state.clips.end(), std::make_move_iterator(kept.begin()), std::make_move_iterator(kept.end()));
    target.resetMixer();
    if (!destination) target.autoLooperPlaybackTime = -1;
    if (unloadedInserts) *unloadedInserts = unloaded;
    destinations.swap(indices);
    return {};
}
