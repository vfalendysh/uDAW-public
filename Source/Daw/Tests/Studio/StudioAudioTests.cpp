#include "StudioCases.h"
#include "../../Mixer.h"
#include "../../RecordingInput.h"
#include "../../ExportLoudness.h"
#include <cmath>
#include <cstdio>

namespace studio_tests
{
bool applicationInputNeedsPrintedAudio()
{
    struct Signal final : CaptureInput
    {
        void read(float* out, int frames, double) noexcept override { std::fill_n(out, frames, 0.15f); }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
    };
    Session session;
    const auto track = session.addTrack(juce::String(studio::RecordingInput::applicationPrefix) + "Fixture (PID 42) [abc]");
    session.setClick(false);
    RecordRoute route {track, 0, std::make_shared<Signal>()};
    session.setMonitoring({route});
    juce::AudioBuffer<float> output(2, count);
    const auto tick = [&] {
        session.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, count, {});
        return output.getMagnitude(0, count / 4, count / 2);
    };
    const auto exportPeak = [&] {
        const juce::TemporaryFile file(".wav");
        Session::ExportRequest request;
        if (session.prepareExport(request, file.getFile(), 48000, 32, ExportFormat::wav, false, {}, {0, count / testRate}).isNotEmpty() ||
            request.run().isNotEmpty()) return -1.0f;
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.getFile().createInputStream().release(), true));
        if (!reader || !reader->read(&output, 0, count, 0, true, true)) return -1.0f;
        return output.getMagnitude(0, count / 4, count / 2);
    };
    if (tick() != 0 || exportPeak() != 0 || session.record({route}, 0).isNotEmpty()) return false;
    if (tick() != 0) return false;
    tick();
    session.requestRecordingStop();
    tick();
    std::vector<int> recorded;
    if (session.finishRecording(recorded).isNotEmpty() || recorded != std::vector{track}) return false;
    session.seek(0);
    session.togglePlayback();
    return tick() > 0.01f && exportPeak() > 0.01f;
}

bool loopLayersUseGroupEffects()
{
    struct ToneInput final : CaptureInput
    {
        void read(float* destination, int frames, double rate) noexcept override
        {
            for (int i = 0; i < frames; ++i, ++position)
                destination[i] = position < count
                    ? static_cast<float>(0.1 * std::sin(juce::MathConstants<double>::twoPi * 800 * position / rate))
                    : 0.0f;
        }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        int position = 0;
    };

    Session studio;
    studio.addTrack();
    studio.addTrack({}, false, true);
    studio.setClick(false);
    const auto tracks = studio.arrangement().tracks;
    auto mix = tracks[1].mix;
    mix.graphicEq.enabled = true;
    mix.graphicEq.gains[6] = 12;
    studio.setTrackMix(1, mix);
    if (!studio.setTrackOutput(tracks[0].id, tracks[1].id) ||
        studio.record({{0, 0, std::make_shared<ToneInput>()}}, 0, {0, count / testRate}).isNotEmpty())
        return false;

    juce::AudioBuffer<float> output(2, count);
    const auto tick = [&] {
        studio.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, count, {});
        return output.getMagnitude(0, count / 2, count / 2);
    };
    if (tick() != 0)
        return false;
    const auto priorLayer = tick();
    studio.requestRecordingStop();
    tick();
    std::vector<int> recorded;
    if (studio.finishRecording(recorded).isNotEmpty() || recorded != std::vector{0})
        return false;
    studio.seek(0);
    studio.togglePlayback();
    return priorLayer > 0.35f && near(priorLayer, tick());
}

bool captureTake(Session& session, int track, float backingLevel)
{
    session.seek(128 / testRate);
    if (session.record(track).isNotEmpty())
        return false;
    juce::AudioBuffer<float> input(1, count), output(2, count);
    juce::FloatVectorOperations::fill(input.getWritePointer(0), 0.5f, count);
    session.audioDeviceIOCallbackWithContext(input.getArrayOfReadPointers(), 1,
                                             output.getArrayOfWritePointers(), 2, count, {});
    const auto levels = session.meters().tracks[static_cast<size_t>(track)];
    if (levels.stereo || !near(levels.maximum(), 0.5f) ||
        !near(output.getSample(0, 64), backingLevel) || !near(output.getSample(1, 64), backingLevel))
        return false;
    int destination = -1;
    return session.finishRecording(destination).isEmpty() && destination == track;
}

bool renderMatches(Session& session)
{
    const juce::TemporaryFile temporary(".wav");
    if (session.exportWav(temporary.getFile()).isNotEmpty())
        return false;
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(temporary.getFile().createInputStream().release(), true));
    const auto state = session.arrangement();
    if (!reader || reader->lengthInSamples != Mixer::endFrame(state, testRate))
        return false;
    const auto length = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> exported(2, length), reference(2, length);
    if (!reader->read(&exported, 0, length, 0, true, true))
        return false;
    session.seek(0);
    session.togglePlayback();
    for (int start = 0; start < length; start += 293)
    {
        float* output[] { reference.getWritePointer(0, start), reference.getWritePointer(1, start) };
        session.audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, std::min(293, length - start), {});
    }
    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < length; ++i)
            if (!near(exported.getSample(channel, i), reference.getSample(channel, i)))
                return false;
    int clipEnd = 0;
    for (const auto& clip : state.clips)
        clipEnd = std::max(clipEnd, static_cast<int>(std::ceil(clip.end() * testRate)));
    return !session.isPlaying() && length > clipEnd + 2000 &&
           reference.getMagnitude(0, clipEnd + 500, 1500) > 0.0001f;
}

bool graphicEqShapesOutput()
{
    constexpr auto frequency = 800.0;
    auto source = std::make_shared<AudioSource>();
    source->rate = testRate;
    source->samples.setSize(2, count);
    for (int i = 0; i < count; ++i)
    {
        const auto sample = static_cast<float>(0.1 * std::sin(2 * std::numbers::pi * frequency * i / testRate));
        source->samples.setSample(0, i, sample);
        source->samples.setSample(1, i, sample * 0.5f);
    }

    Arrangement project;
    project.tracks.resize(1);
    Clip clip;
    clip.source = source;
    clip.out = source->duration();
    project.clips.push_back(clip);
    auto& track = project.tracks.front().mix;
    auto& master = project.master.mix;
    const auto render = [&] (float expected) {
        Mixer mixer(testRate, 1);
        juce::AudioBuffer<float> output(2, count);
        mixer.render(project, output.getArrayOfWritePointers(), 2, count, 0);
        return std::abs(output.getMagnitude(0, count / 2, count / 2) - expected) < 0.001f &&
               std::abs(output.getMagnitude(1, count / 2, count / 2) - expected * 0.5f) < 0.001f;
    };
    track.graphicEq.enabled = true;
    track.graphicEq.gains[6] = 6.0f;
    track.eq = 12;
    if (!render(0.1995f))
        return false;
    master.graphicEq.enabled = true;
    master.graphicEq.gains[6] = -6.0f;
    if (!render(0.1f))
        return false;
    track.effectsEnabled = false;
    if (!render(0.0501f))
        return false;
    master.effectsEnabled = false;
    return render(0.1f);
}

bool monitorMatchesClip(MonitorTransport transport)
{
    TestDevice device(testRate, 2, 4);
    Session session;
    const int outputPercent = transport == MonitorTransport::recording ? 40 : 100;
    session.setOutputVolume(outputPercent);
    session.audioDeviceAboutToStart(&device);
    session.addTrack();
    session.addTrack({}, false, true);
    auto project = session.arrangement();
    if (!session.setTrackOutput(project.tracks[0].id, project.tracks[1].id))
        return false;
    auto trackMix = project.tracks[0].mix;
    trackMix.graphicEq.enabled = true;
    trackMix.graphicEq.gains[6] = 8;
    trackMix.sharedReverbSend = 0.4f;
    session.setTrackMix(0, trackMix);
    auto groupMix = project.tracks[1].mix;
    groupMix.pan = 0.35f;
    groupMix.compression = 0.7f;
    session.setTrackMix(1, groupMix);
    auto masterMix = project.master.mix;
    masterMix.eq = -5;
    session.setMasterMix(masterMix);

    auto tone = std::make_shared<AudioSource>();
    tone->rate = testRate;
    tone->samples.setSize(1, count);
    for (int i = 0; i < count; ++i)
        tone->samples.setSample(0, i, static_cast<float>(0.2 * std::sin(2 * std::numbers::pi * 800 * i / testRate)));
    Clip backing {tone, 0, 0, tone->duration()};
    backing.gain = 0.3f;
    int clipIndex = -1;
    if (session.pasteClip(backing, 0, 0, clipIndex).isNotEmpty())
        return false;
    project = session.arrangement();
    if (transport == MonitorTransport::stopped)
        project.clips.clear();
    project.clips.push_back({tone, 0, 0, tone->duration()});
    Mixer reference(testRate, project.tracks.size());
    juce::AudioBuffer<float> expected(2, count), heard(2, count);
    reference.render(project, expected.getArrayOfWritePointers(), 2, count, 0);

    RecordRoute route {0, 3};
    route.directStream = session.playbackGeneration();
    const std::vector<RecordRoute> routes {route};
    session.setMonitoring(routes);
    if (const auto latency = session.monitorLatency(0);
        !latency || !latency->sharedDevice || std::abs(latency->input * testRate - 7) > 0.01)
        return false;
    if (transport == MonitorTransport::playback)
        session.togglePlayback();
    if (transport == MonitorTransport::recording)
    {
        session.setRange({0, tone->duration()});
        session.setPunchEnabled(true);
        if (session.record(routes, 0).isNotEmpty())
            return false;
    }
    for (int offset = 0; offset < count; offset += 733)
    {
        const float* in[] {nullptr, nullptr, nullptr, tone->samples.getReadPointer(0, offset)};
        float* out[] {heard.getWritePointer(0, offset), heard.getWritePointer(1, offset)};
        session.audioDeviceIOCallbackWithContext(in, 4, out, 2, std::min(733, count - offset), {});
    }
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < count; ++i)
            if (!near(heard.getSample(side, i), expected.getSample(side, i) * outputPercent / 100.0f))
                return false;
    const auto levels = session.meters();
    if (expected.getMagnitude(0, count) <= 0.05f || levels.tracks[1].maximum() <= 0.05f)
        return false;
    if (transport == MonitorTransport::stopped)
    {
        session.audioDeviceStopped();
        session.audioDeviceAboutToStart(&device);
        const float* in[] {nullptr, nullptr, nullptr, tone->samples.getReadPointer(0)};
        session.audioDeviceIOCallbackWithContext(in, 4, heard.getArrayOfWritePointers(), 2, 256, {});
        return !session.monitorLatency(0) && heard.getMagnitude(0, 256) == 0;
    }
    return true;
}

bool masterSpectrumReadsStereo()
{
    MasterSpectrum spectrum;
    juce::AudioBuffer<float> stereo(2, static_cast<int>(MasterSpectrum::frames));
    constexpr double frequency = 1000;
    for (int i = 0; i < stereo.getNumSamples(); ++i)
    {
        const auto wave = static_cast<float>(0.5 * std::sin(2 * std::numbers::pi * frequency * i / testRate));
        stereo.setSample(0, i, wave);
        stereo.setSample(1, i, -wave);
    }
    spectrum.append(stereo.getArrayOfWritePointers(), 2, stereo.getNumSamples());
    const auto trace = MasterSpectrum::analyse(spectrum.snapshot(testRate));
    const auto peak = std::max_element(trace.begin(), trace.end());
    const auto position = std::distance(trace.begin(), peak) / static_cast<double>(trace.size() - 1);
    const auto centre = 25 * std::pow(14000.0 / 25.0, position);
    if (std::abs(centre - frequency) >= 130 || *peak <= -9 || trace.front() >= -55 || trace.back() >= -55)
        return false;

    Session session;
    auto source = std::make_shared<AudioSource>();
    source->rate = testRate;
    source->samples = stereo;
    int clip = -1;
    if (session.addTrack() != 0 || session.pasteClip({source, 0, 0, source->duration()}, 0, 0, clip).isNotEmpty())
        return false;
    session.enableMasterSpectrum(true);
    session.togglePlayback();
    juce::AudioBuffer<float> output(2, stereo.getNumSamples());
    session.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, output.getNumSamples(), {});
    const auto published = session.masterSpectrum();
    const auto reread = session.masterSpectrum();
    const auto meters = session.publishedMeterLevels();
    const auto exact = session.meters();
    session.enableMasterSpectrum(false);
    return published.rate == testRate && published.channels[0][41] == output.getSample(0, 41) &&
        published.channels[1][41] == output.getSample(1, 41) &&
        published.intervalPeaks[0] > 0.49f && published.intervalPeaks[1] > 0.49f &&
        reread.intervalPeaks == std::array<float, 2>{} &&
        meters.tracks == exact.tracks && meters.master == exact.master && meters.clipped == exact.clipped &&
        session.masterSpectrum().rate == 0;
}

bool liveLoudnessMeasuresStereoWindows()
{
    const juce::ScopedNoDenormals suppressDenormals;
    studio::StereoLoudnessMeter meter(48000, false);
    juce::AudioBuffer<float> block(2, 480);
    for (int i = 0; i < block.getNumSamples(); ++i)
    {
        const auto sample = 0.5f * std::sin(static_cast<float>(2 * std::numbers::pi * i / 48));
        block.setSample(0, i, sample);
        block.setSample(1, i, sample);
    }
    for (int i = 0; i < 40; ++i) meter.add(block, block.getNumSamples());
    const auto early = meter.live();
    if (!early.momentary || early.shortTerm || std::abs(*early.momentary + 6.02) > 0.15) return false;
    for (int i = 40; i < 300; ++i) meter.add(block, block.getNumSamples());
    const auto full = meter.live();
    if (!full.shortTerm || std::abs(*full.shortTerm + 6.02) > 0.15 || std::abs(full.truePeak + 6.02) > 0.15)
        return false;
    meter.reset();
    const auto cleared = meter.live();
    return !cleared.momentary && !cleared.shortTerm && cleared.truePeak < -150;
}

bool trackSpectrumReadsOnlyItsChannel()
{
    if (!phaseScopeFollowsProjectTime()) return false;
    Arrangement project;
    project.tracks.resize(2);
    constexpr auto frames = static_cast<int>(MasterSpectrum::frames);
    constexpr std::array frequencies {440.0, 2200.0};
    for (size_t track = 0; track < frequencies.size(); ++track)
    {
        auto source = std::make_shared<AudioSource>();
        source->rate = testRate;
        source->samples.setSize(1, frames * 2);
        for (int frame = 0; frame < source->samples.getNumSamples(); ++frame)
            source->samples.setSample(0, frame, static_cast<float>(0.5 * std::sin(2 * std::numbers::pi * frequencies[track] * frame / testRate)));
        project.clips.push_back({source, 0, 0, source->duration(), 1, false, static_cast<int>(track)});
    }
    Mixer mixer(testRate, project.tracks.size());
    mixer.enableTrackSpectrum(0, true);
    mixer.enableTrackSpectrum(1, true);
    juce::AudioBuffer<float> output(2, frames);
    mixer.render(project, output.getArrayOfWritePointers(), 2, frames, 0);
    for (size_t track = 0; track < frequencies.size(); ++track)
    {
        const auto snapshot = mixer.trackSpectrum(track);
        const auto trace = MasterSpectrum::analyse(snapshot);
        const auto peak = std::max_element(trace.begin(), trace.end());
        const auto position = std::distance(trace.begin(), peak) / static_cast<double>(trace.size() - 1);
        const auto centre = 25 * std::pow(14000.0 / 25.0, position);
        if (snapshot.rate != testRate || std::abs(centre / frequencies[track] - 1.0) > 0.08 || *peak < -9)
            return false;
    }
    project.tracks.front().mix.muted = true;
    mixer.enableTrackSpectrum(1, false);
    project.tracks[1].mix.pan = 1.0f;
    project.tracks[1].mix.gain = 0.5f;
    project.master.mix.gain = 0.5f;
    for (int track : {-1, 0, 1}) mixer.enableTrackAnalysis(track, true);
    mixer.render(project, output.getArrayOfWritePointers(), 2, frames, frames);
    auto snapshot = std::make_unique<studio::TrackAnalysisSnapshot>();
    double channelPeak = 0;
    for (const auto& [track, right] : {std::pair{0, 0.0f}, std::pair{1, 0.25f}, std::pair{-1, 0.125f}})
    {
        mixer.readTrackAnalysis(track, *snapshot);
        const auto truePeak = snapshot->truePeakDb.value_or(0);
        const auto expectedPeak = track == -1 ? channelPeak - 20 * std::log10(2.0) : 20 * std::log10(right);
        // The interpolated peak can exceed the sample peak at the start of the tap.
        const auto validPeak = track == 0 ? truePeak < -150 : track == 1
            ? truePeak >= expectedPeak - 0.01 && truePeak < 0 : std::abs(truePeak - expectedPeak) < 0.05;
        if (snapshot->rate != testRate || snapshot->intervalPeaks[0] != 0 ||
            std::abs(snapshot->intervalPeaks[1] - right) > 0.001f || !validPeak)
        {
            std::fprintf(stderr, "Analysis tap %d at %.0f Hz measured %.3f/%.3f and %.2f dBTP.\n",
                         track, snapshot->rate, snapshot->intervalPeaks[0], snapshot->intervalPeaks[1],
                         snapshot->truePeakDb.value_or(0));
            return false;
        }
        if (track == 1) channelPeak = truePeak;
    }
    mixer.resetTrackAnalysis(1);
    mixer.readTrackAnalysis(1, *snapshot);
    return snapshot->rate == 0 && mixer.trackSpectrum(0).rate == 0 && mixer.trackSpectrum(1).rate == 0;
}

static bool channelModePreservesOtherVoices()
{
    auto patch = SynthSettings::preset(3);
    patch.attack = 3;
    patch.release = 10;
    patch.lfoDepth = 0;
    juce::AudioBuffer<float> audio(2, 18000);
    for (const auto command : {64, 120, 121, 123, -1})
    {
        AnalogSynth synth;
        juce::MidiBuffer events;
        events.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(105)), 0);
        if (command == 64 || command == 121)
        {
            events.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 1);
            events.addEvent(juce::MidiMessage::noteOff(1, 60), 2);
        }
        if (command == -1)
        {
            events.addEvent(juce::MidiMessage::noteOn(2, 60, static_cast<juce::uint8>(80)), 5);
            events.addEvent(juce::MidiMessage::noteOff(2, 60), 6);
        }
        else events.addEvent(juce::MidiMessage::controllerEvent(2, command, 0), 5);
        audio.clear();
        synth.render(patch, events, audio.getWritePointer(0), audio.getWritePointer(1), audio.getNumSamples(), testRate, 0, 120);
        if (audio.getMagnitude(0, 12500, 1000) < 0.02f) return false;
    }

    // Reset All Controllers releases only the addressed pedal. A held key
    // on that channel must still take part in the arpeggio.
    for (const bool keyDown : {false, true})
    {
        AnalogSynth synth;
        juce::MidiBuffer events;
        events.addEvent(juce::MidiMessage::noteOn(3, 60, static_cast<juce::uint8>(105)), 0);
        events.addEvent(juce::MidiMessage::controllerEvent(3, 64, 127), 1);
        if (!keyDown) events.addEvent(juce::MidiMessage::noteOff(3, 60), 2);
        events.addEvent(juce::MidiMessage::controllerEvent(3, 121, 0), 5);
        audio.clear();
        synth.render(patch, events, audio.getWritePointer(0), audio.getWritePointer(1), audio.getNumSamples(), testRate, 0, 120);
        if ((audio.getMagnitude(0, 12500, 1000) > 0.02f) != keyDown) return false;
    }

    DrumKit kit;
    juce::MidiBuffer drums;
    drums.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(105)), 0);
    drums.addEvent(juce::MidiMessage::allSoundOff(2), 128);
    drums.addEvent(juce::MidiMessage::allSoundOff(1), 512);
    audio.clear();
    kit.render(drums, audio.getWritePointer(0), audio.getWritePointer(1), 1024, testRate);
    return audio.getMagnitude(0, 128, 384) > 0.02f && audio.getMagnitude(0, 512, 512) == 0;
}

bool synthFollowsTempo()
{
    if (!channelModePreservesOtherVoices()) return false;
    auto patch = SynthSettings::preset(3);
    patch.attack = 3;
    patch.release = 10;
    patch.lfoDepth = 0;
    patch.cutoff = 4200;
    juce::MidiBuffer notes;
    notes.addEvent(juce::MidiMessage::noteOn(1, 52, static_cast<juce::uint8>(105)), 0);
    notes.addEvent(juce::MidiMessage::noteOn(1, 55, static_cast<juce::uint8>(105)), 0);
    juce::AudioBuffer<float> output(2, 24000);
    for (const double tempo : {120.0, 90.0})
    {
        AnalogSynth synth;
        output.clear();
        synth.render(patch, notes, output.getWritePointer(0), output.getWritePointer(1), output.getNumSamples(), testRate, 0, tempo);
        const auto next = juce::roundToInt(testRate * 30 / tempo);
        if (output.getMagnitude(0, 500, 800) < 0.02f ||
            output.getMagnitude(0, next - 1500, 600) > 0.004f ||
            output.getMagnitude(0, next + 500, 800) < 0.02f)
            return false;
    }
    return true;
}
}
