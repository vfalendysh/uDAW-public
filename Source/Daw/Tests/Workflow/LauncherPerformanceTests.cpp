#include "WorkflowCases.h"
#include "../../ClipLauncher.h"

#include <iostream>

namespace workflow_tests
{
namespace
{
constexpr int first = 1200, second = 69600, third = 21600, final = 7200;
constexpr int captureFrames = first + second + third + final;

std::shared_ptr<AudioSource> signal(const char* name, double duration, float left, float right)
{
    auto source = std::make_shared<AudioSource>();
    source->name = name;
    source->rate = rate;
    const auto frames = static_cast<int>(std::llround(duration * rate));
    source->samples.setSize(2, frames);
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), left, frames);
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(1), right, frames);
    Session::buildPeaks(*source);
    return source;
}
}

int exerciseLauncherPerformance(const juce::File& root)
{
    const auto fail = [](const char* check) {
        std::cerr << "Launcher performance: " << check << std::endl;
        return 1536;
    };
    using Grid = Session::SceneQuantize;
    auto session = std::make_unique<Session>();
    if (session->addTrack({}, false) != 0 || session->addTrack({}, true) != 1)
        return fail("the audio and MIDI tracks were not available");
    session->setTempo(120);
    if (!session->setTempoChange(2, TempoChange{2, 60, {4, 4}}))
        return fail("could not set up the tempo change");
    const auto tracks = session->arrangement().tracks;
    const auto audioTrack = tracks[0].id, midiTrack = tracks[1].id;
    const auto bed = signal("Arrangement bed", 3.8, 0.09f, 0);
    const auto opening = signal("First section hit", 0.22, 0.15f, 0);
    const auto ending = signal("Last section hit", 0.17, 0.23f, 0);
    const auto hit = signal("Standalone hit", 0.11, 0.32f, 0);
    const auto voice = signal("Midi voice", 1, 0, 0.25f);
    int index = -1, standalone = -1;
    if (session->pasteClip({bed, 0, 0, bed->duration()}, 0, 0, index).isNotEmpty() ||
        session->pasteClip({opening, 0, 0, opening->duration()}, 0, 4.1, index).isNotEmpty() ||
        session->pasteClip({ending, 0, 0, ending->duration()}, 0, 4.68, index).isNotEmpty() ||
        session->pasteClip({hit, 0, 0, hit->duration()}, 0, 5.6, standalone).isNotEmpty() ||
        !session->setSampleInstrument(midiTrack, {voice, 0, voice->duration()}, session->revision()))
        return fail("could not create the section and one-shot media");
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 0.8;
    notes->notes = {{0.06, 0.6, 60, 100, 1}};
    const MidiClip notesInSection {juce::Uuid{}, midiTrack, "Section motif", 6.1, 0.8, notes};
    if (!session->putMidiClip(notesInSection)) return fail("could not create the MIDI section");
    const TimelineMarker marker {"Section scene", 4, 5};
    session->setMarker(marker);
    const auto original = session->arrangement();
    juce::Uuid scene, oneShot;
    if (session->createLauncherSceneFromSection(marker, original.revision, scene).isNotEmpty())
        return fail("the section did not convert to a scene");
    const auto converted = session->arrangement();
    if (converted.clips != original.clips || converted.midiClips != original.midiClips ||
        !converted.clipLauncher || converted.clipLauncher->scenes.size() != 1 ||
        converted.clipLauncher->scenes.front().cells.size() != 2)
        return fail("conversion removed source clips or omitted compatible tracks");
    const auto& section = converted.clipLauncher->scenes.front();
    const auto* sceneAudio = studio::findLauncherCell(section, audioTrack);
    const auto* sceneMidi = studio::findLauncherCell(section, midiTrack);
    if (!sceneAudio || !sceneMidi) return fail("the section grid lost a destination track");
    const auto& audioCell = std::get<studio::LauncherAudio>(*studio::findLauncherSource(*converted.clipLauncher, *sceneAudio));
    const auto& midiCell = std::get<MidiClip>(*studio::findLauncherSource(*converted.clipLauncher, *sceneMidi));
    if (!near(audioCell.clip.duration(), 1) || !near(midiCell.length, 1) ||
        !near(audioCell.clip.source->samples.getSample(0, 24000), 0) ||
        !near(audioCell.clip.source->samples.getSample(0, 6000), 0.15) ||
        !near(audioCell.clip.source->samples.getSample(0, 36000), 0.23) ||
        midiCell.pattern->notes.size() != 1 || !near(midiCell.pattern->notes.front().beat, 0.16))
        return fail("the section did not preserve both hits, the gap and the MIDI offset");
    if (!session->undo() || session->arrangement().clipLauncher ||
        !session->redo() || session->arrangement().clipLauncher != converted.clipLauncher)
        return fail("section conversion was not one Undo/Redo step");
    if (session->addLauncherScene("One shot", session->revision(), oneShot).isNotEmpty() ||
        session->putLauncherClip(oneShot, audioTrack, standalone, session->revision()).isNotEmpty() ||
        session->editLauncherCell(oneShot, audioTrack, "One hit", false, false, session->revision()).isNotEmpty())
        return fail("could not create a one-shot scene");
    const auto grid = session->arrangement().clipLauncher;
    const auto* oneShotRow = studio::findLauncherScene(*grid, oneShot);
    const auto* oneShotCell = oneShotRow ? studio::findLauncherCell(*oneShotRow, audioTrack) : nullptr;
    if (!oneShotCell) return fail("the one-shot assignment is unavailable");

    session->setRange({1.75, 2.75});
    session->setLoopEnabled(true);
    session->seek(1.95);
    session->togglePlayback();
    if (session->recordLauncherPerformance(true).isNotEmpty() ||
        session->launchClipCells(scene, std::nullopt, Grid::beat).isNotEmpty())
        return fail("could not arm the mixed capture");
    juce::AudioBuffer<float> performed(2, captureFrames), block(2, 79);
    int recorded = 0;
    const auto render = [&](int frames) {
        const auto stop = recorded + frames;
        while (recorded < stop)
        {
            const auto count = std::min(block.getNumSamples(), stop - recorded);
            tick(*session, block, count);
            for (int ch = 0; ch < 2; ++ch) performed.copyFrom(ch, recorded, block, ch, 0, count);
            recorded += count;
        }
    };
    render(first);
    // This request precedes the mixed scene boundary and must not create a recorded event.
    if (session->launchClipCells(scene, std::nullopt, Grid::beat).isNotEmpty())
        return fail("the queued retry was refused");
    render(second);
    if (session->launchClipCells(oneShot, std::nullopt, Grid::immediate).isNotEmpty())
        return fail("the one-shot scene was refused");
    render(third);
    if (session->returnLauncherToArrangement(std::nullopt, Grid::immediate).isNotEmpty())
        return fail("the arrangement return was refused");
    render(final);
    if (session->recordLauncherPerformance(false).isNotEmpty()) return fail("capture could not finish");
    session->stop();
    if (session->launcherCaptureState().runs < 5 || session->launcherCaptureState().full)
        return fail("transport transitions did not produce a bounded capture");

    const auto before = session->arrangement();
    Session::LauncherPerformance review;
    if (const auto error = session->prepareLauncherPerformance(review); error.isNotEmpty())
    {
        std::cerr << error << std::endl;
        return fail("could not review the performance");
    }
    if (!near(review.destination.length(), captureFrames / rate, 1.0e-9) ||
        review.destination.start < 5.71 || session->revision() != before.revision ||
        session->arrangement().clips != before.clips)
        return fail("review changed the arrangement or returned a wrong destination");
    const auto oneHit = std::find_if(review.audio.begin(), review.audio.end(), [&](const auto& clip) {
        return clip.launcherSource == oneShotCell->source;
    });
    if (oneHit == review.audio.end() || oneHit->source->id != hit->id ||
        !near(oneHit->start - review.destination.start, (first + second) / rate, 1.0e-9) ||
        !near(oneHit->duration(), hit->duration(), 1.0e-9) ||
        std::none_of(review.midi.begin(), review.midi.end(), [&](const auto& clip) { return clip.launcherSource == sceneMidi->source; }))
        return fail("review lost a committed source ID, duration or boundary");
    TimeRange inserted;
    if (session->applyLauncherPerformance(review, inserted).isNotEmpty() || inserted != review.destination ||
        !session->undo() || session->arrangement().clips != before.clips || session->arrangement().midiClips != before.midiClips ||
        !session->redo())
        return fail("appending the performance did not undo and redo in one step");
    session->setLoopEnabled(false);

    const auto folder = root.getChildFile("Captured launcher performance");
    const auto project = folder.getChildFile("Performance.mydaw");
    const auto mix = folder.getChildFile("Performance.wav");
    if (session->saveProject(project, true).isNotEmpty()) return fail("could not save the captured arrangement");
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty() || session->exportWav(mix, static_cast<int>(rate), 32).isNotEmpty())
        return fail("could not reopen and export the captured arrangement");
    const auto reopened = session->arrangement();
    if (std::none_of(reopened.clips.begin(), reopened.clips.end(), [&](const auto& clip) {
            return clip.launcherSource == oneShotCell->source && clip.source->id == hit->id;
        }) || std::none_of(reopened.midiClips.begin(), reopened.midiClips.end(), [&](const auto& clip) {
            return clip.launcherSource == sceneMidi->source;
        }))
        return fail("save and reopen lost launcher provenance");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(mix.createInputStream().release(), true));
    juce::AudioBuffer<float> exported(2, captureFrames);
    const auto startFrame = std::llround(inserted.start * rate);
    if (!reader || !reader->read(&exported, 0, captureFrames, startFrame, true, true))
        return fail("could not inspect the exported capture range");
    for (int frame = 0; frame < captureFrames; ++frame)
        if (!near(performed.getSample(0, frame), exported.getSample(0, frame), 0.00001))
        {
            std::cerr << "Capture frame " << frame << " live " << performed.getSample(0, frame)
                      << " export " << exported.getSample(0, frame) << std::endl;
            return fail("the exported audio differed from the performed timeline");
        }
    for (const int offset : {10, 14000, captureFrames - 700})
        if (!near(performed.getSample(1, offset), exported.getSample(1, offset), 0.00001))
            return fail("the exported MIDI did not follow the captured transport timing");
    return 0;
}
}
