#include "PluginCases.h"
#include "../../Bounce.h"
#include "../../Mixer.h"
#include <cstdio>

namespace plugin_tests
{
namespace
{
constexpr int rate = 48000;
constexpr int onset = 29;

std::shared_ptr<AudioSource> tone(float left, float right)
{
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Sidechain test signal";
    audio->rate = rate;
    audio->samples.setSize(2, 4096);
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), left, 4096);
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(1), right, 4096);
    Session::buildPeaks(*audio);
    return audio;
}

bool near(float sample, float target)
{
    return std::abs(sample - target) < 0.001f;
}

struct LiveInput : MixerInput
{
    LiveInput()
    {
        audible = true;
        program.fill(0.5f);
        std::fill(key.begin() + onset, key.end(), 0.8f);
    }

    void read(Tracks& tracks, int offset, int) override
    {
        tracks[0] = {program.data() + offset, program.data() + offset};
        tracks[1] = {key.data() + offset, key.data() + offset};
    }

    std::array<float, 512> program {}, key {};
};
}

PluginSlot PluginCases::sidechainFixture(double sampleRate)
{
    return dspFixture(std::make_unique<SidechainFixture>(), sampleRate);
}

int PluginCases::testSidechainRouting()
{
    using studio::SidechainTap;
    const auto fail = [](int code, const char* stage) {
        std::fprintf(stderr, "Sidechain routing: %s failed.\n", stage);
        return code;
    };
    Arrangement project;
    project.tracks.resize(3);
    auto& program = project.tracks[0];
    auto& key = project.tracks[1];
    auto& bus = project.tracks[2];
    bus.isGroup = true;
    bus.mix.muted = true;
    bus.mix.gain = 0.5f;
    key.mix.gain = 0.5f;
    key.outputGroup = bus.id;
    key.plugins = {dspFixture(std::make_unique<SampleDelayPlugin>(13))};
    bus.plugins = {dspFixture(std::make_unique<SampleDelayPlugin>(17))};
    program.plugins = {sidechainFixture(rate)};
    auto& insert = program.plugins.front();
    if (!insert.live || insert.live->sidechainChannels() != 2) return fail(2240, "stereo fixture");
    project.clips = {{tone(0.5f, 0.5f), 0, 0, 4096.0 / rate},
                     {tone(0.8f, 0.4f), double(onset) / rate, 0, 4096.0 / rate, 1, false, 1}};
    juce::AudioBuffer<float> output(2, 512);
    for (const auto group : {false, true})
        for (const auto tap : {SidechainTap::preEffects, SidechainTap::preFader, SidechainTap::postFader})
        {
            insert.sidechainSource = group ? bus.id : key.id;
            insert.sidechainTap = tap;
            Mixer mixer(rate, project.tracks.size());
            mixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
            const auto gain = (group ? key.mix.gain : 1.0f) *
                (tap == SidechainTap::postFader ? (group ? bus.mix.gain : key.mix.gain) : 1.0f);
            if (!near(output.getSample(0, onset - 1), 0.0f) ||
                !near(output.getSample(0, onset), 0.4f * gain) ||
                !near(output.getSample(1, onset), 0.2f * gain))
                return fail(2241, "tap gain and sample alignment");
        }

    insert.sidechainSource = bus.id;
    insert.sidechainTap = SidechainTap::postFader;
    key.plugins.front().live->requestReset();
    bus.plugins.front().live->requestReset();
    LiveInput live;
    Mixer liveMixer(rate, project.tracks.size());
    liveMixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0, false, &live);
    if (!near(output.getSample(0, onset + 29), 0.0f) || !near(output.getSample(0, onset + 30), 0.1f))
        return fail(2242, "live input path and latency");
    bus.plugins.front().bypassed = true;
    bus.mix.gain = 0.25f;
    key.plugins.front().live->requestReset();
    liveMixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0, false, &live);
    if (!near(output.getSample(0, onset + 12), 0.0f) || !near(output.getSample(0, onset + 13), 0.05f))
        return fail(2243, "key source bypass");
    insert.sidechainSource = juce::Uuid{};
    liveMixer.render(project, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0, false, &live);
    if (!near(output.getSample(0, 0), 0.5f) || !near(output.getSample(1, onset), 0.5f))
        return fail(2244, "missing key preserves the main signal");

    auto session = std::make_unique<Session>();
    const auto programIndex = session->addTrack();
    const auto keyIndex = session->addTrack();
    const auto busIndex = session->addTrack({}, false, true);
    if (programIndex != 0 || keyIndex != 1 || busIndex != 2) return fail(2245, "session fixture tracks");
    const auto initial = session->arrangement();
    const auto programId = initial.tracks[0].id;
    const auto busId = initial.tracks[2].id;
    auto busMix = initial.tracks[2].mix;
    busMix.muted = true;
    busMix.gain = 0.5f;
    session->setTrackMix(2, busMix);
    auto edited = initial.tracks[0];
    edited.dynamicsKey = busId;
    edited.dynamicsKeyTap = SidechainTap::postFader;
    edited.mix.dynamics.quick = false;
    edited.mix.dynamics[DynamicsProcessor::compressor].parameters = {-24, 12, 1, 10, 0};
    int index = -1;
    if (!session->setTrackOutput(initial.tracks[1].id, busId) || !session->setTrackSettings(0, edited) ||
        session->setTrackOutput(programId, busId) || !session->undo() ||
        !session->arrangement().tracks[0].dynamicsKey.isNull() || !session->redo() ||
        session->arrangement().tracks[0].dynamicsKeyTap != SidechainTap::postFader ||
        session->pasteClip({tone(0.5f, 0.5f), 0, 0, 4096.0 / rate}, 0, 0, index).isNotEmpty() ||
        session->pasteClip({tone(0.8f, 0.8f), 0, 0, 4096.0 / rate}, 1, 0, index).isNotEmpty())
        return fail(2246, "feedback rejection, undo and redo");

    Files files;
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(files.project).isNotEmpty() || reopened->openProject(files.project).isNotEmpty() ||
        reopened->arrangement().tracks[0].dynamicsKey != busId ||
        reopened->arrangement().tracks[0].dynamicsKeyTap != SidechainTap::postFader)
        return fail(2247, "reopen the bus and tap");
    juce::AudioBuffer<float> liveReference(2, 4096);
    Mixer reference(rate, 3);
    reference.render(reopened->arrangement(), liveReference.getArrayOfWritePointers(), 2, 4096, 0);
    const auto expected = liveReference.getSample(0, 2048);
    if (expected < 0.06f || expected > 0.13f) return fail(2248, "audible native dynamics key");

    InstrumentBounce bounce;
    if (reopened->prepareRangeBounce({0, 4096.0 / rate}, {programId}, true, bounce).isNotEmpty())
        return fail(2249, "prepare selective bounce");
    bounce.render();
    if (!bounce.source || !near(bounce.source->samples.getSample(0, 2048), expected))
        return fail(2250, "bounce matches playback without leaking a key");
    Session::ExportRequest exportRequest;
    const std::array selected{programId};
    if (reopened->prepareExport(exportRequest, files.wet.getFile(), rate, 24, ExportFormat::wav, false, {},
                                {0, 4096.0 / rate}, {}, 8, selected).isNotEmpty() || exportRequest.run().isNotEmpty())
        return fail(2251, "export selected program");
    juce::WavAudioFormat wav;
    auto reader = std::unique_ptr<juce::AudioFormatReader>(wav.createReaderFor(files.wet.getFile().createInputStream().release(), true));
    if (!reader || !reader->read(&output, 0, 512, 2048, true, true) || !near(output.getSample(0, 0), expected))
        return fail(2252, "export matches playback");
    if (!reopened->removeTrack(busIndex) || !reopened->arrangement().tracks[0].dynamicsKey.isNull() || !reopened->undo() ||
        reopened->arrangement().tracks[0].dynamicsKey != busId)
        return fail(2253, "deleted key and undo");

    auto hosted = reopened->arrangement().tracks.front();
    hosted.plugins = {sidechainFixture(rate)};
    hosted.plugins.front().sidechainSource = busId;
    hosted.plugins.front().sidechainTap = SidechainTap::preFader;
    if (!reopened->setTrackSettings(0, hosted) || !reopened->removeTrack(busIndex) ||
        reopened->saveProject(files.project).isNotEmpty())
        return fail(2254, "save plug-in with a missing bus");
    auto restored = std::make_unique<Session>();
    if (restored->openProject(files.project, nullptr, {}, true).isNotEmpty())
        return fail(2255, "reopen plug-in with a missing bus");
    const auto routes = restored->arrangement();
    if (routes.tracks.front().plugins.empty() || routes.tracks.front().plugins.front().sidechainSource != busId ||
        routes.tracks.front().plugins.front().sidechainTap != SidechainTap::preFader)
        return fail(2256, "preserve missing plug-in routing");
    return 0;
}
}
