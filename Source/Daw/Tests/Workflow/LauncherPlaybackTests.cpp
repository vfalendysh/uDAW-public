#include "WorkflowCases.h"
#include "../../LauncherPlayback.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int rateFrames = 48000, start = 2 * rateFrames - 933, launch = 2 * rateFrames;
constexpr int loopFrames = 10560, oneShotFrames = 4320;
constexpr float bedLevel = 0.08f, oneShotLevel = 0.31f;

float loopLevel(int frame)
{
    return 0.12f + 0.1f * static_cast<float>(frame % loopFrames) / loopFrames;
}

std::shared_ptr<AudioSource> audio(const char* name, int frames, const auto& sample, bool midiVoice = false)
{
    auto result = std::make_shared<AudioSource>();
    result->name = name;
    result->rate = rate;
    result->samples.setSize(2, frames);
    for (int i = 0; i < frames; ++i)
        result->samples.setSample(midiVoice ? 1 : 0, i, sample(i));
    result->samples.clear(midiVoice ? 0 : 1, 0, frames);
    Session::buildPeaks(*result);
    return result;
}

class ShortBlocks
{
public:
    explicit ShortBlocks(Session& target) : session(target) {}

    bool render(int frames, const auto& check)
    {
        constexpr std::array sizes {23, 127, 59, 79, 101};
        for (int offset = 0; offset < frames;)
        {
            const auto count = std::min(frames - offset, sizes[part++ % sizes.size()]);
            tick(session, block, count);
            for (int i = 0; i < count; ++i)
                if (!check(offset + i, block.getSample(0, i), block.getSample(1, i)))
                {
                    std::cerr << "Clip launcher sample " << offset + i << ": " << block.getSample(0, i)
                              << ", " << block.getSample(1, i) << std::endl;
                    return false;
                }
            offset += count;
        }
        return true;
    }

private:
    Session& session;
    juce::AudioBuffer<float> block {2, 127};
    size_t part = 0;
};
}

// Each queued cell owns a distinct source. The weak observers detect even
// an early release followed by allocation at the same address.
static bool retainedLauncherCells()
{
    using Playback = studio::LauncherPlayback;
    using Grid = Session::SceneQuantize;
    auto playback = std::make_unique<Playback>();
    std::array<std::weak_ptr<const AudioSource>, 128> sources;
    size_t used = 0;
    for (auto& lane : playback->lanes)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            Playback::Cell cell {};
            auto& clip = std::get<Clip>(cell.media);
            clip.source = std::make_shared<AudioSource>();
            sources[used++] = clip.source;
            clip.gainEnvelope.resize(Clip::maxGainPoints);
            const auto* storage = clip.gainEnvelope.data();
            lane.queue(std::move(cell), Grid::beat, pass * 24000, 1);
            lane.reclaim();
            lane.activate();
            if (std::get<Clip>(lane.active->media).gainEnvelope.data() != storage) return false;
        }
        lane.pending = Playback::Change{nullptr, Grid::immediate, 0, 1};
        lane.activate();
        lane.clear();
    }
    const auto expired = [](const auto& source) { return source.expired(); };
    if (std::any_of(sources.begin(), sources.end(), expired)) return false;
    playback->reclaim();
    return std::all_of(sources.begin(), sources.end(), expired);
}

int exerciseLauncherPlayback(const juce::File& root)
{
    using Grid = Session::SceneQuantize;
    const auto fail = [](const char* detail) {
        std::cerr << "Clip launcher playback: " << detail << std::endl;
        return 2980;
    };
    if (!retainedLauncherCells()) return fail("launcher freed or copied cell storage at a transition");
    auto session = std::make_unique<Session>();
    if (session->addTrack({}, false) != 0 || session->addTrack({}, true) != 1)
        return fail("could not create the audio and MIDI tracks");
    session->setTempo(120);
    if (!session->setTempoChange(2, TempoChange{2, 60, {4, 4}}))
        return fail("could not create the tempo change");
    const auto tracks = session->arrangement().tracks;
    const auto audioId = tracks[0].id, midiId = tracks[1].id;
    const auto bed = audio("Continuous bed", rateFrames * 7, [](int) { return bedLevel; });
    const auto loop = audio("Ramp loop", loopFrames, loopLevel);
    const auto hit = audio("One shot", oneShotFrames, [](int) { return oneShotLevel; });
    const auto voice = audio("Held MIDI voice", rateFrames * 7, [](int) { return 0.24f; }, true);
    int bedIndex = -1, loopIndex = -1, hitIndex = -1;
    if (session->pasteClip({bed, 0, 0, bed->duration()}, 0, 0, bedIndex).isNotEmpty() ||
        session->pasteClip({loop, 0, 0, loop->duration()}, 0, 8, loopIndex).isNotEmpty() ||
        session->pasteClip({hit, 0, 0, hit->duration()}, 0, 9, hitIndex).isNotEmpty() ||
        !session->setSampleInstrument(midiId, {voice, 0, voice->duration()}, session->revision()))
        return fail("could not assign the playback fixtures");
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 4;
    notes->notes = {{0, 4, 60, 100, 1}};
    const MidiClip sourceNotes {juce::Uuid{}, midiId, "Hold", 16, 4, notes};
    if (!session->putMidiClip(sourceNotes))
        return fail("could not create the sliced MIDI notes");
    juce::Uuid first, second;
    if (session->addLauncherScene("Mixed scene", session->revision(), first).isNotEmpty() ||
        session->addLauncherScene("One shot", session->revision(), second).isNotEmpty() ||
        session->putLauncherClip(first, audioId, loopIndex, session->revision()).isNotEmpty() ||
        session->putLauncherClip(first, midiId, sourceNotes.id, session->revision()).isNotEmpty() ||
        session->putLauncherClip(second, audioId, hitIndex, session->revision()).isNotEmpty() ||
        session->editLauncherCell(second, audioId, "One shot", false, false, session->revision()).isNotEmpty())
        return fail("could not set up the audio and MIDI launcher cells");
    const auto revision = session->revision();
    const auto checkLeft = [](float value, float expected) { return near(value, expected, 0.00001); };
    ShortBlocks blocks(*session);
    session->seek(start / rate);
    session->togglePlayback();
    if (session->launchClipCells(first, std::nullopt, Grid::beat).isNotEmpty())
        return fail("next-beat scene was rejected");
    const auto queued = session->launcherTrackStates();
    if (queued.size() != 2 || !std::all_of(queued.begin(), queued.end(), [&](const auto& row) {
            return row.activeScene.isNull() && row.queuedScene == first;
        }))
        return fail("the two tracks did not queue the same scene");
    const auto lead = launch - start;
    if (!blocks.render(lead + loopFrames + 550, [&](int frame, float left, float right) {
        const auto offset = frame - lead;
        return checkLeft(left, offset < 0 ? bedLevel : loopLevel(offset)) &&
            (offset < 0 ? near(right, 0) : offset < 400 || right > 0.10f);
    }))
        return fail("mixed launch or loop was not sample-aligned across the tempo change");
    const auto active = session->launcherTrackStates();
    if (active.size() != 2 || !std::all_of(active.begin(), active.end(), [&](const auto& row) {
            return row.activeScene == first && row.queuedScene.isNull();
        }))
        return fail("the queued scene did not become active on both tracks");

    session->togglePlayback();
    const auto paused = session->position();
    if (session->isPlaying() || !blocks.render(140, [](int, float left, float right) { return near(left, 0) && near(right, 0); }) ||
        session->position() != paused || session->launcherTrackStates() != active)
        return fail("pause did not hold the playhead and launcher phase");
    session->togglePlayback();
    if (!blocks.render(301, [&](int frame, float left, float) {
            return checkLeft(left, loopLevel(550 + frame));
        }))
        return fail("resuming reset the cell's audio phase");

    if (session->launchClipCells(second, audioId, Grid::immediate).isNotEmpty() ||
        !blocks.render(oneShotFrames + 450, [&](int i, float left, float right) {
            return checkLeft(left, i < oneShotFrames ? oneShotLevel : bedLevel) && right > 0.10f;
        }))
        return fail("audio one-shot did not replace and then return while MIDI kept playing");
    const auto remaining = session->launcherTrackStates();
    if (remaining.size() != 1 || remaining.front().track != midiId || remaining.front().activeScene != first)
        return fail("the audio one-shot kept ownership after its end");

    for (int attempt = 0; attempt < 8; ++attempt)
    {
        if (session->launchClipCells(first, midiId, Grid::immediate).isNotEmpty() ||
            session->launchClipCells(first, midiId, Grid::immediate).isNotEmpty() ||
            !blocks.render(500, [&](int i, float left, float right) {
                return checkLeft(left, bedLevel) && right >= 0 && right < 0.17f &&
                       (i == 0 ? right < 0.002f : i < 300 || right > 0.1f);
            }))
            return fail("rapid retriggers left duplicate or held MIDI notes");
    }

    const auto from = static_cast<int>(std::llround(session->position() * rate));
    constexpr int returnAt = 6 * rateFrames;
    if (session->returnLauncherToArrangement(std::nullopt, Grid::bar).isNotEmpty() ||
        session->launcherTrackStates().size() != 1 || !session->launcherTrackStates().front().returning ||
        !blocks.render(returnAt - from + 95, [&](int i, float left, float right) {
            return checkLeft(left, bedLevel) && (from + i < returnAt ? right > 0.1f : near(right, 0));
        }) || !session->launcherTrackStates().empty())
        return fail("next-bar return did not switch at the tempo-adjusted boundary");

    session->setRange({1.8, 2.23});
    session->setLoopEnabled(true);
    session->seek(2.12);
    if (session->launchClipCells(first, audioId, Grid::immediate).isNotEmpty() ||
        !blocks.render(loopFrames + 400, [&](int i, float left, float right) {
            return checkLeft(left, loopLevel(i)) && near(right, 0);
        }))
        return fail("the arrangement loop seam changed the cell phase");
    if (session->launchClipCells(first, midiId, Grid::bar).isNotEmpty())
        return fail("could not queue the test seek launch");
    session->seek(1.9);
    if (!session->launcherTrackStates().empty() ||
        !blocks.render(151, [&](int, float left, float right) { return checkLeft(left, bedLevel) && near(right, 0); }))
        return fail("seek did not relinquish ownership and discard the queued launch");
    session->stop();
    if (session->launchClipCells(first, midiId, Grid::bar).isNotEmpty() ||
        !blocks.render(400, [&](int i, float left, float right) { return checkLeft(left, bedLevel) && (i < 300 || right > 0.1f); }))
        return fail("launching from stopped did not start at the loop cursor");
    session->stop();
    if (session->isPlaying() || session->position() != 0 || !session->launcherTrackStates().empty() || session->revision() == revision)
        return fail("Stop did not clear transport state, or the range fixture was not applied");

    session->setLoopEnabled(false);
    const auto beforeLaunch = session->revision();
    const auto folder = root.getChildFile("Launcher playback");
    const auto project = folder.getChildFile("Clips.mydaw");
    const auto wave = folder.getChildFile("Arrangement.wav");
    if (session->launchClipCells(first, audioId, Grid::immediate).isNotEmpty() ||
        !blocks.render(240, [&](int i, float left, float) { return checkLeft(left, loopLevel(i)); }) ||
        session->revision() != beforeLaunch || session->saveProject(project, true).isNotEmpty() ||
        session->exportWav(wave, rateFrames, 32).isNotEmpty())
        return fail("live launcher changed the project history or prevented save/export");
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(wave.createInputStream().release(), true));
    juce::AudioBuffer<float> exported(2, 160);
    if (!reader || !reader->read(&exported, 0, 160, 0, true, true) ||
        !checkLeft(exported.getSample(0, 100), bedLevel) || !near(exported.getSample(1, 100), 0))
        return fail("arrangement export included transient launcher playback");
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty() || !session->launcherTrackStates().empty() ||
        !session->arrangement().clipLauncher)
        return fail("reopening kept ephemeral ownership or lost the grid");
    return 0;
}
}
