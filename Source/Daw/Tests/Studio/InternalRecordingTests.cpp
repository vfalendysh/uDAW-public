#include "StudioCases.h"
#include "../../Drummer.h"
#include "../../InternalRecording.h"
#include "../../Mixer.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include <cstdio>

namespace studio_tests
{
namespace
{
bool captureRateBoundaryCheck(int recordingRate, bool split, bool deviceLost)
{
    constexpr int frames = 1031, directLatency = 16;
    const auto sample = [](int i) { return .04f * ((i % 17) - 8); };
    auto session = std::make_unique<Session>();
    TestDevice device(testRate, 2, 1);
    session->audioDeviceAboutToStart(&device);
    const auto source = session->addTrack();
    const auto tap = session->addTrack();
    const auto direct = session->addTrack();
    auto rates = session->audioRates();
    rates.recording = recordingRate;
    if (!session->setAudioRates(rates)) return false;
    auto track = session->arrangement().tracks[static_cast<size_t>(tap)];
    track.internalInputSource = session->arrangement().tracks[static_cast<size_t>(source)].id;
    if (!session->setTrackSettings(tap, track)) return false;

    auto input = std::make_shared<AudioSource>();
    input->name = "Recording clock fixture";
    input->rate = testRate;
    input->samples.setSize(1, frames + directLatency);
    for (int i = 0; i < input->samples.getNumSamples(); ++i)
        input->samples.setSample(0, i, sample(i));
    Session::buildPeaks(*input);
    int clip = -1;
    if (session->pasteClip({input, 0, 0, input->duration()}, source, 0, clip).isNotEmpty()) return false;
    RecordRoute internal;
    internal.track = tap;
    internal.internalSource = track.internalInputSource;
    if (session->record({internal, RecordRoute{direct, 0}}, 0).isNotEmpty()) return false;

    juce::AudioBuffer<float> sink(2, frames);
    const auto send = [&](int first, int count) {
        const float* inputs[] {input->samples.getReadPointer(0, first)};
        session->audioDeviceIOCallbackWithContext(inputs, 1, sink.getArrayOfWritePointers(), 2, count, {});
    };
    constexpr std::array blocks {1, 2, 77, 3, 257};
    for (int first = 0, block = 0; first < frames;)
    {
        const auto count = std::min(frames - first, split ? blocks[block++ % blocks.size()] : frames);
        send(first, count);
        first += count;
    }
    if (deviceLost) session->audioDeviceStopped();
    else
    {
        session->requestRecordingStop();
        send(frames, directLatency);
    }

    std::vector<int> recorded;
    Session::RecordingReport report;
    if (session->finishRecording(recorded, &report).isNotEmpty() || recorded != std::vector<int>{tap, direct} ||
        report.missingFrames != 0 ||
        report.end != (deviceLost ? Session::RecordingEnd::deviceLost : Session::RecordingEnd::normal)) return false;
    const auto opened = session->arrangement();
    for (const int row : {tap, direct})
    {
        const auto take = std::find_if(opened.clips.begin(), opened.clips.end(), [&](const Clip& item) {
            return item.track == row;
        });
        const auto skip = row == direct ? directLatency : 0;
        const auto end = frames + (row == direct && !deviceLost ? directLatency : 0);
        const auto first = static_cast<int>(std::llround(skip * recordingRate / testRate));
        const auto length = static_cast<int>(std::llround(end * recordingRate / testRate)) - first;
        if (take == opened.clips.end() || take->source->rate != recordingRate) return false;
        const auto offset = static_cast<int>(std::llround(take->in * recordingRate));
        if (take->source->frameCount() != offset + length)
            return false;
        juce::AudioBuffer<float> result(1, length);
        if (!take->source->readSamples(result, 0, offset, length)) return false;
        for (int i = 0; i < length; ++i)
        {
            const auto position = std::min((first + i) * testRate / recordingRate, static_cast<double>(end - 1));
            const auto lower = static_cast<int>(position);
            const auto expected = std::lerp(sample(lower), sample(std::min(end - 1, lower + 1)),
                                            static_cast<float>(position - lower));
            if (std::abs(result.getSample(0, i) - expected) > 0.0001f) return false;
        }
    }
    return true;
}
}

int exerciseInternalRecording()
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Internal recording: %s failed.\n", stage);
        return 2305;
    };
    for (const auto rate : {44100, 96000})
        for (const auto split : {false, true})
            if (!captureRateBoundaryCheck(rate, split, split))
                return fail("callback-independent samples across rate conversion and stop");

    auto session = std::make_unique<Session>();
    TestDevice device(48000, 2, 1);
    session->audioDeviceAboutToStart(&device);
    const auto source = session->addTrack();
    const auto bus = session->addTrack({}, false, true);
    const auto destination = session->addTrack();
    const auto parallel = session->addTrack();
    const auto external = session->addTrack("Hardware fixture");
    const auto project = session->arrangement();
    const auto busId = project.tracks[static_cast<size_t>(bus)].id;
    const auto effects = PluginRuntime::stockEffects();
    const auto makeInsert = [&](const char* id) {
        const auto found = std::find_if(effects.begin(), effects.end(), [&](const auto& effect) { return effect.fileOrIdentifier == id; });
        if (found == effects.end()) return PluginSlot{};
        PluginSlot slot{found->name, found->createXml()->toString()};
        juce::String error;
        slot.live = PluginRuntime::load(slot, testRate, false, error);
        return slot;
    };
    const auto hosted = PluginRuntime::installedUdawPlugin("uDAW Stereo Tempo Delay");
    if (!hosted) return fail("find bundled tempo delay");
    PluginSlot delay{hosted->name, hosted->createXml()->toString()};
    juce::String error;
    delay.live = PluginRuntime::load(delay, testRate, false, error);
    auto latency = makeInsert("udaw.master-finish");
    if (!delay.live || !delay.live->setPatchParameter("Delay sync", 1.0f / 7.0f) ||
        !latency.live || latency.live->latencySamples() <= 0)
        return fail("tempo effect and latency fixture");
    auto group = project.tracks[static_cast<size_t>(bus)];
    group.mix.gain = 0.65f;
    group.mix.pan = -0.30f;
    group.plugins = {delay};
    auto late = project.tracks[static_cast<size_t>(parallel)];
    late.plugins = {latency};
    auto record = project.tracks[static_cast<size_t>(destination)];
    record.internalInputSource = busId;
    record.stereoInput = true;
    record.monitor = true;
    record.recordingOffset = 3.0 / testRate;
    const auto recordId = record.id;
    if (source != 0 || !session->setTrackOutput(project.tracks.front().id, busId) ||
        !session->setTrackSettings(bus, group) || !session->setTrackSettings(parallel, late) ||
        !session->setTrackSettings(destination, record) || session->toggleTrackMonitoring(destination))
        return fail("routing and capture-only monitoring");
    const auto input = [&](float left, float right, int frames) {
        auto audio = std::make_shared<AudioSource>();
        audio->name = "Internal tap input";
        audio->rate = testRate;
        audio->samples.setSize(2, frames);
        juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), left, frames);
        juce::FloatVectorOperations::fill(audio->samples.getWritePointer(1), right, frames);
        Session::buildPeaks(*audio);
        return audio;
    };
    constexpr int start = 4800, duration = 30119, onset = 176;
    const TimeRange punch{start / testRate, (start + duration) / testRate};
    auto pulse = input(0.4f, 0.6f, 88);
    auto old = input(0.8f, 0.8f, duration);
    int clip = -1;
    if (session->pasteClip({pulse, 0, 0, pulse->duration()}, source, (start + onset) / testRate, clip).isNotEmpty() ||
        session->pasteClip({old, 0, 0, old->duration()}, destination, punch.start, clip).isNotEmpty())
        return fail("punch material");
    if (!session->setTrackOutput(recordId, busId) || session->record(destination).isEmpty() ||
        !session->setTrackOutput(recordId, juce::Uuid::null()))
        return fail("feedback preflight");
    auto reference = session->arrangement();
    reference.tracks[static_cast<size_t>(destination)].mix.muted = true;
    if (const auto message = Drummer::prepareBacking(reference, testRate, juce::Uuid::null()); message.isNotEmpty())
        return fail("independent reference plugins");
    juce::AudioBuffer<float> expected(2, duration), output(2, 257);
    Mixer offline(testRate, reference.tracks.size());
    offline.render(reference, expected.getArrayOfWritePointers(), 2, duration, start);
    if (std::abs(expected.getSample(0, onset)) < 0.05f || expected.getMagnitude(0, 23000, 2000) < 0.01f)
        return fail("controlled quarter-note echo");

    session->setMaster(0.5f);
    session->setRange(punch);
    session->setPunchEnabled(true);
    session->setClick(false);
    RecordRoute routed;
    routed.track = destination;
    routed.internalSource = busId;
    routed.stereo = true;
    if (const auto message = session->record({routed}, 1); message.isNotEmpty())
        return fail("start count-in with internal input");
    for (int i = 0; i < 510 && session->isRecording(); ++i)
    {
        const auto before = session->position();
        session->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, output.getNumSamples(), {});
        if (before > punch.start + 0.04 && before < punch.end && output.getMagnitude(0, output.getNumSamples()) > 0.22f)
            return fail("recording destination stays silent and the source is heard once");
    }
    std::vector<int> recorded;
    Session::RecordingReport report;
    if (session->isRecording() || session->finishRecording(recorded, &report).isNotEmpty() ||
        recorded != std::vector{destination} || report.end != Session::RecordingEnd::normal)
        return fail("exact final punch block and disk writer");
    const auto loaded = session->arrangement();
    const auto take = std::find_if(loaded.clips.begin(), loaded.clips.end(), [&](const Clip& item) {
        return item.track == destination && item.source->temporaryRecording;
    });
    if (take == loaded.clips.end() || !take->source->disk || take->source->frameCount() != duration ||
        std::abs(take->start - (punch.start + record.recordingOffset)) > 0.5 / testRate ||
        std::abs(take->end() - punch.end) > 0.5 / testRate || take->source->channels() != 2)
        return fail("disk-backed stereo asset and one placement offset");
    juce::AudioBuffer<float> print(2, duration);
    if (!take->source->readSamples(print, 0, 0, duration)) return fail("read the take from disk");
    for (int channel = 0; channel < 2; ++channel)
        for (int frame = 0; frame < duration; ++frame)
            if (std::abs(print.getSample(channel, frame) - expected.getSample(channel, frame)) > 0.002f)
            {
                std::fprintf(stderr, "Internal tap channel %d sample %d: got %.6f expected %.6f\n",
                             channel, frame, print.getSample(channel, frame), expected.getSample(channel, frame));
                return fail("sample-aligned pre-Master render and excluded count-in");
            }

    juce::TemporaryFile folder{".udaw-test"};
    const juce::ScopeGuard cleanup{[&] {
        const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory);
        if (folder.getFile().isAChildOf(temp)) folder.getFile().deleteRecursively();
    }};
    const auto path = folder.getFile().getChildFile(studio::projectFiles::manifest);
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(path).isNotEmpty() || reopened->openProject(path).isNotEmpty() ||
        reopened->arrangement().tracks[static_cast<size_t>(destination)].internalInputSource != busId ||
        !reopened->undo() || !reopened->redo() || !reopened->removeTrack(bus))
        return fail("project media and input UUID recovery");
    const auto missing = reopened->arrangement();
    const auto& missingTrack = missing.tracks[static_cast<size_t>(destination - 1)];
    if (missingTrack.internalInputSource != busId || !studio::internalInputProblem(missing.tracks, missingTrack) ||
        !reopened->undo())
        return fail("missing source stays unavailable without changing the input");

    auto rates = session->audioRates();
    rates.recording = 44100;
    record.stereoInput = false;
    record.recordingOffset = 0;
    if (!session->setAudioRates(rates) || !session->setTrackSettings(destination, record))
        return fail("mono and recording-rate setup");
    session->setRange({punch.start, punch.start + 511.0 / testRate});
    RecordRoute internal;
    internal.track = destination;
    internal.internalSource = busId;
    if (session->record({internal, RecordRoute{external, 0}}, 0).isNotEmpty())
        return fail("mixed internal and hardware take");
    juce::AudioBuffer<float> inputBuffer(1, 257);
    juce::FloatVectorOperations::fill(inputBuffer.getWritePointer(0), 0.17f, inputBuffer.getNumSamples());
    for (int i = 0; i < 8 && session->isRecording(); ++i)
        session->audioDeviceIOCallbackWithContext(inputBuffer.getArrayOfReadPointers(), 1, output.getArrayOfWritePointers(), 2,
                                                  output.getNumSamples(), {});
    recorded.clear();
    if (session->isRecording() || session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{destination, external})
        return fail("hardware drain preserves the internal partial block");
    const auto mixed = session->arrangement();
    const auto mono = std::find_if(mixed.clips.begin(), mixed.clips.end(), [&](const Clip& item) {
        return item.track == destination && item.source->rate == 44100 && item.source->channels() == 1;
    });
    if (mono == mixed.clips.end() || mono->source->frameCount() != std::lround(511.0 * 44100 / testRate))
        return fail("precise rate-converted sample count");
    juce::AudioBuffer<float> downmix(1, mono->source->frameCount());
    if (!mono->source->readSamples(downmix, 0, 0, downmix.getNumSamples()) || downmix.getMagnitude(0, downmix.getNumSamples()) < 0.1f)
        return fail("mono sum contains the source");

    session->setPunchEnabled(false);
    session->setLoopEnabled(true);
    if (session->record({internal}, 0).isNotEmpty()) return fail("begin internal loop takes");
    for (int i = 0; i < 4; ++i)
        session->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, output.getNumSamples(), {});
    session->requestRecordingStop();
    for (int i = 0; i < 4 && session->isRecording(); ++i)
        session->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, output.getNumSamples(), {});
    recorded.clear();
    if (session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{destination})
        return fail("finish internal loop takes");
    const auto looped = session->arrangement();
    if (std::count_if(looped.clips.begin(), looped.clips.end(), [&](const Clip& item) {
            return item.track == destination && item.lane > 0;
        }) < 2) return fail("separate loop passes become take lanes");
    session->setLoopEnabled(false);
    if (session->record({internal}, 1).isNotEmpty()) return fail("start cancellable count-in");
    session->requestRecordingStop();
    recorded.clear();
    session->finishRecording(recorded);
    if (!recorded.empty()) return fail("count-in cancellation creates no take");
    return 0;
}
}
