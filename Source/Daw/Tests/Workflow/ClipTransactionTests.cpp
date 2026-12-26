#include "WorkflowCases.h"
#include "../../ReverseReverb.h"

#include <future>
#include <iostream>

namespace workflow_tests
{
namespace
{
bool sameArrangement(const Arrangement& actual, const Arrangement& expected)
{
    if (actual.tracks.size() != expected.tracks.size() || actual.clips.size() != expected.clips.size() ||
        actual.bpm != expected.bpm)
        return false;
    for (size_t i = 0; i < actual.tracks.size(); ++i)
        if (actual.tracks[i].id != expected.tracks[i].id || actual.tracks[i].name != expected.tracks[i].name)
            return false;
    for (size_t i = 0; i < actual.clips.size(); ++i)
    {
        const auto& a = actual.clips[i];
        const auto& b = expected.clips[i];
        if (a.source->id != b.source->id || a.track != b.track || a.clipGroup != b.clipGroup ||
            std::llround(a.start * rate) != std::llround(b.start * rate) ||
            std::llround(a.end() * rate) != std::llround(b.end() * rate) ||
            std::llround(a.in * a.source->rate) != std::llround(b.in * b.source->rate))
            return false;
    }
    return true;
}
}

int exerciseClipTransactions(const juce::File& root)
{
    namespace swell = studio::ReverseReverb;
    const auto fail = [](const char* check) {
        std::cerr << "Clip transactions: " << check << std::endl;
        return 2950;
    };
    Session session;
    auto source = std::make_shared<AudioSource>();
    source->name = "Transaction fixture";
    source->rate = rate;
    source->samples.setSize(2, static_cast<int>(rate));
    for (int frame = 0; frame < source->frameCount(); ++frame)
        for (int channel = 0; channel < 2; ++channel)
            source->samples.setSample(channel, frame, static_cast<float>(0.2 * std::sin(frame * (channel == 0 ? 0.08 : 0.13))));
    Session::buildPeaks(*source);
    const juce::Uuid group;
    Clip first {source, 3.0, 0.025, 0.43};
    Clip second {source, 3.75, 0.045, 0.74, 1, false, 1};
    first.clipGroup = second.clipGroup = group;
    const Clip other {source, 5, 0.02, 0.8};
    std::vector<int> indices;
    if (session.pasteClips({first, second, other}, 0, first.start, indices).isNotEmpty() ||
        indices != std::vector<int>{0, 1, 2} || !session.updateProjectSettings({}, true) || session.canUndo())
        return fail("could not establish the clean grouped fixture");

    const auto folder = root.getChildFile("Clip action transactions");
    const auto project = folder.getChildFile("History.mydaw");
    const auto audioFolder = folder.getChildFile("Audio");
    if (session.saveProject(project, false).isNotEmpty()) return fail("baseline save failed");
    const auto baselineMedia = audioFolder.findChildFiles(juce::File::findFiles, false, "*");
    const auto baselineReferences = Session::projectAudioFiles(project);
    if (baselineMedia.size() != 1 || baselineReferences.size() != 1 || !baselineReferences.contains(source->id))
        return fail("the baseline did not own a single shared audio asset");

    const auto baseline = session.arrangement();
    const auto matches = Session::batchSampleMatches(baseline, 0, {0}, Session::BatchSampleScope::sameSourceOnTrack);
    if (matches != std::vector<int>{0, 2}) return fail("the batch crossed a source track boundary");
    const auto replacement = folder.getChildFile("Replacement.wav");
    juce::WavAudioFormat wav;
    if (!createFixture(replacement, wav)) return fail("could not create the replacement sample");

    std::promise<void> release;
    auto render = std::async(std::launch::async, [baseline, ready = release.get_future()]() mutable {
        ready.wait();
        Clip audio;
        const std::atomic<bool> cancelled {false};
        auto error = swell::render(baseline.clips.front(), baseline.timing(), rate, Session::memoryLimit, {}, cancelled, audio);
        return std::pair{std::move(audio), std::move(error)};
    });
    session.setTempo(137);
    release.set_value();
    auto [staged, error] = render.get();
    if (error.isNotEmpty() || !staged.source) return fail("the stale render never produced a result");
    const auto changed = session.arrangement();
    const Session::ClipTrackDrop drop {{0, 1}, {}, 128 / rate, false};
    Session::ClipTrackDropResult dropped;
    int inserted = -1;
    if (session.addReverseReverb(0, staged, baseline.revision, inserted) ||
        session.applyBatchSample(replacement, matches, Session::BatchSampleAction::replaceInPlace, baseline.revision).isEmpty() ||
        session.dropClipsOnNewTracks(drop, baseline.revision, dropped).isEmpty() ||
        session.revision() != changed.revision || !sameArrangement(session.arrangement(), changed))
        return fail("a stale clip edit modified the project");

    Clip discarded;
    const std::atomic<bool> cancel {true};
    if (swell::render(changed.clips.front(), changed.timing(), rate, Session::memoryLimit, {}, cancel, discarded).isNotEmpty() ||
        discarded.source || session.revision() != changed.revision)
        return fail("a cancelled render returned media or modified the project");
    if (session.saveProject(project, false).isNotEmpty() || Session::projectAudioFiles(project) != baselineReferences ||
        audioFolder.findChildFiles(juce::File::findFiles, false, "*") != baselineMedia ||
        !session.undo() || !sameArrangement(session.arrangement(), baseline) || session.canUndo())
        return fail("cancel or stale completion left media or an undo step");

    if (session.applyBatchSample(replacement, matches, Session::BatchSampleAction::replaceInPlace, session.revision()).isNotEmpty())
        return fail("the ready batch edit failed");
    const auto afterBatch = session.arrangement();
    const auto batchAsset = afterBatch.clips.front().source->id;
    if (batchAsset == source->id || afterBatch.clips[2].source->id != batchAsset ||
        !session.canUndo() || session.canRedo())
        return fail("the batch did not replace precisely its matched clips in one new history branch");
    if (session.dropClipsOnNewTracks(drop, afterBatch.revision, dropped).isNotEmpty() ||
        dropped.tracks.size() != 2 || dropped.audio != std::vector<int>{0, 1})
        return fail("the grouped move did not create matching tracks");
    const auto afterDrop = session.arrangement();
    if (afterDrop.clips[0].track != 2 || afterDrop.clips[1].track != 3 ||
        afterDrop.clips[0].clipGroup != baseline.clips[0].clipGroup || afterDrop.clips[1].clipGroup != baseline.clips[1].clipGroup ||
        !session.undo() || !sameArrangement(session.arrangement(), afterBatch) || !session.canRedo())
        return fail("one undo did not revert the grouped move and its created tracks");

    if (session.saveProject(project, false).isNotEmpty()) return fail("save with both history directions failed");
    const auto savedReferences = Session::projectAudioFiles(project);
    if (savedReferences.size() != 2 || !savedReferences.contains(source->id) || !savedReferences.contains(batchAsset) ||
        savedReferences.contains(staged.source->id) || audioFolder.findChildFiles(juce::File::findFiles, false, "*").size() != 2)
        return fail("save did not collect exactly the original and committed batch assets");

    Session reopened;
    ProjectLoadInfo info;
    if (reopened.openProject(project, &info).isNotEmpty() || info.historyIncomplete ||
        !sameArrangement(reopened.arrangement(), afterBatch) || !reopened.canUndo() || !reopened.canRedo())
        return fail("reopen did not recover the current arrangement and both history directions");
    if (!reopened.redo() || !sameArrangement(reopened.arrangement(), afterDrop) ||
        !reopened.undo() || !sameArrangement(reopened.arrangement(), afterBatch) ||
        !reopened.undo() || !sameArrangement(reopened.arrangement(), baseline) || reopened.canUndo() ||
        !reopened.redo() || !sameArrangement(reopened.arrangement(), afterBatch) ||
        !reopened.redo() || !sameArrangement(reopened.arrangement(), afterDrop) || reopened.canRedo())
        return fail("recovered history did not preserve one transaction per operation");
    return 0;
}
}
