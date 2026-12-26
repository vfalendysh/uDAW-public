#include "../Session.h"
#include "../Mixer.h"
#include "../DiskRecording.h"
#include "CaptureSpool.h"

#if defined(UDAW_ENABLE_TESTS)
int runSmokeTest()
{
    const juce::TemporaryFile source(".wav");
    const juce::TemporaryFile output(".wav");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = source.getFile().createOutputStream();
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
                                      .withSampleRate(24000).withNumChannels(1).withBitsPerSample(16));
    juce::AudioBuffer<float> data(1, 2400);
    for (int i = 0; i < data.getNumSamples(); ++i)
        data.setSample(0, i, i < 1200 ? 0.125f : 0.25f);
    if (!writer || !writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples()))
        return 1;
    writer.reset();

    Session session;
    if (session.importAudio(source.getFile(), 0).isNotEmpty() ||
        session.importAudio(source.getFile(), 0.025).isNotEmpty())
        return 2;

    auto clip = session.snapshot().front();
    clip.start = 0.05;
    clip.in = 0.05;
    clip.out = 0.075;
    session.edit(0, clip);
    if (session.exportWav(output.getFile()).isNotEmpty())
        return 3;

    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(output.getFile().createInputStream().release(), true));
    if (!reader || reader->lengthInSamples != 6000 || reader->sampleRate != 48000 ||
        reader->numChannels != 2 || reader->bitsPerSample != 24)
        return 4;
    juce::AudioBuffer<float> mixed(2, 6000), played(2, 6000);
    if (!reader->read(&mixed, 0, 6000, 0, true, true))
        return 5;

    const auto near = [](float actual, float expected) { return std::abs(actual - expected) < 0.001f; };
    if (!near(mixed.getSample(0, 1000), 0) || !near(mixed.getSample(0, 1800), 0.125f) ||
        !near(mixed.getSample(1, 3000), 0.375f) || !near(mixed.getSample(0, 4200), 0.25f))
        return 6;
    session.togglePlayback();
    session.audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, 6000, {});
    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < 6000; ++i)
            if (!near(played.getSample(channel, i), mixed.getSample(channel, i)))
                return 7;
    if (session.isPlaying()) return 8;

    struct PulseInput final : CaptureInput
    {
        void read(float* destination, int frames, double) noexcept override
        {
            for (int i = 0; i < frames; ++i) destination[i] = position++ == 10 ? 0.5f : 0.0f;
        }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        int position = 0;
    };

    auto looper = std::make_unique<Session>(Session::Purpose::autoLooper);
    looper->addTrack();
    looper->setClick(false);
    const RecordRoute route {0, 0, std::make_shared<PulseInput>()};
    looper->setMonitoring({route});
    if (looper->startAutoLooper(route, 0, 1).isNotEmpty()) return 9;
    const auto tick = [&] {
        looper->audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, 512, {});
    };
    tick();
    looper->requestRecordingStop();
    tick();

    const auto truncate = [](const std::shared_ptr<Session::CaptureSpool>& spool, juce::int64 bytes) {
        if (!spool || !spool->finish()) return false;
        auto output = spool->path().createOutputStream();
        return output && output->setPosition(spool->path().getSize() - bytes) && output->truncate().wasOk();
    };
    // Truncate the printed WAV but keep its header. The dry copy is too short to cover the result.
    const auto& take = looper->takes.front();
    if (!truncate(take.spool, 128 * 2 * sizeof(float)) || !truncate(take.drySpool, 256 * sizeof(float)))
        return 10;
    std::vector<int> tracks;
    Session::RecordingReport report;
    const auto removeRecoveredAudio = [&] {
        for (const auto& path : report.recoveredAudio)
            juce::File(path).deleteFile();
    };
    const auto removeLatestRecovery = juce::ScopeGuard{removeRecoveredAudio};
    if (looper->finishRecording(tracks, &report).isNotEmpty() || report.end != Session::RecordingEnd::diskSlow ||
        !report.dryAudioOmitted || !looper->autoLooperTake.drySources.empty() || looper->autoLooperTake.clips.size() != 1)
        return 11;
    const auto& kept = looper->autoLooperTake.clips.front().source->samples;
    if (kept.getNumChannels() != 2 || kept.getNumSamples() != 384 || !near(kept.getSample(0, 10), 0.5f))
        return 12;
    removeRecoveredAudio();
    looper->clearAutoLooper();
    if (looper->startAutoLooper(route, 0, 1).isNotEmpty()) return 13;
    tick();
    // Close the optional writer while capture is active to simulate a dry-only failure.
    if (!looper->takes.front().drySpool->finish()) return 14;
    tick();
    if (!looper->takes.front().dryOmitted || !looper->isPlaying()) return 15;
    looper->requestRecordingStop();
    tick();
    const auto error = looper->finishRecording(tracks, &report);
    const auto& continued = looper->autoLooperTake.clips;
    if (error.isNotEmpty() || !report.dryAudioOmitted || continued.empty() || continued.front().source->frameCount() < 1024)
    {
        std::fprintf(stderr, "Dry failure fixture: %s, dry omitted %d, printed frames %d.\n",
                     error.toRawUTF8(), report.dryAudioOmitted, continued.empty() ? 0 : continued.front().source->frameCount());
        return 16;
    }
    removeRecoveredAudio();
    looper->clearAutoLooper();
    if (looper->startAutoLooper(route, 0, 1).isNotEmpty()) return 17;
    tick();
    looper->requestRecordingStop();
    tick();
    // Lose the processed audio but keep the independent dry capture.
    const auto& failed = looper->takes.front();
    if (!failed.spool->finish() || !failed.spool->path().deleteFile()) return 18;
    const auto failure = looper->finishRecording(tracks, &report);
    const auto recoveredPath = report.recoveredAudio[0];
    if (!juce::File::isAbsolutePath(recoveredPath)) return 19;
    const juce::File recovered(recoveredPath);
    const juce::ScopeGuard removeFixture{[&] {
        if (recovered.getParentDirectory().getFileName() == "uDAW Recovered Recordings")
            recovered.deleteFile();
    }};
    if (failure.isEmpty() || looper->hasRecording() || !tracks.empty() ||
        recovered.getParentDirectory().getFileName() != "uDAW Recovered Recordings") return 19;
    auto dry = DiskRecording::CheckedReader::open(recovered);
    if (!dry || dry->readableLength() <= 0) return 20;
    auto multi = std::make_unique<Session>();
    multi->addTrack();
    multi->addTrack();
    const auto firstInput = std::make_shared<PulseInput>();
    const auto secondInput = std::make_shared<PulseInput>();
    if (multi->record({{0, 0, firstInput}, {1, 0, secondInput}}, 0).isNotEmpty()) return 21;
    const auto recordBlock = [&] {
        multi->audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, 512, {});
    };
    recordBlock();
    multi->requestRecordingStop();
    recordBlock();
    auto damaged = multi->takes.back().spool->path();
    if (!multi->takes.back().spool->finish() || !damaged.replaceWithText("Damaged capture")) return 22;
    tracks.clear();
    if (multi->finishRecording(tracks, &report).isNotEmpty() || tracks != std::vector{0} ||
        report.recoveredAudio.size() != 1 || report.end != Session::RecordingEnd::diskSlow) return 23;
    const juce::File keptCapture(report.recoveredAudio[0]);
    const juce::ScopeGuard removeDamagedFixture{[&] { keptCapture.deleteFile(); }};
    if (keptCapture.loadFileAsString() != "Damaged capture") return 24;
    return 0;
}
#endif
