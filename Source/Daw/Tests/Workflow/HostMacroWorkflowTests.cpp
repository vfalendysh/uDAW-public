#include "WorkflowCases.h"
#include "../../HostMacroMix.h"
#include "../../Mixer.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include <cstdio>

namespace workflow_tests
{
namespace
{
std::array<float, 2> amplitude(Session& session, double from)
{
    session.stop();
    session.seek(from);
    session.togglePlayback();
    juce::AudioBuffer<float> block(2, 512);
    std::array<float, 2> peak{};
    for (int i = 0; i < 14; ++i)
    {
        tick(session, block, block.getNumSamples());
        if (i >= 10)
            for (int side = 0; side < 2; ++side)
                peak[static_cast<size_t>(side)] = std::max(peak[static_cast<size_t>(side)], block.getMagnitude(side, 0, block.getNumSamples()));
    }
    session.stop();
    return peak;
}
}

int exerciseHostMacros(const juce::File& root)
{
    using namespace studio;
    const auto fail = [](const char* detail) { std::fprintf(stderr, "Host macros: %s\n", detail); return 3180; };
    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0 || session->addTrack() != 1) return fail("could not create tracks");
    auto tone = std::make_shared<AudioSource>();
    tone->rate = rate;
    tone->name = "Host Macro Signal";
    tone->samples.setSize(1, static_cast<int>(rate));
    for (int i = 0; i < tone->samples.getNumSamples(); ++i)
        tone->samples.setSample(0, i, static_cast<float>(0.16 * std::sin(i * juce::MathConstants<double>::twoPi * 100 / rate)));
    Session::buildPeaks(*tone);
    int index = -1;
    if (session->pasteClip({tone, 0, 0, 1}, 0, 0, index).isNotEmpty()) return fail("could not place tone");
    {
        const auto id = session->arrangement().tracks.front().id;
        HostMacroBank trim;
        auto& control = trim.controls.front();
        control.assignments = {{mixerTarget(id, AutomationParameter::gain), "Gain", 0, .3f, .5f},
                               {mixerTarget(id, AutomationParameter::balance), "Pan", 0, .6f, .5f},
                               {mixerTarget(juce::Uuid::null(), AutomationParameter::gain), "Master", 0, .2f, .5f}};
        if (!session->setHostMacros(id, trim, session->revision()) ||
            !session->setHostMacroValue(id, 0, .75f, true)) return fail("could not map freeze trims");
        Session::FreezeRequest pending;
        const auto beforeCancel = session->revision();
        if (session->prepareFreeze(0, pending).isNotEmpty() ||
            pending.render([](double, ExportPhase) { return false; }).isEmpty() || pending.audio ||
            session->revision() != beforeCancel || session->arrangement().tracks.front().frozen)
            return fail("cancelled freeze changed the session");
        if (session->prepareFreeze(0, pending).isNotEmpty() || pending.render().isNotEmpty() ||
            !session->setHostMacroValue(id, 0, .7f, true) || session->applyFreeze(pending).isEmpty() ||
            session->arrangement().tracks.front().frozen || !session->undo())
            return fail("stale freeze replaced a newer edit");
        const auto reference = amplitude(*session, .2);
        const auto matches = [&](Session& current) {
            const auto result = amplitude(current, .2);
            return near(result[0], reference[0], .003f) && near(result[1], reference[1], .003f);
        };
        const auto frozenFile = root.getChildFile("Frozen Macros").getChildFile(projectFiles::manifest);
        auto thawed = std::make_unique<Session>();
        if (session->freezeTrack(0).isNotEmpty() || !matches(*session) ||
            session->saveProject(frozenFile).isNotEmpty() || thawed->openProject(frozenFile).isNotEmpty() ||
            !matches(*thawed) || !thawed->unfreezeTrack(0) || !matches(*thawed) ||
            !session->unfreezeTrack(0) || !session->setHostMacros(id, {}, session->revision()))
            return fail("live channel or Master macro applied twice during freeze or recall");
    }
    {
        const auto setup = session->arrangement();
        const std::array selected{setup.tracks[0].id};
        const auto owner = setup.tracks[1].id;
        HostMacroBank external;
        external.controls[0].assignments = {{mixerTarget(selected.front(), AutomationParameter::balance), "Pan", 0, .5f, .5f}};
        external.controls[1].assignments = {{mixerTarget(juce::Uuid::null(), AutomationParameter::gain), "Master", 0, .25f, .5f}};
        Session::ExportRequest request;
        if (!session->setHostMacros(owner, external, session->revision()) ||
            !session->setHostMacroValue(owner, 0, 1, true) || !session->setHostMacroValue(owner, 1, 1, true) ||
            session->prepareExport(request, root.getChildFile("Selection.wav"), 48000, 24,
                ExportFormat::wav, false, {}, {}, {}, 8, selected).isNotEmpty() ||
            request.project.tracks.size() != 1 || request.project.clips.size() != 1)
            return fail("independent controller added an audio route or prevented selection");
        auto compiled = std::make_unique<HostMacroMix>();
        compiled->prepare(request.project);
        if (!near(compiled->mixerOffset(0, AutomationParameter::balance), .25f) ||
            !near(compiled->mixerOffset(-1, AutomationParameter::gain), .125f))
            return fail("independent controller lost or duplicated in selected mix");
        Session::ExportRequest dry;
        if (session->prepareExport(dry, root, 48000, 24, ExportFormat::wav, true).isNotEmpty())
            return fail("could not prepare dry stems");
        compiled->prepare(dry.project);
        if (!near(compiled->mixerOffset(0, AutomationParameter::balance), .25f) ||
            !near(compiled->mixerOffset(-1, AutomationParameter::gain), 0.f) ||
            !session->setHostMacros(owner, {}, session->revision()))
            return fail("Master offset applied to dry stems or channel offset lost");
    }
    const auto plug = PluginRuntime::installedUdawPlugin("uDAW Interactive Dynamic EQ");
    if (!plug || !PluginRuntime::isExternalFormat(*plug)) return fail("hosted filter bundle unavailable");
    auto track = session->arrangement().tracks[0];
    auto& slot = track.plugins.emplace_back(PluginSlot{plug->name, plug->createXml()->toString()});
    juce::String error;
    slot.live = PluginRuntime::load(slot, rate, false, error);
    if (!slot.live || !session->setTrackSettings(0, track)) return fail("could not install hosted filter");
    const auto parameters = slot.live->automatableParameters();
    const auto filter = std::find_if(parameters.begin(), parameters.end(), [](const auto& value) {
        return value.name.containsIgnoreCase("Band 1 gain");
    });
    if (filter == parameters.end() || !near(filter->value, .5f)) return fail("hosted filter gain parameter unavailable");
    const auto lane = makePluginLaneKey(track, 0, filter->id);
    const auto key = SurfaceKey{1, 94, false};
    HostMacroBank bank;
    auto& hand = bank.controls[0];
    hand.name = "Focus";
    hand.midi = key;
    hand.assignments = {{mixerTarget(track.id, AutomationParameter::balance), "Pan", 0, .8f, .5f},
                        {deviceTarget(lane), "Hosted filter", 0, .8f, .5f, true}};
    const auto neutral = amplitude(*session, .1);
    if (neutral[0] < .08f || !near(neutral[0], neutral[1], .004f) ||
        !session->setHostMacros(track.id, bank, session->revision())) return fail("could not establish neutral baseline");
    const auto armed = amplitude(*session, .1);
    if (!near(neutral[0], armed[0], .003f) || !near(neutral[1], armed[1], .003f))
        return fail("enabling the mapping changed the signal at its captured position");

    MidiSurfaceSettings settings;
    settings.input = "Synthetic Host Control";
    MidiSurfaceQueue queue;
    queue.configure(settings);
    queue.learn(settings.input, true);
    if (queue.receive("Other input", key.message(127)) || queue.receive(settings.input, SurfaceKey{1, 96, true}.message(127)) ||
        !queue.receive(settings.input, key.message(127))) return fail("macro learn accepted an unrelated device or note");
    const auto learned = queue.take();
    if (learned.size() != 1 || !learned.front().learned || !learned.front().hostMacro || learned.front().control != key)
        return fail("macro learn did not use the control queue");
    queue.learn({});
    queue.configureHostMacros(session->hostMacroMidiKeys());
    if (!queue.receive(settings.input, key.message(127))) return fail("learned MIDI key was not routed");
    const auto events = queue.take();
    if (events.size() != 1 || events.front().learned || !events.front().hostMacro ||
        !session->receiveHostMacroMidi(events.front().control, events.front().value / 127.f, true))
        return fail("learned control did not move the macro");
    const auto modulated = amplitude(*session, .1);
    if (modulated[1] > neutral[1] * .7f || modulated[1] < neutral[1] * .05f || !near(modulated[0] / modulated[1], .2f, .04f) ||
        !near(slot.live->describeAutomationParameter(filter->id)->value, .5f) ||
        !near(session->arrangement().tracks[0].mix.pan, 0)) return fail("opposed pan/filter modulation or base restoration was incorrect");
    if (!session->undo() || session->hostMacroBank(track.id) != bank || !session->redo() ||
        session->hostMacroBank(track.id)->controls[0].value != 1) return fail("MIDI move undo/redo failed");

    const PluginTimelineLane shown{filter->id, "Filter gain", .5f};
    const PluginAutomation filterEnvelope{filter->id, {{0, .8f}, {1, .8f}}};
    if (!session->setPluginTimelineLane(lane, &shown, session->revision()) ||
        !session->setPluginEnvelope(lane, filterEnvelope, session->revision()) ||
        !session->editAutomation(0, AutomationParameter::balance, 0, -.4f) ||
        !session->editAutomation(0, AutomationParameter::balance, .9, -.4f)) return fail("could not stage target automation");
    auto relocated = session->arrangement();
    relocated.tracks[1].plugins = std::move(relocated.tracks[0].plugins);
    const auto offsets = std::make_unique<HostMacroMix>();
    offsets->prepare(relocated);
    if (!offsets->device(0, 0).empty() || offsets->device(1, 0).size() != 1 ||
        !near(offsets->device(1, 0).front().amount, -.4f)) return fail("macro did not re-resolve a moved device slot");
    const auto playing = amplitude(*session, .1);
    if (!near(playing[0] / playing[1], .6f, .05f) || playing[1] < modulated[1] * 1.3f || playing[1] >= neutral[1])
        return fail("automation did not supply the value before normalized modulation");
    auto bypass = session->hostMacroBank(track.id).value();
    bypass.controls[0].bypass = true;
    if (!session->setHostMacros(track.id, bypass, session->revision())) return fail("could not set bypass");
    const auto bypassed = amplitude(*session, .1);
    if (!near(bypassed[1] / bypassed[0], .6f, .05f) || bypassed[0] <= neutral[0] || !session->undo())
        return fail("bypass did not restore the timeline result");

    auto missing = session->arrangement().tracks[0];
    missing.plugins[0].savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
    missing.plugins[0].live.reset();
    if (!session->setTrackSettings(0, missing) ||
        AutomationTargetRegistry(session->arrangement()).resolve(deviceTarget(lane)).status != AutomationTargetStatus::unavailableDevice ||
        session->hostMacroBank(track.id)->controls[0].assignments.size() != 2 || !session->undo())
        return fail("missing hosted filter discarded the mapping");

    const auto folder = root.getChildFile("Host Macros");
    if (folder.createDirectory().failed()) return fail("could not create verification directory");
    const auto file = folder.getChildFile("Project").getChildFile(projectFiles::manifest);
    const auto exportFile = folder.getChildFile("Mapped.wav");
    const auto patch = folder.getChildFile("Focus.udawpatch");
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty() ||
        reopened->hostMacroBank(track.id) != session->hostMacroBank(track.id) ||
        reopened->exportWav(exportFile).isNotEmpty() || session->saveTrackPatch(track.id, patch, "Focus").isNotEmpty())
        return fail("project or patch round-trip could not retain the bank");
    SampleInstrument rendered;
    if (Session::readSampleInstrument(exportFile, reopened->audioMemoryAvailable(), rendered).isNotEmpty())
        return fail("could not read exported macro mix");
    const auto& samples = rendered.source->samples;
    const auto left = samples.getMagnitude(0, 6000, 4096);
    const auto right = samples.getMagnitude(1, 6000, 4096);
    if (!near(left, playing[0], .01f) || !near(right, playing[1], .01f)) return fail("export differed from live automation and macro playback");
    Track saved;
    if (Session::readTrackPatch(patch, saved, session->audioMemoryAvailable()).isNotEmpty() || !saved.hostMacros ||
        saved.hostMacros->controls[0].midi || saved.hostMacros->controls[0].assignments.size() != 2)
        return fail("patch did not carry portable bindings without hardware");
    const auto second = reopened->arrangement().tracks[1].id;
    if (!reopened->applyTrackPatch(second, saved, reopened->revision())) return fail("could not apply portable macro bank");
    const auto copied = reopened->arrangement().tracks[1];
    if (!copied.hostMacros || copied.hostMacros->controls[0].assignments[0].target.channel != second ||
        copied.hostMacros->controls[0].assignments[1].target.slot != copied.plugins[0].id || copied.plugins[0].id == slot.id)
        return fail("patch mappings were not remapped to independent slots");
    return 0;
}
}
