#include "../Session.h"
#include "../Mixer.h"
#include "CaptureSpool.h"
#include "SessionDetail.h"

#include <exception>
#include <map>

using SessionDetail::toFrame;
using SessionDetail::autoLooperContinuationFrames;

juce::String Session::finishRecording(int& recordedTrack)
{
    std::vector<int> tracks;
    const auto error = finishRecording(tracks);
    recordedTrack = tracks.empty() ? -1 : tracks.front();
    return error;
}

double Session::recordingTimeRemaining() const
{
    const std::scoped_lock guard(mutex);
    const auto capacity = looperOnly && autoLoopPasses > 0
        ? std::min<int64_t>(captureCapacity, captureEnd - captureStart) : captureCapacity;
    return takes.empty() ? 0 : std::max<int64_t>(0, capacity - captured) / rate;
}

juce::String Session::finishRecording(std::vector<int>& recordedTracks, RecordingReport* report)
{
    bool ownsTake = false;
    const juce::ScopeGuard releaseTake{[&] {
        if (!ownsTake) return;
        std::vector<Take> retired;
        std::shared_ptr<const RecordingSurface> retiredSurface;
        const std::scoped_lock guard(mutex);
        // Cover early failures during finalization as well as normal stops.
        // Release the channel storage after leaving the callback mutex.
        captureClockActive.store(false, std::memory_order_release);
        retiredSurface = recordingSurface.exchange(nullptr, std::memory_order_acq_rel);
        retired.swap(takes);
        finishingRecording = false;
    }};
    RecordingReport ignored;
    auto* result = report != nullptr ? report : &ignored;
    juce::String error;
    try { error = finishRecordingImpl(recordedTracks, result, ownsTake); }
    catch (const std::exception&) { error = "Could not finalize the recording."; }
    if (!ownsTake) return error;
    if (error.isNotEmpty()) recordedTracks.clear();

    if (captured > 0)
        for (const auto& take : takes)
            for (const auto& spool : {take.spool, take.drySpool})
                if (spool && (error.isNotEmpty() || spool->needsRecovery()))
                    if (const auto file = spool->preserve(); file != juce::File{})
                        result->recoveredAudio.add(file.getFullPathName());
    return error;
}

juce::String Session::finishRecordingImpl(std::vector<int>& recordedTracks, RecordingReport* report, bool& ownsTake)
{
    auto& completed = takes;
    int count = 0;
    int64_t stopAt = -1, timelineEnd = 0, residentBudget = 0;
    double sampleRate = 0, workingRate = 0;
    TempoDisplay timingData;
    int bits = 32;
    bool repeated = false;
    bool overdubbing = false;
    bool asTake = false;
    int autoPasses = 0;
    int previousLayers = 0;
    bool resumedLooper = false;
    int64_t phaseOffset = 0, performanceLead = 0;
    std::vector<AutoLooperOverdub> punches;
    AutoLooperMix completedMix;
    std::shared_ptr<const AudioSource> completedLiveMix;
    TimeRange region;
    std::vector<Track> tracks;
    std::array<int, 64> takeLanes {};
    {
        const std::scoped_lock guard(mutex);
        if (takes.empty() || finishingRecording)
            return "There is no take to finish.";
        finishingRecording = ownsTake = true;
        playing = capturing = false;
        for (auto& take : takes) flushCaptureRateTail(take);
        looperClickSuppressed = false;
        looperBusPeaks = {};
        captureClockActive.store(false, std::memory_order_relaxed);
        countInRemaining = 0;
        publishPosition();
        for (const auto& [track, edit] : recordedPluginEdits) checkpointPluginEdit(track, edit);
        recordedPluginEdits.clear();
        if (report != nullptr) *report = recordingReport;
        count = captured;
        stopAt = requestedStop;
        timelineEnd = captureEnd;
        requestedStop = -1;
        sampleRate = captureRate;
        workingRate = rate;
        timingData.update(state.timing());
        bits = projectRates.recordingBits;
        repeated = recordPasses;
        asTake = std::exchange(recordInTakeLane, false);
        overdubbing = std::exchange(loopOverdub, false);
        autoPasses = std::exchange(autoLoopPasses, 0);
        performanceLead = std::exchange(performanceCountInFrames, 0);
        resumedLooper = std::exchange(continuingLooper, false);
        phaseOffset = std::exchange(looperPhaseOffset, 0);
        punches.swap(looperOverdubs);
        std::swap(completedMix, overdubMix);
        completedLiveMix.swap(liveAutoLooperMix);
        finishedOverdubBuffers = 0;
        if (looperOnly && autoLooperTake.hasLoop) previousLayers = autoLooperTake.passes;
        region = captureRange;
        tracks = state.tracks;
        residentBudget = availableMemory();
        for (const auto& clip : state.clips)
            takeLanes[static_cast<size_t>(clip.track)] = std::max(clip.lane, takeLanes[static_cast<size_t>(clip.track)]);
        for (const auto& clip : state.midiClips)
            if (clip.takeLane > 0)
                for (size_t row = 0; row < tracks.size(); ++row)
                    if (tracks[row].id == clip.track) takeLanes[row] = std::max(clip.takeLane, takeLanes[row]);
    }
    std::vector<Clip> clips;
    std::map<juce::Uuid, std::shared_ptr<const AudioSource>> drySources;
    std::vector<double> layerOffsets;
    int capturedLayers = 0;
    bool invalidMidiPattern = false;
    std::vector<MidiClip> patterns;
    const auto timing = timingData.map();
    int64_t decodedBytes = 0;
    for (const auto& take : completed)
        decodedBytes += toFrame(count / workingRate, sampleRate) * take.route.channels() * static_cast<int64_t>(sizeof(float));
    const auto useDisk = decodedBytes > std::min<int64_t>(residentBudget, 256LL << 20);
    for (auto& take : completed)
    {
        const auto available = take.route.isInternal() ? take.internalFrames : count;
        const auto end = stopAt < 0 ? available : static_cast<int>(juce::jlimit<int64_t>(0, available, stopAt - take.start));
        if (take.route.midi)
        {
            if (take.events.empty() || end <= 0)
                continue;
            const auto passLength = repeated ? std::max<int64_t>(1, toFrame(region.end, workingRate) - take.start) : end;
            auto& lane = takeLanes[static_cast<size_t>(take.route.track)];
            const auto startBeat = timing.midiQuarterAtTime(take.start / workingRate);
            std::map<std::pair<int, int>, juce::uint8> held;
            std::optional<MidiControllerChase> controllerState;
            if (repeated && !overdubbing) controllerState.emplace();
            const auto release = [&](const juce::MidiMessage& message) {
                if (message.isNoteOnOrOff())
                    held.erase({message.getChannel(), message.getNoteNumber()});
                else if (message.isAllNotesOff() || message.isAllSoundOff())
                    std::erase_if(held, [&](const auto& note) { return note.first.first == message.getChannel(); });
            };
            const auto processed = tracks[static_cast<size_t>(take.route.track)].midiProcessors.tap ==
                studio::MidiProcessorSettings::Tap::processed;
            if (processed)
                std::stable_sort(take.events.begin(), take.events.end(), [](const auto& a, const auto& b) {
                    return a.getTimeStamp() < b.getTimeStamp();
                });
            auto nextEvent = take.events.begin();
            for (int64_t offset = 0; offset < end && (!repeated || overdubbing || lane < Clip::maxTakeLane) &&
                 (nextEvent != take.events.end() || !held.empty()); offset += passLength)
            {
                const auto countInPass = std::min<int64_t>(passLength, end - offset);
                if (held.empty() && (nextEvent == take.events.end() || nextEvent->getTimeStamp() >= offset + countInPass))
                    continue;
                juce::MidiMessageSequence events;
                if (controllerState && offset > 0)
                    for (const auto& control : controllerState->collect())
                        events.addEvent(control.message());
                const auto carriedControls = static_cast<size_t>(events.getNumEvents());
                // Notes changed at the wrap belong to the new pass directly.
                for (auto boundary = nextEvent; boundary != take.events.end() && boundary->getTimeStamp() == offset; ++boundary)
                    release(*boundary);
                for (const auto& [key, velocity] : held)
                    events.addEvent(juce::MidiMessage::noteOn(key.first, key.second, velocity));
                while (nextEvent != take.events.end() && nextEvent->getTimeStamp() < offset + countInPass)
                {
                    auto event = *nextEvent++;
                    if (event.isNoteOn())
                        held[{event.getChannel(), event.getNoteNumber()}] = event.getVelocity();
                    else
                        release(event);
                    if (controllerState && MidiControl::accepts(event))
                        controllerState->add(MidiControl::fromMessage(event, event.getTimeStamp()));
                    event.setTimeStamp(timing.midiQuarterAtTime((take.start + event.getTimeStamp() - offset) / workingRate) - startBeat);
                    events.addEvent(event);
                }
                events.updateMatchedPairs();
                const auto beats = timing.midiQuarterAtTime((take.start + countInPass) / workingRate) - startBeat;
                auto pattern = MidiPattern::fromMessages(events, 1.0, beats);
                pattern.beats = std::max(MidiPattern::minimumLength, beats);
                for (auto& note : pattern.notes)
                {
                    note.length = std::min(note.length, pattern.beats - note.beat);
                    note.processed = processed;
                }
                std::erase_if(pattern.notes, [](const MidiNote& note) { return note.length < MidiPattern::minimumLength; });
                std::erase_if(pattern.controls, [&](const MidiControl& control) { return control.beat >= pattern.beats; });
                if (pattern.notes.empty() && pattern.controls.size() <= carriedControls)
                    continue;
                if (!pattern.valid())
                {
                    invalidMidiPattern = true;
                    continue;
                }
                const auto length = pattern.beats;
                patterns.push_back({juce::Uuid{}, tracks[static_cast<size_t>(take.route.track)].id, "MIDI Take",
                                    startBeat, length, std::make_shared<const MidiPattern>(std::move(pattern))});
                if ((repeated || asTake) && !overdubbing)
                {
                    patterns.back().takeLane = ++lane;
                    patterns.back().name += " " + juce::String(lane);
                }
                if (!repeated)
                    break;
            }
            if (std::any_of(patterns.begin(), patterns.end(), [&](const MidiClip& clip) {
                    return clip.track == tracks[static_cast<size_t>(take.route.track)].id;
                }))
                recordedTracks.push_back(take.route.track);
            continue;
        }
        const auto& track = tracks[static_cast<size_t>(take.route.track)];
        const auto start = take.start + toFrame(track.recordingOffset, workingRate);
        const auto earliest = region.valid() ? toFrame(region.start, workingRate) : 0;
        const auto skip = static_cast<int>(juce::jlimit<int64_t>(0, end, earliest - start));
        if (!take.aligned || end <= skip)
            continue;
        const auto latest = looperOnly && autoPasses > 0 ? timelineEnd
                          : !region.valid() || autoPasses > 0 ? toFrame(maxTime, workingRate)
                          : repeated ? start + end : toFrame(region.end, workingRate);
        const auto usableEnd = static_cast<int>(std::min<int64_t>(end, latest - start));
        if (usableEnd <= skip)
            continue;
        const auto firstSample = static_cast<int>(toFrame(skip / workingRate, sampleRate));
        auto lastSample = static_cast<int>(toFrame(usableEnd / workingRate, sampleRate));
        auto reader = take.spool ? take.spool->finish() : nullptr;
        juce::int64 readableFrames = 0;
        if (take.spool)
        {
            if (reader) readableFrames = reader->readableLength();
            if (readableFrames < lastSample || take.spool->writeFailed())
            {
                take.spool->markForRecovery();
                report->end = RecordingEnd::diskSlow;
            }
            if (!reader) continue;
            lastSample = static_cast<int>(std::min<int64_t>(lastSample, readableFrames));
        }
        if (lastSample <= firstSample)
            continue;
        if ((useDisk || take.route.isInternal()) && take.canKeepOnDisk && take.spool)
        {
            auto source = std::make_shared<AudioSource>();
            source->disk = take.spool->reopenDisk(static_cast<int>(readableFrames));
            if (!source->disk)
            {
                take.spool->markForRecovery();
                if (report) report->end = RecordingEnd::diskSlow;
                continue;
            }
            source->temporaryRecording = true;
            source->name = "Take";
            source->rate = sampleRate;
            source->backingFile = take.spool->path();
            source->backingSize = source->backingFile.getSize();
            source->backingModified = source->backingFile.getLastModificationTime();
            source->peaks = take.spool->waveform(static_cast<int>(readableFrames));
            Clip clip {source, (start + skip) / workingRate, firstSample / sampleRate,
                std::min(lastSample / sampleRate, firstSample / sampleRate + (usableEnd - skip) / workingRate),
                1, false, take.route.track};
            if (asTake) clip.lane = ++takeLanes[static_cast<size_t>(take.route.track)];
            clips.push_back(std::move(clip));
            recordedTracks.push_back(take.route.track);
            continue;
        }
        auto dryReader = take.drySpool && !take.dryOmitted ? take.drySpool->finish() : nullptr;
        if (take.dryOmitted || (take.drySpool && (!dryReader || take.drySpool->writeFailed())))
        {
            if (take.drySpool) take.drySpool->markForRecovery();
            report->dryAudioOmitted = true;
            dryReader.reset();
        }
        const auto readPart = [&](const juce::String& name, int from, int to) -> std::shared_ptr<AudioSource> {
            if (to <= from) return {};
            auto source = std::make_shared<AudioSource>();
            source->name = name;
            source->rate = sampleRate;
            source->bitDepth = bits;
            source->floatingPoint = bits == 32;
            const auto printed = looperOnly && autoPasses > 0;
            const auto channels = printed ? 2 : take.route.channels();
            source->samples.setSize(channels, to - from);
            if (reader && !reader->read(source->samples, 0, from, to - from))
            {
                take.spool->markForRecovery();
                if (report) report->end = RecordingEnd::diskSlow;
                return {};
            }
            for (int lane = 0; lane < channels && !printed; ++lane)
            {
                if (!reader) source->samples.copyFrom(lane, 0, take.samples[lane].data() + from, to - from);
                if (const auto effect = track.recordedInputEffect(); effect != InputEffect::none || bits != 32)
                {
                    auto* samples = source->samples.getWritePointer(lane);
                    std::transform(samples, samples + source->samples.getNumSamples(), samples, [effect, bits](float sample) {
                        const auto result = applyInputEffect(effect, sample);
                        return bits == 32 ? result : std::clamp(result, -1.0f, 1.0f);
                    });
                }
            }
            buildPeaks(*source);
            return source;
        };
        if (autoPasses > 0)
        {
            const auto loopLength = toFrame(region.end, workingRate) - earliest;
            const auto recordedEnd = std::min(start + usableEnd, start + toFrame(lastSample / sampleRate, workingRate));
            const auto beginning = start + skip;
            const auto sampleAt = [&](int64_t at) {
                return static_cast<int>(juce::jlimit<int64_t>(firstSample, lastSample,
                    toFrame((at - start) / workingRate, sampleRate)));
            };
            const auto initialPasses = resumedLooper ? 0 : autoPasses;
            const auto append = [&](int64_t from, int64_t to, int64_t origin, int layer, const juce::String& name)
            {
                from = std::max(beginning, from);
                to = std::min(recordedEnd, to);
                if (to <= from) return false;
                if (auto source = readPart(name, sampleAt(from), sampleAt(to)))
                {
                    if (dryReader)
                    {
                        auto dry = std::make_shared<AudioSource>();
                        dry->name = name;
                        dry->rate = sampleRate;
                        dry->bitDepth = bits;
                        dry->floatingPoint = bits == 32;
                        const auto size = source->samples.getNumSamples();
                        dry->samples.setSize(take.route.channels(), size);
                        dry->samples.clear();
                        // The preview has insert latency. The dry input shares the capture clock without that delay.
                        const auto rawStart = toFrame((from - start - take.printedLatency) / workingRate, sampleRate);
                        const auto readFrom = std::max<int64_t>(0, rawStart);
                        const auto readTo = rawStart + size;
                        if (readTo > dryReader->length() ||
                            (readTo > readFrom && !dryReader->read(dry->samples,
                                static_cast<int>(readFrom - rawStart), readFrom, static_cast<int>(readTo - readFrom))))
                        {
                            take.drySpool->markForRecovery();
                            report->dryAudioOmitted = true;
                        }
                        else
                        {
                            buildPeaks(*dry);
                            drySources.emplace(source->id, std::move(dry));
                        }
                    }
                    clips.push_back({source, (from - origin) / workingRate, 0,
                        std::min(source->duration(), (to - from) / workingRate), 1, false, layer});
                    return true;
                }
                return false;
            };
            const auto layerName = [&] {
                const auto layer = previousLayers + capturedLayers;
                return layer == 0 ? juce::String("Loop") : "Overdub " + juce::String(layer);
            };
            for (int pass = 0; pass < initialPasses; ++pass)
                if (append(earliest + pass * loopLength, earliest + (pass + 1) * loopLength,
                           looperOnly ? pass * loopLength : 0, looperOnly ? capturedLayers : pass, layerName()))
                {
                    ++capturedLayers;
                    if (looperOnly) layerOffsets.push_back(pass * loopLength / workingRate);
                }

            const auto performanceStart = earliest + initialPasses * loopLength;
            if (looperOnly)
            {
                auto cursor = performanceStart + performanceLead;
                const auto performanceOrigin = initialPasses * loopLength - phaseOffset;
                for (const auto& overdub : punches)
                {
                    const auto from = earliest + overdub.start;
                    if (from >= recordedEnd) break;
                    append(cursor, from, performanceOrigin, -1, "Performance");
                    cursor = from;
                    if (from + loopLength <= recordedEnd && from + loopLength <= earliest + count &&
                        append(from, from + loopLength, overdub.start, capturedLayers, layerName()))
                    {
                        ++capturedLayers;
                        layerOffsets.push_back((overdub.start + phaseOffset) / workingRate);
                        cursor += loopLength;
                    }
                }
                append(cursor, recordedEnd, performanceOrigin, -1, "Performance");
            }
            else
                append(performanceStart, recordedEnd, 0, autoPasses, "Performance");
            continue;
        }
        auto source = readPart(overdubbing ? "Loop Pass" : "Take", firstSample, lastSample);
        if (!source) continue;
        if (!repeated)
        {
            Clip clip{source, (start + skip) / workingRate, 0,
                std::min(source->duration(), (usableEnd - skip) / workingRate), 1, false, take.route.track};
            if (asTake) clip.lane = ++takeLanes[static_cast<size_t>(take.route.track)];
            clips.push_back(std::move(clip));
        }
        else
        {
            const auto passFrames = toFrame(region.end, workingRate) - earliest;
            auto& lane = takeLanes[static_cast<size_t>(take.route.track)];
            for (auto sample = start + skip; sample < start + usableEnd && (overdubbing || lane < Clip::maxTakeLane);)
            {
                const auto within = (sample - earliest) % passFrames;
                const auto next = std::min<int64_t>(start + usableEnd, sample + passFrames - within);
                const auto in = (sample - start - skip) / workingRate;
                const auto out = std::min(source->duration(), (next - start - skip) / workingRate);
                if (out <= in)
                    break;
                Clip clip {source, (earliest + within) / workingRate, in, out, 1, false, take.route.track};
                clip.lane = overdubbing ? 0 : ++lane;
                clips.push_back(std::move(clip));
                sample = next;
            }
        }
        recordedTracks.push_back(take.route.track);
    }
    if (report != nullptr) report->midiClipsOmitted = invalidMidiPattern;
    if (clips.empty() && patterns.empty())
        return invalidMidiPattern ? "The recorded MIDI exceeds the pattern limit."
                                                            : "No audio samples or MIDI events were captured.";
    std::unique_lock guard(mutex);
    if (autoPasses > 0)
    {
        const auto badge = tracks[static_cast<size_t>(completed.front().route.track)].badge;
        const TimeRange aligned {toFrame(region.start, workingRate) / workingRate, toFrame(region.end, workingRate) / workingRate};
        AutoLooperTake staged;
        staged.clips = std::move(clips);
        staged.drySources = std::move(drySources);
        staged.range = aligned;
        staged.passes = autoPasses;
        staged.badge = badge;
        staged.bars = recordingLooperBars;
        if (looperOnly)
        {
            staged.passes = previousLayers + capturedLayers;
            staged.hasLoop = staged.passes > 0;
            const auto span = aligned.length();
            const auto continuation = resumedLooper
                ? autoLooperContinuationFrames(autoLooperTake.performanceEnd, toFrame(span, workingRate), workingRate) / workingRate : 0.0;
            staged.performanceOffset = resumedLooper ? autoLooperTake.performanceOffset
                : (previousLayers + autoPasses) * span;
            staged.layerOffsets = autoLooperTake.layerOffsets;
            staged.layerOffsets.resize(static_cast<size_t>(previousLayers));
            const auto layerTime = resumedLooper ? staged.performanceOffset + continuation : previousLayers * span;
            for (const auto offset : layerOffsets)
                staged.layerOffsets.push_back(layerTime + offset);
            for (auto& clip : staged.clips)
            {
                if (clip.track >= 0)
                    clip.track += previousLayers;
                else
                {
                    clip.track = staged.passes;
                    clip.start += continuation;
                    staged.hasPerformance = true;
                    staged.performanceEnd = std::max(staged.performanceEnd, clip.end() - aligned.start);
                }
                clip.start += clip.track * span;
            }
            for (auto clip : autoLooperTake.clips)
            {
                if (clip.track < previousLayers || resumedLooper || !staged.hasPerformance)
                    if (const auto dry = autoLooperTake.drySources.find(clip.source->id); dry != autoLooperTake.drySources.end())
                        staged.drySources.emplace(dry->first, dry->second);
                if (clip.track < previousLayers)
                    staged.clips.push_back(std::move(clip));
                else if (resumedLooper || !staged.hasPerformance)
                {
                    clip.start += capturedLayers * span;
                    clip.track = staged.passes;
                    staged.clips.push_back(std::move(clip));
                }
            }
            if ((resumedLooper || !staged.hasPerformance) && autoLooperTake.hasPerformance)
            {
                if (!resumedLooper) staged.performanceOffset = std::max(staged.performanceOffset, autoLooperTake.performanceOffset);
                staged.hasPerformance = true;
                staged.performanceEnd = std::max(staged.performanceEnd, autoLooperTake.performanceEnd);
            }
            std::sort(staged.clips.begin(), staged.clips.end(), [](const Clip& a, const Clip& b) {
                return std::tie(a.track, a.start) < std::tie(b.track, b.start);
            });
        }
        else
            for (const auto& clip : staged.clips)
                if (clip.track < autoPasses)
                    staged.hasLoop = true;
                else
                {
                    staged.hasPerformance = true;
                    staged.performanceEnd = clip.end() - aligned.start - autoPasses * aligned.length();
                }
        if (looperOnly)
        {
            guard.unlock();
            staged.cacheBacking(workingRate);
            guard.lock();
        }
        autoLooperTake = std::move(staged);
        automaticCleanupLayers = std::min(autoPasses, capturedLayers);
        if (report && !report->dryAudioOmitted && looperOnly && previousLayers == 0 && autoLooperTake.hasLoop &&
            stopAt >= toFrame(region.end, workingRate) && report->end == RecordingEnd::normal)
            report->autoLooperCleanup = looperOptions.cleanup;
        originalAutoLooperTake.reset();
        autoLooperOpeningTake.reset();
        autoLooperEdits = {};
        ++autoLooperRevision;
        return {};
    }
    const auto patternCount = patterns.size();
    juce::String error;
    if (!repeated && !asTake)
        error = commitRecordingPass(std::move(clips), patterns, !region.valid());
    else
    {
        const auto available = state.midiClips.size() < 4096 ? 4096 - state.midiClips.size() : 0;
        if (patterns.size() > available) patterns.resize(available);
        if (clips.empty() && patterns.empty()) return "The project has reached its MIDI clip limit.";
        state.midiClips.reserve(state.midiClips.size() + patterns.size());
        state.clips.reserve(state.clips.size() + clips.size());
        checkpoint();
        state.midiClips.insert(state.midiClips.end(), patterns.begin(), patterns.end());
        state.clips.insert(state.clips.end(), std::make_move_iterator(clips.begin()), std::make_move_iterator(clips.end()));
    }
    if (patterns.size() != patternCount)
    {
        if (report != nullptr) report->midiClipsOmitted = true;
        std::erase_if(recordedTracks, [&](int index) {
            const auto& track = tracks[static_cast<size_t>(index)];
            return track.isMidi && std::none_of(patterns.begin(), patterns.end(), [&](const MidiClip& clip) {
                return clip.track == track.id;
            });
        });
    }
    return error;
}
