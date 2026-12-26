#include "WorkflowCases.h"
#include "../StemSeparationFixture.h"

namespace workflow_tests
{
int exerciseStemSeparation(const juce::File& root)
{
    namespace stem = studio::stemSeparation;
    stem_tests::Fixture fixture;
    const stem::Run run = [&](const auto& args, const auto& cancel) { return fixture.run(args, cancel); };
    std::atomic<bool> cancelled{false};
    const auto python = fixture.python();
    if (stem::preflight({}, stem::Model::four, false, cancelled, run).outcome != stem::Outcome::missingPython) return 3080;
    fixture.missingDependency = true;
    const auto missing = stem::preflight(python, stem::Model::four, false, cancelled, run);
    if (missing.outcome != stem::Outcome::dependencies || missing.imports[2] ||
        !missing.imports[1] || !missing.detail.contains("torchaudio") || fixture.downloads != 0) return 3081;
    fixture.missingDependency = false;
    if (stem::preflight(python, stem::Model::four, false, cancelled, run).outcome != stem::Outcome::missingModel || fixture.downloads != 0 ||
        stem::preflight(python, stem::Model::four, true, cancelled, run).outcome != stem::Outcome::ready || fixture.downloads != 1 ||
        stem::preflight(python, stem::Model::four, false, cancelled, run).outcome != stem::Outcome::ready)
        return 3082;

   #if JUCE_WINDOWS
    int installCalls = 0;
    const auto environment = root.getChildFile("Stem setup fixture");
    const stem::Run failedInstall = [&](const auto& args, const auto&) {
        ++installCalls;
        if (args.size() != 6 || args[4] != environment.getFullPathName() ||
            !juce::File(args[3]).loadFileAsString().contains("venv.EnvBuilder"))
            return stem::Execution::cancelled;
        return stem::Execution::failed;
    };
    if (stem::installPackages({}, environment, stem::Model::four, cancelled, failedInstall).outcome != stem::Outcome::missingPython ||
        stem::installPackages(python, environment, stem::Model::four, cancelled, failedInstall).outcome != stem::Outcome::installFailed ||
        installCalls != 1 || fixture.downloads != 1)
        return 3112;
    cancelled = true;
    if (stem::installPackages(python, environment, stem::Model::four, cancelled, failedInstall).outcome != stem::Outcome::cancelled ||
        installCalls != 1)
        return 3113;
    cancelled = false;
   #endif

    auto session = std::make_unique<Session>();
    if (session->addTrack("Original") != 0) return 3083;
    const auto source = stem_tests::Fixture::tone();
    int index = -1, unrelated = -1;
    if (session->pasteClip({source, 1.75, 0.125125, 0.625875}, 0, 1.75, index).isNotEmpty() ||
        session->pasteClip({source, 3, 0, 0.125}, 0, 3, unrelated).isNotEmpty()) return 3084;
    auto edited = session->snapshot()[static_cast<size_t>(index)];
    edited.gain = 0.65f;
    edited.fadeIn = 0.01;
    edited.fadeOut = 0.03;
    edited.gainEnvelope = {{0.02, 0.7f}, {0.30, 0.95f}};
    if (!session->editClips({{index, edited}})) return 3085;
    auto mix = session->arrangement().tracks.front().mix;
    mix.gain = 0.75f;
    mix.pan = -0.2f;
    session->setTrackMix(0, mix);
    const auto original = session->arrangement();
    const auto clip = original.clips[static_cast<size_t>(index)];
    stem::Stems separated;
    fixture.fail = true;
    if (stem::separate(clip, python, stem::Model::four, 10LL << 20, cancelled, separated, run).outcome != stem::Outcome::processing ||
        !separated.empty()) return 3086;
    fixture.fail = false;
    cancelled = true;
    if (stem::separate(clip, python, stem::Model::four, 10LL << 20, cancelled, separated, run).outcome != stem::Outcome::cancelled ||
        fixture.renders != 1 || !separated.empty()) return 3087;
    cancelled = false;
    if (stem::separate(clip, python, stem::Model::four, 10LL << 20, cancelled, separated, run).outcome != stem::Outcome::ready)
        return 3088;
    const auto frames = static_cast<int>(std::ceil(clip.duration() * stem::outputRate));
    for (const auto& part : separated)
        if (!part || part->frameCount() != frames || part->channels() != 2) return 3089;

    const auto a = stem::audition(clip, original.tracks[0], {}, stem::outputRate, 10LL << 20, cancelled);
    const auto b = stem::audition(clip, original.tracks[0], separated, stem::outputRate, 10LL << 20, cancelled);
    if (!a || !b || a->frameCount() != b->frameCount() || a->samples.getMagnitude(0, 0, a->frameCount()) < 0.05f)
        return 3090;
    for (int frame = 0; frame < a->frameCount(); ++frame)
        for (int channel = 0; channel < 2; ++channel)
            if (!near(a->samples.getSample(channel, frame), b->samples.getSample(channel, frame), 0.00002))
                return 3091;

    std::vector<juce::Uuid> added;
    if (session->commitSeparatedStems(index, clip, original.revision + 1, separated, true, added).isEmpty() ||
        !added.empty() || session->revision() != original.revision ||
        session->commitSeparatedStems(index, clip, original.revision, separated, false, added).isNotEmpty())
        return 3092;
    const auto muted = session->arrangement();
    if (added.size() != 5 || muted.clips[static_cast<size_t>(index)] != clip ||
        !muted.tracks[1].isGroup || !muted.tracks[1].mix.muted || !session->undo() ||
        session->snapshot() != original.clips)
        return 3093;
    if (session->commitSeparatedStems(index, clip, session->revision(), separated, true, added).isNotEmpty()) return 3094;
    const auto applied = session->arrangement();
    auto mutedOriginal = clip;
    mutedOriginal.muted = true;
    if (applied.clips[static_cast<size_t>(index)] != mutedOriginal ||
        applied.clips[static_cast<size_t>(unrelated)] != original.clips[static_cast<size_t>(unrelated)] ||
        applied.tracks[0].mix != mix || applied.tracks[1].mix.muted || applied.tracks[1].mix.gain != mix.gain ||
        applied.tracks[1].mix.pan != mix.pan || applied.tracks.size() != 6) return 3095;
    const auto group = applied.clips.back().clipGroup;
    for (size_t i = 0; i < separated.size(); ++i)
    {
        const auto& item = applied.clips[original.clips.size() + i];
        if (item.start != clip.start || item.duration() != clip.duration() || item.gain != clip.gain ||
            item.gainEnvelope != clip.gainEnvelope || item.fadeIn != clip.fadeIn || item.fadeOut != clip.fadeOut ||
            item.source != separated[i] || item.clipGroup.isNull() || item.clipGroup != group ||
            applied.tracks[i + 2].outputGroup != applied.tracks[1].id) return 3096;
    }
    if (!session->undo() || session->snapshot() != original.clips || !session->redo() ||
        session->snapshot() != applied.clips) return 3097;

    const auto project = root.getChildFile("Grouped stem separation").getChildFile("Project.udaw");
    if (session->saveProject(project).isNotEmpty()) return 3098;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty()) return 3099;
    const auto restored = session->arrangement();
    if (restored.tracks.size() != applied.tracks.size() || restored.clips.size() != applied.clips.size() ||
        !restored.clips[static_cast<size_t>(index)].muted || restored.tracks[1].id != applied.tracks[1].id ||
        restored.tracks[2].outputGroup != restored.tracks[1].id ||
        restored.clips.back().clipGroup != group || restored.clips.back().source->id != applied.clips.back().source->id)
        return 3100;
    juce::File output;
    if (session->exportStems(project.getParentDirectory(), restored.tracks[2].id, {clip.start, clip.end()},
                             stem::outputRate, 32, output).isNotEmpty()) return 3101;
    const auto exports = output.findChildFiles(juce::File::findFiles, false, "*.wav");
    if (exports.size() != 1) return 3102;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(exports[0].createInputStream().release(), true));
    if (!reader || reader->lengthInSamples < frames - 1 || reader->lengthInSamples > frames + 1 ||
        reader->sampleRate != stem::outputRate) return 3103;
    juce::AudioBuffer<float> wavSamples(2, static_cast<int>(reader->lengthInSamples));
    return reader->read(&wavSamples, 0, wavSamples.getNumSamples(), 0, true, true) &&
        wavSamples.getMagnitude(0, 0, wavSamples.getNumSamples()) > 0.005f ? 0 : 3104;
}
}
