#include "DialogAudit.h"
#include "../Workflow/WorkflowFixtures.h"
#include "../../BatchSampleView.h"
#include "../../ClipOverridesView.h"
#include "../../ClipPitchEnvelopeView.h"
#include "../../ClipProcessView.h"
#include "../../ClipTimingView.h"
#include "../../NotePitchView.h"
#include "../../PerformanceTempoView.h"
#include "../../PitchDetailView.h"
#include "../../PluginCatalog.h"
#include "../../RecordingToolsView.h"
#include "../../RemoveSilenceView.h"
#include "../../ReverseReverbView.h"
#include "../../SelectionEffectsView.h"
#include "../../SpectralRepairView.h"
#include "../../StemSeparationView.h"
#include "../../TakeAlignmentView.h"
#include "../../TakeManagerView.h"
#include "../../WarpMarkersView.h"
#include "../../WaveformEditorView.h"

namespace studio::app
{
void captureAudio(DialogAudit& audit)
{
    if (audit.project.clips.empty() || !audit.project.clips.front().source)
    {
        audit.report << "Audio dialogs skipped: the fixture has no audio clip.\n";
        ++audit.errors;
        return;
    }

    const auto& clip = audit.project.clips.front();
    const auto rate = audit.session.sampleRate();
    const TimeRange selection {0.25, 0.75};
    const auto capture = [&]<typename View>(const char* title, auto&&... args)
    {
        View view(std::forward<decltype(args)>(args)...);
        audit.capture(title, view);
    };

    capture.operator()<AudioToMidiView>("Audio to MIDI", false);
    capture.operator()<AudioToMidiView>("Track to MIDI", true);
    capture.operator()<RecordingCleanupView>("Recording cleanup", clip.duration(), TimeRange {0, 0.25});
    capture.operator()<SpectralRepairView>("Spectral repair", selection, clip.source->rate);
    capture.operator()<RemoveSilenceView>("Remove silence");
    capture.operator()<ClipTimingView>("Clip timing", clip, rate);
    capture.operator()<ClipOverridesView>("Clip overrides", clip);
    capture.operator()<PitchDetailView>("Pitch detail", true);
    capture.operator()<WarpMarkersView>("Warp markers", clip);

    {
        auto history = std::make_shared<ClipProcessHistory>();
        history->original = clip.source;
        history->rendered = clip.source->id;
        ClipProcessStep step;
        step.kind = ClipProcessKind::notePitch;
        step.first = 0.2;
        step.last = 0.65;
        step.noteDetail = NotePitchDetail{};
        step.noteDetail->cents = 12.f;
        history->steps.push_back(step);
        auto processed = clip;
        processed.processHistory = std::move(history);
        capture.operator()<ClipProcessView>("Clip processing history", processed);
    }

    capture.operator()<ClipPitchEnvelopeView>("Transposition envelope", clip);
    {
        NotePitchView view(clip);
        std::vector<EditablePitchNote> notes(3);
        notes[0].first = 0.15; notes[0].last = 0.48; notes[0].midi = 60;
        notes[1].first = 0.53; notes[1].last = 0.91; notes[1].midi = 64;
        notes[2].first = 1.03; notes[2].last = 1.52; notes[2].midi = 67;
        for (auto& note : notes) note.detail.midi = note.midi;
        view.setNotes(std::move(notes));
        audit.capture("Edit note pitch", view);
    }

    auto guide = clip;
    guide.name = "Guide take";
    guide.start += 0.05;
    capture.operator()<TakeAlignmentView>("Align audio takes", clip, guide, false);
    capture.operator()<PerformanceTempoView>("Tempo from performance", clip, audit.project.timing());
    capture.operator()<ReverseReverbView>("Reverse reverb", true);

    {
        const auto file = audit.folder.getChildFile("theme-audio-sample.wav");
        juce::WavAudioFormat format;
        if (file.existsAsFile() || workflow_tests::createFixture(file, format))
            capture.operator()<BatchSampleView>("Layer or replace sample", file, audit.project, 0, std::vector<int>{0}, rate);
        else
        {
            audit.report << "Layer or replace sample skipped: could not write the WAV fixture.\n";
            ++audit.errors;
        }
    }

    {
        using stemSeparation::Outcome;
        using stemSeparation::View;
        View view(clip, true, true);
        audit.capture("Stem separation setup", view);
        view.start(View::Job::install);
        audit.capture("Stem package installation", view);
        view.finish({Outcome::cancelled});
        view.setPython(audit.folder.getChildFile("python.exe"));
        view.start(View::Job::check);
        view.finish({Outcome::ready, {}, {true, true, true, true}});
        view.start(View::Job::separate);
        view.finish({Outcome::ready, {}, {true, true, true, true}}, true);
        audit.capture("Stem separation result", view);
    }

    {
        TakeManagerView view("Audio", selection);
        ManagedTake first;
        first.index = 0;
        first.lane = 1;
        first.name = "Take 1";
        first.range = selection;
        ManagedTake second = first;
        second.index = 1;
        second.lane = 2;
        second.name = "Take 2";
        second.starred = true;
        view.setTakes({first, second}, 0);
        audit.capture("Manage takes", view);
    }

    auto catalog = std::make_shared<PluginCatalog>(audit.folder.getChildFile("theme-audio-plugin-cache.xml"),
                                                   audit.folder.getChildFile("theme-audio-plugin-settings.xml"));
    capture.operator()<SelectionEffectsView>("Apply effects to selection", catalog, rate, true);
    auto audioFrames = [sourceRate = clip.source->rate](double seconds)
    {
        return juce::roundToInt(seconds * sourceRate);
    };
    capture.operator()<WaveformEditorView>("Waveform editor", clip,
        juce::Range<int>{audioFrames(0.25), audioFrames(0.75)}, 0);
}
}
