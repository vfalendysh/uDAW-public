#include "Session.h"
#include "DiskRecording.h"
#include "AutoPiano.h"
#include "ChordDetection.h"
#include "AudioTrim.h"
#include "AudioRepair.h"
#include "WaveformEdit.h"
#include "SpectralRepair.h"
#include "RecordingTools.h"
#include "PerformanceTempo.h"
#include "ClipProcessRender.h"
#include "NotePitchEditing.h"
#include "TakeAlignment.h"
#include "../Shared/Dsp/PitchEditing.h"
#include "ClipGrouping.h"
#include "ClipNormalization.h"
#include "ClipProperties.h"
#include "MidiNoteEdits.h"
#include "MidiGroove.h"
#include "MidiInputClock.h"
#include "CompTransitions.h"
#include "CrossfadeTools.h"
#include "AudioFileFormats.h"
#include "Bounce.h"
#include "Mixer.h"
#include "SoundLibrary.h"
#include "GuitarPatches.h"
#include "FactoryTrackPatches.h"
#include "PluginHost.h"
#include "../Shared/Ui/UiLanguage.h"
#include "SilenceScan.h"
#include "SelectionEffects.h"
#include "ExportLoudness.h"
#include "ReferenceComparison.h"
#include "StemSeparation.h"
#include "MixAnalysis.h"
#include "RenderQueuePreset.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <iostream>
#include <set>
#include "Tests/Workflow/WorkflowCases.h"

using namespace workflow_tests;

int runAudioImportTest(const juce::File& file)
{
    Session session;
    if (session.importAudio(file, 0.5).isNotEmpty())
        return 151;
    const auto original = session.snapshot().front();
    if (session.appendAudio(file, 0).isNotEmpty() || session.replaceClipAudio(file, 0).isNotEmpty())
        return 152;
    const auto clips = session.snapshot();
    if (clips.size() != 2 || clips[0].start != original.start || clips[1].start != original.end() ||
        clips[0].source == original.source || clips[0].source->samples.getNumChannels() != original.source->samples.getNumChannels())
        return 153;

    const juce::TemporaryFile folder(".mydaw-audio");
    const auto root = folder.getFile();
    const juce::ScopeGuard cleanup{[&] {
        if (root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))) root.deleteRecursively();
    }};
    for (const bool copy : {false, true})
    {
        const auto project = root.getChildFile(copy ? "Copied" : "Linked").getChildFile("Project.mydaw");
        Session reopened;
        if (session.saveProject(project, copy).isNotEmpty() || reopened.openProject(project).isNotEmpty())
            return copy ? 155 : 154;
        const auto restored = reopened.snapshot();
        if (restored.size() != clips.size() || restored.front().source->externalFile != (copy ? juce::File{} : file))
            return 156;
        const auto& source = *restored.front().source;
        if (source.rate != original.source->rate || source.duration() != original.source->duration() ||
            source.samples.getNumChannels() != original.source->samples.getNumChannels())
            return 157;
        for (int channel = 0; channel < source.samples.getNumChannels(); ++channel)
            if (!near(source.samples.getMagnitude(channel, 0, source.samples.getNumSamples()),
                      original.source->samples.getMagnitude(channel, 0, original.source->samples.getNumSamples())))
                return 158;
    }
    return 0;
}

int runClapHostTest(const juce::File& directory)
{
    const auto effectFile = directory.getChildFile("uDAWClapTest_fx.clap");
    const auto synthFile = directory.getChildFile("uDAWClapTest_synth.clap");
    juce::String error;
    const auto effects = PluginRuntime::inspectModule(effectFile, &error);
    const auto synths = PluginRuntime::inspectModule(synthFile, &error);
    const auto failure = [&](int code, const char* stage) {
        std::cerr << stage << " " << error << std::endl;
        return code;
    };
    if (effects.size() != 1 || synths.size() != 1 || effects[0].isInstrument || !synths[0].isInstrument ||
        effects[0].pluginFormatName != "CLAP" || synths[0].pluginFormatName != "CLAP")
        return failure(160, "CLAP discovery");

    PluginSlot insert {effects[0].name, effects[0].createXml()->toString()}, synth {synths[0].name, synths[0].createXml()->toString()};
    insert.live = PluginRuntime::load(insert, rate, false, error);
    if (!insert.live || !insert.live->setPatchParameter("gain", 0.25f)) return failure(161, "CLAP gain");
    const auto checkEffect = [](const std::shared_ptr<PluginRuntime>& live) {
        std::array<float, 128> left, right;
        left.fill(0.4f);
        right.fill(-0.8f);
        live->process(left.data(), right.data(), static_cast<int>(left.size()), 0, rate, {120, {}, {}});
        return near(left.back(), 0.1f) && near(right.back(), -0.2f);
    };
    if (!checkEffect(insert.live)) return failure(162, "CLAP effect audio");
    const auto offline = PluginRuntime::cloneForOffline(insert, rate, error);
    if (!offline || !checkEffect(offline)) return failure(163, "CLAP offline clone");
    auto editor = insert.live->createEditor(&error);
    if (!editor || editor->getWidth() <= 0) return failure(164, "CLAP parameter editor");
    editor.reset();

    synth.live = PluginRuntime::load(synth, rate, false, error, true);
    if (!synth.live) return failure(165, "CLAP instrument load");
    std::array<float, 256> left {}, right {};
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 0.75f), 32);
    synth.live->process(left.data(), right.data(), static_cast<int>(left.size()), 0, rate, {120, {}, {}}, &midi);
    if (std::any_of(left.begin(), left.begin() + 32, [](float value) { return value != 0; }) ||
        std::none_of(left.begin() + 32, left.end(), [](float value) { return std::abs(value) > 0.01f; }))
        return failure(166, "CLAP note timing");

    const juce::TemporaryFile project(".mydaw");
    auto saved = std::make_unique<Session>();
    if (saved->addTrack() != 0) return failure(167, "CLAP test track");
    auto track = saved->arrangement().tracks.front();
    track.plugins = {insert};
    if (!saved->setTrackSettings(0, track)) return failure(167, "CLAP insert assignment");
    if (saved->addTrack({}, true) != 1) return failure(167, "CLAP test MIDI track");
    const auto midiId = saved->arrangement().tracks[1].id;
    if (!saved->setMidiInstrument(midiId, synth)) return failure(167, "CLAP instrument assignment");
    if (error = saved->saveProject(project.getFile(), false); error.isNotEmpty())
        return failure(168, "CLAP state save");
    auto reopened = std::make_unique<Session>();
    if (error = reopened->openProject(project.getFile()); error.isNotEmpty()) return failure(169, "CLAP project reload");
    const auto restored = reopened->arrangement();
    if (restored.tracks.size() != 2 || restored.tracks.front().plugins.size() != 1)
        return failure(170, "CLAP restored track layout");
    if (const auto& slot = restored.tracks.front().plugins.front(); !slot.live || !checkEffect(slot.live))
        return failure(170, "CLAP effect state restore");
    if (!restored.tracks[1].instrument || !restored.tracks[1].instrument->live)
        return failure(170, "CLAP instrument state restore");
    if (const auto result = exerciseDropTrackPlugins(*reopened); result != 0) return result;
    std::cout << "CLAP discovery, audio, note timing, offline processing, controls and project state passed.\n";
    return 0;
}

int runWorkflowTest()
{
    {
        Arrangement mix;
        mix.tracks.emplace_back();
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(2, 48000);
        for (int i = 0; i < source->frameCount(); ++i)
            for (int channel = 0; channel < 2; ++channel)
                source->samples.setSample(channel, i, 0.24f * std::sin(1000 * juce::MathConstants<float>::twoPi * i / 48000));
        mix.clips.push_back({source, 0, 0, 1});
        auto clip = mix.clips.front();
        clip.in = 0.1;
        clip.out = 0.25;
        clip.gain = 0.5f;
        SampleInstrument sample;
        if (Session::renderSamplerClip(clip, 48000, Session::memoryLimit, mix.timing(), sample).isNotEmpty() ||
            !sample.valid() || sample.source->frameCount() != 7200 || sample.source == source ||
            !near(sample.source->samples.getMagnitude(0, 0, 7200), 0.12f, 1.0e-4)) return 1663;
        Session sampler;
        Arrangement copied;
        auto& track = copied.tracks.emplace_back();
        track.isMidi = true;
        track.sampleInstrument = sample;
        std::vector<juce::Uuid> sampled;
        if (sampler.pasteTracks(std::move(copied), {}, sampled).isNotEmpty() || sampled.size() != 1 ||
            sampler.arrangement().tracks.back().sampleInstrument != sample ||
            !sampler.undo() || !sampler.arrangement().tracks.empty() || !sampler.redo() ||
            sampler.arrangement().tracks.back().sampleInstrument != sample) return 1663;
        constexpr TimeRange range{0, 1};
        const std::atomic<bool> cancelled{false};
        studio::MixAnalysis before, after;
        if (studio::analyseMix(mix, 48000, range, cancelled, before).isNotEmpty() || !before.master.integrated ||
            before.correlation < 0.99 || before.trackDb.size() != 1 ||
            before.bandDb[2] <= before.bandDb[0] || before.bandDb[2] <= before.bandDb[4]) return 1662;
        const auto rejected = studio::previewMixBalance(mix, R"({"actions":[{"op":"mute","target":"t1","value":true}]})");
        const auto plan = studio::previewMixBalance(mix, R"({"actions":[{"op":"gainDeltaDb","target":"t1","value":-6}]})");
        if (rejected.canApply() || !rejected.rejected || !plan.canApply()) return 1662;
        studio::applyMixBalance(mix, plan.edits);
        if (studio::analyseMix(mix, 48000, range, cancelled, after).isNotEmpty() || !after.master.integrated ||
            !near(before.master.truePeak - after.master.truePeak, 6.0, 0.1) ||
            !near(*before.master.integrated - *after.master.integrated, 6.0, 0.1) ||
            studio::mixBalanceReadings(before, after).isEmpty()) return 1662;
    }
    if (const auto python = juce::SystemStats::getEnvironmentVariable("UDAW_TEST_DEMUCS_PYTHON", {});
        juce::File::isAbsolutePath(python))
    {
        auto fixture = std::make_shared<AudioSource>();
        fixture->rate = 44100;
        fixture->name = "Test mix";
        fixture->samples.setSize(2, 44100 * 3);
        for (int i = 0; i < fixture->frameCount(); ++i)
        {
            const auto angle = juce::MathConstants<float>::twoPi * i / 44100;
            const auto sample = 0.13f * std::sin(110 * angle) + 0.07f * std::sin(330 * angle);
            fixture->samples.setSample(0, i, sample);
            fixture->samples.setSample(1, i, sample);
        }
        const std::atomic<bool> cancel {false};
        namespace separation = studio::stemSeparation;
        const auto environment = separation::preflight(juce::File(python), separation::Model::four, false, cancel);
        separation::Stems separated;
        const auto result = environment.outcome == separation::Outcome::ready
            ? separation::separate({fixture, 2, 0, 3}, juce::File(python), separation::Model::four, 64 * 1024 * 1024, cancel, separated)
            : environment;
        if (result.outcome != separation::Outcome::ready)
        {
            std::fprintf(stderr, "Demucs integration test: %s\n", result.detail.toRawUTF8());
            return 1661;
        }
        if (separated.size() != separation::fourOutputs.size()) return 1661;
        for (const auto& stem : separated)
            if (!stem || stem->frameCount() != 44100 * 3) return 1661;
    }
    const juce::TemporaryFile folder(".mydaw-workflow");
    const auto root = folder.getFile();
    const juce::ScopeGuard cleanup{[&] {
        if (root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))) root.deleteRecursively();
    }};
    if (!root.createDirectory().wasOk())
        return 121;
    {
        auto session = std::make_unique<Session>();
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(2, 48000);
        for (int i = 0; i < source->samples.getNumSamples(); ++i)
            for (int channel = 0; channel < 2; ++channel)
                source->samples.setSample(channel, i, 0.4f * std::sin(juce::MathConstants<float>::twoPi * i / 48));
        int index = -1;
        const auto reference = root.getChildFile("Reference comparison fixture.wav");
        if (session->addTrack() != 0 || session->pasteClip({source, 0, 0, 1}, 0, 0, index).isNotEmpty() ||
            session->exportWav(reference, 48000, 32).isNotEmpty()) return 1658;
        Session::ExportRequest request;
        if (session->prepareExport(request, root.getChildFile("Comparison excerpt.wav"),
                48000, 32, ExportFormat::wav, false, {}, {0, 0.8}).isNotEmpty()) return 1658;
        request.project.master.mix.gain *= 0.5f;
        studio::ReferenceComparison comparison;
        const std::atomic<bool> cancelled {false};
        if (studio::prepareReferenceComparison(std::move(request), reference, cancelled, comparison).isNotEmpty() ||
            !comparison.mix || !comparison.reference || comparison.mix->frameCount() != comparison.reference->frameCount() ||
            std::abs(comparison.referenceLufs - comparison.mixLufs - 6.02) > 0.1 ||
            std::abs(comparison.reference->samples.getMagnitude(0, 0, comparison.reference->frameCount()) -
                     comparison.mix->samples.getMagnitude(0, 0, comparison.mix->frameCount())) > 0.005f) return 1658;
    }
    if (const auto result = runEditingWorkflowTests(root); result != 0) return result;
    if (const auto result = runStagedAutomationTest(root, root.getChildFile("Electric #1.WAV")); result != 0) return result;
    if (const auto result = runPerformanceTempoTest(root); result != 0) return result;
    if (const auto result = runNamedEditingViewTest(root); result != 0) return result;
    return runTakeEditingTest(root);
}
