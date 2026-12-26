#include "WorkflowCases.h"
#include "../../Bounce.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include "../../SelectedRender.h"
#include "../../HostModulation.h"
#include <cstdio>

namespace workflow_tests
{
int exerciseSelectedRender(const juce::File& root)
{
    using studio::SelectedRenderOptions;
    constexpr int rate = 48000;
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Selected render: %s failed.\n", stage);
        return 2300;
    };
    const auto session = std::make_unique<Session>();
    const auto a = session->addTrack();
    const auto ghost = session->addTrack();
    const auto compressor = session->addTrack();
    const auto bus = session->addTrack({}, false, true);
    const auto aux = session->addTrack({}, false, true);
    const auto fixture = [](float left, float right) {
        auto source = std::make_shared<AudioSource>();
        source->name = "Selected path fixture";
        source->rate = rate;
        source->samples.setSize(2, 4096);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), left, 4096);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(1), right, 4096);
        Session::buildPeaks(*source);
        return source;
    };
    const auto original = session->arrangement();
    const auto source = original.tracks[static_cast<size_t>(a)].id;
    const auto keyMember = original.tracks[static_cast<size_t>(ghost)].id;
    const auto programme = original.tracks[static_cast<size_t>(compressor)].id;
    const auto groupId = original.tracks[static_cast<size_t>(bus)].id;
    const auto sendId = original.tracks[static_cast<size_t>(aux)].id;
    auto channel = original.tracks[static_cast<size_t>(a)];
    channel.mix.gain = 0.5f;
    channel.mix.sharedDelaySend = 0.5f;
    channel.sends[0] = {sendId, 0.75f, BusSend::Point::preFader};
    auto keyed = original.tracks[static_cast<size_t>(compressor)];
    keyed.dynamicsKey = groupId;
    keyed.dynamicsKeyTap = studio::SidechainTap::postFader;
    keyed.mix.dynamics.quick = false;
    keyed.mix.dynamics[DynamicsProcessor::compressor].parameters = {-24, 12, 1, 10, 0};
    auto groupMix = original.tracks[static_cast<size_t>(bus)].mix;
    groupMix.gain = 0.5f;
    session->setTrackMix(bus, groupMix);
    session->setTrackMix(aux, groupMix);
    auto master = original.master.mix;
    master.gain = 0.4f;
    master.sharedDelayReturn = 0.75f;
    session->setMasterMix(master);
    constexpr double onset = 128.0 / rate;
    constexpr TimeRange range{0, 0.12};
    int index = -1;
    if (!session->setTrackSettings(a, channel) || !session->setTrackOutput(source, groupId) ||
        !session->setTrackOutput(keyMember, groupId) || !session->setTrackSettings(compressor, keyed) ||
        session->pasteClip({fixture(0.20f, 0.10f), 0, 0, 4096.0 / rate}, a, onset, index).isNotEmpty() ||
        session->pasteClip({fixture(0.8f, 0.8f), 0, 0, 4096.0 / rate}, ghost, onset, index).isNotEmpty() ||
        session->pasteClip({fixture(0.35f, 0.35f), 0, 0, 4096.0 / rate}, compressor, onset, index).isNotEmpty() ||
        session->pasteClip({fixture(0.5f, 0.5f), 0, 0, 4096.0 / rate}, a, 0.2, index).isNotEmpty())
        return fail("fixture routes");

    const auto render = [&](std::vector<juce::Uuid> ids, SelectedRenderOptions choices, InstrumentBounce& request) {
        const auto error = session->prepareSelectedRender(range, ids, choices, request);
        if (error.isNotEmpty())
        {
            std::fprintf(stderr, "%s\n", error.toRawUTF8());
            return false;
        }
        request.render();
        return request.source && request.error.isEmpty();
    };
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    const auto level = [](const InstrumentBounce& job, int frame = 2048, int channel = 0) {
        return job.source->samples.getSample(channel, frame);
    };
    InstrumentBounce dry, legacy, plain, group, keyedOnly, both;
    if (session->prepareRangeBounce(range, {source}, false, dry).isNotEmpty() ||
        session->prepareRangeBounce(range, {source}, true, legacy).isNotEmpty())
        return fail("existing dry and insert-only bounces");
    dry.render();
    legacy.render();
    if (!dry.source || !legacy.source || !render({source}, {}, plain) ||
        !near(level(dry), 0.20f) || !near(level(legacy), level(plain)) ||
        !near(level(plain, 127), 0) || !near(level(plain, 128), 0.10f))
        return fail("dry level, channel-only null and sample position");
    if (!render({source}, {.groups = true}, group) || !render({programme}, {.groups = true}, keyedOnly) ||
        !render({source, programme}, {.groups = true}, both) ||
        !near(level(group), 0.05f) || level(keyedOnly) < 0.025f || level(keyedOnly) > 0.1f ||
        !near(level(both), level(group) + level(keyedOnly)) ||
        !near(level(both, 2048, 1), level(group, 2048, 1) + level(keyedOnly, 2048, 1)))
        return fail("audible group and full sidechain key have independent sums");

    studio::HostModulationGraph graph;
    auto& follower = graph.sources.emplace_back();
    follower.kind = studio::HostModulationKind::follower;
    follower.followerChannel = groupId;
    follower.assignments.push_back({studio::mixerTarget(groupId, AutomationParameter::gain), "Key level", .25f});
    InstrumentBounce modKey, modGroup, modBoth;
    if (!session->setHostModulation(graph, session->revision()) ||
        !render({programme}, {.groups = true}, modKey) || !render({source}, {.groups = true}, modGroup) ||
        !render({source, programme}, {.groups = true}, modBoth) ||
        near(level(keyedOnly), level(modKey)) || !near(level(modBoth), level(modGroup) + level(modKey)) || !session->undo())
        return fail("independent follower state on the full key and audible subset");

    InstrumentBounce send, afterFader;
    if (!render({source}, {.sends = true}, send) ||
        !near(level(send), 0.175f) || !near(level(send, 2048, 1), 0.0875f))
        return fail("pre-fader stereo send");
    channel = session->arrangement().tracks[static_cast<size_t>(a)];
    channel.sends[0].point = BusSend::Point::postFader;
    if (!session->setTrackSettings(a, channel) || !render({source}, {.sends = true}, afterFader) ||
        !near(level(afterFader), 0.1375f))
        return fail("post-fader send");
    InstrumentBounce tail;
    if (!render({source}, {.returns = true, .tails = true}, tail) || tail.frameCount < rate ||
        !near(level(tail, rate / 5 + 256), 0) || !near(level(tail, rate / 2 + 256), 0.0375f))
        return fail("shared return tail excludes later clip material");

    InstrumentBounce masterWav;
    masterWav.outputFile = root.getChildFile("Selected paths with Master.wav");
    if (!render({source}, {.master = true}, masterWav) ||
        !masterWav.outputFile.existsAsFile() || !near(level(masterWav), 0.04f))
        return fail("Master applied once in the WAV");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> wav(formats.createReaderFor(masterWav.outputFile));
    juce::AudioBuffer<float> exported(2, 1);
    if (!wav || wav->sampleRate != rate || wav->lengthInSamples != masterWav.frameCount ||
        !wav->read(&exported, 0, 1, 2048, true, true) || !near(exported.getSample(0, 0), 0.04f))
        return fail("read aligned Master-printed samples from WAV");
    int destination = -1;
    if (session->finishTrackMerge(masterWav, destination).isEmpty() || session->arrangement().tracks.size() != 5)
        return fail("Master-printed audio cannot be inserted through Master");

    auto delaySettings = session->arrangement().tracks[static_cast<size_t>(bus)];
    const auto effects = PluginRuntime::stockEffects();
    const auto limiter = std::find_if(effects.begin(), effects.end(), [](const auto& item) { return item.fileOrIdentifier == "udaw.master-finish"; });
    if (limiter == effects.end()) return fail("PDC fixture description");
    PluginSlot delay{limiter->name, limiter->createXml()->toString()};
    juce::String error;
    delay.live = PluginRuntime::load(delay, rate, false, error);
    delaySettings.plugins.push_back(delay);
    InstrumentBounce compensated;
    if (!delay.live || delay.live->latencySamples() <= 0 || !session->setTrackSettings(bus, delaySettings) ||
        !render({source}, {.groups = true}, compensated) || !near(level(compensated, 127), 0) || level(compensated, 128) <= 0)
        return fail("group PDC preserves the first sample");

    InstrumentBounce isolated;
    if (session->prepareSelectedRender(range, {source}, {}, isolated).isNotEmpty())
        return fail("prepare render without the group path");
    const auto& excluded = isolated.renderProject.tracks[static_cast<size_t>(bus)];
    if (std::any_of(excluded.plugins.begin(), excluded.plugins.end(),
                    [&](const auto& slot) { return slot.live == delay.live; }))
        return fail("excluded group insert still shares the live processor");

    if (session->freezeTrack(a).isNotEmpty()) return fail("freeze source in the normal workflow");
    InstrumentBounce frozen;
    if (!render({source}, {.muteSources = true}, frozen) || session->finishTrackMerge(frozen, destination).isNotEmpty() ||
        destination != 5 || !session->arrangement().tracks[static_cast<size_t>(a)].mix.muted ||
        !session->undo() || session->arrangement().tracks[static_cast<size_t>(a)].mix.muted ||
        !session->arrangement().tracks[static_cast<size_t>(a)].frozen || !session->redo())
        return fail("render a frozen track and undo the track and source mute together");
    const auto path = root.getChildFile("Selected render").getChildFile(studio::projectFiles::manifest);
    const auto portable = root.getChildFile("Portable selected render").getChildFile(studio::projectFiles::manifest);
    const auto reopened = std::make_unique<Session>();
    if (session->saveProject(path).isNotEmpty() || session->savePortableProject(path, portable, {}).isNotEmpty() ||
        reopened->openProject(portable).isNotEmpty())
        return fail("portable media save and reopen");
    const auto saved = reopened->arrangement();
    if (saved.tracks.size() != 6 || !saved.tracks[static_cast<size_t>(a)].frozen ||
        !saved.clips.back().source || saved.clips.back().source->frameCount() != frozen.frameCount ||
        saved.clips.back().start != range.start || !reopened->undo() || reopened->arrangement().tracks.size() != 5 ||
        !reopened->redo() || !reopened->arrangement().tracks[static_cast<size_t>(a)].mix.muted)
        return fail("portable asset, frozen source and history boundary");

    InstrumentBounce stale, cancelled;
    if (!render({source}, {}, stale) || session->prepareSelectedRender(range, {source}, {}, cancelled).isNotEmpty())
        return fail("prepare jobs for stale and cancelled guards");
    cancelled.cancelled.store(true);
    cancelled.render();
    if (cancelled.source || session->finishTrackMerge(cancelled, destination).isEmpty()) return fail("cancel is atomic");
    session->setMaster(0.8f);
    if (session->finishTrackMerge(stale, destination).isEmpty() || session->arrangement().tracks.size() != 6)
        return fail("stale render is atomic");
    InstrumentBounce alternate;
    if (!render({source}, {.returns = true}, alternate) || session->finishTrackMerge(alternate, destination).isNotEmpty() ||
        !session->arrangement().tracks.back().mix.muted ||
        session->arrangement().tracks.back().mix.sharedDelaySend != 0)
        return fail("alternate print starts muted with its sends off");
    const auto repeated = std::make_unique<Session>();
    repeated->setTempo(120);
    if (repeated->addTrack("Repeating keys", true) != 0) return fail("repeated MIDI track");
    const auto keys = repeated->arrangement().tracks.front().id;
    auto riff = std::make_shared<MidiPattern>();
    riff->beats = 1.0 / 32;
    riff->notes = {{0, 1.0 / 64, 60, 100, 1}, {1.0 / 64, 1.0 / 64, 64, 100, 1}};
    if (!repeated->putMidiClip({juce::Uuid{}, keys, "Long repetition", 0, 600, riff}))
        return fail("repeated MIDI clip");
    // More than a pattern's event limit precedes this range. The scheduler only needs its audible repeats.
    InstrumentBounce lateRange;
    if (repeated->prepareSelectedRender({256.0, 256.125}, {keys}, {}, lateRange).isNotEmpty())
        return fail("prepare repeated MIDI excerpt");
    lateRange.render();
    if (!lateRange.source || lateRange.source->samples.getMagnitude(0, 0, lateRange.frameCount) <= 0.001f)
        return fail("late repeated MIDI excerpt contains audio");

    // The third quarter-note echo falls six seconds after the attack at 30 BPM.
    // Neither selected render nor range bounce should require a note inside the visible range.
    auto echo = std::make_unique<Session>();
    echo->setTempo(30);
    const auto atlas = PluginRuntime::installedUdawPlugin("uDAW Wave Atlas", true);
    if (!atlas || echo->addTrack("Echo", true) != 0) return fail("find Wave Atlas");
    auto voice = echo->arrangement().tracks.front();
    voice.instrument = PluginSlot{atlas->name, atlas->createXml()->toString()};
    juce::String loadError;
    auto& live = voice.instrument->live;
    live = PluginRuntime::load(*voice.instrument, echo->sampleRate(), false, loadError, true);
    if (!live || !live->setPatchParameter("Echo", 1) || !live->setPatchParameter("Echo time", 1) ||
        !live->setPatchParameter("Feedback", 1)) return fail("configure long instrument echo");
    std::array<float, 64> left {}, right {};
    juce::MidiBuffer empty;
    live->process(left.data(), right.data(), 64, 0, echo->sampleRate(), echo->arrangement().timing(), &empty);
    live->refreshTail();
    auto strike = std::make_shared<MidiPattern>();
    strike->beats = 0.25;
    strike->notes = {{0, 0.1, 60, 100, 1}};
    if (!echo->setTrackSettings(0, voice) ||
        !echo->putMidiClip({juce::Uuid{}, voice.id, "Strike", 0, 0.25, strike}))
        return fail("insert instrument tail fixture");
    const TimeRange decay {5.95, 6.25};
    for (const bool selected : {false, true})
    {
        InstrumentBounce excerpt;
        const auto error = selected ? echo->prepareSelectedRender(decay, {voice.id}, {}, excerpt)
                                    : echo->prepareRangeBounce(decay, {voice.id}, false, excerpt);
        if (error.isNotEmpty()) return fail(selected ? "selected echo preflight" : "range echo preflight");
        excerpt.render();
        if (!excerpt.source || excerpt.source->samples.getMagnitude(0, 0, excerpt.frameCount) < 0.0001f)
            return fail(selected ? "selected echo audio" : "range echo audio");
    }
    return 0;
}
}
