#include "StudioCases.h"
#include "../../PluginHost.h"
#include "../../GuitarPatches.h"
#include <cmath>
#include <cstdio>

using namespace studio_tests;

int runGuitarRigTest(bool compare)
{
    const auto fail = [](const char* check) {
        std::fprintf(stderr, "Guitar rig: %s.\n", check);
        return 1;
    };
    const auto phrase = studio::guitarPatchAuditionPhrase(testRate);
    const auto frames = phrase.source->frameCount();
    constexpr int block = PluginRuntime::blockSize;
    TestDevice device(testRate);
    auto session = std::make_unique<Session>();
    session->audioDeviceAboutToStart(&device);
    session->setClick(false);
    const auto track = session->addTrack();
    const auto setRig = [&](int preset) {
        auto settings = studio::builtInGuitarPatch(studio::guitarPatchPresetBase + preset, false);
        if (settings.plugins.size() < 3) return false;
        settings.plugins.resize(3);
        PluginRuntime::loadStockInserts(settings, testRate, true);
        return std::all_of(settings.plugins.begin(), settings.plugins.end(), [](const auto& slot) { return slot.live != nullptr; }) &&
            session->setTrackSettings(track, settings);
    };
    if (track < 0 || !setRig(0)) return fail("load Pedalboard, Amp Head, and Cabinet IR");
    const std::vector<RecordRoute> routes {{track, 0}};
    session->setMonitoring(routes);
    if (session->record(routes, 0).isNotEmpty()) return fail("start recording");
    juce::AudioBuffer<float> output(2, block);
    float monitorPeak = 0;
    for (int start = 0; start < frames; start += block)
    {
        const auto length = std::min(block, frames - start);
        const float* input[] {phrase.source->samples.getReadPointer(0, start)};
        session->audioDeviceIOCallbackWithContext(input, 1, output.getArrayOfWritePointers(), 2, length, {});
        monitorPeak = std::max(monitorPeak, output.getMagnitude(0, length));
    }
    Session::RecordingReport report;
    std::vector<int> tracks;
    if (session->finishRecording(tracks, &report).isNotEmpty() || tracks != std::vector{track} ||
        report.missingFrames != 0 || monitorPeak < .001f) return fail("capture and monitor the entire take");
    session->setMonitoring({});
    const auto captured = session->snapshot();
    if (captured.size() != 1 || std::abs(captured.front().source->frameCount() - frames) > block)
        return fail("recorded take length");
    juce::AudioBuffer<float> dry(1, captured.front().source->frameCount());
    if (!captured.front().source->readSamples(dry, 0, 0, dry.getNumSamples()) ||
        dry.getMagnitude(0, dry.getNumSamples()) < .01f) return fail("recorded input is silent");

    const juce::TemporaryFile sandbox(".udaw-guitar-rig");
    const auto directory = sandbox.getFile();
    const auto project = directory.getChildFile("Project.udaw");
    const juce::ScopeGuard cleanup {[&] {
        session.reset();
        directory.deleteRecursively();
    }};
    const auto render = [&](const char* name) -> std::optional<juce::AudioBuffer<float>> {
        const auto file = directory.getChildFile(name);
        if (session->exportWav(file, static_cast<int>(testRate), 24).isNotEmpty()) return {};
        juce::WavAudioFormat format;
        const std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
        if (!reader || reader->sampleRate != testRate || reader->numChannels != 2 || reader->lengthInSamples < frames - block ||
            reader->lengthInSamples > frames + 2 * testRate) return {};
        juce::AudioBuffer<float> audio(2, frames - block);
        if (!reader->read(&audio, 0, audio.getNumSamples(), 0, true, true)) return {};
        for (const auto* channel : {audio.getReadPointer(0), audio.getReadPointer(1)})
            if (std::any_of(channel, channel + audio.getNumSamples(), [](float sample) { return !std::isfinite(sample); }))
                return {};
        return audio;
    };
    if (session->saveProject(project).isNotEmpty()) return fail("save the guitar project");
    const auto baseline = render("Before reopen.wav");
    if (!baseline || baseline->getMagnitude(0, baseline->getNumSamples()) < .001f)
        return fail("export the processed guitar");
    const auto rig = session->arrangement().tracks.front().plugins;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty()) return fail("reopen the guitar project");
    const auto restored = session->arrangement();
    if (restored.tracks.size() != 1 || restored.clips.size() != 1 || restored.tracks.front().plugins.size() != rig.size())
        return fail("restore the take and all three inserts");
    for (size_t i = 0; i < rig.size(); ++i)
    {
        const auto& insert = restored.tracks.front().plugins[i];
        if (!insert.live || insert.name != rig[i].name || insert.live->captureState() != rig[i].live->captureState())
            return fail("restore the original insert state and order");
    }
    auto a = render("After reopen.wav");
    if (!a) return fail("export the reopened project");
    const auto difference = [](const auto& left, const auto& right) {
        float peak = 0;
        for (int channel = 0; channel < left.getNumChannels(); ++channel)
            for (int i = 0; i < left.getNumSamples(); ++i)
                peak = std::max(peak, std::abs(left.getSample(channel, i) - right.getSample(channel, i)));
        return peak;
    };
    const auto reopenError = difference(*baseline, *a);
    if (reopenError > .0001f) return fail("reopened export differs from the original");
    std::fprintf(stderr, "Guitar take: %d frames, monitor peak %.4f, reopen peak error %.6f.\n",
        captured.front().source->frameCount(), monitorPeak, reopenError);
    if (!compare) return 0;

    if (!setRig(2)) return fail("load a different complete rig for the same take");
    auto b = render("Rig B.wav");
    if (!b) return fail("render the same take through rig B");
    const auto rms = [](const auto& audio) {
        const auto count = audio.getNumSamples();
        return std::hypot(audio.getRMSLevel(0, 0, count), audio.getRMSLevel(1, 0, count)) / std::sqrt(2.0f);
    };
    const auto rmsA = rms(*a), rmsB = rms(*b);
    if (std::min(rmsA, rmsB) <= .0001f) return fail("silent A/B render");
    const auto target = std::min(rmsA, rmsB);
    a->applyGain(target / rmsA);
    b->applyGain(target / rmsB);
    const auto errorDb = std::abs(juce::Decibels::gainToDecibels(rms(*a) / rms(*b)));
    const auto toneDifference = difference(*a, *b);
    if (errorDb > .05f || toneDifference < .001f) return fail("level matching erased the rig difference");
    std::fprintf(stderr, "Level-matched guitar A/B: %.4f dB apart, peak sample difference %.4f.\n", errorDb, toneDifference);
    return 0;
}
