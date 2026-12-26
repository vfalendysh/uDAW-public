#include "WorkflowCases.h"
#include "../../Session.h"
#include <cmath>

namespace workflow_tests
{
int exerciseLooper()
{
    Session studio;
    if (studio.addTrack() != 0 || studio.addTrack({}, true) != 1)
        return 237;
    auto keys = studio.arrangement().tracks[1];
    keys.midiInput = "test keyboard";
    keys.midiInputName = "Test Keyboard";
    if (!studio.setTrackSettings(1, keys))
        return 238;
    auto input = std::make_shared<TestInput>();
    if (studio.record({{0, 0, input}, {1, 0, {}, true}}, 0, {0, 0.05}).isNotEmpty() || !studio.isLoopOverdubbing())
        return 239;
    juce::AudioBuffer<float> output(2, 2400);
    studio.receiveMidi(keys.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)));
    tick(studio, output, 1200);
    studio.receiveMidi(keys.midiInput, juce::MidiMessage::noteOff(1, 60));
    tick(studio, output, 1200);
    if (!near(output.getMagnitude(0, 0, 1200), 0))
        return 240;
    input->level = 0.5f;
    tick(studio, output, 2400);
    if (!near(output.getSample(0, 4), 0.25f, 0.015) || output.getMagnitude(0, 250, 1300) < 0.30f)
        return 241;
    input->level = 0.0f;
    tick(studio, output, 512);
    if (!near(output.getSample(0, 4), 0.75f, 0.015))
        return 242;
    studio.requestRecordingStop();
    tick(studio, output, 512);
    std::vector<int> tracks;
    if (studio.finishRecording(tracks).isNotEmpty() || tracks != std::vector{0, 1} || studio.isLoopOverdubbing())
        return 243;
    const auto loop = studio.arrangement();
    if (loop.clips.size() != 3 || std::any_of(loop.clips.begin(), loop.clips.end(), [](const Clip& clip) { return clip.lane != 0 || clip.start != 0; }) ||
        loop.midiClips.size() != 1 || loop.midiClips.front().beat != 0 || loop.midiClips.front().pattern->notes.size() != 1)
        return 244;
    return studio.undo() && studio.arrangement().clips.empty() && studio.arrangement().midiClips.empty() ? 0 : 245;
}

int exerciseLooperGroup()
{
    Session studio;
    if (studio.addTrack() != 0 || studio.addTrack({}, false, true) != 1)
        return 370;
    const auto tracks = studio.arrangement().tracks;
    auto group = tracks[1].mix;
    group.muted = true;
    studio.setTrackMix(1, group);
    if (!studio.setTrackOutput(tracks[0].id, tracks[1].id) ||
        studio.record({{0, 0, std::make_shared<TestInput>()}}, 0, {0, 0.05}).isNotEmpty())
        return 370;
    juce::AudioBuffer<float> output(2, 2400);
    tick(studio, output, 2400);
    if (!near(output.getMagnitude(0, 0, 2400), 0))
        return 371;
    tick(studio, output, 2400);
    return near(output.getMagnitude(0, 0, 2400), 0) ? 0 : 372;
}

int exerciseAutoLooper(const juce::File& root)
{
    class Input final : public CaptureInput
    {
    public:
        Input(int length, int countIn) : pass(length), preroll(countIn) {}
        void read(float* output, int count, double) noexcept override
        {
            for (int i = 0; i < count; ++i, ++frame)
                output[i] = frame < preroll ? -0.25f : frame < preroll + pass ? 0.25f : 0.60f;
        }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        double sampleRate() const noexcept override { return rate; }
    private:
        const int pass, preroll;
        int frame = 0;
    };

    Session studio;
    studio.setTempo(300);
    if (studio.addTrack("Guitar input") != 0) return 426;
    studio.setTrackBadge(0, TrackBadge::electricGuitar);
    constexpr int pass = 38400;
    constexpr int performance = pass + 9611;
    constexpr int countIn = pass;
    auto input = std::make_shared<Input>(pass, countIn);
    const auto initialRevision = studio.arrangement().revision;
    if (studio.startAutoLooper({0, 0, input}, 1, 1).isNotEmpty() ||
        studio.autoLooperProgress().phase != Session::AutoLooperPhase::countIn ||
        studio.autoLooperProgress().countInBeat != 1)
        return 427;
    juce::AudioBuffer<float> output(2, 512);
    constexpr int beatFrames = countIn / 4;
    for (int beat = 1; beat <= 4; ++beat)
    {
        if (studio.autoLooperProgress().countInBeat != beat) return 427;
        tick(studio, output, 512);
        if (output.getMagnitude(0, 0, 512) < 0.01f) return 427;
        for (int frame = 512; frame < beatFrames; frame += 512)
            tick(studio, output, std::min(512, beatFrames - frame));
    }
    if (studio.autoLooperProgress().phase != Session::AutoLooperPhase::recordingLoop) return 428;
    for (int frame = 0; frame < pass - 13; frame += 512) tick(studio, output, std::min(512, pass - 13 - frame));
    tick(studio, output, 24);
    for (int i = 0; i < 24; ++i)
        if (!near(output.getSample(0, i), i < 13 ? 0.0 : 0.25)) return 429;
    const auto handoff = studio.autoLooperProgress();
    if (handoff.phase != Session::AutoLooperPhase::recordingPerformance ||
        !near(handoff.elapsed, 11 / rate) || !near(handoff.fraction, 11.0 / pass) || !near(handoff.inputPeak, 0.60) ||
        studio.arrangement().tracks.size() != 1 || !studio.arrangement().clips.empty())
        return 430;
    for (int frame = 11; frame < performance; frame += 512)
    {
        const auto size = std::min(512, performance - frame);
        tick(studio, output, size);
        if (!near(output.getSample(0, size - 1), 0.25)) return 429;
    }
    studio.requestRecordingStop();
    tick(studio, output, 64);
    std::vector<int> tracks;
    if (studio.finishRecording(tracks).isNotEmpty() || !tracks.empty() || studio.arrangement().revision != initialRevision ||
        studio.arrangement().tracks.size() != 1 || !studio.arrangement().clips.empty() ||
        !studio.autoLooperProgress().hasLoop || !studio.autoLooperProgress().hasPerformance || !studio.playAutoLooper()) return 431;
    tick(studio, output, 64);
    if (!near(output.getSample(0, 0), 0.85) || studio.autoLooperProgress().phase != Session::AutoLooperPhase::auditioning ||
        !studio.autoLooperProgress().playingPerformance) return 431;
    studio.stopAutoLooperPlayback();
    tick(studio, output, 64);
    if (output.getMagnitude(0, 0, 64) != 0 ||
        studio.addAutoLooperToTracks(false, true, tracks).isNotEmpty() || tracks != std::vector{1} ||
        studio.arrangement().tracks.back().name != "Performance" ||
        studio.arrangement().tracks.back().badge != TrackBadge::performance || !studio.undo() ||
        studio.addAutoLooperToTracks(true, true, tracks).isNotEmpty() || tracks != std::vector{1, 2}) return 431;
    const auto kept = studio.arrangement();
    if (kept.clips.size() != 4 || kept.tracks.size() != 3 || kept.tracks[1].name != "Loop" ||
        kept.tracks[2].name != "Performance" || kept.tracks[0].badge != TrackBadge::electricGuitar ||
        kept.tracks[1].badge != TrackBadge::loop || kept.tracks[2].badge != TrackBadge::performance ||
        kept.clips[0].track != 1 || kept.clips[1].track != 1 ||
        kept.clips[2].track != 1 || kept.clips[3].track != 2 || kept.clips[0].source != kept.clips[1].source ||
        kept.clips[1].source != kept.clips[2].source || kept.clips[0].source == kept.clips[3].source ||
        !near(kept.clips[1].start, pass / rate) || !near(kept.clips[2].start, 2 * pass / rate) ||
        !near(kept.clips[3].start, pass / rate) ||
        kept.clips[0].source->samples.getNumSamples() != pass || kept.clips[3].source->samples.getNumSamples() != performance ||
        !near(kept.clips[0].source->samples.getSample(0, pass - 1), 0.25) ||
        !near(kept.clips[3].source->samples.getSample(0, 0), 0.60) || !studio.undo() ||
        studio.arrangement().tracks.size() != 1 || !studio.arrangement().clips.empty() || !studio.redo())
        return 432;
    const auto file = root.getChildFile("Auto Looper").getChildFile("Project.udaw");
    Session reopened;
    if (studio.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.arrangement().clips.size() != 4 || reopened.arrangement().tracks.size() != 3)
        return 433;
    const auto savedTracks = reopened.arrangement().tracks;
    if (savedTracks[0].badge != TrackBadge::electricGuitar || savedTracks[1].badge != TrackBadge::loop ||
        savedTracks[2].badge != TrackBadge::performance)
        return 433;
    studio.seek(0);
    if (!studio.undo() || studio.startAutoLooper({0, 0, std::make_shared<TestInput>()}, 0, 1).isNotEmpty()) return 434;
    tick(studio, output, 512);
    studio.requestRecordingStop();
    tick(studio, output, 64);
    tracks.clear();
    if (studio.finishRecording(tracks).isNotEmpty() || !tracks.empty() || studio.autoLooperProgress().hasPerformance ||
        !studio.autoLooperProgress().hasLoop || studio.addAutoLooperToTracks(true, false, tracks).isNotEmpty() ||
        tracks != std::vector{1} || studio.arrangement().clips.size() != 1)
        return 435;
    studio.clearAutoLooper();
    if (studio.autoLooperProgress().hasLoop || studio.playAutoLooper() || studio.arrangement().clips.size() != 1) return 435;
    return 0;
}

int exerciseAutoLooperOverdubs()
{
    constexpr int passFrames = 4800;
    class Input final : public CaptureInput
    {
    public:
        void read(float* output, int count, double) noexcept override
        {
            for (int i = 0; i < count; ++i, ++frame)
                output[i] = 0.04f * (1 + frame / passFrames);
        }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        double sampleRate() const noexcept override { return rate; }
    private:
        int frame = 0;
    };
    Session studio;
    studio.setTempo(300);
    studio.setTimeSignature({1, 8});
    if (studio.addTrack("Guitar") != 0) return 436;
    constexpr int passes = Session::maxAutoLoopPasses;
    if (studio.startAutoLooper({0, 0, std::make_shared<Input>()}, 0, 1, passes + 1).isEmpty() ||
        studio.startAutoLooper({0, 0, std::make_shared<Input>()}, 0, 1, passes).isNotEmpty())
        return 437;
    juce::AudioBuffer<float> buffer(2, 127);
    const auto end = passes * passFrames + 193;
    for (int at = 0; at < end;)
    {
        const auto count = std::min(buffer.getNumSamples(), end - at);
        tick(studio, buffer, count);
        for (int sample = 0; sample < count; ++sample)
        {
            const auto complete = std::min(passes, (at + sample) / passFrames);
            const auto backing = 0.02 * complete * (complete + 1);
            if (!near(buffer.getSample(0, sample), backing, 1e-5)) return 438;
        }
        at += count;
        const auto status = studio.autoLooperProgress();
        if (status.passes != passes || status.pass != std::min(passes, at / passFrames + 1) ||
            status.phase != (at >= passes * passFrames ? Session::AutoLooperPhase::recordingPerformance
                                                      : Session::AutoLooperPhase::recordingLoop))
            return 439;
    }
    studio.requestRecordingStop();
    tick(studio, buffer, 64);
    std::vector<int> tracks;
    if (studio.finishRecording(tracks).isNotEmpty() || !tracks.empty() || studio.arrangement().tracks.size() != 1 ||
        studio.addAutoLooperToTracks(true, false, tracks).isNotEmpty() || tracks.size() != passes ||
        studio.arrangement().clips.size() != passes) return 440;
    for (const auto& clip : studio.arrangement().clips)
        if (!near(clip.start, 0.0)) return 440;
    if (!studio.undo() || studio.addAutoLooperToTracks(true, true, tracks).isNotEmpty() || tracks.size() != passes + 1) return 440;
    const auto kept = studio.arrangement();
    for (int pass = 0; pass <= passes; ++pass)
    {
        const auto clip = std::find_if(kept.clips.begin(), kept.clips.end(), [&](const Clip& value) {
            return value.track == pass + 1;
        });
        const auto name = pass == 0 ? juce::String("Loop") : pass == passes ? juce::String("Performance")
                                                                           : "Overdub " + juce::String(pass);
        if (clip == kept.clips.end() || kept.tracks[static_cast<size_t>(pass + 1)].name != name ||
            !near(clip->start, pass * passFrames / rate) || !near(clip->source->samples.getSample(0, 0), 0.04 * (pass + 1)))
            return 441;
    }
    return studio.undo() && studio.arrangement().tracks.size() == 1 && studio.arrangement().clips.empty() ? 0 : 442;
}

int exerciseAutoLooperPerformanceCountIn(const juce::File& root)
{
    Session looper(Session::Purpose::autoLooper);
    looper.setTempo(300);
    looper.setTimeSignature({1, 8});
    looper.addTrack("Auto Looper");
    auto track = looper.arrangement().tracks.front();
    track.monitor = false;
    const auto profile = root.getChildFile("Performance count-in.udaw");
    if (!looper.setTrackSettings(0, track) || looper.saveAutoLooperSettings(profile, track, {true, true}).isNotEmpty() ||
        looper.loadAutoLooperSettings(profile).isNotEmpty() || !looper.getAutoLooperOptions().countInPerformance)
        return 890;
    auto input = std::make_shared<TestInput>();
    RecordRoute route {0, 0, input};
    looper.setMonitoring({route});
    looper.setClickSettings({2, 65, true});
    looper.setClick(true);
    juce::AudioBuffer<float> output(4, 256);
    const auto render = [&](int frames) {
        looper.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 4, frames, {});
    };
    const auto run = [&](int frames) {
        for (int at = 0; at < frames; at += 256) render(std::min(256, frames - at));
    };
    constexpr auto beat = 4800;
    constexpr auto loop = 2 * beat;
    input->level = 0.15f;
    if (looper.startAutoLooper(route, 1, 2, 2).isNotEmpty()) return 891;
    render(256);
    std::array<float, 256> openingClick;
    std::copy_n(output.getReadPointer(2), openingClick.size(), openingClick.begin());
    const auto sameClick = [&] {
        return std::equal(openingClick.begin(), openingClick.end(), output.getReadPointer(2),
                          [](float a, float b) { return near(a, b, 0.000001); });
    };
    if (output.getMagnitude(2, 0, 256) < 0.10f || output.getMagnitude(0, 0, 256) != 0) return 918;
    run(beat + loop - 256);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingLoop) return 892;
    run(loop);
    const auto countdown = looper.autoLooperProgress();
    if (countdown.phase != Session::AutoLooperPhase::performanceCountIn || !countdown.hasLoop || countdown.countInBeat != 1 ||
        looper.queueAutoLooperOverdub(route).isEmpty()) return 893;
    input->level = 0.82f;
    render(256);
    if (!near(output.getSample(0, 0), 0.3) || !sameClick()) return 894;
    run(beat - 256);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance) return 895;
    input->level = 0.41f;
    run(512);
    looper.requestRecordingStop();
    run(256);
    std::vector<int> tracks;
    Session destination;
    if (looper.finishRecording(tracks).isNotEmpty() ||
        looper.addAutoLooperToTracks(true, true, tracks, &destination).isNotEmpty()) return 896;
    const auto clips = destination.arrangement().clips;
    const auto performance = std::find_if(clips.begin(), clips.end(), [](const Clip& clip) { return clip.track == 2; });
    if (performance == clips.end() || !near(performance->start, (2 * loop + beat) / rate) ||
        !near(performance->source->samples.getMagnitude(0, 0, 512), 0.41)) return 897;
    if (!looper.playAutoLooper()) return 919;
    render(256);
    if (!sameClick()) return 920;
    looper.clearAutoLooper();
    if (looper.startAutoLooper(route, 0, 2).isNotEmpty()) return 898;
    run(loop);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance) return 899;
    looper.requestRecordingStop();
    run(256);
    if (looper.finishRecording(tracks).isNotEmpty() || looper.autoLooperProgress().hasPerformance) return 900;
    looper.clearAutoLooper();
    if (looper.saveAutoLooperSettings(profile, track, {true, true, {}, 2}).isNotEmpty() ||
        looper.loadAutoLooperSettings(profile).isNotEmpty() || looper.getAutoLooperOptions().performanceCountInBars != 2 ||
        looper.startAutoLooper(route, 0, 2).isNotEmpty()) return 921;
    run(loop);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::performanceCountIn) return 922;
    run(beat);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::performanceCountIn ||
        looper.autoLooperProgress().countInBeat != 2) return 923;
    run(beat);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance) return 924;
    looper.requestRecordingStop();
    run(256);
    if (looper.finishRecording(tracks).isNotEmpty()) return 925;
    looper.clearAutoLooper();
    looper.setAutoLooperOptions({true, false, {}, 2});
    if (looper.startAutoLooper(route, 1, 2, 2).isNotEmpty()) return 926;
    run(beat + 2 * loop);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance) return 927;
    looper.requestRecordingStop();
    run(256);
    return looper.finishRecording(tracks).isEmpty() ? 0 : 928;
}

int exerciseIndependentLooperClick()
{
    auto project = std::make_unique<Session>();
    project->setTempo(96);
    project->setTimeSignature({4, 4});
    project->setRange({0, 2.5});
    project->setLoopEnabled(true);
    project->setClick(true);
    project->togglePlayback();
    juce::AudioBuffer<float> mainOutput(2, 256);
    tick(*project, mainOutput, 256);
    if (mainOutput.getMagnitude(0, 0, 256) < 0.1f) return 940;
    project->seek(0);
    project->setClickOutputSuppressed(true);
    tick(*project, mainOutput, 256);
    if (mainOutput.getMagnitude(0, 0, 256) != 0 || !project->isPlaying() || !project->clickEnabled()) return 941;

    Session looper(Session::Purpose::autoLooper);
    looper.setTempo(199);
    looper.setTimeSignature({3, 8});
    looper.setClickSettings({2, 75, true});
    looper.setClick(true);
    looper.addTrack("Auto Looper");
    auto input = std::make_shared<TestInput>();
    input->level = 0.15f;
    const RecordRoute route {0, 0, input};
    looper.setMonitoring({route});
    if (looper.startAutoLooper(route, 1, 1).isNotEmpty()) return 942;
    constexpr int barFrames = 21709, beatFrames = 7236, probe = 64;
    juce::AudioBuffer<float> output(4, 256);
    const auto render = [&](int frames) {
        looper.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 4, frames, {});
    };
    const auto run = [&](int frames) {
        for (int at = 0; at < frames; at += 256) render(std::min(256, frames - at));
    };
    render(probe);
    std::array<float, probe> downbeat;
    std::copy_n(output.getReadPointer(2), probe, downbeat.begin());
    if (output.getMagnitude(2, 0, probe) < 0.1f || output.getMagnitude(0, 0, probe) != 0) return 943;
    const auto sameDownbeat = [&](int offset = 0) {
        return std::equal(downbeat.begin(), downbeat.end(), output.getReadPointer(2, offset),
                          [](float a, float b) { return near(a, b, 0.000001); });
    };
    run(beatFrames - probe);
    if (looper.autoLooperProgress().countInBeat != 2) return 944;
    render(probe);
    if (output.getMagnitude(2, 0, probe) < 0.1f || sameDownbeat()) return 945;
    run(barFrames - beatFrames - probe - 11);
    render(11 + probe);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingLoop || !sameDownbeat(11))
        return 946;
    run(barFrames * 2 - probe - 11);
    render(11 + probe);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance || !sameDownbeat(11))
        return 947;
    looper.requestRecordingStop();
    render(256);
    std::vector<int> tracks;
    if (looper.finishRecording(tracks).isNotEmpty() || !looper.playAutoLooper()) return 948;
    run(barFrames * 2 - 11);
    render(11 + probe);
    if (!sameDownbeat(11)) return 949;
    project->seek(0);
    project->setClickOutputSuppressed(false);
    tick(*project, mainOutput, 256);
    return mainOutput.getMagnitude(0, 0, 256) > 0.1f ? 0 : 950;
}

int exerciseAutoLooperCleanup(const juce::File& root)
{
    class Strum final : public CaptureInput
    {
    public:
        void read(float* samples, int count, double) noexcept override
        {
            for (int i = 0; i < count; ++i, ++frame)
            {
                const auto elapsed = frame - 1440;
                samples[i] = elapsed < 0 || frame >= 9600 ? 0.0f
                    : 0.28f * std::cos(elapsed * 0.048f) + 0.18f * std::sin(elapsed * 0.061f);
            }
        }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        double sampleRate() const noexcept override { return rate; }
    private:
        int frame = 0;
    };
    Session looper(Session::Purpose::autoLooper);
    looper.setTempo(300);
    looper.setTimeSignature({1, 8});
    looper.addTrack("Auto Looper");
    const auto profile = root.getChildFile("Automatic loop cleanup.udaw");
    const Session::AutoLooperEdits automatic {true, false, true};
    if (looper.saveAutoLooperSettings(profile, looper.arrangement().tracks.front(), {false, false, automatic}).isNotEmpty() ||
        looper.loadAutoLooperSettings(profile).isNotEmpty() || looper.getAutoLooperOptions().cleanup != automatic)
        return 913;
    const RecordRoute route {0, 0, std::make_shared<Strum>()};
    looper.setMonitoring({route});
    if (looper.startAutoLooper(route, 0, 2).isNotEmpty()) return 901;
    constexpr auto span = 9600;
    juce::AudioBuffer<float> output(2, 256);
    const auto advance = [&](int frames) {
        for (int at = 0; at < frames; at += 256) tick(looper, output, std::min(256, frames - at));
    };
    if (looper.needsLiveAutoLooperCleanup()) return 914;
    advance(span);
    if (!looper.needsLiveAutoLooperCleanup() || looper.editLiveAutoLooperTake().isNotEmpty() ||
        looper.needsLiveAutoLooperCleanup()) return 915;
    tick(looper, output, 250);
    if (!near(output.getMagnitude(0, 0, 250), 0)) return 916;
    advance(span - 250);
    tick(looper, output, 250);
    if (output.getMagnitude(0, 0, 250) < 0.15f ||
        looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance) return 917;
    looper.requestRecordingStop();
    tick(looper, output, 256);
    std::vector<int> tracks;
    Session::RecordingReport report;
    if (looper.finishRecording(tracks, &report).isNotEmpty() || report.autoLooperCleanup != automatic) return 902;
    const auto take = [&](Session& source) -> Arrangement {
        Session project;
        if (source.addAutoLooperToTracks(true, true, tracks, &project).isNotEmpty()) return {};
        auto arrangement = project.arrangement();
        std::erase_if(arrangement.clips, [](const Clip& clip) { return clip.track == 0 && clip.start > 0; });
        return arrangement;
    };
    const auto original = take(looper);
    if (original.clips.size() != 2 || !near(original.clips[0].source->samples.getMagnitude(0, 0, 700), 0)) return 903;
    looper.beginAutoLooperEditPreview();
    if (!looper.playAutoLooper() || looper.editAutoLooperTake(report.autoLooperCleanup, nullptr, true).isNotEmpty() ||
        looper.autoLooperProgress().phase != Session::AutoLooperPhase::auditioning) return 904;
    const auto aligned = take(looper);
    if (aligned.clips.size() != 2 || aligned.clips[1].source->id != original.clips[1].source->id ||
        !near(aligned.clips[0].duration(), original.clips[0].duration())) return 905;
    const auto& samples = aligned.clips[0].source->samples;
    if (samples.getMagnitude(0, 0, 250) < 0.15f || !near(samples.getSample(0, 0), samples.getSample(0, span - 1))) return 906;
    if (looper.editAutoLooperTake({false, true, true}).isNotEmpty() ||
        looper.getAutoLooperEdits() != Session::AutoLooperEdits{true, true, true}) return 907;
    const auto fitted = take(looper);
    if (fitted.clips.size() != 2 || !near(fitted.clips[0].duration(), span / rate) ||
        !near(fitted.clips[0].source->samples.getSample(0, 200), samples.getSample(0, 200))) return 908;
    looper.finishAutoLooperEditPreview(false);
    const auto restored = take(looper);
    if (restored.clips.size() != 2 || restored.clips[0].source->id != original.clips[0].source->id ||
        looper.getAutoLooperEdits() != Session::AutoLooperEdits{}) return 909;
    if (looper.editAutoLooperTake({true, false, true}).isNotEmpty()) return 910;
    const auto file = root.getChildFile("Cleaned Loop").getChildFile("Project.udaw");
    Session reopened(Session::Purpose::autoLooper);
    int lead = 0, passes = 0;
    if (looper.saveAutoLooper(file, 0, 1).isNotEmpty() || reopened.loadAutoLooper(file, lead, passes).isNotEmpty() ||
        !reopened.playAutoLooper()) return 911;
    return looper.editAutoLooperTake({}).isEmpty() && looper.getAutoLooperEdits() == Session::AutoLooperEdits{} ? 0 : 912;
}

int exerciseIndependentAutoLooper(const juce::File& root)
{
    class Input final : public CaptureInput
    {
    public:
        explicit Input(float value) : signal(value) {}
        void read(float* output, int count, double) noexcept override { std::fill_n(output, count, signal); }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
        double sampleRate() const noexcept override { return rate; }
    private:
        float signal;
    };
    Session arrangement;
    arrangement.setTempo(87);
    arrangement.seek(3.25);
    const auto arrangementRevision = arrangement.revision();
    Session looper(Session::Purpose::autoLooper);
    looper.setTempo(300);
    looper.setTimeSignature({1, 8});
    if (looper.addTrack("Auto Looper") != 0) return 510;
    auto track = looper.arrangement().tracks.front();
    track.mix.gain = 0.5f;
    track.mix.pan = 0.25f;
    track.monitor = true;
    if (!looper.setTrackSettings(0, track)) return 510;
    const auto unchanged = [&] {
        return !arrangement.hasRecording() && !arrangement.isPlaying() && near(arrangement.position(), 3.25) &&
               arrangement.revision() == arrangementRevision && arrangement.arrangement().tracks.empty();
    };
    juce::AudioBuffer<float> output(2, 256);
    constexpr int pass = 4800;
    const auto advance = [&](int frames) {
        for (int elapsed = 0; elapsed < frames; elapsed += 256) tick(looper, output, std::min(256, frames - elapsed));
    };
    RecordRoute base {0, 0, std::make_shared<Input>(0.2f)};
    looper.setMonitoring({base});
    tick(looper, output, 64);
    if (!near(output.getSample(0, 0), 0.075) || !near(output.getSample(1, 0), 0.1)) return 511;
    if (looper.startAutoLooper(base, 0, 1).isNotEmpty() || !unchanged()) return 512;
    advance(pass);
    tick(looper, output, 80);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance ||
        !near(output.getSample(0, 0), 0.15) || !near(output.getSample(1, 0), 0.2) || !unchanged()) return 513;
    looper.requestRecordingStop();
    tick(looper, output, 64);
    std::vector<int> tracks;
    if (looper.finishRecording(tracks).isNotEmpty() || !tracks.empty() || !looper.autoLooperProgress().hasPerformance ||
        !looper.playAutoLooper() || !unchanged()) return 514;
    looper.stopAutoLooperPlayback();

    RecordRoute overdub {0, 0, std::make_shared<Input>(0.4f)};
    track.monitor = false;
    if (!looper.setTrackSettings(0, track)) return 515;
    looper.setMonitoring({overdub});
    if (looper.startAutoLooper(overdub, 0, 2).isNotEmpty() || looper.autoLooperProgress().pass != 2) return 515;
    tick(looper, output, 100);
    if (!near(output.getSample(0, 0), 0.075) || !near(output.getSample(1, 0), 0.1)) return 515;
    looper.requestRecordingStop();
    tick(looper, output, 64);
    if (looper.finishRecording(tracks).isNotEmpty() || !unchanged()) return 515;

    const auto file = root.getChildFile("Loops").getChildFile("Guitar Pedal").getChildFile("Project.udaw");
    const ClickSettings clickProfile {1, 50, false};
    looper.setClickSettings(clickProfile);
    if (looper.saveAutoLooper(file, 2, 2).isNotEmpty() || !file.existsAsFile() ||
        file.getSiblingFile("Audio").findChildFiles(juce::File::findFiles, false, "*.wav").size() != 6 || !unchanged()) return 516;
    Session reopened(Session::Purpose::autoLooper);
    int lead = -1, passes = -1;
    if (reopened.loadAutoLooper(file, lead, passes).isNotEmpty() || lead != 2 || passes != 2 ||
        reopened.getClickSettings() != clickProfile || reopened.arrangement().tracks.front().name != "Auto Looper" ||
        reopened.arrangement().tracks.front().inputDevice.isNotEmpty()) return 517;
    auto manifest = juce::JSON::parse(file);
    auto metadata = juce::JSON::parse(manifest.getProperty("memo", {}).toString());
    if (manifest.getDynamicObject() == nullptr || metadata.getDynamicObject() == nullptr ||
        static_cast<int>(metadata.getProperty("countIn", -1)) != 4) return 517;
    metadata.getDynamicObject()->setProperty("countIn", 1);
    manifest.getDynamicObject()->setProperty("memo", juce::JSON::toString(metadata, true));
    if (!file.replaceWithText(juce::JSON::toString(manifest))) return 517;
    if (reopened.loadAutoLooper(file, lead, passes).isNotEmpty() || lead != 1 || passes != 2 ||
        reopened.arrangement().tracks.front().mix != track.mix || !reopened.playAutoLooper()) return 517;
    tick(reopened, output, 64);
    if (!near(output.getSample(0, 0), 0.3) || !near(output.getSample(1, 0), 0.4)) return 518;
    auto effects = reopened.arrangement().tracks.front();
    effects.mix.reverb = 0.35f;
    effects.mix.sharedReverbSend = 0.25f;
    effects.mix.sharedDelaySend = 0.5f;
    effects.mix.eq = 3;
    effects.mix.compression = 0.2f;
    effects.mix.dynamics.quick = false;
    effects.inputEffect = InputEffect::softDrive;
    if (!reopened.setTrackSettings(0, effects)) return 518;
    if (reopened.addAutoLooperToTracks(true, true, tracks, &arrangement).isNotEmpty() || tracks.size() != 3 ||
        arrangement.isPlaying() || arrangement.hasRecording() || !near(arrangement.position(), 3.25)) return 519;
    const auto project = arrangement.arrangement();
    if (project.bpm != 87 || project.tracks[1].name != "Overdub 1" || project.tracks[2].name != "Performance" ||
        !near(project.clips.front().start, 3.25) || project.clips.front().source->samples.getNumChannels() != 1 ||
        !near(project.clips.front().source->samples.getSample(0, 0), 0.2) ||
        !std::all_of(project.tracks.begin(), project.tracks.end(), [&](const Track& copied) {
            return copied.mix == effects.mix && copied.inputEffect == effects.inputEffect && !copied.monitor;
        }) ||
        !arrangement.undo()) return 520;
    if (reopened.addAutoLooperToTracks(true, true, tracks, &arrangement, nullptr, true).isNotEmpty() ||
        arrangement.arrangement().bpm != 300 || arrangement.arrangement().signature != project.signature ||
        arrangement.arrangement().tracks.size() != 3 || !arrangement.undo() ||
        arrangement.arrangement().bpm != 87 || !arrangement.arrangement().tracks.empty() ||
        !arrangement.redo() || arrangement.arrangement().bpm != 300 ||
        arrangement.arrangement().tracks.size() != 3 || !arrangement.undo()) return 951;
    reopened.clearAutoLooper();
    const auto undone = arrangement.arrangement();
    return !reopened.playAutoLooper() && file.existsAsFile() && undone.tracks.empty() && undone.clips.empty() &&
        undone.bpm == 87 && near(arrangement.position(), 3.25) ? 0 : 521;
}

int exerciseQueuedAutoLooper(const juce::File& root)
{
    struct Input final : CaptureInput
    {
        float level = 0.05f;
        double delay = 0;
        void read(float* output, int count, double) noexcept override { std::fill_n(output, count, level); }
        double delaySeconds() const noexcept override { return delay; }
        bool available() const noexcept override { return true; }
        double sampleRate() const noexcept override { return rate; }
    };
    Session looper(Session::Purpose::autoLooper);
    looper.setTempo(300);
    looper.setTimeSignature({1, 8});
    if (looper.addTrack("Looper profile") != 0) return 600;
    auto track = looper.arrangement().tracks.front();
    track.monitor = false;
    track.inputDevice = "Disconnected test input";
    track.inputChannel = 3;
    track.mix.reverb = 0.25f;
    const auto settings = root.getChildFile("Auto Looper Settings.udaw");
    if (looper.saveAutoLooperSettings(settings, track, {true}).isNotEmpty() ||
        looper.loadAutoLooperSettings(settings).isNotEmpty()) return 601;
    const auto emptyLooper = std::make_unique<Session>(Session::Purpose::autoLooper);
    if (emptyLooper->loadAutoLooperSettings(settings).isEmpty()) return 881;
    const auto restored = looper.arrangement().tracks.front();
    const auto options = looper.getAutoLooperOptions();
    if (restored.inputDevice != track.inputDevice || restored.inputChannel != 3 ||
        restored.monitor || restored.mix != track.mix || !options.stopMetronome)
        return 602;
    track.mix.reverb = 0;
    if (!looper.setTrackSettings(0, track)) return 602;
    const auto input = std::make_shared<Input>();
    const RecordRoute route {0, 0, input};
    looper.setMonitoring({route});
    looper.setClick(true);
    if (looper.startAutoLooper(route, 0, 1, 2).isNotEmpty()) return 603;
    juce::AudioBuffer<float> output(2, 256);
    constexpr auto span = 4800;
    const auto advance = [&](int frames) {
        for (int done = 0; done < frames; done += 256) tick(looper, output, std::min(256, frames - done));
    };
    advance(span - 27);
    if (!looper.clickEnabled()) return 604;
    advance(27);
    const auto firstPass = looper.autoLooperProgress();
    if (firstPass.pass != 2 || looper.clickEnabled() || !near(firstPass.busPeaks[0], 0.05) || firstPass.busPeaks[1] != 0)
        return 604;
    advance(span);
    input->level = 0.08f;
    advance(100);
    if (looper.queueAutoLooperOverdub(route).isNotEmpty() || !looper.autoLooperProgress().overdubPending ||
        looper.queueAutoLooperOverdub(route).isEmpty()) return 605;
    advance(span - 100);
    if (!looper.autoLooperProgress().overdubbing || looper.autoLooperProgress().pass != 3) return 606;
    input->level = 0.13f;
    advance(span);
    if (looper.autoLooperProgress().phase != Session::AutoLooperPhase::recordingPerformance ||
        looper.autoLooperProgress().overdubbing) return 607;
    input->level = 0.22f;
    advance(128);
    const auto performing = looper.autoLooperProgress();
    if (!near(output.getSample(0, 0), 0.23) || !near(performing.busPeaks[0], 0.23) || !near(performing.busPeaks[1], 0.22))
        return 608;
    looper.setAutoLooperGain(0, 0.5f);
    looper.setAutoLooperGain(1, 0.75f);
    looper.requestRecordingStop();
    tick(looper, output, 64);
    std::vector<int> tracks;
    if (looper.finishRecording(tracks).isNotEmpty() || !looper.clickEnabled() ||
        looper.autoLooperProgress().busPeaks != std::array{0.0f, 0.0f}) return 609;
    looper.setClick(false);
    if (!looper.playAutoLooper()) return 609;
    advance(50);
    const auto auditioning = looper.autoLooperProgress();
    if (!near(output.getSample(0, 0), 0.175) || !near(auditioning.busPeaks[0], 0.115) || !near(auditioning.busPeaks[1], 0.06))
        return 610;
    if (looper.queueAutoLooperOverdub(route).isNotEmpty()) return 611;
    advance(span - 50);
    if (!looper.autoLooperProgress().overdubbing) return 611;
    advance(span + 200);
    looper.requestRecordingStop();
    tick(looper, output, 64);
    if (looper.finishRecording(tracks).isNotEmpty() || looper.clickEnabled()) return 612;
    const auto file = root.getChildFile("Queued Loop").getChildFile("Project.udaw");
    if (looper.saveAutoLooper(file, 1, 1).isNotEmpty()) return 613;
    Session reopened(Session::Purpose::autoLooper), project;
    int lead = 0, passes = 0;
    if (reopened.loadAutoLooper(file, lead, passes).isNotEmpty() ||
        reopened.getAutoLooperGains() != std::array{0.5f, 0.75f} ||
        reopened.addAutoLooperToTracks(true, true, tracks, &project).isNotEmpty() || tracks.size() != 5)
        return 614;
    {
        auto portable = juce::JSON::parse(file);
        auto* data = portable.getDynamicObject();
        if (!data) return 885;
        const auto* rows = data->getProperty("clips").getArray();
        if (!rows) return 885;
        juce::Array<juce::var> mixed, performance;
        bool omittedDryLoop = false;
        for (const auto& row : *rows)
        {
            const auto bus = static_cast<int>(row.getProperty("track", -1));
            if (bus == 2 || bus == 4) performance.add(row);
            if (bus == 3 && !omittedDryLoop)
            {
                omittedDryLoop = true;
                continue;
            }
            mixed.add(row);
        }
        data->setProperty("clips", juce::var(mixed));
        const auto legacy = file.getSiblingFile("Mixed Loop.udaw");
        const auto repacked = root.getChildFile("Repacked Loop").getChildFile("Project.udaw");
        const auto mixedLooper = std::make_unique<Session>(Session::Purpose::autoLooper);
        const auto generic = std::make_unique<Session>();
        if (!omittedDryLoop || !legacy.replaceWithText(juce::JSON::toString(portable)) ||
            mixedLooper->loadAutoLooper(legacy, lead, passes).isNotEmpty() ||
            mixedLooper->saveAutoLooper(repacked, lead, passes).isNotEmpty() ||
            generic->openProject(repacked).isNotEmpty()) return 886;
        const auto buses = generic->arrangement().tracks;
        if (buses.size() != 5 || buses[1].mix.muted || !buses[2].mix.muted || !buses[3].mix.muted ||
            buses[4].mix.muted) return 887;

        auto metadata = juce::JSON::parse(data->getProperty("memo").toString());
        if (performance.isEmpty() || !metadata.isObject()) return 888;
        metadata.getDynamicObject()->setProperty("layers", 0);
        data->setProperty("memo", juce::JSON::toString(metadata));
        data->setProperty("rangeEnd", 0.000001);
        data->setProperty("clips", juce::var(performance));
        if (!legacy.replaceWithText(juce::JSON::toString(portable)) ||
            mixedLooper->loadAutoLooper(legacy, lead, passes).isEmpty()) return 888;
    }
    const auto arrangement = project.arrangement();
    std::vector<Clip> performance;
    for (const auto& clip : arrangement.clips)
        if (clip.track == tracks.back()) performance.push_back(clip);
    if (performance.size() != 4 || !near(performance[0].start, 0.2) ||
        !near(performance[1].start - performance[0].end(), 0.1) ||
        !near(performance[0].source->samples.getSample(0, 0), 0.08) ||
        !near(performance[1].source->samples.getSample(0, 0), 0.22) ||
        arrangement.tracks[2].name != "Overdub 2" || arrangement.tracks[2].mix.gain != 0.5f ||
        arrangement.tracks.back().name != "Performance" || arrangement.tracks.back().mix.gain != 0.75f)
        return 615;
    const auto overdub = std::find_if(arrangement.clips.begin(), arrangement.clips.end(),
        [&](const Clip& clip) { return clip.track == tracks[2]; });
    if (overdub == arrangement.clips.end() || !near(overdub->start, performance[0].end()) ||
        !near(overdub->duration(), 0.1)) return 616;

    reopened.setMonitoring({route});
    if (reopened.queueAutoLooperOverdub(route).isNotEmpty()) return 875;
    for (int done = 0; done < 2 * span; done += 256)
        tick(reopened, output, std::min(256, 2 * span - done));
    reopened.requestRecordingStop();
    tick(reopened, output, 64);
    const auto resaved = root.getChildFile("Resaved Overdub").getChildFile("Project.udaw");
    if (reopened.finishRecording(tracks).isNotEmpty() || reopened.autoLooperProgress().recordedBars != 1 ||
        reopened.saveAutoLooper(resaved, 0, 1).isNotEmpty() ||
        reopened.loadAutoLooper(resaved, lead, passes).isNotEmpty()) return 876;

    looper.clearAutoLooper();
    input->level = 0.001f;
    if (looper.startAutoLooper(route, 0, 1, 2).isNotEmpty()) return 617;
    advance(2 * span);
    const auto exhaustive = juce::SystemStats::getEnvironmentVariable("UDAW_TEST_MAX_OVERDUBS", {}).isNotEmpty();
    const auto layers = exhaustive ? Session::maxAutoLooperLayers : 66;
    for (int layer = 2; layer < layers; ++layer)
    {
        if (looper.queueAutoLooperOverdub(route).isNotEmpty()) return 618;
        advance(2 * span);
        if (looper.autoLooperProgress().pass != layer + 1) return 619;
        juce::Thread::sleep(2);
    }
    if (exhaustive && looper.queueAutoLooperOverdub(route).isEmpty()) return 619;
    advance(100);
    looper.requestRecordingStop();
    tick(looper, output, 64);
    const auto manyLayers = root.getChildFile("Many overdubs").getChildFile("Project.udaw");
    if (looper.finishRecording(tracks).isNotEmpty() || looper.saveAutoLooper(manyLayers, 0, 1).isNotEmpty() ||
        reopened.loadAutoLooper(manyLayers, lead, passes).isNotEmpty() || !reopened.playAutoLooper())
        return 620;
    tick(reopened, output, 64);
    if (!near(output.getSample(0, 0), 0.0005 * layers + 0.00075)) return 621;

    looper.clearAutoLooper();
    looper.setAutoLooperOptions({false});
    looper.setAutoLooperGain(0, 1);
    looper.setAutoLooperGain(1, 1);
    input->level = 0.05f;
    if (looper.startAutoLooper(route, 0, 1).isNotEmpty()) return 870;
    advance(span);
    looper.requestRecordingStop();
    tick(looper, output, 64);
    if (looper.finishRecording(tracks).isNotEmpty()) return 870;
    const auto endFixture = root.getChildFile("End of Looper Timeline").getChildFile("Project.udaw");
    if (looper.saveAutoLooper(endFixture, 0, 1).isNotEmpty()) return 877;
    auto manifest = juce::JSON::parse(endFixture);
    auto metadata = juce::JSON::parse(manifest.getProperty("memo", {}).toString());
    if (!manifest.isObject() || !metadata.isObject()) return 877;
    const auto setTimelineBudget = [&](double remaining) {
        metadata.getDynamicObject()->setProperty("performanceOffset", Session::maxTime - remaining);
        manifest.getDynamicObject()->setProperty("memo", juce::JSON::toString(metadata));
        return endFixture.replaceWithText(juce::JSON::toString(manifest)) &&
               reopened.loadAutoLooper(endFixture, lead, passes).isEmpty();
    };
    if (!setTimelineBudget(0.10) || reopened.queueAutoLooperOverdub(route).isEmpty() || reopened.hasRecording() ||
        !setTimelineBudget(0.30) || reopened.queueAutoLooperOverdub(route).isNotEmpty()) return 878;
    for (int done = 0; done < 2 * span; done += 256)
        tick(reopened, output, std::min(256, 2 * span - done));
    if (reopened.queueAutoLooperOverdub(route).isEmpty()) return 879;
    tick(reopened, output, span / 20);
    reopened.requestRecordingStop();
    tick(reopened, output, 64);
    const auto nearEnd = root.getChildFile("Near End Overdub").getChildFile("Project.udaw");
    if (reopened.finishRecording(tracks).isNotEmpty() || reopened.saveAutoLooper(nearEnd, 0, 1).isNotEmpty() ||
        reopened.loadAutoLooper(nearEnd, lead, passes).isNotEmpty()) return 880;

    input->delay = 0.002;
    if (!setTimelineBudget(0.2) || reopened.queueAutoLooperOverdub(route).isNotEmpty()) return 882;
    for (int done = 0; done < 2 * span; done += 256)
        tick(reopened, output, std::min(256, 2 * span - done));
    tick(reopened, output, 256);
    const auto exactEnd = root.getChildFile("Exact End Overdub").getChildFile("Project.udaw");
    if (reopened.isRecording() || reopened.finishRecording(tracks).isNotEmpty() ||
        reopened.saveAutoLooper(exactEnd, 0, 1).isNotEmpty()) return 883;
    const auto exactManifest = juce::JSON::parse(exactEnd);
    const auto exactMetadata = juce::JSON::parse(exactManifest.getProperty("memo", {}).toString());
    if (static_cast<int>(exactMetadata.getProperty("layers", 0)) != 2) return 884;
    input->delay = 0;

    input->level = 0;
    looper.setClick(true);
    if (!looper.playAutoLooper()) return 871;
    advance(128);
    advance(64);
    juce::AudioBuffer<float> audition(2, 64);
    for (int lane = 0; lane < 2; ++lane)
        audition.copyFrom(lane, 0, output, lane, 0, 64);
    if (!looper.playAutoLooper()) return 871;
    advance(128);
    if (looper.queueAutoLooperOverdub(route).isNotEmpty()) return 871;
    advance(64);
    for (int sample = 0; sample < 64; ++sample)
        if (!near(output.getSample(0, sample), audition.getSample(0, sample))) return 872;

    looper.setClick(false);
    advance(span - 192);
    input->level = 0.2f;
    advance(128);
    looper.requestRecordingStop();
    tick(looper, output, 64);
    const auto partial = std::make_unique<Session>();
    if (looper.finishRecording(tracks).isNotEmpty() ||
        looper.addAutoLooperToTracks(true, true, tracks, partial.get()).isNotEmpty() || tracks.size() != 2) return 873;
    const auto partialTake = partial->arrangement();
    const auto retained = std::find_if(partialTake.clips.begin(), partialTake.clips.end(), [&](const Clip& clip) {
        return clip.track == tracks.back() && near(clip.source->samples.getSample(0, 0), 0.2);
    });
    if (retained == partialTake.clips.end() || !near(retained->duration(), 128.0 / 48000)) return 874;
    return 0;
}
}
