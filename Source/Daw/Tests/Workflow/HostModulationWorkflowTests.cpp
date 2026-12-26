#include "WorkflowCases.h"
#include "../../HostModulationMix.h"
#include "../../Mixer.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include <cstdio>
#include <thread>

namespace workflow_tests
{
namespace
{
constexpr int frames = 144000;

juce::AudioBuffer<float> render(const Arrangement& project, int chunk)
{
    auto mixer = std::make_unique<Mixer>(rate, project.tracks.size(), false);
    juce::AudioBuffer<float> result(2, frames);
    for (int at = 0; at < frames; at += chunk)
    {
        float* outputs[]{result.getWritePointer(0, at), result.getWritePointer(1, at)};
        mixer->render(project, outputs, 2, std::min(chunk, frames - at), at);
    }
    return result;
}

float balanceAt(const juce::AudioBuffer<float>& samples, double seconds)
{
    const auto at = juce::roundToInt(seconds * rate);
    const auto left = samples.getSample(0, at), right = samples.getSample(1, at);
    return left < right ? 1 - left / right : right / left - 1;
}

bool sameFrames(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int first, int last, float tolerance)
{
    if (a.getNumChannels() != b.getNumChannels() || last > a.getNumSamples() || last > b.getNumSamples()) return false;
    for (int channel = 0; channel < a.getNumChannels(); ++channel)
        for (int i = first; i < last; ++i)
            if (!near(a.getSample(channel, i), b.getSample(channel, i), tolerance)) return false;
    return true;
}
}

int exerciseHostModulation(const juce::File& root)
{
    using namespace studio;
    const auto fail = [](const char* message) { std::fprintf(stderr, "Host modulation: %s\n", message); return 3190; };
    const juce::ScopedJuceInitialiser_GUI gui;
    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0 || session->addTrack() != 1) return fail("could not create fixture tracks");
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Modulation test level";
    audio->rate = rate;
    audio->samples.setSize(1, frames);
    for (int i = 0; i < frames; ++i) audio->samples.setSample(0, i, i >= 48000 && i < 96000 ? .25f : .1f);
    Session::buildPeaks(*audio);
    int clip = -1;
    TempoChange first{1, 120, {}}, second{2, 90, {}}, third{3, 110, {}};
    first.overrides.endBpm = 75;
    if (session->pasteClip({audio, 0, 0, 3}, 0, 0, clip).isNotEmpty() ||
        !session->setTempoChange(2, second) || !session->setTempoChange(3, third) || !session->setTempoChange(1, first) ||
        !session->editAutomation(0, AutomationParameter::balance, 0, .1f)) return fail("could not set up tempo ramp and mixer automation");
    const auto starting = session->arrangement();
    const auto track = starting.tracks[0].id;
    const auto pan = mixerTarget(track, AutomationParameter::balance);

    HostModulationGraph graph;
    auto& lfo = graph.sources.emplace_back();
    lfo.name = "Push across";
    lfo.period = 3;
    lfo.assignments.push_back({pan, "Pan", .25f});
    for (size_t i = 0; i < lfo.curve.size(); ++i)
        lfo.curve[i] = .5f + .5f * std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / lfo.curve.size());
    const auto timeline = starting.timing();
    if (!near(syncedHostModulation(lfo, timeline, timeline.timeAtQuarter(.5)), 1) ||
        !near(syncedHostModulation(lfo, timeline, timeline.timeAtQuarter(2.5)), 1) ||
        !near(syncedHostModulation(lfo, timeline, timeline.timeAtQuarter(4.5)), 1))
        return fail("phase did not stay on quarter notes across a ramp and tempo change");
    auto envelope = lfo;
    envelope.kind = HostModulationKind::envelope;
    envelope.reset = HostModulationReset::section;
    envelope.curve.front() = 0;
    envelope.curve.back() = 1;
    if (!near(syncedHostModulation(envelope, timeline, timeline.timeAtQuarter(3)), 1) ||
        !near(syncedHostModulation(envelope, timeline, timeline.timeAtQuarter(4)), 0, .002))
        return fail("one shot did not hold its final value and retrigger in the next section");

    auto zero = graph;
    zero.sources[0].assignments[0].depth = 0;
    auto zeroProject = starting;
    zeroProject.hostModulation = std::make_shared<const HostModulationGraph>(zero);
    if (!sameFrames(render(starting, 733), render(zeroProject, 733), 0, frames, 0))
        return fail("zero depth changed samples or block partitioning");
    if (!session->setHostModulation(graph, session->revision()) || !session->undo() || session->arrangement().hostModulation ||
        !session->redo() || *session->arrangement().hostModulation != graph) return fail("graph publication and undo/redo failed");
    const auto modulated = session->arrangement();
    const auto a = render(modulated, 733), b = render(modulated, 197);
    if (!sameFrames(a, b, 0, frames, .000001f) ||
        !near(balanceAt(a, timeline.timeAtQuarter(.5)), .6, .014) ||
        !near(balanceAt(a, timeline.timeAtQuarter(1.5)), -.4, .014)) return fail("actual mixer cycles depended on the callback partition or ignored automation");
    session->seek(0);
    session->togglePlayback();
    juce::AudioBuffer<float> live(2, 312);
    juce::AudioBuffer<float> heard(2, frames);
    for (int at = 0; at < frames; at += live.getNumSamples())
    {
        const auto count = std::min(live.getNumSamples(), frames - at);
        tick(*session, live, count);
        for (int side = 0; side < 2; ++side) heard.copyFrom(side, at, live, side, 0, count);
    }
    session->stop();
    if (!sameFrames(a, heard, 9000, frames - 1024, .001f)) return fail("live session and offline mixer disagreed");
    const auto file = root.getChildFile("Host Modulation").getChildFile("Project").getChildFile(projectFiles::manifest);
    const auto exportFile = file.getParentDirectory().getSiblingFile("Modulated.wav");
    auto restored = std::make_unique<Session>();
    if (session->saveProject(file).isNotEmpty() || restored->openProject(file).isNotEmpty() ||
        !restored->arrangement().hostModulation || *restored->arrangement().hostModulation != graph ||
        restored->exportWav(exportFile, static_cast<int>(rate), 32).isNotEmpty()) return fail("project or WAV export lost the modulation graph");
    SampleInstrument exported;
    if (Session::readSampleInstrument(exportFile, restored->audioMemoryAvailable(), exported).isNotEmpty() ||
        !sameFrames(a, exported.source->samples, 9000, frames - 1024, .001f)) return fail("export cycle positions did not match playback");

    auto followerProject = starting;
    HostModulationGraph followerGraph;
    auto& envelopeFollower = followerGraph.sources.emplace_back();
    envelopeFollower.kind = HostModulationKind::follower;
    envelopeFollower.followerChannel = track;
    envelopeFollower.attackMs = 8;
    envelopeFollower.releaseMs = 140;
    envelopeFollower.assignments.push_back({pan, "Pre-effects level to Pan", .5f});
    followerProject.hostModulation = std::make_shared<const HostModulationGraph>(followerGraph);
    const auto f = render(followerProject, 281), g = render(followerProject, 1024);
    if (!sameFrames(f, g, 0, frames, .000001f) ||
        !near(balanceAt(f, .5), .2, .014) || !near(balanceAt(f, 1.18), .35, .014) ||
        !near(balanceAt(f, 2.5), .205, .014)) return fail("follower attack/release did not track the controlled channel's dry level");

    const auto stock = PluginRuntime::stockEffects()[5];
    PluginSlot gain{stock.name, stock.createXml()->toString()};
    juce::String error;
    gain.live = PluginRuntime::load(gain, rate, false, error);
    if (!gain.live) return fail("stock Gain could not load");
    const auto gainId = gain.live->automatableParameters().front().id;
    auto sound = session->arrangement().tracks[0];
    gain.automation = {{gainId, {{0, .4f}, {3, .4f}}}};
    sound.plugins = {gain};
    if (!session->setTrackSettings(0, sound)) return fail("could not create stock device target");
    const auto device = deviceTarget(makePluginLaneKey(sound, 0, gainId));
    HostModulationGraph withTouch;
    auto& fixed = withTouch.sources.emplace_back();
    fixed.kind = HostModulationKind::envelope;
    fixed.curve.fill(.5f);
    fixed.assignments.push_back({device, "Stock gain", .2f});
    HostMacroBank macros;
    macros.controls[0].assignments = {{device, "Gain", 0, .25f, .5f}};
    if (!session->setHostModulation(withTouch, session->revision()) || !session->setHostMacros(track, macros, session->revision()) ||
        !session->setHostMacroValue(track, 0, .7f, true)) return fail("could not combine a macro with the timed source");
    for (const auto kind : {HostModulationKind::envelope, HostModulationKind::lfo, HostModulationKind::follower})
    {
        auto test = withTouch;
        auto& source = test.sources.front();
        source.kind = kind;
        source.followerChannel = track;
        if (kind != HostModulationKind::follower) source.assignments.push_back({pan, "Live pan", .15f});
        if (kind == HostModulationKind::lfo) source.curve = graph.sources.front().curve;
        if (!session->setHostModulation(test, session->revision())) return fail("could not assign freeze modulation");
        const auto reference = render(session->arrangement(), 512);
        if (session->freezeTrack(0).isNotEmpty() ||
            !sameFrames(reference, render(session->arrangement(), 512), 9000, frames - 1024, .002f) ||
            !session->unfreezeTrack(0) || *session->arrangement().hostModulation != test)
            return fail("freeze lost insert modulation or applied pan twice");
    }
    if (!session->setHostModulation(withTouch, session->revision())) return fail("could not restore envelope fixture");
    const auto compiled = std::make_unique<HostModulationMix>();
    auto moved = session->arrangement();
    moved.tracks[1].plugins = std::move(moved.tracks[0].plugins);
    compiled->prepare(moved, rate);
    compiled->beginBlock(0, true);
    if (!compiled->device(0, 0, 0, {}).empty() || compiled->device(1, 0, 0, {}).size() != 1)
        return fail("stable device ID did not follow the moved slot");
    moved.tracks[1].plugins[0].live.reset();
    compiled->prepare(moved, rate);
    if (!compiled->device(1, 0, 0, {}).empty() || *moved.hostModulation != withTouch) return fail("missing device lost its suspended binding");
    moved.tracks[1].plugins[0].live = gain.live;
    compiled->prepare(moved, rate);
    if (compiled->device(1, 0, 0, {}).empty()) return fail("restored device did not resume modulation");

    const auto hosted = PluginRuntime::installedUdawPlugin("uDAW Interactive Dynamic EQ");
    if (!hosted || !PluginRuntime::isExternalFormat(*hosted)) return fail("hosted filter fixture could not be found");
    PluginSlot filter{hosted->name, hosted->createXml()->toString()};
    filter.live = PluginRuntime::load(filter, rate, false, error);
    if (!filter.live || filter.live->automatableParameters().empty()) return fail("hosted filter had no usable parameters");
    auto foreign = session->arrangement();
    foreign.tracks[1].plugins = {filter};
    auto forHosted = withTouch;
    const auto hostedId = filter.live->automatableParameters().front().id;
    forHosted.sources[0].assignments = {{deviceTarget(makePluginLaneKey(foreign.tracks[1], 0, hostedId)), "Hosted filter", .2f}};
    foreign.hostModulation = std::make_shared<const HostModulationGraph>(forHosted);
    compiled->prepare(foreign, rate);
    compiled->beginBlock(0, true);
    const auto external = compiled->device(1, 0, 0, {});
    if (external.size() != 1 || *external.front().parameter != hostedId || !near(external.front().amount, .1))
        return fail("hosted filter could not resolve a modulation offset");

    auto window = gain.live->createEditor();
    if (!window || window->getAudioProcessor()->getParameters().isEmpty()) return fail("stock Gain gesture was unavailable");
    auto* parameter = window->getAudioProcessor()->getParameters()[0];
    session->seek(.2);
    session->togglePlayback();
    session->setDeviceTouchWrite(true);
    for (int i = 0; i < 6; ++i) tick(*session, live, live.getNumSamples());
    const auto automated = live.getSample(1, 120);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(.6f);
    for (int i = 0; i < 16; ++i) tick(*session, live, live.getNumSamples());
    const auto touched = live.getSample(1, 120);
    parameter->endChangeGesture();
    if (!session->updateDeviceTouchWrite()) return fail("Touch did not commit the input gesture");
    session->stop();
    window.reset();
    const auto written = session->arrangement().tracks[0].plugins[0].automation[0];
    if (!near(automated, .1 * juce::Decibels::decibelsToGain(2.4), .009) ||
        !near(touched, .1 * juce::Decibels::decibelsToGain(12.), .02) || !near(written.valueAt(.25), .6, .01))
        return fail("Touch, timeline, macro and modulation ordering changed the raw written value");

    session->seek(.4);
    session->togglePlayback();
    std::atomic<bool> stop = false, finite = true, started = false;
    std::jthread callbacks([&] {
        juce::AudioBuffer<float> output(2, 33);
        while (!stop.load())
        {
            tick(*session, output, output.getNumSamples());
            for (int i = 0; i < output.getNumSamples(); ++i)
                if (!std::isfinite(output.getSample(0, i))) finite.store(false);
            started.store(true);
            std::this_thread::yield();
        }
    });
    while (!started.load()) std::this_thread::yield();
    bool applied = true;
    for (int i = 0; i < 48; ++i)
    {
        auto draft = i % 2 == 0 ? graph : withTouch;
        draft.sources[0].assignments[0].depth = static_cast<float>(i) / 48.f;
        if (!session->setHostModulation(std::move(draft), session->revision())) applied = false;
    }
    stop.store(true);
    callbacks.join();
    session->stop();
    return applied && finite.load() ? 0 : fail("rapid graph updates were not safe during callbacks");
}
}
