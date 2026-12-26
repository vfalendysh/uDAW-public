#include "WorkflowCases.h"
#include "../StemSeparationFixture.h"
#include "../../../Shared/Ui/UiLanguage.h"

namespace workflow_tests
{
int exerciseSixStemSeparation(const juce::File& root)
{
    namespace stem = studio::stemSeparation;
    constexpr auto four = stem::Model::four, six = stem::Model::six;
    constexpr auto budget = 10LL << 20;
    const std::atomic<bool> cancelled{false};
    stem_tests::Fixture fixture;
    const stem::Run runner = [&](const auto& args, const auto& stop) { return fixture.run(args, stop); };
    const auto python = fixture.python();
    if (stem::tracksNeeded(four) != 5 || stem::tracksNeeded(six) != 7 ||
        stem::preflight(python, four, true, cancelled, runner).outcome != stem::Outcome::ready ||
        stem::preflight(python, six, false, cancelled, runner).outcome != stem::Outcome::missingModel ||
        fixture.downloads != 1 || fixture.sixDownloads != 0 ||
        stem::preflight(python, six, true, cancelled, runner).outcome != stem::Outcome::ready ||
        fixture.sixDownloads != 1)
        return 3160;

    Session session;
    if (session.addTrack("Six-stem source") != 0) return 3161;
    const auto source = stem_tests::Fixture::tone();
    int index = -1;
    if (session.pasteClip({source, 1.25, 0.145125, 0.835725, 0.63f}, 0, 1.25, index).isNotEmpty())
        return 3162;
    const auto before = session.arrangement();
    const auto& clip = before.clips[static_cast<size_t>(index)];
    const auto frames = static_cast<int>(std::ceil(clip.duration() * stem::outputRate));
    stem::Stems parts;
    const auto fourStemBytes = frames * 2 * static_cast<int64_t>(sizeof(float)) * 4;
    if (stem::separate(clip, python, six, fourStemBytes, cancelled, parts, runner).outcome != stem::Outcome::processing ||
        fixture.renders != 0 || !parts.empty()) return 3163;
    fixture.omitGuitar = true;
    if (stem::separate(clip, python, six, budget, cancelled, parts, runner).outcome != stem::Outcome::processing ||
        !parts.empty()) return 3164;
    fixture.omitGuitar = false;
    if (stem::separate(clip, python, six, budget, cancelled, parts, runner).outcome != stem::Outcome::ready ||
        parts.size() != 6) return 3165;
    constexpr std::array labels{"Vocals", "Drums", "Bass", "Guitar", "Piano", "Other"};
    for (size_t i = 0; i < parts.size(); ++i)
        if (!parts[i] || parts[i]->frameCount() != frames || !parts[i]->name.endsWith(studio::tr(labels[i])))
            return 3166;

    std::vector<juce::Uuid> added;
    if (session.commitSeparatedStems(index, clip, before.revision, std::span{parts}.first(5), true, added).isEmpty() ||
        !added.empty() || session.revision() != before.revision ||
        session.commitSeparatedStems(index, clip, before.revision, parts, true, added).isNotEmpty())
        return 3167;
    const auto result = session.arrangement();
    if (result.tracks.size() != 8 || added.size() != 7 || result.clips.size() != 7 ||
        !result.clips[static_cast<size_t>(index)].muted || result.clips[static_cast<size_t>(index)].source != clip.source ||
        !result.tracks[1].isGroup || result.tracks[1].mix.muted) return 3168;
    const auto group = result.clips.back().clipGroup;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const auto& placed = result.clips[i + 1];
        if (placed.start != clip.start || placed.duration() != clip.duration() || placed.gain != clip.gain ||
            placed.clipGroup != group || group.isNull() || result.tracks[i + 2].outputGroup != added.front())
            return 3169;
    }
    if (!session.undo() || session.snapshot() != before.clips ||
        !session.redo() || session.snapshot() != result.clips) return 3170;
    const auto file = root.getChildFile("Six separated stems").getChildFile("Project.udaw");
    if (session.saveProject(file).isNotEmpty()) return 3171;
    Session reopened;
    if (reopened.openProject(file).isNotEmpty()) return 3172;
    const auto project = reopened.arrangement();
    if (project.tracks.size() != 8 || project.clips.size() != 7 ||
        project.clips.back().clipGroup != group || project.tracks[5].outputGroup != added.front() ||
        project.tracks[6].outputGroup != added.front()) return 3173;
    for (const auto i : {5, 6})
    {
        juce::File output;
        if (reopened.exportStems(file.getParentDirectory(), project.tracks[static_cast<size_t>(i)].id,
                                 {clip.start, clip.end()}, stem::outputRate, 32, output).isNotEmpty())
            return 3174;
        const auto exports = output.findChildFiles(juce::File::findFiles, false, "*.wav");
        if (exports.size() != 1 || !exports[0].getFileNameWithoutExtension().endsWith(studio::tr(i == 5 ? "Guitar" : "Piano")))
            return 3175;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(exports[0].createInputStream().release(), true));
        if (!reader || reader->sampleRate != stem::outputRate || std::abs(reader->lengthInSamples - frames) > 1)
            return 3176;
    }

    const auto realPython = juce::SystemStats::getEnvironmentVariable("UDAW_TEST_DEMUCS_SIX_PYTHON", {});
    if (juce::File::isAbsolutePath(realPython))
    {
        const juce::File executable(realPython);
        const auto setup = stem::preflight(executable, six, false, cancelled);
        if (setup.outcome != stem::Outcome::ready)
        {
            std::fprintf(stderr, "Six-stem model cache is not ready: %s\n", setup.detail.toRawUTF8());
            return 3177;
        }
        stem::Stems real;
        const auto status = stem::separate(clip, executable, six, budget, cancelled, real);
        if (status.outcome != stem::Outcome::ready || real.size() != labels.size())
        {
            std::fprintf(stderr, "Six-stem Demucs integration test: %s\n", status.detail.toRawUTF8());
            return 3178;
        }
        for (size_t i = 0; i < real.size(); ++i)
            if (!real[i] || real[i]->channels() != 2 || real[i]->rate != stem::outputRate ||
                real[i]->frameCount() != frames || !real[i]->name.endsWith(studio::tr(labels[i])))
                return 3179;
    }
    return 0;
}
}
