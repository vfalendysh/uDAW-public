#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../PerformanceTempo.h"
#include "../../ClipProcessRender.h"
#include "../../NotePitchEditing.h"
#include "../../TakeAlignment.h"
#include "../../Mixer.h"
#include <cmath>

namespace workflow_tests
{
int runStagedAutomationTest(const juce::File& root, const juce::File& audio)
{
    auto automation = std::make_unique<Session>();
    auto reopened = std::make_unique<Session>();
    if (automation->importAudio(audio, 0).isNotEmpty()) return 780;
    auto settings = automation->arrangement().tracks.front().mix;
    settings.gain = 0.5f;
    automation->setTrackMix(0, settings);
    for (const auto parameter : automationLaneOrder)
    {
        float value = 0;
        switch (parameter)
        {
            case AutomationParameter::gain: value = 1; break;
            case AutomationParameter::preGain: case AutomationParameter::postGain: value = 0.5f; break;
            case AutomationParameter::preBalance: value = -0.5f; break;
            case AutomationParameter::postBalance: value = 0.5f; break;
            default: break;
        }
        if (!automation->addAutomationLane(0, parameter) || !automation->editAutomation(0, parameter, 0, value)) return 781;
    }
    const auto file = root.getChildFile("Staged automation").getChildFile("Project.udaw");
    if (automation->saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty()) return 782;
    const auto saved = automation->arrangement();
    auto playback = reopened->arrangement();
    auto& track = playback.tracks.front();
    if (track.automation != saved.tracks.front().automation || track.automationVisibility != allAutomationLaneBits ||
        !reopened->undo() || !reopened->redo()) return 783;
    juce::AudioBuffer<float> block(2, 960);
    Mixer renderer(rate, 1);
    const auto render = [&] {
        renderer.reset();
        renderer.render(playback, block.getArrayOfWritePointers(), 2, block.getNumSamples(), 0);
        return block.getSample(0, 959);
    };
    if (!near(render(), 0.03125) || !near(block.getSample(1, 959), 0.03125)) return 784;
    track.automation = {};
    track.mix.gain = 1;
    track.automation[static_cast<size_t>(AutomationParameter::preCompression)] = {{0, 1}};
    track.automation[static_cast<size_t>(AutomationParameter::preGain)] = {{0, 0.5f}};
    const auto compressedAfterTrim = render();
    track.automation[static_cast<size_t>(AutomationParameter::preGain)].clear();
    track.automation[static_cast<size_t>(AutomationParameter::postGain)] = {{0, 0.5f}};
    if (render() >= compressedAfterTrim - 0.01f) return 785;
    return 0;
}

int runPerformanceTempoTest(const juce::File& root)
{
    auto session = std::make_unique<Session>();
    const auto audio = root.getChildFile("Performance tempo.wav");
    juce::WavAudioFormat wav;
    if (!createFixture(audio, wav, 6) || session->importAudio(audio, 0).isNotEmpty()) return 1650;
    const auto before = session->arrangement();
    const auto& clip = before.clips.front();
    constexpr std::array anchors {PerformanceDownbeat{1, 0}, PerformanceDownbeat{2, 1.8}, PerformanceDownbeat{3, 4}};
    if (session->applyPerformanceTempo(0, before.revision, anchors).isNotEmpty()) return 1651;
    const auto after = session->arrangement();
    if (!near(after.timing().timeAtBar(2), 1.8) || !near(after.timing().timeAtBar(3), 4) ||
        after.clips.front().source != clip.source || after.clips.front().start != clip.start ||
        after.clips.front().end() != clip.end()) return 1652;
    auto click = session->getClickSettings();
    click.volume = 100;
    const auto guide = Session::renderPerformanceTempoPreview(clip, 1.8, after.timing(), rate, click);
    click.volume = 0;
    const auto dry = Session::renderPerformanceTempoPreview(clip, 1.8, after.timing(), rate, click);
    if (!guide || !dry || guide->samples.getNumSamples() != dry->samples.getNumSamples() ||
        near(guide->samples.getRMSLevel(0, 0, 160), dry->samples.getRMSLevel(0, 0, 160), 0.00001)) return 1653;

    const auto path = root.getChildFile("Performance tempo").getChildFile("Tempo.udaw");
    auto reopened = std::make_unique<Session>();
    if (session->applyPerformanceTempo(0, before.revision, anchors).isEmpty() ||
        session->saveProject(path).isNotEmpty() || reopened->openProject(path).isNotEmpty() ||
        reopened->arrangement().tempoChanges != after.tempoChanges || !reopened->undo() ||
        reopened->arrangement().tempoChanges != before.tempoChanges) return 1654;

    auto ramp = TempoChange::inherited(1);
    ramp.overrides.inheritTempo = false;
    ramp.overrides.endBpm = 140;
    auto end = TempoChange::inherited(8);
    end.overrides.key = {4, 3};
    const std::array changes {ramp, end};
    const TempoMap original{120, {4, 4}, changes};
    const auto from = original.timeAtBar(4);
    const std::array middle {PerformanceDownbeat{4, from}, PerformanceDownbeat{6, from + 5}};
    std::vector<TempoChange> fit;
    if (fitPerformanceTempo(original, middle, fit).isNotEmpty()) return 1655;
    const TempoMap edited{120, {4, 4}, fit};
    if (!near(edited.timeAtBar(3), original.timeAtBar(3)) || !near(edited.timeAtBar(6), from + 5) ||
        !near(edited.atBar(6).bpm, original.atBar(6).bpmAt(20)) || edited.atBar(8).overrides.key != end.overrides.key)
        return 1656;
    return 0;
}

int runNamedEditingViewTest(const juce::File& root)
{
    auto session = std::make_unique<Session>();
    if (session->addTrack() < 0 || session->addTrack() < 0) return 1657;
    const auto tracks = session->arrangement().tracks;
    NamedEditingView comp;
    comp.name = "Comping";
    comp.trackOrder = {tracks[0].id.toString(), tracks[1].id.toString()};
    comp.rangeTracks = {comp.trackOrder[1]};
    comp.rangeStart = 1.25;
    comp.rangeEnd = 3.5;
    comp.layout.trackHeights = {40, 120};
    comp.layout.hiddenTracks = {comp.trackOrder[0]};
    comp.layout.zoom = 350;
    comp.layout.scrollTime = 1.2;
    auto mix = comp;
    mix.name = "Mixing";
    mix.layout.hiddenTracks.clear();
    mix.layout.showMixer = true;
    mix.layout.showMasterEq = true;
    ProjectView view;
    view.editingViews = {comp, mix};
    const auto path = root.getChildFile("Named editing views").getChildFile("Views.udaw");
    auto reopened = std::make_unique<Session>();
    ProjectLoadInfo info;
    if (session->saveProject(path, true, view).isNotEmpty() || reopened->openProject(path, &info).isNotEmpty() ||
        info.view.editingViews != view.editingViews) return 1658;
    return 0;
}

int runTakeEditingTest(const juce::File& root)
{
    using namespace studio;
    auto raw = std::make_shared<AudioSource>();
    raw->name = "Guitar phrase";
    raw->rate = rate;
    raw->samples.setSize(2, static_cast<int>(rate * 2));
    raw->samples.clear();
    const auto tone = [&](double from, double to, double hz) {
        for (int i = juce::roundToInt(from * rate); i < to * rate; ++i)
            raw->samples.setSample(0, i, static_cast<float>(0.4 * std::sin(juce::MathConstants<double>::twoPi * hz * i / rate)));
    };
    tone(0.2, 0.75, 220);
    tone(0.95, 1.6, 330);
    raw->samples.copyFrom(1, 0, raw->samples.getReadPointer(0), raw->samples.getNumSamples(), 0.25f);
    const auto clip = Clip{raw, 0, 0.12, 1.8};
    std::vector<EditablePitchNote> notes;
    if (detectEditablePitchNotes(clip, notes).isNotEmpty() || notes.size() < 2 || notes.front().midi != 57) return 1660;
    constexpr auto budget = 16LL * 1024 * 1024;
    auto edited = clip;
    const ClipProcessStep pitch{ClipProcessKind::notePitch, true, 0.25, 0.65, 12};
    const auto cleanup = cleanupStep(clip, {0, 0, 0, 50, false});
    if (renderClipProcesses(edited, {pitch}, budget, true).isNotEmpty() ||
        renderClipProcesses(edited, {cleanup}, budget, true).isNotEmpty() || !edited.hasProcessHistory() ||
        edited.processHistory->original != raw || edited.processHistory->steps != std::vector{pitch, cleanup} ||
        edited.in != clip.in || edited.out != clip.out || edited.source->samples.getNumSamples() != raw->samples.getNumSamples()) return 1661;
    if (near(edited.source->samples.getSample(0, 17224), raw->samples.getSample(0, 17224), 0.005)) return 1662;
    auto session = std::make_unique<Session>();
    if (session->addTrack() < 0) return 1663;
    int index = -1;
    if (session->pasteClip(edited, 0, 0, index).isNotEmpty()) return 1663;
    const auto path = root.getChildFile("Clip processes").getChildFile("Project.udaw");
    const auto portable = root.getChildFile("Portable clip processes").getChildFile("Project.udaw");
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(path).isNotEmpty() || session->savePortableProject(path, portable, {}).isNotEmpty() ||
        reopened->openProject(portable).isNotEmpty()) return 1664;
    auto recovered = reopened->snapshot().front();
    if (!recovered.hasProcessHistory() || recovered.processHistory->steps != std::vector{pitch, cleanup} ||
        recovered.processHistory->original->id != raw->id) return 1665;
    auto bypassed = recovered.processHistory->steps;
    for (auto& step : bypassed) step.enabled = false;
    if (renderClipProcesses(recovered, bypassed, budget).isNotEmpty() || recovered.source->id != raw->id ||
        !reopened->installRenderedClips({{0, recovered}}, reopened->revision()) || !reopened->undo() ||
        reopened->snapshot().front().source->id == raw->id) return 1666;

    bool reload = false;
    const auto splitProject = root.getChildFile("Split clip processes").getChildFile("Project.udaw");
    if (reopened->splitStereoTrack(0, false, reload).isNotEmpty() || reopened->saveProject(splitProject).isNotEmpty() ||
        reopened->openProject(splitProject).isNotEmpty()) return 1670;
    const auto split = reopened->snapshot();
    if (split.size() != 2) return 1670;
    for (int side = 0; side < 2; ++side)
    {
        auto part = split[static_cast<size_t>(side)];
        if (!part.hasProcessHistory() || part.processHistory->steps != edited.processHistory->steps ||
            renderClipProcesses(part, {}, budget).isNotEmpty() || part.source->samples.getNumChannels() != 1 ||
            !near(part.source->samples.getSample(0, 17224), raw->samples.getSample(side, 17224))) return 1670;
    }

    // Save a project whose only processing history is inside an offline take.
    auto printed = clip;
    printed.offlineFx = std::make_shared<const OfflineFxTake>(OfflineFxTake{edited, {}});
    auto nested = std::make_unique<Session>();
    const auto nestedProject = root.getChildFile("Nested clip processes").getChildFile("Project.udaw");
    if (nested->addTrack() < 0 || nested->pasteClip(printed, 0, 0, index).isNotEmpty() ||
        !nested->updateProjectSettings({}, true) || nested->saveProject(nestedProject).isNotEmpty()) return 1671;
    auto manifest = juce::JSON::parse(nestedProject);
    if (!manifest.isObject() || static_cast<int>(manifest["version"]) != 64) return 1671;
    manifest.getDynamicObject()->setProperty("version", 52);
    if (!nestedProject.replaceWithText(juce::JSON::toString(manifest)) || reopened->openProject(nestedProject).isNotEmpty()) return 1671;
    const auto nestedTake = reopened->snapshot().front().offlineFx;
    if (!nestedTake || !nestedTake->dry.hasProcessHistory() || nestedTake->dry.processHistory->original->id != raw->id ||
        nestedTake->dry.processHistory->steps != edited.processHistory->steps) return 1671;

    const auto attacks = [](double lag) {
        auto source = std::make_shared<AudioSource>();
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(2 * rate));
        source->samples.clear();
        for (const auto time : {0.32, 0.70, 1.15, 1.65})
            for (int i = 0; i < 960; ++i)
                source->samples.setSample(0, juce::roundToInt((time + lag) * rate) + i, 0.7f * std::exp(-i / 200.0f));
        return Clip{source, 0, 0, 2};
    };
    const auto reference = attacks(0);
    auto delayed = attacks(0.065);
    std::vector<WarpPoint> warp;
    if (alignTakeAttacks(reference, delayed, 0.12, 1, warp).isNotEmpty() || warp.size() != 4 ||
        !near(warp.front().source - warp.front().target, 0.065, 0.007) ||
        Session::renderWarpedClip(delayed, warp, budget).isNotEmpty() || delayed.duration() != reference.duration()) return 1667;
    return 0;
}
}
