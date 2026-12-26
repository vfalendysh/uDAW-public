#include "StudioCases.h"
#include "../../PluginHost.h"
#include <cmath>
#include <thread>
#include <cstdio>
#include <chrono>

using namespace studio_tests;

int runRecordingStressTest(int seconds)
{
    if (seconds < 1 || seconds > 3600) return 1260;
    constexpr int rate = 48000;
    const int block = seconds <= 60 ? 128 : 512;
    const auto total = seconds * rate;
    const auto file = juce::TemporaryFile(".udaw-recording-stress");
    const auto directory = file.getFile();
    const auto cleanup = juce::ScopeGuard([&] { directory.deleteRecursively(); });
    const auto manifest = directory.getChildFile("Project.udaw");
    auto studio = std::make_unique<Session>();
    TestDevice device(rate, 4);
    studio->audioDeviceAboutToStart(&device);
    Track draft;
    draft.name = "Simulated input";
    draft.inputDevice = "Test input";
    draft.monitor = true;
    draft.cueSends[0].level = 0.5f;
    const auto effects = PluginRuntime::stockEffects();
    const auto clipper = std::find_if(effects.begin(), effects.end(),
        [](const auto& description) { return description.name == "Studio Clipper"; });
    if (clipper == effects.end()) return 1261;
    PluginSlot slot {clipper->name, clipper->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, rate, false, error);
    if (!slot.live) return 1261;
    draft.plugins.push_back(std::move(slot));
    if (studio->applyRecordingSetup(std::move(draft), true, studio->revision()) != 0) return 1261;
    auto backing = std::make_shared<AudioSource>();
    backing->name = "Backing fixture";
    backing->rate = rate;
    backing->samples.setSize(1, 480);
    juce::FloatVectorOperations::fill(backing->samples.getWritePointer(0), 0.06f, 480);
    constexpr int backingTracks = 16, clipsPerTrack = 96;
    for (int i = 0; i < backingTracks; ++i)
    {
        const auto track = studio->addTrack();
        if (track < 0) return 1261;
        for (int j = 0; j < clipsPerTrack; ++j)
        {
            int placed = -1;
            if (studio->pasteClip({backing, 0, 0, backing->duration()}, track,
                                  (i + j * backingTracks) * 0.018, placed).isNotEmpty()) return 1261;
        }
    }
    const RecordRoute route {0, 0};
    studio->setMonitoring({route});
    if (const auto failure = studio->record({route}, 0); failure.isNotEmpty())
    {
        std::fprintf(stderr, "%s\n", failure.toRawUTF8());
        return 1262;
    }

    std::atomic<int> submitted {0};
    int snapshots = 0, polls = 0;
    double peakSnapshotMs = 0;
    std::jthread feedback([&](std::stop_token stop) {
        while (!stop.stop_requested())
        {
            studio->surfaceFeedback(polls % 2 * 8, 0);
            ++polls;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    juce::String saveError;
    std::jthread workload([&](std::stop_token stop) {
        for (const auto point : {total / 4, total / 2, total * 3 / 4})
        {
            while (!stop.stop_requested() && submitted.load(std::memory_order_relaxed) < point)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (stop.stop_requested()) return;
            studio->setOutputVolume(snapshots % 2 == 0 ? 75 : 100);
            const auto started = std::chrono::steady_clock::now();
            auto snapshot = studio->prepareProjectSave(ProjectSaveMode::regular);
            peakSnapshotMs = std::max(peakSnapshotMs, std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count());
            if (snapshot.project.clips.size() != backingTracks * clipsPerTrack)
            {
                saveError = "Snapshot lost backing clips.";
                return;
            }
            ProjectSaveOrigin written;
            saveError = Session::savePreparedProject(snapshot, manifest, true, {}, nullptr, ProjectSaveMode::regular, {}, &written);
            if (saveError.isNotEmpty()) return;
            studio->adoptProjectSave(std::move(written));
            ++snapshots;
        }
    });
    juce::AudioBuffer<float> input(1, block), output(4, block);
    const auto realtime = juce::SystemStats::getEnvironmentVariable("UDAW_RECORDING_STRESS_REALTIME", {}) == "1";
    const int batch = realtime ? 1 : 4;
    const auto batchInterval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(batch * block / ((realtime ? 1.0 : 25.0) * rate)));
    int overBudget = 0;
    auto nextBatch = std::chrono::steady_clock::now() + batchInterval;
    const auto duration = seconds == 3600 ? total - block : total;
    const auto inputAt = [](int sample) { return 0.22f + 0.12f * static_cast<float>(std::sin(sample * 0.056)); };
    int silentMain = 0, silentCue = 0;
    int consecutiveFallbacks = 0, longestFallback = 0;
    double peakCallbackMs = 0;
    // This driver is the sole callback thread. Sample immediately after each block.
    const auto& pending = studio->contendedCapture->beforeStop;
    size_t peakDepth = 0;
    int overflowBlocks = 0;
    for (int offset = 0; offset < duration && studio->isRecording(); offset += block)
    {
        const auto frames = std::min(block, duration - offset);
        for (int i = 0; i < frames; ++i)
            input.setSample(0, i, inputAt(offset + i));
        const auto conflicts = studio->audioCallbackConflicts();
        const auto started = std::chrono::steady_clock::now();
        studio->audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 4, frames, {});
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        peakCallbackMs = std::max(peakCallbackMs, elapsed);
        if (elapsed > frames * 1000.0 / rate) ++overBudget;
        consecutiveFallbacks = conflicts != studio->audioCallbackConflicts() ? consecutiveFallbacks + 1 : 0;
        longestFallback = std::max(longestFallback, consecutiveFallbacks);
        peakDepth = std::max(peakDepth, pending.size);
        if (pending.missed != 0) ++overflowBlocks;
        if (output.getMagnitude(0, 0, frames) == 0 && output.getMagnitude(1, 0, frames) == 0) ++silentMain;
        if (output.getMagnitude(2, 0, frames) == 0 && output.getMagnitude(3, 0, frames) == 0) ++silentCue;
        submitted.store(offset + frames, std::memory_order_relaxed);
        if ((offset + frames) % (block * batch) == 0)
        {
            std::this_thread::sleep_until(nextBatch);
            nextBatch = std::max(nextBatch + batchInterval, std::chrono::steady_clock::now() + batchInterval / 2);
        }
        if (offset / rate / 300 != (offset + frames) / rate / 300)
        {
            std::fprintf(stderr, "Simulated capture: %d minutes\n", (offset + frames) / rate / 60);
            std::fflush(stderr);
        }
    }
    if (submitted.load(std::memory_order_relaxed) != duration) workload.request_stop();
    feedback.request_stop();
    feedback.join();
    workload.join();
    std::fprintf(stderr, "Schedule %s, callbacks over device budget %d\n", realtime ? "real-time" : "accelerated", overBudget);
    std::fprintf(stderr, "Block %d, peak callback %.3f ms, peak snapshot %.3f ms, longest fallback run %d blocks, surface polls %d\n",
                 block, peakCallbackMs, peakSnapshotMs, longestFallback, polls);
    std::fprintf(stderr, "Capture queue peak %zu/%zu blocks, overflow blocks %d\n",
                 peakDepth, pending.blocks.size(), overflowBlocks);
    studio->requestRecordingStop();
    // Feed the device's latency compensation tail from the same input stream.
    for (int i = 0; i < 4 && studio->isRecording(); ++i)
    {
        for (int sample = 0; sample < block; ++sample)
            input.setSample(0, sample, inputAt(submitted.load(std::memory_order_relaxed) + i * block + sample));
        studio->audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 4, block, {});
    }
    Session::RecordingReport report;
    std::vector<int> tracks;
    const auto finish = studio->finishRecording(tracks, &report);
    const auto clips = studio->snapshot();
    const auto take = std::find_if(clips.begin(), clips.end(), [](const Clip& clip) { return clip.track == 0; });
    const auto samples = take == clips.end() ? 0 : take->source->frameCount();
    const bool onDisk = take != clips.end() && take->source->disk != nullptr;
    const auto latency = device.getInputLatencyInSamples() + device.getOutputLatencyInSamples();
    const auto offset = onDisk && take != clips.end() ? static_cast<int>(std::llround(take->in * rate)) : 0;
    const auto playbackFrames = take == clips.end() ? 0 : static_cast<int>(std::llround(take->duration() * rate));
    juce::AudioBuffer<float> tail(1, 1);
    tail.clear();
    const bool readableTail = playbackFrames > 0 && offset + playbackFrames <= samples &&
                              take->source->readSamples(tail, 0, offset + playbackFrames - 1, 1);
    const auto expectedTail = inputAt(duration + latency - 1);
    std::fprintf(stderr, "Input frames %d, recorded frames %d (%s), callback conflicts %llu, missing frames %lld, snapshots saved %d, silent main blocks %d, silent cue blocks %d\n",
        submitted.load(), samples, onDisk ? "disk" : "memory", static_cast<unsigned long long>(studio->audioCallbackConflicts()),
        static_cast<long long>(report.missingFrames), snapshots, silentMain, silentCue);
    if (finish.isNotEmpty() || saveError.isNotEmpty())
        std::fprintf(stderr, "%s %s\n", finish.toRawUTF8(), saveError.toRawUTF8());
    const auto endReason = [&] {
        switch (report.end)
        {
            case Session::RecordingEnd::normal: return "normal";
            case Session::RecordingEnd::capacity: return "capacity";
            case Session::RecordingEnd::deviceLost: return "device unavailable";
            case Session::RecordingEnd::diskSlow: return "disk write stalled";
        }
        return "unknown";
    };
    std::fprintf(stderr, "Recording ended: %s. Tracks %zu, clip frames %d, final sample %.6f (input %.6f, readable %s)\n",
        endReason(), tracks.size(), playbackFrames, tail.getSample(0, 0), expectedTail, readableTail ? "yes" : "no");
    return finish.isEmpty() && saveError.isEmpty() && report.end == Session::RecordingEnd::normal &&
        !studio->recordingSurface.load(std::memory_order_acquire) &&
        tracks == std::vector<int>{0} && snapshots == 3 && polls > 0 && overflowBlocks == 0 &&
        submitted.load() == duration && playbackFrames == duration && report.missingFrames == 0 &&
        readableTail && near(tail.getSample(0, 0), expectedTail) &&
        silentMain == 0 && silentCue == 0 && (seconds != 3600 || onDisk) ? 0 : 1263;
}
