#include "StudioCases.h"
#include "../../DiskRecording.h"
#include "../../Mixer.h"
#include "../../RateBridge.h"
#include "../../Bounce.h"
#include "../../PluginHost.h"
#include "../../GuitarPatches.h"
#include <cmath>
#include <future>
#include <thread>
#include <cstdio>
#include <chrono>

using namespace studio_tests;

bool testMidiControllerChase();

namespace
{
bool exerciseHostedLoop(const char* name, bool master, int block)
{
    const auto fail = [&](const char* stage) {
        std::fprintf(stderr, "%s on %s (%d frames) failed at %s\n", name, master ? "Master" : "track", block, stage);
        return false;
    };
    const auto device = PluginRuntime::installedUdawPlugin(name);
    if (!device) return fail("bundled VST3 lookup");
    PluginSlot slot{device->name, device->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, testRate, false, error);
    const auto trigger = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("trigger"));
    if (!slot.live || !slot.live->hasAutomationParameter(trigger)) return fail("trigger parameter");
    slot.automation = {{trigger, {{0, 0.f}, {1.225, 1.f}, {1.235, 0.f}}, AutomationShape::stepped}};

    // The dry signal ends exactly at the wrap. Both the next repeat and the
    // slowing tape should still read the preceding audio over the silent head.
    constexpr TimeRange cycle{0.5, 1.5};
    constexpr int length = 48000, probe = 1536;
    auto audio = std::make_shared<AudioSource>();
    audio->rate = testRate;
    audio->samples.setSize(1, 2 * length);
    audio->samples.clear();
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0, length), 0.125f, length / 2);
    PreparedProject project;
    auto& arrangement = project.arrangement;
    arrangement.range = cycle;
    arrangement.clips.push_back({audio, 0, 0, audio->duration()});
    arrangement.tracks.emplace_back();
    (master ? arrangement.master : arrangement.tracks.front()).plugins.push_back(slot);
    if (!master)
    {
        // Force the performance insert to render ahead of the output clock.
        const auto effects = PluginRuntime::stockEffects();
        const auto finish = std::find_if(effects.begin(), effects.end(),
            [](const auto& effect) { return effect.fileOrIdentifier == "udaw.master-finish"; });
        if (finish == effects.end()) return fail("latency fixture");
        PluginSlot limiter{finish->name, finish->createXml()->toString()};
        limiter.live = PluginRuntime::load(limiter, testRate, false, error);
        if (!limiter.live || limiter.live->latencySamples() <= 0) return fail("latency");
        arrangement.master.plugins.push_back(limiter);
    }

    TestDevice output;
    auto session = std::make_unique<Session>();
    session->audioDeviceAboutToStart(&output);
    if (session->installProject(std::move(project), true).isNotEmpty()) return fail("session");
    session->setClick(false);
    juce::AudioBuffer<float> buffer(2, length + probe);
    const auto render = [&](int frames) {
        for (int i = 0; i < frames; i += block)
        {
            auto* channels = buffer.getArrayOfWritePointers();
            float* window[]{channels[0] + i, channels[1] + i};
            session->audioDeviceIOCallbackWithContext(nullptr, 0, window, 2, std::min(block, frames - i), {});
        }
    };
    session->setLoopEnabled(false);
    session->seek(cycle.start);
    session->togglePlayback();
    render(length + probe);
    std::array<float, probe> reference{};
    std::copy_n(buffer.getReadPointer(0, length), probe, reference.begin());
    if (!(reference.back() > 0.05f)) return fail("continuous reference");
    const auto wrapped = [&] {
        render(length + probe);
        return std::abs(session->position() - cycle.start - probe / testRate) < 1.e-7 &&
               std::equal(reference.begin(), reference.end(), buffer.getReadPointer(0, length), near);
    };
    const auto silent = [&] {
        render(probe);
        return buffer.getMagnitude(0, probe) < 1.e-5f;
    };
    session->stop();
    session->setLoopEnabled(true);
    session->togglePlayback();
    if (!wrapped()) return fail("timeline wrap");
    render(length - probe);
    session->seek(cycle.start);
    if (!silent()) return fail("seek from loop end to start");
    render(length - probe);
    session->stop();
    session->setLoopEnabled(false);
    session->togglePlayback();
    if (!silent()) return fail("stop and restart");

    // Replacing a repeating scene with the same range must still reset it.
    const auto launch = [&] { return session->launchScene(cycle, Session::SceneQuantize::immediate, true); };
    if (!launch() || !wrapped()) return fail("repeating scene");
    render(length - probe);
    if (!launch() || !silent()) return fail("scene replacement");
    return true;
}
}

int runTransportTest()
{
    for (const auto* name : {"uDAW Tape Gesture", "uDAW Beat Repeat"})
        for (const auto block : {73, 512})
            if (!exerciseHostedLoop(name, false, block) || !exerciseHostedLoop(name, true, block)) return 2213;
    {
        const juce::TemporaryFile media(".wav");
        auto output = std::make_unique<juce::FileOutputStream>(media.getFile(), 0);
        std::unique_ptr<juce::OutputStream> stream(std::move(output));
        auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
            .withSampleRate(testRate).withNumChannels(2).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        juce::AudioBuffer<float> signal(2, 128);
        signal.clear();
        if (!writer || !writer->writeFromAudioSampleBuffer(signal, 0, 128)) return 2212;
        writer.reset();
        auto audio = std::make_shared<AudioSource>();
        if (Session::reopenDiskAudio(media.getFile(), *audio).isNotEmpty() || !audio->disk || audio->channels() != 2)
            return 2212;
        Session session;
        PreparedProject project;
        project.arrangement.tracks.emplace_back();
        project.arrangement.clips.push_back({audio, 0, 0, audio->duration()});
        if (session.installProject(std::move(project), true).isNotEmpty()) return 2212;
        const auto exact = session.meters();
        const auto published = session.publishedMeterLevels();
        if (exact.tracks.size() != 1 || !exact.tracks[0].stereo ||
            published.tracks.size() != 1 || !published.tracks[0].stereo) return 2212;
    }
    if (!testMidiControllerChase()) return 2208;
    if (const auto failed = exerciseMonitorRouting()) return failed;
    if (const auto failed = exerciseInternalRecording()) return failed;
    if (const auto failed = exerciseHardwareInsert()) return failed;
    {
        const juce::TemporaryFile media(".wav");
        auto output = std::make_unique<juce::FileOutputStream>(media.getFile(), 0);
        std::unique_ptr<juce::OutputStream> stream(std::move(output));
        auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
            .withSampleRate(testRate).withNumChannels(1).withBitsPerSample(32)
            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        constexpr int frames = 512, blocks = 512;
        constexpr int pageFrames = 8192;
        constexpr int keyStart = pageFrames * 9, auditionStart = pageFrames * 17, backingStart = pageFrames * 25;
        juce::AudioBuffer<float> signal(1, frames), playback(2, frames);
        if (!writer) return 2205;
        for (int i = 0; i < blocks; ++i)
        {
            const auto start = i * frames;
            const auto value = start == keyStart ? 0.60f : start == auditionStart ? 0.12f : start == backingStart ? 0.40f : 0.25f;
            juce::FloatVectorOperations::fill(signal.getWritePointer(0), value, frames);
            if (!writer->writeFromAudioSampleBuffer(signal, 0, frames)) return 2205;
        }
        writer.reset();
        auto audio = std::make_shared<AudioSource>();
        if (Session::reopenDiskAudio(media.getFile(), *audio).isNotEmpty()) return 2205;
        auto session = std::make_unique<Session>();
        TestDevice device;
        session->audioDeviceAboutToStart(&device);
        PreparedProject project;
        project.arrangement.tracks.emplace_back();
        project.arrangement.clips.push_back({audio, 0, 0, audio->duration()});
        if (session->installProject(std::move(project), true).isNotEmpty()) return 2205;
        session->setRange({0, audio->duration()});
        session->setLoopEnabled(true);
        session->togglePlayback();
        const auto render = [&] {
            session->audioDeviceIOCallbackWithContext(nullptr, 0, playback.getArrayOfWritePointers(), 2, frames, {});
        };
        bool advanced = false;
        bool wrapped = false;
        const auto wrapDeadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
        for (int i = 0; juce::Time::getMillisecondCounterHiRes() < wrapDeadline; ++i)
        {
            render();
            const auto position = session->position();
            advanced |= position > audio->duration() - 0.1;
            if (advanced && position < 0.1)
            {
                wrapped = true;
                break;
            }
            // Let the read-ahead worker run while advancing the simulated device.
            if (i % 8 == 7) juce::Thread::sleep(10);
        }
        if (!wrapped || playback.getMagnitude(0, 0, frames) < 0.20f) return 2206;
        {
            auto recorder = std::make_unique<Session>();
            recorder->audioDeviceAboutToStart(&device);
            auto backing = std::make_shared<AudioSource>();
            if (Session::reopenDiskAudio(media.getFile(), *backing).isNotEmpty()) return 2211;
            // Drive the reader between callbacks so disk scheduling cannot hide a late request.
            auto& disk = *backing->disk;
            disk.worker().removeTimeSliceClient(&disk);
            const juce::ScopeGuard restoreReader{[&] { disk.worker().addTimeSliceClient(&disk); }};
            constexpr int passEnd = keyStart + 14 * pageFrames;
            PreparedProject capture;
            capture.arrangement.tracks.resize(2);
            capture.arrangement.clips.push_back({backing, 0, 0, backing->duration()});
            if (recorder->installProject(std::move(capture), true).isNotEmpty()) return 2211;
            recorder->setClick(false);
            recorder->setRange({keyStart / testRate, passEnd / testRate});
            recorder->setLoopEnabled(true);
            if (recorder->record({{1, 0}}, 0).isNotEmpty()) return 2211;

            // Drain the initial four pages and the nonzero start requested by arming.
            disk.useTimeSlice();
            disk.useTimeSlice();
            signal.clear();
            const auto recordBlock = [&] {
                recorder->audioDeviceIOCallbackWithContext(signal.getArrayOfReadPointers(), 1,
                                                          playback.getArrayOfWritePointers(), 2, frames, {});
            };
            // Publishing another slot must not silence the resident first page.
            auto* other = disk.findPage(0);
            if (!other || !disk.findPage(keyStart / pageFrames)) return 2211;
            {
                const juce::SpinLock::ScopedLockType publishing(other->lock);
                juce::AudioBuffer<float> sample(1, 1);
                if (!disk.readBuffered(sample, keyStart, 1) || !near(sample.getSample(0, 0), 0.60f))
                    return 2211;
            }
            bool evicted = false;
            for (int at = keyStart; at < passEnd; at += frames)
            {
                recordBlock();
                if (at == keyStart && playback.getSample(0, 0) < 0.50f) return 2211;
                disk.useTimeSlice();
                evicted |= disk.findPage(keyStart / pageFrames) == nullptr;
            }
            if (!evicted || !disk.findPage(keyStart / pageFrames)) return 2211;
            recordBlock();
            if (!recorder->isRecording() || playback.getSample(0, 0) < 0.50f) return 2211;
            std::vector<int> recorded;
            if (recorder->finishRecording(recorded).isNotEmpty()) return 2211;
        }
        const TimeRange scene {backingStart / testRate, (backingStart + pageFrames) / testRate};
        if (!session->launchScene(scene, Session::SceneQuantize::immediate, false)) return 2207;
        const auto renderUntilLaunched = [&](TimeRange destination) {
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 300.0;
            do
            {
                render();
                if (session->sceneLauncherState().playing == std::optional{destination}) return true;
                juce::Thread::sleep(1);
            } while (juce::Time::getMillisecondCounterHiRes() < deadline);
            return false;
        };
        if (!renderUntilLaunched(scene) || playback.getSample(0, 0) < 0.35f) return 2207;

        // Three simultaneous slices of the same backing file used to overwrite one request slot.
        session->stop();
        auto takes = std::make_shared<AudioSource>();
        if (Session::reopenDiskAudio(media.getFile(), *takes).isNotEmpty()) return 2209;
        PreparedProject audition;
        auto& tracks = audition.arrangement.tracks;
        tracks.resize(2);
        tracks[1].dynamicsKey = tracks[0].id;
        tracks[1].mix.dynamics[DynamicsProcessor::gate] = {true, {-10, 4, 1, 5, 0}};
        const auto clipFrom = [&](int start, int track, int lane) {
            Clip clip{takes, 0, start / testRate, (start + pageFrames) / testRate};
            clip.track = track;
            clip.lane = lane;
            return clip;
        };
        audition.arrangement.clips = {clipFrom(keyStart, 0, 0), clipFrom(auditionStart, 0, 1), clipFrom(backingStart, 1, 0)};
        if (session->installProject(std::move(audition), true).isNotEmpty()) return 2209;
        const TimeRange comparison {0, pageFrames / testRate};
        if (!session->auditionTakeRange(0, 1, comparison, false, session->arrangement().revision) || !renderUntilLaunched(comparison))
            return 2209;
        juce::AudioBuffer<float> check(1, 1);
        const auto cachedSample = [&](int position, float expected) {
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 20.0;
            do
            {
                if (takes->disk->readBuffered(check, position, 1)) return near(check.getSample(0, 0), expected);
                juce::Thread::sleep(1);
            } while (juce::Time::getMillisecondCounterHiRes() < deadline);
            return false;
        };
        if (!cachedSample(keyStart, 0.60f) || !cachedSample(auditionStart, 0.12f) ||
            !cachedSample(backingStart, 0.40f) || playback.getSample(0, frames - 1) < 0.40f)
            return 2209;

        session->stop();
        auto warm = std::make_shared<AudioSource>();
        warm->rate = testRate;
        warm->samples.setSize(1, 2 * frames);
        juce::FloatVectorOperations::fill(warm->samples.getWritePointer(0), 0.3f, 2 * frames);
        PreparedProject scenes;
        scenes.arrangement.tracks.resize(1);
        scenes.arrangement.clips.push_back({warm, 0, 0, warm->duration()});
        auto coldClip = clipFrom(backingStart, 0, 0);
        coldClip.start = 2.0;
        scenes.arrangement.clips.push_back(std::move(coldClip));
        if (session->installProject(std::move(scenes), true).isNotEmpty()) return 2210;
        const TimeRange repeating{0, warm->duration()};
        const TimeRange pending{2.0, 2.0 + pageFrames / testRate};
        if (!session->launchScene(repeating, Session::SceneQuantize::immediate, true) || !renderUntilLaunched(repeating))
            return 2210;
        {
            // Hold the target out of the cache while the old scene reaches its loop boundary.
            auto& disk = *takes->disk;
            disk.worker().removeTimeSliceClient(&disk);
            const juce::ScopeGuard resume{[&] { disk.worker().addTimeSliceClient(&disk); }};
            if (auto* resident = disk.findPage(backingStart / pageFrames))
                resident->number.store(-1);
            if (!session->launchScene(pending, Session::SceneQuantize::bar, false)) return 2210;
            render();
            render();
            if (session->sceneLauncherState().playing != std::optional{repeating} ||
                session->sceneLauncherState().queued != std::optional{pending} ||
                std::abs(session->position() - frames / testRate) > 1e-6 || playback.getMagnitude(0, 0, frames) < 0.25f)
                return 2210;
        }
        if (!renderUntilLaunched(pending) || playback.getMagnitude(0, 0, frames) < 0.35f) return 2210;
    }
    {
        auto session = std::make_unique<Session>();
        auto& take = *session;
        TestDevice device;
        take.audioDeviceAboutToStart(&device);
        PreparedProject project;
        project.arrangement.tracks.resize(2);
        auto& instrument = project.arrangement.tracks[1];
        instrument.isMidi = true;
        instrument.midiInput = "MIDI limit fixture";
        const auto id = instrument.id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->beats = 2.0;
        pattern->notes.push_back({0, 1, 60, 90, 1});
        auto& midi = project.arrangement.midiClips;
        for (int i = 0; i < 4095; ++i)
            midi.push_back({juce::Uuid{}, id, "Existing", 1.0, 2.0, pattern});
        midi.push_back({juce::Uuid{}, id, "Punch target", 4.0, 0.5, pattern});
        if (take.installProject(std::move(project), true).isNotEmpty()) return 2201;
        const std::vector<RecordRoute> routes{{0, 0}, {1, 0, {}, true}};
        take.setPunchEnabled(true);
        take.setRange({0.75, 1.0});
        if (take.record(routes, 0).isNotEmpty()) return 2202;
        juce::AudioBuffer<float> input(1, 512), output(2, 512);
        juce::FloatVectorOperations::fill(input.getWritePointer(0), 0.25f, 512);
        take.receiveMidi("MIDI limit fixture", juce::MidiMessage::noteOn(1, 62, static_cast<juce::uint8>(100)));
        for (int block = 0; block < 12; ++block)
            take.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2, 512, {});
        take.receiveMidi("MIDI limit fixture", juce::MidiMessage::noteOff(1, 62));
        for (int block = 0; block < 20; ++block)
            take.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2, 512, {});
        std::vector<int> tracks;
        Session::RecordingReport report;
        if (take.finishRecording(tracks, &report).isNotEmpty() || tracks != std::vector{0} || !report.midiClipsOmitted ||
            take.snapshot().size() != 1 || take.arrangement().midiClips.size() != 4096)
            return 2203;

        take.setRange({2.0, 2.25});
        if (take.record({routes[1]}, 0).isNotEmpty()) return 2208;
        take.receiveMidi("MIDI limit fixture", juce::MidiMessage::noteOn(1, 65, static_cast<juce::uint8>(100)));
        for (int block = 0; block < 12; ++block)
            take.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2, 512, {});
        take.receiveMidi("MIDI limit fixture", juce::MidiMessage::noteOff(1, 65));
        for (int block = 0; block < 20; ++block)
            take.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2, 512, {});
        tracks.clear();
        if (take.finishRecording(tracks, &report).isNotEmpty() || tracks != std::vector{1} || report.midiClipsOmitted ||
            take.arrangement().midiClips.size() != 4096 || take.arrangement().midiClips.back().name == "Punch target")
            return 2208;
        take.audioDeviceStopped();
    }
    {
        auto session = std::make_unique<Session>();
        auto& setup = *session;
        TestDevice device(48000, 4);
        setup.audioDeviceAboutToStart(&device);
        auto draft = studio::builtInGuitarPatch(studio::guitarPatchPresetBase + studio::firstBassDiPatch + 2, false);
        PluginRuntime::loadStockInserts(draft, testRate, true);
        if (draft.plugins.empty() || !draft.plugins.front().live) return 1264;
        draft.inputDevice = "Test input";
        draft.monitor = true;
        draft.cueSends[0].level = 0.5f;
        const auto id = draft.id;
        if (setup.applyRecordingSetup(draft, true, setup.revision()) != 0 ||
            setup.applyRecordingSetup(draft, true, setup.revision()) >= 0 || !setup.undo() ||
            !setup.arrangement().tracks.empty() || !setup.redo()) return 1264;
        const auto restored = setup.arrangement();
        if (restored.tracks.size() != 1 || restored.tracks[0].id != id || !restored.tracks[0].monitor ||
            restored.tracks[0].cueSends[0].level != 0.5f) return 1264;
        if (!setup.setTrackEditLocks({id}, EditLock::position)) return 1264;
        const auto lockedRevision = setup.revision();
        if (setup.applyRecordingSetup(draft, false, lockedRevision) >= 0 || setup.revision() != lockedRevision ||
            !setup.setTrackEditLocks({id}, EditLock::none)) return 1264;
        const RecordRoute route {0, 0};
        setup.setMonitoring({route});
        if (setup.record({route}, 0).isNotEmpty() || setup.applyRecordingSetup(draft, false, setup.revision()) >= 0)
            return 1264;
        juce::AudioBuffer<float> input(1, 512), output(4, 512);
        for (int i = 0; i < input.getNumSamples(); ++i)
            input.setSample(0, i, static_cast<float>(0.25 * std::sin(2 * std::numbers::pi * i / 512)));
        for (int block = 0; block < 8; ++block)
            setup.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 4, 512, {});
        if (output.getMagnitude(2, 0, 512) < 0.10f) return 1264;
        int take = -1;
        if (setup.finishRecording(take).isNotEmpty() || take != 0) return 1264;
        const auto clips = setup.snapshot();
        if (clips.size() != 1 || clips.front().source->samples.getNumSamples() < 512) return 1264;
        const auto* dry = clips.front().source->samples.getReadPointer(0);
        const auto firstSample = device.getInputLatencyInSamples() + device.getOutputLatencyInSamples();
        double monitorDifference = 0;
        for (int i = 0; i < input.getNumSamples(); ++i)
        {
            // At timeline zero the recorder trims the compensated round trip from the take.
            const auto expected = input.getSample(0, (i + firstSample) % input.getNumSamples());
            if (std::abs(dry[i] - expected) > 0.0001f)
            {
                std::fprintf(stderr, "Bass DI take differed from dry input at frame %d: %.5f vs %.5f\n", i, dry[i], expected);
                return 1264;
            }
            monitorDifference += std::abs(output.getSample(0, i) - input.getSample(0, i));
        }
        if (monitorDifference / input.getNumSamples() < 0.025) return 1264;
    }
    {
        Session player;
        TestDevice device;
        player.audioDeviceAboutToStart(&device);
        player.addTrack("Analyzer");
        auto source = std::make_shared<AudioSource>();
        source->name = "Analyzer signal";
        source->rate = 48000;
        source->samples.setSize(1, 24000);
        for (int frame = 0; frame < source->samples.getNumSamples(); ++frame)
            source->samples.setSample(0, frame, static_cast<float>(std::sin(0.016 * frame) * 0.2));
        Session::buildPeaks(*source);
        int clip = -1;
        if (player.pasteClip({source, 0, 0, 0.5}, 0, 0, clip).isNotEmpty()) return 1248;
        const auto id = player.arrangement().tracks.front().id;
        player.setTrackSpectrumTargets({id});
        player.togglePlayback();
        constexpr int frames = 512;
        juce::AudioBuffer<float> output(2, frames);
        for (int i = 0; i < 16; ++i)
            player.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, frames, {});
        std::unique_lock hold(player.mutex);
        auto snapshot = std::async(std::launch::async, [&] { return player.trackSpectrum(id); });
        const auto ready = snapshot.wait_for(std::chrono::milliseconds(500)) == std::future_status::ready;
        hold.unlock();
        const auto captured = snapshot.get();
        if (!ready || captured.rate != 48000 ||
            *std::max_element(captured.channels[0].begin(), captured.channels[0].end()) < 0.1f)
            return 1248;
    }
    for (const auto deviceRate : {48000.0, 44100.0})
    {
        const auto record = [deviceRate](int contendedBlock) -> std::shared_ptr<const AudioSource> {
            Session session;
            TestDevice device(deviceRate);
            session.audioDeviceAboutToStart(&device);
            session.addTrack();
            if (session.record({RecordRoute{0, 0}}, 0).isNotEmpty()) return {};
            constexpr int frames = 256;
            juce::AudioBuffer<float> input(1, frames), output(2, frames);
            const auto process = [&] {
                session.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1,
                    output.getArrayOfWritePointers(), 2, frames, {});
            };
            for (int block = 0; block < 8; ++block)
            {
                for (int i = 0; i < frames; ++i)
                    input.setSample(0, i, static_cast<float>(0.35 * std::sin(0.023 * (block * frames + i))));
                if (block == contendedBlock)
                {
                    const std::scoped_lock hold(session.mutex);
                    std::thread blocked(process);
                    blocked.join();
                }
                else process();
            }
            session.requestRecordingStop();
            juce::FloatVectorOperations::fill(input.getWritePointer(0), 0.8f, frames);
            process();
            Session::RecordingReport report;
            std::vector<int> tracks;
            if (session.finishRecording(tracks, &report).isNotEmpty() || tracks != std::vector<int>{0} || report.missingFrames != 0 ||
                session.audioCallbackConflicts() != static_cast<uint64_t>(contendedBlock >= 0)) return {};
            return session.snapshot().front().source;
        };
        const auto reference = record(-1);
        for (const auto contendedBlock : {3, 7})
        {
            const auto restored = record(contendedBlock);
            if (!reference || !restored || reference->samples.getNumSamples() != restored->samples.getNumSamples() ||
                !std::equal(reference->samples.getReadPointer(0), reference->samples.getReadPointer(0) + reference->samples.getNumSamples(),
                            restored->samples.getReadPointer(0), [](auto a, auto b) { return near(a, b); }))
                return contendedBlock == 7 ? 1251 : 1233;
        }
    }
    {
        auto live = std::make_unique<Session>();
        TestDevice device(48000, 4);
        live->audioDeviceAboutToStart(&device);
        Track track;
        track.inputDevice = "Test input";
        track.monitor = true;
        track.cueSends[0].level = 0.5f;
        if (live->applyRecordingSetup(std::move(track), true, live->revision()) != 0) return 1265;
        live->setMonitoring({RecordRoute{0, 0}});
        constexpr int frames = 512;
        juce::AudioBuffer<float> input(1, frames), output(4, frames);
        juce::FloatVectorOperations::fill(input.getWritePointer(0), 0.2f, frames);
        const auto process = [&] {
            live->audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 4, frames, {});
        };
        process();
        const auto main = output.getSample(0, frames - 1), cue = output.getSample(2, frames - 1);
        if (main < 0.05f || cue < 0.05f) return 1265;
        {
            const std::scoped_lock hold(live->mutex);
            std::thread worker(process);
            worker.join();
        }
        if (!near(output.getSample(0, 0), main) || !near(output.getSample(2, 0), cue) ||
            output.getSample(0, 100) <= 0 || output.getSample(0, 100) >= main ||
            output.getSample(0, frames - 1) != 0 || output.getSample(2, frames - 1) != 0) return 1265;
        process();
        if (output.getSample(0, 0) >= 0.01f || output.getSample(2, 0) >= 0.01f ||
            !near(output.getSample(0, frames - 1), main) || !near(output.getSample(2, frames - 1), cue)) return 1265;
    }
    for (const auto [deviceLost, queuedBlocks] : {std::pair{false, 0}, std::pair{false, 2}, std::pair{false, 6},
                                                 std::pair{true, 0}, std::pair{true, 2}})
    {
        auto studio = std::make_unique<Session>();
        TestDevice device;
        studio->audioDeviceAboutToStart(&device);
        studio->addTrack();
        if (studio->record({RecordRoute{0, 0}}, 0).isNotEmpty()) return 1252;
        {
            const auto id = studio->arrangement().tracks.front().id;
            std::unique_lock hold(studio->mutex);
            auto poll = std::async(std::launch::async, [&] { return studio->surfaceFeedback(8, 0); });
            const auto ready = poll.wait_for(std::chrono::milliseconds(500)) == std::future_status::ready;
            hold.unlock();
            const auto result = poll.get();
            if (!ready || !result.playing || !result.taking || result.looping || result.firstTrack != 0 ||
                !result.bank[0] || result.bank[0]->id != id || !result.selected || result.selected->id != id) return 4280;
        }
        constexpr int frames = 256;
        const auto latency = device.getInputLatencyInSamples() + device.getOutputLatencyInSamples();
        juce::AudioBuffer<float> input(1, frames), output(2, frames);
        const auto process = [&] {
            studio->audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1,
                output.getArrayOfWritePointers(), 2, frames, {});
        };
        const auto send = [&](float value, bool contend) {
            juce::FloatVectorOperations::fill(input.getWritePointer(0), value, frames);
            if (contend)
            {
                const std::scoped_lock hold(studio->mutex);
                std::thread blocked(process);
                blocked.join();
            }
            else process();
        };
        send(0.125f, false);
        for (int i = 0; i < queuedBlocks; ++i)
            send(i == 0 ? 0.25f : 0.375f, true);
        studio->requestRecordingStop();
        send(0.5f, true);
        send(0.625f, true);
        if (deviceLost) studio->audioDeviceStopped();
        else send(0.75f, false);
        Session::RecordingReport report;
        std::vector<int> tracks;
        if (studio->isRecording() || studio->finishRecording(tracks, &report).isNotEmpty() ||
            tracks != std::vector<int>{0} || studio->audioCallbackConflicts() != static_cast<unsigned>(queuedBlocks + 2)) return 1252;
        const auto source = studio->snapshot().front().source;
        if (deviceLost)
        {
            const auto missing = queuedBlocks * frames + latency;
            if (report.end != Session::RecordingEnd::deviceLost || report.missingFrames != missing ||
                source->samples.getNumSamples() != frames - latency) return 1253;
        }
        else if (queuedBlocks == 0)
        {
            if (report.end != Session::RecordingEnd::normal || report.missingFrames != 0 ||
                source->samples.getNumSamples() != frames ||
                !near(source->samples.getSample(0, frames - latency - 1), 0.125f) ||
                !near(source->samples.getSample(0, frames - latency), 0.5f)) return 1255;
        }
        else
        {
            const auto overflowFrames = std::max(0, queuedBlocks - 4) * frames;
            if (report.end != Session::RecordingEnd::normal || report.missingFrames != overflowFrames ||
                source->samples.getNumSamples() != (queuedBlocks + 1) * frames ||
                !near(source->samples.getSample(0, frames - latency - 1), 0.125f) ||
                !near(source->samples.getSample(0, frames - latency), 0.25f) ||
                !near(source->samples.getSample(0, 2 * frames - latency), 0.375f) ||
                (overflowFrames > 0 && !near(source->samples.getSample(0, 5 * frames - latency), 0)) ||
                !near(source->samples.getSample(0, (queuedBlocks + 1) * frames - latency), 0.5f)) return 1254;
        }
    }
    for (const auto deviceRate : {48000.0, 44100.0, 96000.0})
    {
        Session cue;
        TestDevice device(deviceRate, CueSend::maxOutputChannels);
        cue.audioDeviceAboutToStart(&device);
        cue.addTrack("Cue source");
        auto source = std::make_shared<AudioSource>();
        source->name = "Cue test";
        source->rate = 48000;
        source->samples.setSize(1, 4800);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.5f, 4800);
        Session::buildPeaks(*source);
        int clip = -1;
        if (cue.pasteClip({source, 0, 0, 0.1}, 0, 0, clip).isNotEmpty()) return 1209;
        auto project = cue.arrangement();
        auto muted = project.tracks.front().mix;
        muted.muted = true;
        cue.setTrackMix(0, muted);
        project = cue.arrangement();
        project.tracks.front().cueSends = {CueSend{0.4f, -1}, CueSend{0.8f, 1}};
        if (!cue.setCueMixes(project.tracks, {0.5f, 1}, project.revision)) return 1210;
        cue.togglePlayback();
        juce::AudioBuffer<float> output(CueSend::maxOutputChannels, 512);
        cue.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), output.getNumChannels(), 512, {});
        if (!near(output.getSample(0, 128), 0) || !near(output.getSample(1, 128), 0) ||
            !near(output.getSample(2, 128), 0.1f) || !near(output.getSample(3, 128), 0) ||
            !near(output.getSample(4, 128), 0) || !near(output.getSample(5, 128), 0.4f)) return 1211;
        cue.stop();
        if (!cue.undo() || cue.arrangement().cueMasters != defaultCueMasters ||
            cue.arrangement().tracks.front().cueSends != CueSends{}) return 1212;
    }
    {
        Session cue;
        TestDevice device(48000, CueSend::maxOutputChannels);
        cue.audioDeviceAboutToStart(&device);
        cue.addTrack();
        auto project = cue.arrangement();
        project.tracks.front().cueSends[1].level = 1;
        if (!cue.setCueMixes(project.tracks, {1, 1}, project.revision)) return 1230;
        const RecordRoute route {0, 0};
        cue.setMonitoring({route});
        if (cue.record({route}, 1).isNotEmpty()) return 1231;
        juce::AudioBuffer<float> input(1, 512), output(CueSend::maxOutputChannels, 512);
        juce::FloatVectorOperations::fill(input.getWritePointer(0), 0.25f, 512);
        cue.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 6, 512, {});
        if (!near(output.getSample(4, 256), 0.25f) || !near(output.getSample(5, 256), 0.25f)) return 1232;
        cue.stop();
    }
    {
        auto test = std::make_unique<Session>();
        TestDevice device(48000, 8);
        test->audioDeviceAboutToStart(&device);
        test->addTrack("Output source");
        auto audio = std::make_shared<AudioSource>();
        audio->name = "Output source";
        audio->rate = 48000;
        audio->samples.setSize(1, 4800);
        juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), 0.5f, 4800);
        Session::buildPeaks(*audio);
        int clip = -1;
        if (test->pasteClip({audio, 0, 0, 0.1}, 0, 0, clip).isNotEmpty()) return 1280;
        auto project = test->arrangement();
        auto trackMix = project.tracks.front().mix;
        trackMix.gain = .5f;
        test->setTrackMix(0, trackMix);
        project = test->arrangement();
        auto master = project.master;
        master.mix.gain = .5f;
        if (!test->setMasterSettings(master)) return 1281;
        project = test->arrangement();
        using Point = OutputControl::Point;
        const auto id = project.tracks.front().id;
        OutputControl control {true, HardwareOutputLayout::key(device),
            {{0, 1.f, false, {{juce::Uuid::null(), Point::postPan}}},
             {2, 1.f, false, {{id, Point::preFader, 1.f, -1.f}}},
             {4, 1.f, false, {{id, Point::postFader}}},
             {6, .5f, false, {{juce::Uuid::null(), Point::preMasterEffects}}}}};
        if (!test->setOutputControl(control, project.revision)) return 1282;
        const auto render = [&](std::initializer_list<float> expected) {
            const auto channels = static_cast<int>(expected.size());
            juce::AudioBuffer<float> outputs(channels, 512);
            test->seek(0);
            test->togglePlayback();
            test->audioDeviceIOCallbackWithContext(nullptr, 0, outputs.getArrayOfWritePointers(), channels, 512, {});
            test->stop();
            int channel = 0;
            for (const auto sample : expected)
                if (!near(outputs.getSample(channel++, 256), sample)) return false;
            return true;
        };
        if (!render({.125f, .125f, .5f, 0.f, .25f, .25f, .125f, .125f})) return 1283;

        device.activeOutputs.setRange(2, 2, false);
        test->audioDeviceAboutToStart(&device);
        if (!render({.125f, .125f, .25f, .25f, .125f, .125f})) return 1284;

        const juce::TemporaryFile folder(".udaw-output-control-test");
        const auto path = folder.getFile().getChildFile("Project.udaw");
        const juce::ScopeGuard cleanup{[&] {
            if (folder.getFile().isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
                folder.getFile().deleteRecursively();
        }};
        auto reopened = std::make_unique<Session>();
        if (test->saveProject(path).isNotEmpty() || reopened->openProject(path).isNotEmpty() ||
            reopened->arrangement().outputControl != control)
            return 1285;

        control.enabled = false;
        if (!test->setOutputControl(control, test->revision()) ||
            !render({.125f, .125f, 0.f, 0.f, 0.f, 0.f}) || !test->undo() ||
            !render({.125f, .125f, .25f, .25f, .125f, .125f}))
            return 1286;
    }
    {
        RateBridge bridge;
        bridge.prepare(48000, 96000);
        bridge.prepareDeviceInputs(1, 96000, 48000);
        juce::AudioBuffer<float> input(1, 2048), output(2, 512), converted(1, bridge.inputCapacity());
        const auto measure = [&](double frequency) {
            bridge.reset();
            for (int i = 0; i < input.getNumSamples(); ++i)
                input.setSample(0, i, static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * i / 96000)));
            float peak = 0;
            for (int offset = 0; offset < input.getNumSamples();)
            {
                const auto size = std::min(offset % 2 == 0 ? 255 : 127, input.getNumSamples() - offset);
                bridge.process(output.getArrayOfWritePointers(), size, [&](juce::AudioBuffer<float>& render, int frames) {
                    const float* pointer = nullptr;
                    bridge.convertDeviceInputs(input.getArrayOfReadPointers(), 1, offset, size, frames, converted, &pointer);
                    if (offset > 512 && frames != 0) peak = std::max(peak, converted.getMagnitude(0, 0, frames));
                    render.clear(0, frames);
                }, true);
                offset += size;
            }
            return peak;
        };
        if (measure(30000) > 0.1f || measure(1000) < 0.95f) return 1233;
    }
    for (double sourceRate : {96000.0, 192000.0})
    {
        RateBridge outputBridge;
        outputBridge.prepare(sourceRate, 48000);
        juce::AudioBuffer<float> block(2, 511);
        int frame = 0;
        for (int pass = 0; pass < 8; ++pass)
            outputBridge.process(block.getArrayOfWritePointers(), block.getNumSamples(), [&](auto& source, int frames) {
                for (int i = 0; i < frames; ++i)
                {
                    const auto phase = juce::MathConstants<double>::twoPi * (frame + i) / sourceRate;
                    source.setSample(0, i, static_cast<float>(std::sin(1000 * phase)));
                    source.setSample(1, i, static_cast<float>(std::sin(30000 * phase)));
                }
                frame += frames;
            });
        const auto low = block.getMagnitude(0, 0, block.getNumSamples());
        const auto alias = block.getMagnitude(1, 0, block.getNumSamples());
        if (low < 0.97f || alias > 0.07f)
        {
            std::fprintf(stderr, "Output conversion %.0f to 48000 Hz: 1 kHz peak %.4f, folded 30 kHz peak %.4f\n",
                         sourceRate, low, alias);
            return 1416;
        }
    }
    {
        Arrangement project;
        auto& track = project.tracks.emplace_back();
        track.isMidi = true;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0, 1, 60, 100, 1}};
        pattern->controls = {{0, 0xb0, 64, 127}, {3, 0xb0, 64, 0}};
        project.midiClips.push_back({juce::Uuid{}, track.id, "Sustain", 0, 4, pattern});
        Mixer mixer(48000, 1);
        juce::AudioBuffer<float> output(2, 1024);
        mixer.render(project, output.getArrayOfWritePointers(), 2, 1024, 48000);
        if (output.getMagnitude(0, 0, 1024) < 0.05f) return 1234;
        mixer.reset();
        mixer.render(project, output.getArrayOfWritePointers(), 2, 1024, 84000);
        if (output.getMagnitude(0, 0, 1024) != 0) return 1235;
    }
    {
        Session session;
        session.setTempo(120);
        session.addTrack("Instrument", true);
        session.addTrack("Audio");
        const auto tracks = session.arrangement().tracks;
        auto notes = std::make_shared<MidiPattern>();
        notes->notes = {{0, 1, 60, 100, 1}};
        auto pedal = std::make_shared<MidiPattern>();
        pedal->controls = {{0, 0xb0, 64, 127}, {3, 0xb0, 64, 0}};
        if (!session.putMidiClip({juce::Uuid{}, tracks[0].id, "Notes", 0, 4, notes}) ||
            !session.putMidiClip({juce::Uuid{}, tracks[0].id, "Pedal", 0, 4, pedal})) return 1236;
        InstrumentBounce bounce;
        if (session.prepareTrackMerge({tracks[0].id, tracks[1].id}, true, bounce).isNotEmpty()) return 1237;
        bounce.render();
        if (!bounce.source || bounce.source->samples.getMagnitude(0, 48000, 512) < 0.05f) return 1238;
    }
    {
        auto session = std::make_unique<Session>();
        auto section = TempoChange::inherited(1);
        section.overrides.swing = 75;
        if (!session->setTempoChange(1, section)) return 1413;
        session->addTrack("Phrase", true);
        session->addTrack("Empty partner");
        session->addTrack("Sidechain");
        const auto tracks = session->arrangement().tracks;
        auto phrase = tracks.front();
        phrase.dynamicsKey = tracks.back().id;
        auto notes = std::make_shared<MidiPattern>();
        notes->beats = 0.25;
        notes->notes = {{0, 0.25, 60, 100, 1}};
        auto key = std::make_shared<AudioSource>();
        key->name = "Late key";
        key->rate = 48000;
        key->samples.setSize(1, 480);
        key->samples.clear();
        int index = -1;
        if (!session->setTrackSettings(0, phrase) ||
            !session->putMidiClip({juce::Uuid{}, phrase.id, "Offbeat", 0.5, 0.25, notes}) ||
            session->pasteClip({key, 0, 0, key->duration()}, 2, 24, index).isNotEmpty()) return 1413;
        InstrumentBounce instrument, merged;
        if (session->prepareInstrumentBounce(phrase.id, false, instrument).isNotEmpty() ||
            session->prepareTrackMerge({phrase.id, tracks[1].id}, false, merged).isNotEmpty()) return 1413;
        for (auto* job : {&instrument, &merged})
        {
            if (job->firstFrame != 18000 || job->frameCount != 8760 || job->renderProject.clips.size() != 1 ||
                job->renderProject.clips.front().start != 24) return 1413;
            job->render();
            if (!job->source || job->source->samples.getMagnitude(0, 0, 512) < 0.01f) return 1413;
        }
        InstrumentBounce before, audible;
        if (session->prepareRangeBounce({0.26, 0.36}, {phrase.id}, true, before).isEmpty() ||
            session->prepareRangeBounce({0.38, 0.42}, {phrase.id}, true, audible).isNotEmpty()) return 1413;
        audible.render();
        if (!audible.source || audible.source->samples.getMagnitude(0, 0, 512) < 0.01f) return 1413;
        Arrangement takes;
        takes.tracks.emplace_back().name = "Mono comp";
        takes.clips.push_back({key, 0, 0, key->duration()});
        auto stereo = std::make_shared<AudioSource>();
        stereo->rate = key->rate;
        stereo->name = "Stereo take";
        stereo->samples.setSize(2, 480);
        stereo->samples.clear();
        takes.clips.push_back({stereo, 0, 0, stereo->duration()});
        takes.clips.back().lane = 1;
        std::vector<juce::Uuid> added;
        InstrumentBounce dry;
        if (session->pasteTracks(std::move(takes), {}, added).isNotEmpty() ||
            session->prepareRangeBounce({0, key->duration()}, added, false, dry).isNotEmpty() ||
            dry.channels != 1) return 1413;
    }
    {
        constexpr int boundary = 96000;
        Arrangement project;
        project.bpm = 120;
        project.tempoChanges.push_back({2, 90, {4, 4}});
        project.master.mix.sharedDelayReturn = 1;
        project.tracks.emplace_back().mix.sharedDelaySend = 1;
        auto impulse = std::make_shared<AudioSource>();
        impulse->rate = 48000;
        impulse->samples.setSize(1, 32);
        impulse->samples.clear();
        impulse->samples.setSample(0, 0, 0.5f);
        project.clips.push_back({impulse, 1.9, 0, impulse->duration()});
        Mixer mixer(48000, 1);
        juce::AudioBuffer<float> output(2, 144000);
        mixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
        if (output.getMagnitude(0, boundary, output.getNumSamples() - boundary) < 0.25f) return 1239;

        project.tempoChanges.front().bpm = 30;
        project.clips.front().start = 1.989;
        const auto end = Mixer::endFrame(project, 48000);
        if (end < 8 * 48000 || end > 18 * 48000) return 1653;
        output.setSize(2, 9 * 48000);
        mixer.reset();
        mixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
        if (output.getMagnitude(0, 7 * 48000, 48000) < 0.02f) return 1653;
    }
    {
        Session live;
        TestDevice device;
        live.audioDeviceAboutToStart(&device);
        live.addTrack();
        auto tone = std::make_shared<AudioSource>();
        tone->name = "Scene audio";
        tone->rate = 48000;
        tone->samples.setSize(1, 288000);
        juce::FloatVectorOperations::fill(tone->samples.getWritePointer(0), 0.1f, 288000);
        Session::buildPeaks(*tone);
        int clip = -1;
        if (live.pasteClip({tone, 0, 0, 6}, 0, 0, clip).isNotEmpty()) return 1201;
        live.setMarker({"Verse", 0, 4});
        live.setMarker({"Chorus", 4, 6});
        const auto original = live.arrangement();
        live.recordScenePerformance(true);
        if (!live.launchScene({0, 4}, Session::SceneQuantize::bar, true)) return 1202;
        juce::AudioBuffer<float> audio(2, 512);
        const auto advance = [&](int frames) {
            for (int offset = 0; offset < frames; offset += 512)
                live.audioDeviceIOCallbackWithContext(nullptr, 0, audio.getArrayOfWritePointers(), 2, std::min(512, frames - offset), {});
        };
        advance(24000);
        if (!near(live.position(), 0.5) || !live.launchScene({4, 6}, Session::SceneQuantize::bar, false)) return 1203;
        advance(72000 - 1);
        if (!live.sceneLauncherState().queued || !near(live.position(), 2.0 - 1.0 / 48000)) return 1204;
        advance(2401);
        const auto launched = live.sceneLauncherState();
        if (launched.queued || launched.playing != std::optional{TimeRange{4, 6}} || launched.captured != 2 ||
            !near(live.position(), 4.05) || live.arrangement().clips != original.clips)
            return 1205;
        TimeRange pasted;
        if (live.appendScenePerformance(pasted).isEmpty()) return 1206;
        live.stop();
        if (live.appendScenePerformance(pasted).isNotEmpty() || !near(pasted.start, 6) || !near(pasted.end, 8.05)) return 1207;
        const auto result = live.arrangement();
        if (result.clips.size() != 3 || !near(result.clips[1].start, 6) || !near(result.clips[2].start, 8) ||
            result.markers.size() != 4 || !live.undo() || live.arrangement().clips != original.clips)
            return 1208;
    }
    {
        auto sceneStorage = std::make_unique<Session>();
        auto& scene = *sceneStorage;
        TestDevice device;
        scene.audioDeviceAboutToStart(&device);
        scene.addTrack("Scene instrument", true);
        const auto track = scene.arrangement().tracks.front().id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0, 1, 60, 100, 1}};
        if (!scene.putMidiClip({juce::Uuid{}, track, "Held note", 0, 4, pattern}) ||
            !scene.launchScene({0, 0.02}, Session::SceneQuantize::immediate, false)) return 1249;
        juce::AudioBuffer<float> output(2, 512);
        scene.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
        if (output.getMagnitude(0, 0, 512) < 0.05f) return 1249;
        scene.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
        if (scene.isPlaying()) return 1249;
        scene.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
        if (output.getMagnitude(0, 0, 512) > 0.0001f) return 1249;
    }
    {
        auto punchStorage = std::make_unique<Session>();
        auto& punch = *punchStorage;
        TestDevice device;
        punch.audioDeviceAboutToStart(&device);
        punch.addTrack("Backing instrument", true);
        punch.addTrack("Punch input");
        const auto track = punch.arrangement().tracks.front().id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0, 1, 60, 100, 1}};
        if (!punch.putMidiClip({juce::Uuid{}, track, "Held note", 0, 4, pattern})) return 1250;
        punch.setRange({1, 2});
        punch.setPunchEnabled(true);
        punch.togglePlayback();
        juce::AudioBuffer<float> input(1, 512), output(2, 512);
        input.clear();
        const auto callback = [&] {
            punch.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2, 512, {});
        };
        callback();
        if (output.getMagnitude(0, 0, 512) < 0.05f || punch.record({RecordRoute{1, 0}}, 0).isNotEmpty()) return 1250;
        callback();
        if (output.getMagnitude(0, 0, 512) > 0.0001f || punch.position() < 1.0) return 1250;
        punch.stop();
    }
    {
        Session history;
        history.addTrack();
        history.renameTrack(0, "Guitar");
        const auto initial = history.editHistorySince(0, 0);
        if (!initial || initial->current != 2 || initial->entries.size() != 3 ||
            juce::String(initial->entries.back().label) != "Renamed track" || !initial->entries.back().target.endsWith("Guitar") ||
            !history.jumpToEdit(0, initial->revision, initial->settingsRevision) ||
            !history.arrangement().tracks.empty() || history.jumpToEdit(2, initial->revision, initial->settingsRevision))
            return 156;
        const auto undone = history.editHistorySince(initial->revision, initial->settingsRevision);
        if (!undone || !history.jumpToEdit(2, undone->revision, undone->settingsRevision) ||
            history.arrangement().tracks.front().name != "Guitar" || history.canRedo())
            return 157;
    }
    {
        Session routed;
        TestDevice device(44100, 4);
        routed.audioDeviceAboutToStart(&device);
        routed.setClickSettings({0, 100, true});
        routed.setClick(true);
        routed.setRange({0, 2});
        routed.setLoopEnabled(true);
        routed.togglePlayback();
        juce::AudioBuffer<float> channels(4, 1024);
        routed.audioDeviceIOCallbackWithContext(nullptr, 0, channels.getArrayOfWritePointers(), 4, 1024, {});
        if (channels.getMagnitude(0, 0, 1024) != 0 || channels.getMagnitude(1, 0, 1024) != 0 ||
            channels.getMagnitude(2, 0, 1024) < 0.30f || channels.getMagnitude(3, 0, 1024) < 0.30f)
            return 152;
        const auto held = routed.position();
        if (held <= 0 || !routed.isPlaying()) return 152;
        routed.pausePlayback();
        if (routed.isPlaying() || routed.position() != held) return 152;
        routed.pausePlayback();
        if (routed.isPlaying() || routed.position() != held) return 152;
        routed.audioDeviceStopped();
        TestDevice stereo;
        routed.audioDeviceAboutToStart(&stereo);
        routed.seek(0);
        routed.togglePlayback();
        routed.audioDeviceIOCallbackWithContext(nullptr, 0, channels.getArrayOfWritePointers(), 2, 1024, {});
        if (channels.getMagnitude(0, 0, 1024) < 0.30f)
            return 153;
    }
    {
        Session rhythm;
        const auto source = Session::renderRhythmLoop(0, 2, 100, {3, 4}, testRate);
        if (!source || source->samples.getNumSamples() != 172800 || source->samples.getNumChannels() != 2 ||
            source->samples.getMagnitude(0, 0, 512) <= 0.01f || !rhythm.previewAudio(source))
            return 146;
        juce::AudioBuffer<float> sound(2, 512);
        const auto preview = [&] {
            rhythm.audioDeviceIOCallbackWithContext(nullptr, 0, sound.getArrayOfWritePointers(), 2, 512, {});
            return sound.getMagnitude(0, 0, 512);
        };
        if (preview() <= 0.01f || rhythm.position() != 0 || !rhythm.snapshot().empty() || !rhythm.isPreviewingAudio())
            return 147;
        auto steady = std::make_shared<AudioSource>();
        steady->rate = testRate;
        steady->samples.setSize(2, 2048);
        for (int channel = 0; channel < 2; ++channel)
            juce::FloatVectorOperations::fill(steady->samples.getWritePointer(channel), .5f, 2048);
        if (!rhythm.previewAudio(steady) || preview() <= 0.3f) return 148;
        rhythm.previewAudio({});
        if (rhythm.isPreviewingAudio() || preview() <= 0.3f ||
            sound.getSample(0, 10) <= sound.getSample(0, 120) ||
            sound.getSample(0, 240) != 0 || sound.getMagnitude(0, 240, 272) != 0 ||
            preview() != 0) return 148;
        steady->samples.setSize(2, 512, true);
        if (!rhythm.previewAudio(steady, false, true) || preview() <= 0.3f ||
            rhythm.audioPreviewPosition() != 0.0) return 148;
        rhythm.previewAudio({});
        if (preview() <= 0.3f || sound.getMagnitude(0, 240, 272) != 0) return 148;
        rhythm.stop();
        int index = -1;
        if (rhythm.pasteClip({source, 0, 0, source->duration()}, 0, 4, index).isNotEmpty() || index != 0 ||
            rhythm.snapshot().front().start != 4 || rhythm.snapshot().front().source != source || !rhythm.undo())
            return 149;
    }
    {
        Session click;
        click.setClick(true);
        click.setLoopEnabled(true);
        click.setRange({0, 2.0});
        juce::AudioBuffer<float> sample(2, 512);
        const auto playback = [&](ClickSettings settings) {
            click.setClickSettings(settings);
            click.seek(0);
            if (!click.isPlaying()) click.togglePlayback();
            click.audioDeviceIOCallbackWithContext(nullptr, 0, sample.getArrayOfWritePointers(), 2, 512, {});
            return sample.getMagnitude(0, 0, 512);
        };
        const auto beep = playback({0, 100});
        if (beep <= 0.3f || !near(playback({0, 50}), 0.5f * beep) || playback({1, 0}) != 0.0f)
            return 135;
        const auto woodblock = playback({1, 100});
        if (woodblock <= 0.2f || near(woodblock, beep))
            return 136;
    }
    class SampleInput final : public CaptureInput
    {
    public:
        SampleInput(float sample, int delay) : level(sample), delayFrames(delay) {}
        void read(float* output, int frames, double) noexcept override
        {
            readFrames += frames;
            juce::FloatVectorOperations::fill(output, level, frames);
        }
        double delaySeconds() const noexcept override { return delayFrames / testRate; }
        bool available() const noexcept override { return true; }
        int readFrames = 0;
    private:
        float level;
        int delayFrames;
    };

    {
        TestDevice device;
        Session meter;
        meter.audioDeviceAboutToStart(&device);
        meter.addTrack();
        RecordRoute route {0, 0, std::make_shared<SampleInput>(-0.22f, 0), false, true,
                           std::make_shared<SampleInput>(0.64f, 0)};
        route.monitorAudible = false;
        meter.setMonitoring({route});
        juce::AudioBuffer<float> output(2, 733);
        meter.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 733, {});
        const auto levels = meter.meters();
        if (!levels.tracks[0].stereo || !near(levels.tracks[0].peaks[0], 0.22f) ||
            !near(levels.tracks[0].peaks[1], 0.64f) || output.getMagnitude(0, 733) != 0 ||
            levels.master.maximum() != 0 || meter.position() != 0)
            return 154;
        std::vector<int> clips;
        if (!meter.canCaptureRecentAudio() || meter.captureRecentAudio(clips).isNotEmpty() ||
            clips != std::vector<int>{0} || meter.canCaptureRecentAudio())
            return 1160;
        const auto captured = meter.snapshot().front();
        if (captured.start != 0 || captured.source->samples.getNumSamples() != 733 ||
            captured.source->samples.getNumChannels() != 2 || !near(captured.source->samples.getSample(0, 0), -0.22f) ||
            !near(captured.source->samples.getSample(1, 732), 0.64f) || !meter.undo() || !meter.snapshot().empty())
            return 1161;
        meter.seek(1.25);
        meter.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 733, {});
        if (meter.captureRecentAudio(clips).isNotEmpty() || std::abs(meter.snapshot().front().start - 1.25) > 1e-6)
            return 1162;
        meter.setMonitoring({});
        if (meter.meters().tracks[0].maximum() != 0)
            return 155;
    }

    {
        Session effects;
        TestDevice device;
        effects.audioDeviceAboutToStart(&device);
        for (int i = 0; i < 2; ++i)
        {
            effects.addTrack();
            auto track = effects.arrangement().tracks[static_cast<size_t>(i)];
            track.inputEffect = InputEffect::softDrive;
            track.printInputEffect = i == 0;
            track.mix.pan = i == 0 ? -1.0f : 1.0f;
            if (!effects.setTrackSettings(i, track))
                return 130;
        }
        auto input = std::make_shared<SampleInput>(0.25f, 0);
        const std::vector<RecordRoute> routes{{0, 0, input}, {1, 0, input}};
        effects.setMonitoring(routes);
        effects.setRange({0, 0.01});
        effects.setPunchEnabled(true);
        if (effects.record(routes, 0).isNotEmpty())
            return 131;
        juce::AudioBuffer<float> output(2, 512);
        effects.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
        const auto affected = applyInputEffect(InputEffect::softDrive, 0.25f);
        if (!near(output.getSample(0, 100), affected) || !near(output.getSample(1, 100), affected) || input->readFrames != 512)
            return 132;
        std::vector<int> tracks;
        if (effects.finishRecording(tracks).isNotEmpty() || tracks != std::vector<int>{0, 1})
            return 133;
        const auto clips = effects.snapshot();
        if (!near(clips[0].source->samples.getSample(0, 0), affected) ||
            !near(clips[1].source->samples.getSample(0, 0), 0.25f))
            return 134;
        effects.audioDeviceStopped();
    }

    for (const auto queued : {false, true})
    {
        Session duplicate;
        TestDevice device;
        duplicate.audioDeviceAboutToStart(&device);
        duplicate.addTrack();
        auto input = queued ? std::make_shared<SampleInput>(0.25f, 0) : nullptr;
        RecordRoute route {0, 0, input, false, true};
        route.duplicateInput = true;
        if (!route.available(queued ? 0 : 1, duplicate.playbackGeneration())) return 551;
        duplicate.setMonitoring({route});
        std::array<float, 512> mono;
        mono.fill(0.25f);
        const float* inputs[] {mono.data()};
        juce::AudioBuffer<float> output(2, static_cast<int>(mono.size()));
        const auto process = [&] {
            duplicate.audioDeviceIOCallbackWithContext(queued ? nullptr : inputs, queued ? 0 : 1,
                output.getArrayOfWritePointers(), 2, output.getNumSamples(), {});
            return near(output.getSample(0, 100), 0.25f) && near(output.getSample(1, 100), 0.25f);
        };
        if (!process() || duplicate.record({route}, 0).isNotEmpty() || !process() ||
            (queued && input->readFrames != 2 * output.getNumSamples()))
            return 552;
        std::vector<int> recorded;
        if (duplicate.finishRecording(recorded).isNotEmpty() || recorded != std::vector<int>{0}) return 553;
        const auto clips = duplicate.snapshot();
        if (clips.size() != 1) return 554;
        const auto& samples = clips.front().source->samples;
        if (samples.getNumChannels() != 2 || samples.getNumSamples() == 0 || !near(samples.getSample(0, 0), 0.25f) ||
            !std::equal(samples.getReadPointer(0), samples.getReadPointer(0) + samples.getNumSamples(), samples.getReadPointer(1)))
            return 555;
        duplicate.audioDeviceStopped();
    }

    const auto recordingSession = std::make_unique<Session>();
    auto& session = *recordingSession;
    TestDevice device;
    session.audioDeviceAboutToStart(&device);
    for (int i = 0; i < 3; ++i)
        if (session.addTrack() != i)
            return 51;
    session.renameTrack(0, "  Guitar  ");
    session.setTrackInput(0, "Interface A", 0, true);
    session.setTrackInput(1, "Interface A", 0);
    session.setTrackInput(2, "Interface B", 1);
    session.setTempo(150);
    session.seek(3);
    auto inputA = std::make_shared<SampleInput>(0.25f, 8);
    auto inputARight = std::make_shared<SampleInput>(-0.5f, 8);
    auto inputB = std::make_shared<SampleInput>(0.75f, 19);
    const std::vector<RecordRoute> routes{{0, 0, inputA, false, true, inputARight}, {1, 0, inputA}, {2, 1, inputB}};
    if (session.record(routes, 1).isNotEmpty() || session.countInBeats() != 4)
        return 52;

    juce::AudioBuffer<float> output(2, 38400);
    const auto process = [&](int frames) {
        session.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, frames, {});
    };
    process(38400);
    if (session.countInBeats() != 2 || session.position() != 3 ||
        output.getMagnitude(0, 0, 1000) <= 0.31f || output.getMagnitude(0, 5000, 1000) != 0)
        return 53;
    process(38400);
    if (session.countInBeats() != 0 || session.position() != 3 ||
        inputA->readFrames != 76800 || inputARight->readFrames != 76800 || inputB->readFrames != 76800)
        return 54;
    session.setMonitoring({routes[0]});
    process(256);
    const auto levels = session.meters();
    if (inputA->readFrames != 77056 || inputARight->readFrames != 77056 || inputB->readFrames != 77056 ||
        !levels.tracks[0].stereo || !near(levels.tracks[0].peaks[0], 0.25f) ||
        !near(levels.tracks[0].peaks[1], 0.5f) || !near(levels.tracks[2].maximum(), 0.75f) ||
        !near(output.getSample(0, 100), 0.25f) || !near(output.getSample(1, 100), -0.5f))
        return 55;
    const auto stop = session.position();
    session.requestRecordingStop();
    process(256);
    if (session.isRecording() || session.position() != stop || inputA->readFrames != 77312 ||
        inputARight->readFrames != 77312 || inputB->readFrames != 77084 ||
        !near(output.getSample(0, 255), 0.25f) || !near(output.getSample(1, 255), -0.5f))
        return 56;
    std::vector<int> recorded;
    if (session.finishRecording(recorded).isNotEmpty() || recorded != std::vector<int>{0, 1, 2})
        return 57;
    session.setMonitoring({});
    const auto clips = session.snapshot();
    if (clips.size() != 3 || std::abs(clips[0].start - (3 - 17 / testRate)) > 1.0e-10 ||
        clips[0].start != clips[1].start || std::abs(clips[2].start - (3 - 28 / testRate)) > 1.0e-10 ||
        std::any_of(clips.begin(), clips.end(), [stop](const Clip& clip) { return std::abs(clip.end() - stop) > 1.0e-10; }) ||
        clips[0].source->samples.getNumChannels() != 2 || clips[1].source->samples.getNumChannels() != 1 ||
        !near(clips[0].source->samples.getSample(0, 0), 0.25f) || !near(clips[0].source->samples.getSample(1, 0), -0.5f) ||
        !near(clips[1].source->samples.getSample(0, 0), 0.25f) || !near(clips[2].source->samples.getSample(0, 0), 0.75f))
        return 58;
    if (!session.undo() || !session.snapshot().empty() || !session.redo() || session.snapshot() != clips)
        return 59;
    const auto original = session.arrangement();
    if (!session.moveTrack(0, 2))
        return 65;
    const auto moved = session.arrangement();
    if (moved.tracks[2].id != original.tracks[0].id || moved.tracks[0].id != original.tracks[1].id ||
        moved.tracks[2].colourIndex != original.tracks[0].colourIndex || moved.clips[0].track != 2 ||
        moved.clips[1].track != 0 || moved.clips[2].track != 1 ||
        moved.clips[0].source != original.clips[0].source || moved.clips[0].start != original.clips[0].start ||
        !session.undo() || session.snapshot() != clips ||
        !session.redo() || session.snapshot() != moved.clips || !session.undo())
        return 66;
    if (!session.removeTrack(1))
        return 67;
    const auto shortened = session.arrangement();
    if (shortened.tracks.size() != 2 || shortened.clips.size() != 2 ||
        shortened.tracks[1].id != original.tracks[2].id || shortened.clips[1].source != clips[2].source ||
        shortened.clips[1].track != 1 || session.meters().tracks.size() != 2 || !session.undo() ||
        session.snapshot() != clips || !session.redo() || session.snapshot() != shortened.clips || !session.undo())
        return 68;
    session.jump(-5);
    if (session.position() != 0)
        return 60;
    session.jump(5);
    if (session.position() != 5)
        return 61;

    const juce::TemporaryFile folder(".mydaw-test");
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const juce::ScopeGuard cleanup{[&] {
        if (folder.getFile().isAChildOf(tempRoot))
            folder.getFile().deleteRecursively();
    }};
    const auto file = folder.getFile().getChildFile("Project.mydaw");
    const auto playbackSession = std::make_unique<Session>();
    auto& reopened = *playbackSession;
    if (session.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty())
        return 62;
    const auto project = reopened.arrangement();
    if (project.bpm != 150 || project.tracks.size() != 3 || project.tracks[0].name != "Guitar" ||
        project.tracks[1].inputDevice != "Interface A" || project.tracks[2].inputDevice != "Interface B" ||
        !project.tracks[0].stereoInput || project.tracks[1].stereoInput || project.tracks[2].inputChannel != 1 ||
        project.clips[0].source->samples.getNumChannels() != 2 ||
        !near(project.clips[0].source->samples.getSample(1, 0), -0.5f))
        return 63;
    reopened.setClick(true);
    reopened.togglePlayback();
    reopened.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
    if (output.getMagnitude(0, 0, 512) < 0.30f)
        return 64;
    reopened.stop();
    auto unassigned = project.tracks[1];
    unassigned.stereoInput = true;
    unassigned.inputDevice.clear();
    if (!reopened.setTrackSettings(1, unassigned) || reopened.saveProject(file).isNotEmpty() ||
        reopened.openProject(file).isNotEmpty())
        return 117;
    auto restored = reopened.arrangement().tracks[1];
    if (!restored.stereoInput || restored.duplicateInput || restored.inputDevice.isNotEmpty() || !reopened.meters().tracks[1].stereo)
        return 118;
    restored.inputDevice = "Interface A";
    restored.inputChannel = 255;
    restored.duplicateInput = true;
    if (!reopened.setTrackSettings(1, restored) || reopened.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty())
        return 556;
    restored = reopened.arrangement().tracks[1];
    if (!restored.stereoInput || !restored.duplicateInput || restored.inputChannel != 255) return 557;
    restored.dynamicsKey = reopened.arrangement().tracks.front().id;
    if (!reopened.setTrackSettings(1, restored)) return 567;
    for (const auto keep : {true, false})
    {
        const auto beforeSplit = reopened.arrangement();
        if (!reopened.canSplitStereoTrack(0, keep) || reopened.canSplitStereoTrack(1, keep)) return 565;
        bool unloaded = true;
        if (reopened.splitStereoTrack(0, keep, unloaded).isNotEmpty() || unloaded) return 566;
        const auto split = reopened.arrangement();
        const auto left = static_cast<size_t>(keep);
        const auto right = left + 1;
        if (split.tracks.size() != beforeSplit.tracks.size() + right || split.clips.size() != beforeSplit.clips.size() + right ||
            (split.tracks[0].id == beforeSplit.tracks[0].id) != keep || (keep && !split.tracks[0].mix.muted) ||
            split.tracks[left].mix.pan != -1 || split.tracks[right].mix.pan != 1 ||
            split.tracks[left].stereoInput || split.tracks[right].stereoInput ||
            split.tracks[left].inputChannel != 0 || split.tracks[right].inputChannel != 1)
            return 567;
        for (const auto side : {left, right})
        {
            auto expected = beforeSplit.clips[0];
            const auto& clip = split.clips[side];
            expected.track = static_cast<int>(side);
            expected.source = clip.source;
            if (clip != expected || clip.source->samples.getNumChannels() != 1 ||
                !near(clip.source->samples.getSample(0, 0), side == left ? 0.25f : -0.5f))
                return 568;
        }
        if (split.tracks[right + 1].dynamicsKey != (keep ? beforeSplit.tracks[0].id : split.tracks[left].id)) return 567;
        auto savedSplit = std::make_unique<Session>();
        if (reopened.saveProject(file).isNotEmpty() || savedSplit->openProject(file).isNotEmpty() ||
            savedSplit->arrangement().tracks[right + 1].dynamicsKey != split.tracks[right + 1].dynamicsKey) return 567;
        if (!keep)
        {
            auto legacy = juce::JSON::parse(file);
            auto* root = legacy.getDynamicObject();
            if (root == nullptr) return 567;
            auto* rows = root->getProperty("tracks").getArray();
            if (rows == nullptr || rows->size() <= static_cast<int>(right + 1)) return 567;
            auto* receiver = rows->getReference(static_cast<int>(right + 1)).getDynamicObject();
            if (receiver == nullptr) return 567;
            receiver->setProperty("dynamicsKey", beforeSplit.tracks.front().id.toString());
            ProjectLoadInfo info;
            if (!file.replaceWithText(juce::JSON::toString(legacy)) || savedSplit->openProject(file, &info).isNotEmpty() ||
                !savedSplit->arrangement().tracks[right + 1].dynamicsKey.isNull() ||
                !info.recoveredDynamicsTracks.contains(split.tracks[right + 1].name)) return 567;
        }
        if (!reopened.undo() || reopened.arrangement().tracks.front().id != beforeSplit.tracks.front().id || reopened.snapshot() != beforeSplit.clips ||
            !reopened.redo() || reopened.snapshot() != split.clips || !reopened.undo())
            return 569;
    }
    return 0;
}
