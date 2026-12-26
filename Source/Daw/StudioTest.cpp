#include "MasterOutput.h"
#include "DiskRecording.h"
#include "Mixer.h"
#include "RateBridge.h"
#include "Bounce.h"
#include "PluginHost.h"
#include "GuitarPatches.h"
#include "ExportLoudness.h"
#include <cmath>
#include <future>
#include <thread>
#include "Tests/Studio/StudioCases.h"

using namespace studio_tests;

int runStudioTest()
{
    if (!liveLoudnessMeasuresStereoWindows()) return 578;
    if (!applicationInputNeedsPrintedAudio()) return 579;
    if (!loopLayersUseGroupEffects())
        return 550;
    {
        constexpr int sampleRate = 192000, stereoTracks = 16, inputChannels = stereoTracks * 2;
        const auto free = juce::File::getSpecialLocation(juce::File::tempDirectory).getBytesFreeOnVolume();
        const auto hourBytes = static_cast<int64_t>(sampleRate) * inputChannels * sizeof(float) * 3600;
        if (free >= (1LL << 29))
        {
            Session recorder;
            TestDevice device(sampleRate, 2, inputChannels);
            recorder.audioDeviceAboutToStart(&device);
            auto rates = recorder.audioRates();
            rates.recording = sampleRate;
            if (!recorder.setAudioRates(rates)) return 379;
            std::vector<RecordRoute> routes;
            std::vector<int> tracks;
            for (int i = 0; i < stereoTracks; ++i)
            {
                tracks.push_back(recorder.addTrack());
                routes.push_back({tracks.back(), i * 2, {}, false, true});
            }
            if (recorder.record(routes, 0).isNotEmpty() ||
                (free >= static_cast<int64_t>(hourBytes) + (1LL << 30) && recorder.recordingTimeRemaining() < 3599.0))
                return 380;
            juce::AudioBuffer<float> input(inputChannels, count), output(2, count);
            for (int channel = 0; channel < inputChannels; ++channel)
                std::fill_n(input.getWritePointer(channel), count, .025f + .001f * channel);
            // Cross the resident-audio limit with real writer traffic and enough time for the capture FIFO to drain.
            auto nextBlock = std::chrono::steady_clock::now();
            for (int block = 0; block < 490; ++block)
            {
                recorder.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), inputChannels,
                    output.getArrayOfWritePointers(), 2, count, {});
                nextBlock += std::chrono::milliseconds(25);
                std::this_thread::sleep_until(nextBlock);
            }
            std::vector<int> destinations;
            Session::RecordingReport report;
            if (recorder.finishRecording(destinations, &report).isNotEmpty() || destinations != tracks ||
                report.end != Session::RecordingEnd::normal)
                return 381;
            const auto captured = recorder.snapshot();
            if (captured.size() != stereoTracks ||
                std::any_of(captured.begin(), captured.end(), [](const Clip& clip) {
                    return !clip.source->disk || clip.source->samples.getNumSamples() != 0 ||
                           clip.source->channels() != 2 || clip.duration() < 11.0;
                })) return 382;
            recorder.seek(8.0);
            recorder.togglePlayback();
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 500.0;
            do
            {
                output.clear();
                recorder.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, count, {});
                if (output.getMagnitude(0, count) >= .10f) break;
                juce::Thread::sleep(2);
            } while (juce::Time::getMillisecondCounterHiRes() < deadline);
            if (output.getMagnitude(0, count) < .10f) return 383;
        }
    }
    {
        const auto free = juce::File::getSpecialLocation(juce::File::tempDirectory).getBytesFreeOnVolume();
        if (free >= (1LL << 30))
        {
            Session diskTake;
            TestDevice device(testRate, 2, 2);
            diskTake.audioDeviceAboutToStart(&device);
            const auto first = diskTake.addTrack();
            const auto second = diskTake.addTrack();
            const std::vector<RecordRoute> tracks {{first, 0, {}, false, true}, {second, 0, {}, false, true}};
            if (diskTake.record(tracks, 0).isNotEmpty() || diskTake.recordingTimeRemaining() < 900)
                return 377;
            juce::AudioBuffer<float> input(2, count), output(2, count);
            input.clear();
            diskTake.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 2, output.getArrayOfWritePointers(), 2, count, {});
            std::vector<int> destinations;
            Session::RecordingReport report;
            if (diskTake.finishRecording(destinations, &report).isNotEmpty() ||
                destinations != std::vector<int>{first, second} || report.end != Session::RecordingEnd::normal)
                return 378;
        }
    }
    {
        Arrangement project;
        project.tempoChanges.push_back({2, 30, {4, 4}});
        project.tracks.resize(1);
        project.tracks.front().mix.sharedDelaySend = 1;
        project.master.mix.sharedDelayReturn = 1;
        auto source = std::make_shared<AudioSource>();
        source->rate = testRate;
        source->samples.setSize(1, 480);
        source->samples.clear();
        source->samples.setSample(0, 0, 0.5f);
        project.clips.push_back({source, 3, 0, source->duration(), 1, false, 0});
        const auto end = Mixer::endFrame(project, testRate);
        if (end <= 9 * testRate)
            return 374;
        Mixer mixer(testRate, 1);
        juce::AudioBuffer<float> output(2, static_cast<int>(end));
        mixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
        if (output.getSample(0, static_cast<int>(9 * testRate)) < 0.06f)
            return 374;
    }
    {
        Session studio;
        if (studio.addTrack({}, true) != 0)
            return 375;
        const auto id = studio.arrangement().tracks.front().id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes.push_back({0, 4, 60, 100, 1});
        if (!studio.putMidiClip({juce::Uuid{}, id, "Later", 4, 4, pattern}) ||
            !studio.putMidiClip({juce::Uuid{}, id, "Earlier", 0, 4, pattern}))
            return 375;
        Mixer mixer(testRate, 1);
        juce::AudioBuffer<float> output(2, static_cast<int>(4 * testRate));
        mixer.render(studio.arrangement(), output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
        if (output.getMagnitude(0, static_cast<int>(3 * testRate), static_cast<int>(testRate)) < 0.1f)
            return 375;
        studio::MasterOutputView waveform;
        for (int i = 0; i < 200 && waveform.duration() == 0; ++i)
        {
            waveform.refresh(studio, 0);
            juce::Thread::sleep(10);
        }
        if (waveform.duration() <= 4.0)
            return 376;
        const auto arrangement = studio.arrangement();
        const auto compEnd = Mixer::endFrame(arrangement, testRate);
        auto alternate = arrangement.midiClips.front();
        alternate.id = juce::Uuid();
        alternate.takeLane = 1;
        alternate.beat = 20;
        if (!studio.putMidiClip(alternate)) return 1415;
        const auto withTake = studio.arrangement();
        if (Mixer::endFrame(withTake, testRate) != compEnd ||
            Mixer::endFrame(withTake, testRate, 0, 1) <= withTake.timing().midiTimeAtQuarter(alternate.end()) * testRate)
            return 1415;
    }
    const auto tunerFollowsInput = [] {
        Session tuner;
        TestDevice device;
        tuner.audioDeviceAboutToStart(&device);
        if (tuner.addTrack() != 0)
            return false;
        RecordRoute input {0, 0, {}};
        input.monitorAudible = false;
        tuner.setMonitoring({input}, 0);
        constexpr int frames = 6700;
        juce::AudioBuffer<float> in(1, frames), out(2, frames);
        for (const auto frequency : {30.8677, 110.0, 440.0})
        {
            for (int i = 0; i < frames; ++i)
            {
                const auto angle = juce::MathConstants<double>::twoPi * i * frequency / testRate;
                in.setSample(0, i, static_cast<float>(0.25 * std::sin(angle) + 0.13 * std::sin(2 * angle)));
            }
            tuner.audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), 1, out.getArrayOfWritePointers(), 2, frames, {});
            const auto snapshot = tuner.tunerSnapshot();
            const auto pitch = studio::PitchTuner::detect(snapshot);
            if (!pitch || std::abs(1200 * std::log2(*pitch / frequency)) > 3 || out.getMagnitude(0, frames) != 0)
                return false;
            const auto harmonics = studio::PitchTuner::harmonics(snapshot, *pitch);
            if (std::abs(harmonics[0].amplitude() - 0.25f) > 0.01f || std::abs(harmonics[1].amplitude() - 0.13f) > 0.01f ||
                std::any_of(harmonics.begin() + 2, harmonics.end(), [](auto harmonic) { return harmonic.amplitude() > 0.005f; }))
                return false;
        }
        in.clear();
        tuner.audioDeviceIOCallbackWithContext(in.getArrayOfReadPointers(), 1, out.getArrayOfWritePointers(), 2, frames, {});
        return !studio::PitchTuner::detect(tuner.tunerSnapshot());
    };
    if (!tunerFollowsInput())
        return 121;
    if (!graphicEqShapesOutput())
        return 54;
    if (!monitorMatchesClip(MonitorTransport::stopped)) return 151;
    if (!monitorMatchesClip(MonitorTransport::playback)) return 152;
    if (!monitorMatchesClip(MonitorTransport::recording)) return 153;
    {
        constexpr int frames = 24000;
        auto tone = std::make_shared<AudioSource>();
        tone->rate = testRate;
        tone->name = "Stereo tone";
        tone->samples.setSize(2, frames);
        for (int i = 0; i < frames; ++i)
        {
            tone->samples.setSample(0, i, static_cast<float>(0.2 * std::sin(2 * std::numbers::pi * 440 * i / testRate)));
            tone->samples.setSample(1, i, static_cast<float>(0.1 * std::sin(2 * std::numbers::pi * 880 * i / testRate)));
        }
        Session edit;
        Clip clip {tone, 0, 0.05, 0.45};
        clip.fadeIn = 0.05;
        int index = -1;
        const auto unchanged = clip;
        if (Session::renderStretchedClip(clip, clip.duration() + 0.000001, edit.audioMemoryAvailable()).isNotEmpty() ||
            clip != unchanged)
            return 151;
        if (edit.pasteClip(clip, 0, 0, index).isNotEmpty() || index != 0 ||
            Session::renderStretchedClip(clip, 0.6, edit.audioMemoryAvailable()).isNotEmpty() ||
            clip.source->samples.getNumSamples() != 28800 || !near(static_cast<float>(clip.fadeIn), 0.075f))
            return 143;
        for (int channel = 0; channel < 2; ++channel)
        {
            auto crossings = 0;
            const auto* data = clip.source->samples.getReadPointer(channel);
            for (int i = 6001; i <= 18000; ++i)
                crossings += data[i - 1] < 0 && data[i] >= 0;
            if (std::abs(crossings * 4 - (channel + 1) * 440) > 12)
                return 144;
        }
        if (!edit.installRenderedClips({{index, clip}}, edit.revision()) ||
            edit.snapshot().front().source == tone || !edit.undo() || edit.snapshot().front().source != tone ||
            !edit.redo() || edit.snapshot().front().source != clip.source)
            return 145;
    }
    if (!masterSpectrumReadsStereo() || !trackSpectrumReadsOnlyItsChannel())
        return 55;
    if (!synthFollowsTempo())
        return 56;
    {
        auto patch = SynthSettings::preset(4);
        patch.octaveB = 1;
        patch.detune = 0;
        patch.resonance = 0;
        patch.sustain = 100;
        juce::MidiBuffer trigger;
        trigger.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(100)), 0);
        juce::AudioBuffer<float> samples(2, 12000);
        const auto harmonic = [&](bool fm) {
            patch.frequencyModulation = fm;
            AnalogSynth synth;
            samples.clear();
            synth.render(patch, trigger, samples.getWritePointer(0), samples.getWritePointer(1), 12000, testRate, 0, 120);
            const auto angular = 2 * std::numbers::pi * 3 * juce::MidiMessage::getMidiNoteInHertz(48) / testRate;
            double cosine = 0, sine = 0;
            const auto* data = samples.getReadPointer(0);
            for (int i = 2000; i < 12000; ++i)
            {
                cosine += data[i] * std::cos(angular * i);
                sine += data[i] * std::sin(angular * i);
            }
            return std::hypot(cosine, sine) / 5000;
        };
        const auto analogue = harmonic(false);
        const auto modulated = harmonic(true);
        if (modulated <= 0.03 || modulated <= 4 * analogue)
            return 150;
    }
    {
        Session synth;
        if (synth.addSynthTrack(0) != 0 || !synth.undo() || !synth.arrangement().tracks.empty() || !synth.redo())
            return 137;
        const auto original = synth.arrangement();
        if (original.midiClips.size() != 1 || original.midiClips.front().length != 16 || !original.tracks.front().synth)
            return 138;
        constexpr int slice = 1024;
        juce::AudioBuffer<float> played(2, slice), dry(2, slice * 2);
        Mixer reference(testRate, original.tracks.size());
        reference.render(original, dry.getArrayOfWritePointers(), 2, slice * 2, 0);
        synth.togglePlayback();
        synth.audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, slice, {});
        if (played.getMagnitude(0, 0, slice) <= 0.01f)
            return 139;
        auto patch = *original.tracks.front().synth;
        patch.oscA = 3;
        patch.transpose = 12;
        patch.layers[0] = {1, 7, 55};
        synth.setSynthPreview(original.tracks.front().id, patch);
        synth.audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, slice, {});
        played.addFrom(0, 0, dry, 0, slice, slice, -1.0f);
        if (played.getMagnitude(0, 0, slice) <= 0.015f || !synth.isPlaying() || synth.revision() != original.revision ||
            synth.arrangement().tracks.front().synth != original.tracks.front().synth)
            return 140;
        synth.setSynthPreview(original.tracks.front().id, std::nullopt);
        synth.stop();
        synth.seek(0);
        synth.togglePlayback();
        synth.audioDeviceIOCallbackWithContext(nullptr, 0, played.getArrayOfWritePointers(), 2, slice, {});
        played.addFrom(0, 0, dry, 0, 0, slice, -1.0f);
        if (played.getMagnitude(0, 0, slice) > 0.00001f)
            return 141;
    }
    Session session;
    TestDevice device;
    session.audioDeviceAboutToStart(&device);
    if (session.addTrack() != 0 || !captureTake(session, 0, 0))
        return 31;
    auto clips = session.snapshot();
    if (clips.size() != 1 || clips[0].track != 0 || clips[0].start != takeStart / testRate ||
        clips[0].source->samples.getNumChannels() != 1 || clips[0].source->samples.getNumSamples() != count)
        return 32;
    if (!session.undo() || !session.snapshot().empty() || !session.redo() || session.snapshot() != clips)
        return 33;
    const auto at = (takeStart + count / 2) / testRate;
    const auto lastRepeat = session.repeatClip(0, 3);
    const auto repeated = session.snapshot();
    if (lastRepeat != 3 || repeated.size() != 4 || repeated.back().source != clips.front().source ||
        std::abs(repeated[2].start - repeated[1].end()) > 1.0e-12 ||
        std::abs(repeated[3].end() - (clips.front().start + 4 * clips.front().duration())) > 1.0e-12 ||
        !session.undo() || session.snapshot() != clips)
        return 142;
    if (session.split(0, at) != 1 || session.duplicate(1) != 2)
        return 34;
    clips = session.snapshot();
    if (clips.size() != 3 || clips[1].track != 0 || clips[2].track != 0 ||
        std::abs(clips[0].end() - clips[1].start) > 1.0e-12 ||
        std::abs(clips[1].end() - clips[2].start) > 1.0e-12)
        return 35;
    session.remove(2);
    if (!session.undo() || session.snapshot() != clips || !session.redo() || session.snapshot().size() != 2)
        return 36;
    if (session.addTrack() != 1 || !captureTake(session, 1, 0.5f))
        return 37;

    MixSettings settings;
    settings.pan = -1;
    settings.solo = true;
    session.setTrackMix(0, settings);
    session.setMaster(0.5f);
    const auto project = session.arrangement();
    Mixer mixer(testRate, project.tracks.size());
    juce::AudioBuffer<float> block(2, count);
    mixer.render(project, block.getArrayOfWritePointers(), 2, count, 0);
    const auto levels = mixer.levels();
    if (!near(block.getSample(0, takeStart + 10), 0.25f) || !near(block.getSample(1, takeStart + 10), 0) ||
        !near(levels.tracks[0].peaks[0], 0.5f) || !near(levels.tracks[0].peaks[1], 0) ||
        !near(levels.tracks[1].maximum(), 0) || !near(levels.master.maximum(), 0.25f))
        return 38;
    settings.solo = false;
    settings.pan = 0;
    session.setTrackMix(0, settings);
    session.setMaster(1.5f);
    mixer.render(session.arrangement(), block.getArrayOfWritePointers(), 2, count, 0);
    if (!mixer.levels().clipped || !near(block.getSample(0, takeStart + 10), 1))
        return 39;
    mixer.clearPeak();
    if (mixer.levels().clipped)
        return 40;

    settings.solo = true;
    session.setMaster(1);
    settings.eq = 6;
    session.setTrackMix(0, settings);
    mixer.reset();
    mixer.render(session.arrangement(), block.getArrayOfWritePointers(), 2, count, 0);
    if (std::abs(block.getSample(0, 1600) - 0.25f) > 0.005f)
        return 47;
    settings.eq = 0;
    settings.compression = 0.8f;
    session.setTrackMix(0, settings);
    mixer.reset();
    mixer.render(session.arrangement(), block.getArrayOfWritePointers(), 2, count, 0);
    if (block.getSample(0, 3000) > 0.25f || block.getSample(0, 3000) <= 0.05f)
        return 48;

    settings.eq = 4;
    settings.graphicEq.enabled = true;
    settings.graphicEq.gains[0] = 4;
    settings.compression = 0.45f;
    settings.reverb = 0.65f;
    session.setTrackMix(0, settings);
    session.setMaster(0.8f);
    auto masterEq = session.arrangement().master.mix;
    masterEq.graphicEq.enabled = true;
    masterEq.graphicEq.gains[1] = -3;
    session.setMasterMix(masterEq);
    if (!renderMatches(session))
        return 41;
    masterEq.graphicEq = {};
    session.setMasterMix(masterEq);
    settings.effectsEnabled = false;
    session.setTrackMix(0, settings);
    const auto dry = session.arrangement();
    mixer.reset();
    mixer.render(dry, block.getArrayOfWritePointers(), 2, count, 0);
    if (!near(block.getSample(0, takeStart + 80), 0.4f) || Mixer::endFrame(dry, testRate) != takeStart + count)
        return 49;
    session.stop();
    session.setMasterBalance(1);
    session.togglePlayback();
    session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, count, {});
    const auto output = session.meters().master;
    if (block.getMagnitude(0, 0, count) != 0 || !near(block.getSample(1, takeStart + 80), 0.4f) ||
        output.peaks[0] != 0 || !near(output.peaks[1], 0.4f))
        return 50;
    const std::atomic<bool> cancelled {false};
    const auto waveform = StereoWaveform::render(session.arrangement(), testRate, cancelled);
    const auto bucket = static_cast<size_t>((takeStart + 80) / (waveform.secondsPerPoint * testRate));
    if (bucket >= waveform.points.size() || waveform.points[bucket].high[0] != 0 ||
        !near(waveform.points[bucket].high[1], 0.4f))
        return 116;
    session.stop();
    session.setClick(true);
    session.setMasterMute(true);
    session.togglePlayback();
    session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, count, {});
    if (block.getMagnitude(0, count) != 0 || session.meters().master.maximum() != 0)
        return 70;
    const juce::TemporaryFile silentMix(".wav");
    if (session.exportWav(silentMix.getFile()).isNotEmpty())
        return 75;
    {
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(silentMix.getFile().createInputStream().release(), true));
        if (!reader || !reader->read(&block, 0, count, 0, true, true) || block.getMagnitude(0, count) != 0)
            return 76;
    }
    session.stop();
    session.setClick(false);
    session.setMasterMute(false);
    session.setMasterBalance(0);
    auto dynamicsFixture = session.arrangement();
    dynamicsFixture.master.mix = {};
    auto& dynamicMix = dynamicsFixture.tracks[0].mix;
    dynamicMix = {};
    dynamicMix.solo = true;
    Mixer dynamicsMixer(testRate, dynamicsFixture.tracks.size());
    dynamicMix.dynamics[DynamicsProcessor::compressor].enabled = false;
    dynamicMix.dynamics[DynamicsProcessor::limiter] = {true, {-12}};
    dynamicsMixer.render(dynamicsFixture, block.getArrayOfWritePointers(), 2, count, 0);
    if (!near(block.getMagnitude(0, 0, count), juce::Decibels::decibelsToGain(-12.0f)))
        return 123;
    dynamicMix.dynamics[DynamicsProcessor::limiter].enabled = false;
    dynamicMix.dynamics[DynamicsProcessor::gate] = {true, {-3, 4, 1, 5, 0}};
    dynamicsMixer.reset();
    dynamicsMixer.render(dynamicsFixture, block.getArrayOfWritePointers(), 2, count, 0);
    if (block.getSample(0, 3000) > 0.002f)
        return 124;
    dynamicMix.dynamics[DynamicsProcessor::gate].enabled = false;
    dynamicMix.dynamics.quick = false;
    dynamicMix.dynamics[DynamicsProcessor::compressor] = {true, {-20, 4, 3, 120, 0}};
    dynamicsMixer.reset();
    dynamicsMixer.render(dynamicsFixture, block.getArrayOfWritePointers(), 2, count, 0);
    if (block.getSample(0, 3000) < 0.12f || block.getSample(0, 3000) > 0.18f)
        return 125;
    dynamicMix.dynamics[DynamicsProcessor::gate] = {true, {-40, 4, 1, 5}};
    dynamicMix.dynamics[DynamicsProcessor::compressor].parameters = {0, 4, 3, 120, 6};
    dynamicMix.dynamics[DynamicsProcessor::limiter].enabled = true;
    const auto renderDynamics = [&] {
        dynamicsMixer.reset();
        dynamicsMixer.render(dynamicsFixture, block.getArrayOfWritePointers(), 2, count, 0);
        return block.getSample(0, 3000);
    };
    const auto limitedAfterCompression = renderDynamics();
    std::swap(dynamicMix.dynamics.order[1], dynamicMix.dynamics.order[2]);
    const auto limitedBeforeCompression = renderDynamics();
    if (!near(limitedAfterCompression, juce::Decibels::decibelsToGain(-12.0f)) ||
        !near(limitedBeforeCompression, limitedAfterCompression * juce::Decibels::decibelsToGain(6.0f)))
        return 130;
    settings.effectsEnabled = true;
    settings.sharedReverbSend = 0.5f;
    session.setTrackMix(0, settings);
    auto shared = session.arrangement();
    auto& sendOnly = shared.tracks[0].mix;
    sendOnly.eq = sendOnly.compression = sendOnly.reverb = 0;
    sendOnly.graphicEq = {};
    auto returnOff = shared;
    returnOff.master.mix.sharedReverbReturn = 0;
    const auto dryLast = static_cast<int>(Mixer::endFrame(returnOff, testRate));
    if (Mixer::endFrame(shared, testRate) != dryLast + 2 * static_cast<int64_t>(testRate))
        return 118;
    juce::AudioBuffer<float> wetTest(2, dryLast + 2048);
    Mixer sharedMixer(testRate, shared.tracks.size());
    sharedMixer.render(shared, wetTest.getArrayOfWritePointers(), 2, wetTest.getNumSamples(), 0);
    const auto wetTail = wetTest.getMagnitude(0, dryLast, 2048);
    if (wetTail <= 0.0001f)
        return 119;
    sendOnly.gain *= 0.5f;
    sharedMixer.reset();
    sharedMixer.render(shared, wetTest.getArrayOfWritePointers(), 2, wetTest.getNumSamples(), 0);
    if (!near(wetTest.getMagnitude(0, dryLast, 2048), wetTail * 0.5f)) return 131;
    sharedMixer.reset();
    sharedMixer.render(returnOff, wetTest.getArrayOfWritePointers(), 2, wetTest.getNumSamples(), 0);
    if (wetTest.getMagnitude(0, dryLast, 2048) != 0.0f)
        return 120;
    Arrangement echo;
    echo.bpm = 120;
    echo.tracks.resize(1);
    echo.tracks.front().mix.sharedDelaySend = 0.5f;
    echo.master.mix.sharedDelayReturn = 0.8f;
    auto pulse = std::make_shared<AudioSource>();
    pulse->rate = testRate;
    pulse->samples.setSize(2, 16);
    pulse->samples.clear();
    pulse->samples.setSample(0, 0, 0.5f);
    Clip pulseClip;
    pulseClip.source = pulse;
    pulseClip.out = pulse->duration();
    echo.clips.push_back(pulseClip);
    for (const bool masterReverb : {false, true})
    {
        auto automated = echo;
        automated.tracks.front().mix.sharedDelaySend = 0;
        auto& channel = masterReverb ? automated.master : automated.tracks.front();
        channel.mix.reverb = 1;
        channel.automation[static_cast<size_t>(AutomationParameter::reverb)] = {{3, 0}};
        if (Mixer::endFrame(automated, testRate) != 16 + 2 * static_cast<int64_t>(testRate)) return 1411;
        Mixer renderer(testRate, 1);
        juce::AudioBuffer<float> tail(2, 8192);
        renderer.render(automated, tail.getArrayOfWritePointers(), 2, 8192, 0);
        if (tail.getMagnitude(0, 16, 8192 - 16) < 0.0001f) return 1411;
        channel.automation[static_cast<size_t>(AutomationParameter::reverb)] = {{0, 0}};
        if (Mixer::endFrame(automated, testRate) != 16) return 1411;
    }
    const auto interval = static_cast<int>(testRate / 2);
    juce::AudioBuffer<float> echoes(2, 2 * interval + 1);
    Mixer echoMixer(testRate, echo.tracks.size());
    echoMixer.render(echo, echoes.getArrayOfWritePointers(), 2, echoes.getNumSamples(), 0);
    if (!near(echoes.getSample(0, interval), 0.2f) || !near(echoes.getSample(0, 2 * interval), 0.07f) ||
        echoes.getMagnitude(1, 0, echoes.getNumSamples()) != 0 || Mixer::endFrame(echo, testRate) != 16 + 8 * interval)
        return 128;
    auto master = session.arrangement().master;
    master.mix.eq = -3;
    master.mix.compression = 0.25f;
    master.mix.reverb = 0.4f;
    master.mix.sharedReverbReturn = 0.8f;
    master.mix.dynamics.quick = false;
    master.mix.dynamics[DynamicsProcessor::compressor] = {true, {-12, 3, 8, 120, 1}};
    master.mix.dynamics[DynamicsProcessor::limiter] = {true, {-3}};
    const auto trackTail = Mixer::endFrame(session.arrangement(), testRate);
    if (!session.setMasterSettings(master) || !renderMatches(session) ||
        Mixer::endFrame(session.arrangement(), testRate) != trackTail + 2 * static_cast<int64_t>(testRate))
        return 109;
    settings.sharedDelaySend = 0.25f;
    session.setTrackMix(0, settings);
    master.mix.sharedDelayReturn = 0.6f;
    if (!session.setMasterSettings(master))
        return 129;

    const juce::TemporaryFile folder(".mydaw-test");
    const auto tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const juce::ScopeGuard cleanup{[&] {
        if (folder.getFile().isAChildOf(tempRoot))
            folder.getFile().deleteRecursively();
    }};
    const auto file = folder.getFile().getChildFile("Project.mydaw");
    Session reopened;
    if (session.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty())
        return 42;
    const auto saved = reopened.arrangement();
    if (saved.clips.size() != 3 || saved.tracks.size() != 2 || saved.tracks[0].mix != settings ||
        saved.master.mix != master.mix || saved.clips[0].source != saved.clips[1].source ||
        !renderMatches(reopened))
        return 43;
    session.setMasterBalance(-0.3f);
    session.setMasterMute(true);
    if (session.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        !reopened.arrangement().master.mix.muted || !near(reopened.arrangement().master.mix.pan, -0.3f))
        return 77;

    auto legacy = juce::JSON::parse(file);
    auto* root = legacy.getDynamicObject();
    auto* oldRows = root != nullptr ? root->getProperty("clips").getArray() : nullptr;
    if (oldRows == nullptr)
        return 44;
    root->setProperty("version", 1);
    root->removeProperty("tracks");
    root->removeProperty("master");
    const auto audioFiles = Session::projectAudioFiles(file);
    for (const auto& [id, asset] : audioFiles)
    {
        const auto legacyFile = asset.getSiblingFile(id.toString() + ".wav");
        if (asset != legacyFile && !asset.copyFileTo(legacyFile))
            return 45;
    }
    for (auto& row : *oldRows)
        row.getDynamicObject()->removeProperty("asset");
    oldRows->getReference(0).getDynamicObject()->setProperty("gain", 0.75);
    oldRows->getReference(1).getDynamicObject()->setProperty("muted", true);
    if (!file.replaceWithText(juce::JSON::toString(legacy)) || reopened.openProject(file).isNotEmpty())
        return 45;
    const auto migrated = reopened.arrangement();
    return !migrated.master.mix.muted && migrated.master.mix.pan == 0 &&
           migrated.tracks.size() == 3 && near(migrated.tracks[0].mix.gain, 0.75f) &&
           migrated.tracks[1].mix.muted && migrated.clips[1].track == 1 && !migrated.clips[1].muted ? 0 : 46;
}
