#include "WorkflowCases.h"

namespace workflow_tests
{
int exerciseSampleBatchEditing(const juce::File& root)
{
    using Scope = Session::BatchSampleScope;
    using Action = Session::BatchSampleAction;
    Session session;
    auto source = std::make_shared<AudioSource>();
    source->name = "Original hit";
    source->rate = rate;
    source->samples.setSize(1, static_cast<int>(2 * rate));
    source->samples.clear();
    Session::buildPeaks(*source);
    auto different = std::make_shared<AudioSource>(*source);
    different->id = juce::Uuid();
    different->name = "Different hit";

    std::vector<int> indices;
    if (session.pasteClips({{source, 128 / rate, 91 / rate, 640 / rate},
                            {source, 1523 / rate, 293 / rate, 1947 / rate},
                            {source, 3019 / rate, 426 / rate, 67283 / rate},
                            {different, 74213 / rate, 0, 208 / rate},
                            {source, 90233 / rate, 671 / rate, 1086 / rate, 1, false, 1}},
                           0, 128 / rate, indices).isNotEmpty() || indices != std::vector<int>{0, 1, 2, 3, 4})
        return 2807;
    const auto project = session.arrangement();
    const auto& originals = project.clips;
    const auto selected = Session::batchSampleMatches(project, 0, {0, 2, 4}, Scope::selectedClips);
    const auto sameSource = Session::batchSampleMatches(project, 0, {0, 2, 4}, Scope::sameSourceOnTrack);
    if (selected != std::vector<int>{0, 2, 4} || sameSource != std::vector<int>{0, 1, 2})
        return 2808;

    const auto file = root.getChildFile("Short batch sample.wav");
    juce::WavAudioFormat wav;
    if (!createFixture(file, wav)) return 2809;
    if (session.applyBatchSample(file, selected, Action::newLayer, project.revision + 1).isEmpty() ||
        session.applyBatchSample(file, {0, 4, 20}, Action::replaceInPlace, project.revision).isEmpty() ||
        session.applyBatchSample(file.getNonexistentSibling(), selected, Action::newLayer, project.revision).isEmpty() ||
        session.revision() != project.revision || session.snapshot() != originals)
        return 2810;

    const auto sameTiming = [](const Clip& a, const Clip& b) {
        return std::llround(a.start * rate) == std::llround(b.start * rate) &&
               std::llround(a.end() * rate) == std::llround(b.end() * rate);
    };
    if (session.applyBatchSample(file, selected, Action::newLayer, project.revision).isNotEmpty())
        return 2811;
    const auto layer = session.arrangement();
    if (layer.tracks.size() != 3 || layer.clips.size() != 8 ||
        !std::equal(originals.begin(), originals.end(), layer.clips.begin()))
        return 2812;
    for (size_t i = 0; i < selected.size(); ++i)
    {
        const auto& clip = layer.clips[originals.size() + i];
        if (!sameTiming(clip, originals[static_cast<size_t>(selected[i])]) ||
            clip.track != 2 || clip.in != 0 || clip.source != layer.clips.back().source)
            return 2813;
    }
    if (!session.undo() || session.snapshot() != originals || session.arrangement().tracks.size() != 2 ||
        !session.redo() || session.snapshot() != layer.clips ||
        !session.undo() || session.snapshot() != originals)
        return 2814;

    if (!session.setClipEditLocks({1}, {}, EditLock::all)) return 2815;
    const auto locked = session.arrangement();
    if (session.applyBatchSample(file, sameSource, Action::replaceInPlace, locked.revision).isEmpty() ||
        session.revision() != locked.revision || session.snapshot() != locked.clips || !session.undo())
        return 2816;
    if (session.applyBatchSample(file, sameSource, Action::replaceInPlace, session.revision()).isNotEmpty())
        return 2817;
    const auto replaced = session.snapshot();
    if (replaced.size() != originals.size() || replaced[3] != originals[3] || replaced[4] != originals[4])
        return 2818;
    for (const auto match : sameSource)
    {
        const auto i = static_cast<size_t>(match);
        if (!sameTiming(replaced[i], originals[i]) || replaced[i].source != replaced.front().source ||
            replaced[i].source == originals[i].source || replaced[i].in != 0)
            return 2819;
    }

    const auto native = root.getChildFile("Batch editing").getChildFile("Batch.mydaw");
    Session reopened;
    if (session.saveProject(native, false).isNotEmpty() || reopened.openProject(native).isNotEmpty())
        return 2820;
    const auto restored = reopened.snapshot();
    if (restored.size() != replaced.size() || !reopened.undo() ||
        reopened.snapshot().front().source->id != originals.front().source->id || !reopened.redo())
        return 2821;
    for (size_t i = 0; i < restored.size(); ++i)
        if (!sameTiming(replaced[i], restored[i]) || restored[i].source->id != replaced[i].source->id)
            return 2822;
    return 0;
}
}
