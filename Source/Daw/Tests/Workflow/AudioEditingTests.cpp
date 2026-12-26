#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../AudioRepair.h"
#include "../../WaveformEdit.h"
#include "../../SpectralRepair.h"
#include "../../ClipProcessRender.h"
#include "../../../Shared/Dsp/PitchEditing.h"
#include "../../ClipNormalization.h"
#include "../../ClipProperties.h"
#include "../../Mixer.h"
#include <cmath>

namespace workflow_tests
{
int exerciseTransientSlices()
{
    Session session;
    session.addTrack();
    constexpr int sampleRate = 48000;
    constexpr std::array attacks {4821, 9763, 15567};
    auto source = std::make_shared<AudioSource>();
    source->rate = sampleRate;
    source->name = "Transient fixture";
    source->samples.setSize(2, sampleRate / 2);
    source->samples.clear();
    for (const auto frame : attacks) source->samples.setSample(1, frame, 1.0f);
    Session::buildPeaks(*source);
    int index = -1;
    if (session.pasteClip({source, 0, 0, 0.5}, 0, 2, index).isNotEmpty()) return 612;
    const auto clip = session.snapshot().front();
    const auto offsets = Session::detectTransients(clip, 0.045, true);
    if (offsets.size() != attacks.size() || Session::detectTransients(clip, 0.15, true).size() != 2) return 613;
    for (size_t i = 0; i < offsets.size(); ++i)
        if (!near(offsets[i], attacks[i] / static_cast<double>(sampleRate), 0.5 / sampleRate)) return 614;
    const auto revision = session.revision();
    std::vector<int> pieces;
    if (session.sliceAudioAtOffsets(index, offsets, revision + 1, pieces) ||
        !session.sliceAudioAtOffsets(index, offsets, revision, pieces) || pieces != std::vector<int>{0, 1, 2, 3}) return 615;
    const auto slices = session.snapshot();
    for (size_t i = 0; i < slices.size(); ++i)
        if (slices[i].source != clip.source || (i > 0 && (!near(slices[i].start, 2 + offsets[i - 1]) ||
            !near(slices[i - 1].end(), slices[i].start)))) return 616;
    if (!near(slices.back().end(), clip.end()) || !session.undo() || session.snapshot().size() != 1) return 617;
    return 0;
}

int exerciseWaveformRepair()
{
    Session session;
    session.addTrack();
    auto source = std::make_shared<AudioSource>();
    source->name = "Repair fixture";
    source->rate = rate;
    source->samples.setSize(2, 1000);
    for (int i = 0; i < 1000; ++i)
    {
        source->samples.setSample(0, i, 0.001f * i);
        source->samples.setSample(1, i, -0.001f * i);
    }
    source->samples.setSample(0, 500, -1.0f);
    source->samples.setSample(1, 500, 1.0f);
    Session::buildPeaks(*source);
    int index = -1;
    const auto start = 2.0;
    const auto in = 0.5 / rate;
    const TimeRange range {start + 498.5 / rate, start + 501.5 / rate};
    if (session.pasteClip({source, 0, in, 999.5 / rate}, 0, start, index).isNotEmpty()) return 618;
    auto repaired = session.snapshot().front();
    const auto originalEnd = repaired.end();
    if (studio::repairShortAudioRegion(repaired, {start - 1 / rate, start + 1 / rate}, 10000).isEmpty() ||
        studio::repairShortAudioRegion(repaired, range, 10000).isNotEmpty() || repaired.source == source ||
        !near(repaired.end(), originalEnd, 1e-9) || !near(repaired.source->samples.getSample(0, 500), 0.5) ||
        !near(repaired.source->samples.getSample(1, 500), -0.5) || !near(repaired.source->samples.getSample(0, 503), 0.503) ||
        !session.installRenderedClips({{index, repaired}}, session.revision()) || !session.undo() ||
        !near(session.snapshot().front().source->samples.getSample(0, 500), -1.0)) return 619;
    return 0;
}

int exerciseWaveformEditor(const juce::File& root)
{
    using namespace studio;
    constexpr int64_t memory = 16LL << 20;
    auto raw = waveAudio(2, 48000, 48000);
    raw->name = "Waveform edit fixture";
    raw->samples.clear();
    for (int i = 0; i < raw->samples.getNumSamples(); ++i)
    {
        raw->samples.setSample(0, i, static_cast<float>(0.4 * std::sin(i * 0.018)));
        raw->samples.setSample(1, i, static_cast<float>(0.6 * std::sin(i * 0.023)));
    }
    raw->samples.setSample(0, 6100, 0.99f);
    Session::buildPeaks(*raw);
    Session session;
    session.addTrack();
    int index = -1;
    if (session.pasteClip({raw, 0, 0.125, 0.875}, 0, 2, index).isNotEmpty()) return 2091;
    const auto original = session.snapshot().front();
    const auto revision = session.revision();
    auto clip = original;
    WaveDraft draft(clip);
    auto pristine = draft;
    juce::Range<int> changed;
    if (runWaveEdit(draft, {WaveTool::gain, {0, 400}, WaveChannels::left, -6, 3, 0}, memory, changed).isNotEmpty() ||
        changed != juce::Range<int>{0, 400} || !near(draft.sample(0, 90), raw->samples.getSample(0, 6090) * 0.501187) ||
        draft.sample(1, 90) != raw->samples.getSample(1, 6090) ||
        draft.sample(0, 401) != pristine.sample(0, 401) || session.revision() != revision) return 2092;
    WaveEdit pencil {WaveTool::pencil, {}, WaveChannels::right};
    pencil.stroke = {{510, -0.3f}, {514, 0.5f}};
    if (runWaveEdit(draft, pencil, memory, changed).isNotEmpty() ||
        !near(draft.sample(1, 512), 0.1f) || draft.sample(0, 512) != pristine.sample(0, 512)) return 2093;
    if (runWaveEdit(draft, {WaveTool::repeat, {400, 500}, WaveChannels::linked, 3}, memory, changed).isNotEmpty() ||
        draft.frames() != pristine.frames() + 200 || draft.sample(1, 400) != draft.sample(1, 600)) return 2094;
    if (runWaveEdit(draft, {WaveTool::crossfade, {555, 575}}, memory, changed).isNotEmpty() ||
        draft.frames() != pristine.frames() + 190 || changed.getLength() != 10) return 2095;
    const std::atomic<bool> cancelled {true};
    if (renderWavePreview(draft, {0, 3000}, 44100, memory, &cancelled)) return 2096;
    const auto preview = renderWavePreview(draft, {0, 3000}, 44100, memory);
    if (!preview || preview->samples.getNumSamples() != 2756 || preview->samples.getNumChannels() != 2) return 2096;
    if (renderWaveDraft(clip, draft, memory).isNotEmpty() || clip.source == raw ||
        !near(clip.in, original.in) || !near(clip.out, original.out + 190.0 / 48000) ||
        clip.source->samples.getSample(0, 1) != raw->samples.getSample(0, 1) ||
        clip.source->samples.getSample(0, 48189) != raw->samples.getSample(0, 47999) ||
        session.installRenderedClips({{index, clip}}, revision + 1) ||
        !session.installRenderedClips({{index, clip}}, revision) || session.snapshot().front() != clip) return 2097;

    const auto file = root.getChildFile("Waveform Editor").getChildFile("Waveforms.udaw");
    Session reopened;
    if (raw->samples.getSample(0, 6100) != 0.99f || session.saveProject(file).isNotEmpty() ||
        reopened.openProject(file).isNotEmpty() || reopened.snapshot().front().source->id != clip.source->id ||
        !reopened.undo() || reopened.snapshot().front().source->id != raw->id || !reopened.redo() ||
        reopened.snapshot().front().source->id != clip.source->id) return 2098;
    return 0;
}

int exerciseSpectralRepair(const juce::File& root)
{
    Session session;
    session.addTrack();
    auto source = std::make_shared<AudioSource>();
    source->name = "Spectral fixture";
    source->rate = rate;
    source->samples.setSize(2, static_cast<int>(rate));
    for (int frame = 0; frame < source->samples.getNumSamples(); ++frame)
    {
        const auto phase = juce::MathConstants<double>::twoPi * frame / rate;
        source->samples.setSample(0, frame, 0.35f * static_cast<float>(std::sin(1000 * phase)));
        source->samples.setSample(1, frame, 0.35f * static_cast<float>(std::sin(3200 * phase)));
    }
    Session::buildPeaks(*source);
    Clip clip {source, 0, 0, 1};
    constexpr TimeRange selection {0.25, 0.75};
    if (studio::attenuateSpectrum(clip, selection, {920, 1080, 24}, 8 * 1024 * 1024).isNotEmpty() ||
        !clip.offlineFx || clip.offlineFx->dry.source != source || clip.source->samples.getMagnitude(0, 18000, 12000) > 0.035f ||
        !near(clip.source->samples.getMagnitude(1, 18000, 12000), source->samples.getMagnitude(1, 18000, 12000), 0.002) ||
        clip.source->samples.getSample(0, 101) != source->samples.getSample(0, 101) ||
        clip.source->samples.getSample(0, 40001) != source->samples.getSample(0, 40001))
        return 1197;
    if (!studio::spectralImage(clip, selection).isValid()) return 1198;
    int index = -1;
    if (session.pasteClip(clip, 0, 0, index).isNotEmpty()) return 1199;
    const auto file = root.getChildFile("Spectral").getChildFile("Repair.udaw");
    Session restored;
    if (session.saveProject(file).isNotEmpty() || restored.openProject(file).isNotEmpty() ||
        !restored.snapshot().front().offlineFx || restored.snapshot().front().offlineFx->dry.source->id != source->id)
        return 1200;
    return 0;
}

int exerciseCompoundAudio(const juce::File& root)
{
    Session session;
    session.addTrack();
    const auto asset = [](const char* name, float level) {
        auto source = std::make_shared<AudioSource>();
        source->name = name;
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(rate / 2));
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), level, source->samples.getNumSamples());
        Session::buildPeaks(*source);
        return source;
    };
    const auto left = asset("Compound left", 0.125f);
    const auto wet = asset("Compound wet", 0.25f);
    wet->samples.setSize(2, wet->samples.getNumSamples(), true);
    juce::FloatVectorOperations::fill(wet->samples.getWritePointer(1), -0.5f, wet->samples.getNumSamples());
    Session::buildPeaks(*wet);
    const auto dry = asset("Compound dry", 0.375f);
    Clip second {wet, 1, 0, 0.5};
    second.offlineFx = std::make_shared<const OfflineFxTake>(OfflineFxTake{{dry, 1, 0, 0.5}, {}});
    int index = -1;
    if (session.pasteClip({left, 0, 0, 0.5}, 0, 0, index).isNotEmpty() ||
        session.pasteClip(second, 0, 1, index).isNotEmpty()) return 621;
    const auto inputs = session.snapshot();
    Clip packed;
    if (Session::renderConsolidation(inputs, rate, session.audioMemoryAvailable(), packed, Session::ClipSequence::compound).isNotEmpty() ||
        !packed.compound || packed.compound->events != inputs || !near(packed.duration(), 1.5) ||
        !near(packed.source->samples.getSample(0, 12000), 0.125) || !near(packed.source->samples.getSample(0, 30000), 0) ||
        !near(packed.source->samples.getSample(0, 54000), 0.25) ||
        !session.installConsolidation({0, 1}, packed, session.revision(), index)) return 622;
    auto moved = packed.section(0.25, 1.5);
    moved.start = 3;
    if (!session.editClips({{index, moved}}) || !session.updateProjectSettings("Compound test", true)) return 623;
    const auto manifest = root.getChildFile("compound-audio").getChildFile("Compound.udaw");
    if (session.saveProject(manifest, true).isNotEmpty()) return 624;
    Session reopened;
    if (reopened.openProject(manifest).isNotEmpty() || reopened.snapshot().size() != 1) return 625;
    const auto saved = reopened.snapshot().front();
    if (!saved.compound || saved.compound->events.size() != 2 ||
        !saved.compound->events.back().offlineFx || saved.compound->events.front().source->id != left->id ||
        saved.compound->events.back().offlineFx->dry.source->id != dry->id) return 626;
    std::vector<int> events;
    if (reopened.unpackCompoundClip(0, reopened.revision() + 1, events).isEmpty() ||
        reopened.unpackCompoundClip(0, reopened.revision(), events).isNotEmpty() || events != std::vector<int>{0, 1}) return 627;
    const auto restored = reopened.snapshot();
    if (restored.size() != 2 || !near(restored.front().start, 3) || !near(restored.front().in, 0.25) ||
        !near(restored.front().duration(), 0.25) || !near(restored.back().start, 3.75) || !near(restored.back().duration(), 0.5) ||
        restored.back().source->id != wet->id || !reopened.undo() || reopened.snapshot() != std::vector<Clip>{saved}) return 628;
    bool reload = false;
    if (reopened.splitStereoTrack(0, false, reload).isNotEmpty() || reopened.saveProject(manifest).isNotEmpty() ||
        reopened.openProject(manifest).isNotEmpty() || reopened.unpackCompoundClip(1, reopened.revision(), events).isNotEmpty() ||
        events.size() != 2) return 628;
    const auto rightEvent = reopened.snapshot()[static_cast<size_t>(events.back())];
    if (rightEvent.track != 1 || rightEvent.source->samples.getNumChannels() != 1 ||
        !near(rightEvent.source->samples.getSample(0, 20), -0.5) || !rightEvent.offlineFx ||
        rightEvent.offlineFx->dry.source->id != dry->id) return 628;
    return 0;
}

int exerciseOfflineFxTake(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty()) return 599;
    const auto dry = session.snapshot().front();
    const auto settings = std::make_shared<const OfflineFxTake>(OfflineFxTake{dry,
        {{"Saved insert", "<PLUGIN/>", std::make_shared<const juce::MemoryBlock>("test", 4), {}, true}}});
    auto rendered = std::make_shared<AudioSource>(*dry.source);
    rendered->id = juce::Uuid();
    rendered->name = "Printed selection";
    rendered->samples.setSize(2, rendered->samples.getNumSamples(), true);
    juce::FloatVectorOperations::fill(rendered->samples.getWritePointer(1), -0.25f, rendered->samples.getNumSamples());
    rendered->externalFile = juce::File{};
    rendered->backingFile = juce::File{};
    int take = -1;
    if (!session.addProcessedTake(0, {0, 0.5}, rendered, session.revision(), take, settings) || take != 1 ||
        !session.removeClips({0}, RippleMode::off) || !session.updateProjectSettings({}, true)) return 600;
    const auto file = root.getChildFile("Offline FX").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 601;
    const auto clips = reopened.snapshot();
    if (clips.size() != 1 || !clips.front().offlineFx || clips.front().offlineFx->chain.size() != 1 ||
        clips.front().offlineFx->dry.source->id != dry.source->id ||
        clips.front().offlineFx->chain.front().name != "Saved insert" || !clips.front().offlineFx->chain.front().bypassed ||
        *clips.front().offlineFx->chain.front().savedState != *settings->chain.front().savedState) return 602;
    const auto unprocessed = std::make_shared<const OfflineFxTake>(OfflineFxTake{clips.front().offlineFx->dry, {}});
    if (!reopened.replaceProcessedTake(0, clips.front().offlineFx->dry.source, reopened.revision(), unprocessed) ||
        reopened.snapshot().front().source->id != dry.source->id || !reopened.snapshot().front().offlineFx->chain.empty() ||
        !reopened.undo() || reopened.snapshot().front().source->id != rendered->id) return 603;
    auto pitched = reopened.snapshot().front();
    auto transposed = pitched;
    const studio::ClipProcessStep transpose{studio::ClipProcessKind::transpose, true, transposed.in, transposed.out, 3};
    if (studio::renderClipProcesses(transposed, {transpose}, reopened.audioMemoryAvailable()).isNotEmpty() ||
        transposed.hasEditableOfflineChain() ||
        studio::renderClipProcesses(transposed, {}, reopened.audioMemoryAvailable()).isNotEmpty() ||
        transposed.source != pitched.source || !transposed.hasEditableOfflineChain()) return 1276;
    auto unrelated = pitched;
    unrelated.loop = AudioLoop{0, 0.25};
    const TempoMap timing{120, {}, {}};
    const studio::PitchDetail shift{0, 0, 0, 100};
    if (Session::renderDetailedPitch(unrelated, timing, shift, reopened.audioMemoryAvailable(), TimeRange{4, 5}).isNotEmpty() ||
        unrelated.source != pitched.source || !pitched.hasEditableOfflineChain() ||
        Session::renderDetailedPitch(pitched, timing, shift, reopened.audioMemoryAvailable()).isNotEmpty() ||
        pitched.hasEditableOfflineChain() || !pitched.offlineFx->beforeEdit || pitched.offlineFx->beforeEdit->id != rendered->id ||
        !reopened.installRenderedClips({{0, pitched}}, reopened.revision()) || reopened.saveProject(file, true).isNotEmpty() ||
        reopened.openProject(file).isNotEmpty()) return 1276;
    const auto saved = reopened.snapshot().front();
    if (saved.source->id != pitched.source->id || saved.hasEditableOfflineChain() || !saved.offlineFx ||
        !saved.offlineFx->beforeEdit || saved.offlineFx->beforeEdit->id != rendered->id ||
        saved.offlineFx->dry.source->id != dry.source->id || saved.offlineFx->chain.front().name != "Saved insert") return 1277;
    bool reload = false;
    if (reopened.splitStereoTrack(0, false, reload).isNotEmpty() || reopened.saveProject(file, true).isNotEmpty() ||
        reopened.openProject(file).isNotEmpty()) return 1282;
    const auto split = reopened.snapshot();
    if (split.size() != 2) return 1283;
    for (int side = 0; side < 2; ++side)
    {
        const auto& channel = split[static_cast<size_t>(side)];
        if (channel.source->samples.getNumChannels() != 1 || !channel.offlineFx || !channel.offlineFx->beforeEdit ||
            channel.offlineFx->beforeEdit->samples.getNumChannels() != 1 || channel.offlineFx->dry.source->samples.getNumChannels() != 1)
            return 1283;
        const auto& retained = channel.offlineFx->beforeEdit->samples;
        for (int frame = 0; frame < retained.getNumSamples(); ++frame)
            if (!near(retained.getSample(0, frame), saved.offlineFx->beforeEdit->samples.getSample(side, frame))) return 1283;
    }
    return 0;
}

int exerciseClipProperties(const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty() || session.duplicate(0) != 1) return 596;
    auto clips = session.snapshot();
    auto& source = clips[0];
    auto& destination = clips[1];
    source.name = "Source clip";
    source.gain = 0.5f;
    source.fadeIn = 0.1;
    source.fadeInShape = FadeShape::smooth;
    source.invertedPolarity = true;
    source.gainEnvelope = {{0, 0.2f}, {0.25, 1.0f}};
    destination.name = "Destination clip";
    destination.muted = true;
    if (!session.editClips({{0, source}, {1, destination}})) return 597;
    const auto start = destination.start;
    const auto duration = destination.duration();
    const ClipProperties properties(source);
    properties.apply(destination);
    if (destination.start != start || destination.duration() != duration || !destination.muted ||
        destination.name != "Destination clip" || destination.gain != source.gain || destination.fadeIn != source.fadeIn ||
        destination.fadeInShape != source.fadeInShape || !destination.invertedPolarity || destination.gainEnvelope != source.gainEnvelope ||
        !session.editClips({{1, destination}}) || !session.undo() || session.snapshot()[1].invertedPolarity) return 598;
    return 0;
}

int exerciseClipNormalization()
{
    auto source = std::make_shared<AudioSource>();
    source->rate = rate;
    source->samples.setSize(2, 4800);
    std::fill_n(source->samples.getWritePointer(0), 4800, 0.25f);
    std::fill_n(source->samples.getWritePointer(1), 4800, -0.5f);
    Clip clip {source, 0, 0, 0.1, 0.9f, true};
    clip.gainEnvelope = {{0, 0.5f}};
    const TempoMap timing {120, {}, {}};
    if (studio::normalizeClipPeak(clip, -6.020599913, timing).isNotEmpty() || !near(clip.gain, 2) || !clip.muted || clip.source != source)
        return 593;
    clip.muted = false;
    juce::AudioBuffer<float> output(2, 4800);
    output.clear();
    Mixer::renderClip(clip, output.getWritePointer(0), output.getWritePointer(1), 4800, 0, rate);
    if (!near(output.getMagnitude(0, 4800), 0.5) || !near(output.getMagnitude(0, 0, 4800), 0.25)) return 594;
    source->samples.clear();
    if (studio::normalizeClipPeak(clip, -1, timing).isNotEmpty() || !near(clip.gain, 2)) return 595;
    return 0;
}

int exerciseClipGainEnvelope(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty()) return 587;
    auto clip = session.snapshot().front();
    clip.gainEnvelope = {{0, 0}, {0.25, 0.5f}, {0.5, 2}};
    if (!session.editClips({{0, clip}}) || session.split(0, 0.125) != 1) return 588;
    const auto segments = session.snapshot();
    if (segments[1].gainEnvelope != Envelope{{0, 0.25f}, {0.125, 0.5f}, {0.375, 2}} || !session.undo()) return 589;
    auto baked = clip;
    const auto project = session.arrangement();
    if (Session::bakeClipGainEnvelope(baked, session.audioMemoryAvailable(), project.timing()).isNotEmpty() ||
        !baked.gainEnvelope.empty()) return 590;
    const auto frame = juce::roundToInt(0.375 * baked.source->rate);
    if (!near(baked.source->samples.getSample(0, frame), clip.source->samples.getSample(0, frame) * 1.25f)) return 591;
    const auto file = root.getChildFile("Clip Gain Envelope").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.snapshot().front().gainEnvelope != clip.gainEnvelope || !reopened.undo() || !reopened.snapshot().front().gainEnvelope.empty())
        return 592;
    return 0;
}

int exerciseLoopTempo(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty() || !session.setTempoChange(2, TempoChange{2, 60, {4, 4}})) return 580;
    auto loop = session.snapshot().front();
    loop.loop = AudioLoop {0.1, 0.2, 0.5};
    loop.in = 0;
    loop.out = 3;
    if (!session.editClips({{0, loop}})) return 581;
    const auto project = session.arrangement();
    const auto timing = project.timing();
    if (!near(loop.sourceTime(0.0625, timing), 0.125) || !near(loop.sourceTime(2.125, timing), 0.125) ||
        session.split(0, 2.125) != 1 || !near(session.snapshot()[1].sourceTime(0.045, timing), loop.sourceTime(2.17, timing))) return 582;
    int merged = -1;
    if (!session.healAudioClips(0, 1, merged) || merged != 0 || !near(session.snapshot()[0].duration(), 3)) return 583;
    auto baked = loop;
    if (Session::bakeAudioLoop(baked, session.audioMemoryAvailable(), timing).isNotEmpty()) return 584;
    juce::AudioBuffer<float> live(2, 512), printed(2, 512);
    Mixer direct(rate, 1), settled(rate, 1);
    auto bakedProject = project;
    bakedProject.clips[0] = baked;
    direct.render(project, live.getArrayOfWritePointers(), 2, 512, 95800);
    settled.render(bakedProject, printed.getArrayOfWritePointers(), 2, 512, 95800);
    printed.addFrom(0, 0, live, 0, 0, 512, -1.0f);
    if (printed.getMagnitude(0, 0, 512) > 1e-5f) return 585;
    const auto file = root.getChildFile("Tempo Loop").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty() || reopened.snapshot()[0].loop != loop.loop)
        return 586;
    return 0;
}

int exerciseAudioLoop(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty()) return 573;
    auto clip = session.snapshot().front();
    clip.loop = AudioLoop{0.1, 0.2};
    clip.in = 0;
    clip.out = 2.5;
    if (!session.editClips({{0, clip}}) || !near(clip.sourceTime(0.137), 0.137) || session.split(0, 0.15) != 1) return 574;
    const auto split = session.snapshot();
    if (!near(split[1].sourceTime(0), 0.15) || !session.undo() || session.snapshot() != std::vector{clip}) return 575;
    auto baked = clip;
    if (Session::bakeAudioLoop(baked, session.audioMemoryAvailable()).isNotEmpty() || baked.loop ||
        baked.source == clip.source || !near(baked.duration(), clip.duration())) return 576;
    const auto at = juce::roundToInt(0.137 * baked.source->rate);
    const auto repeated = baked.source->samples.getSample(0, at);
    if (!near(repeated, baked.source->samples.getSample(0, at + juce::roundToInt(0.1 * baked.source->rate)))) return 577;
    juce::AudioBuffer<float> live(2, 512), printed(2, 512);
    auto project = session.arrangement();
    Mixer direct(rate, 1), settled(rate, 1);
    direct.render(project, live.getArrayOfWritePointers(), 2, 512, 8000);
    project.clips[0] = baked;
    settled.render(project, printed.getArrayOfWritePointers(), 2, 512, 8000);
    printed.addFrom(0, 0, live, 0, 0, 512, -1.0f);
    if (printed.getMagnitude(0, 0, 512) > 1e-5f ||
        !session.installRenderedClips({{0, baked}}, session.revision()) || !session.undo()) return 578;
    const auto file = root.getChildFile("Audio Loop Points").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.snapshot().size() != 1 || reopened.snapshot().front().loop != clip.loop || !near(reopened.snapshot().front().duration(), 2.5))
        return 579;
    return 0;
}
}
