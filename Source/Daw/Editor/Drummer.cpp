#include "Editor.h"
#include "../DrummerView.h"

namespace studio::app
{
void Editor::bindDrummerSongPreview(DrummerView& view, const juce::Uuid& track)
{
    const juce::Component::SafePointer<Editor> safe(this);
    const auto audition = std::make_shared<DrummerSongAudition>();
    view.onSongPreview = [safe, audition, track](DrummerView& player, const DrummerOptions& options, float gain) {
        if (auto* editor = safe.getComponent()) return editor->playDrummerWithSong(player, track, options, gain, audition);
        return false;
    };
    view.toggleSongPlayback = [safe, audition] {
        if (auto* editor = safe.getComponent(); editor && !editor->session.hasRecording())
        {
            if (editor->session.isPlaying())
            {
                audition->startWhenReady = false;
                editor->togglePlayback();
            }
            else if (editor->devices.getCurrentAudioDevice())
            {
                audition->startWhenReady = !editor->session.startDrummerSongPlayback();
                editor->timerCallback();
            }
        }
    };
    view.songIsPlaying = [safe] {
        const auto* editor = safe.getComponent();
        return editor && editor->session.isPlaying();
    };
    view.stopSongPlayback = [safe, audition](bool rewind) {
        if (audition->cancelled) audition->cancelled->store(true, std::memory_order_relaxed);
        audition->active = audition->startWhenReady = false;
        if (auto* editor = safe.getComponent())
        {
            editor->session.clearDrummerSongPreview();
            if (!editor->session.hasRecording())
            {
                if (rewind) editor->session.stop();
                else if (!audition->wasPlaying && editor->session.isPlaying()) editor->session.togglePlayback();
            }
        }
    };
    view.setSongLevel = [safe, audition](float gain) {
        audition->gain = gain;
        if (auto* editor = safe.getComponent()) editor->session.setDrummerSongPreviewGain(gain);
    };
}

bool Editor::playDrummerWithSong(DrummerView& view, const juce::Uuid& track, const DrummerOptions& options, float gain,
                         const std::shared_ptr<DrummerSongAudition>& audition)
{
    if (session.hasRecording() || !devices.getCurrentAudioDevice())
    {
        view.setStatus("Choose an audio output to hear the drum preview.");
        return false;
    }
    if (audition->cancelled) audition->cancelled->store(true, std::memory_order_relaxed);
    auto project = session.arrangement();
    if (!options.valid() || project.timing().timeAtBar(options.firstBar + options.bars) > Session::maxTime)
    {
        view.setStatus("Choose a bar range within the project timeline.");
        return false;
    }
    const auto target = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) { return item.id == track; });
    if (target == project.tracks.end() || !target->isMidi || target->frozen) return false;
    if (!options.builtInKit && !target->drumKit &&
        (!target->instrument || !target->instrument->live || target->instrument->bypassed))
    {
        view.setStatus("Choose the built-in kit or load a drum instrument.");
        return false;
    }
    const auto rate = session.sampleRate();
    const auto reuseAnalysis = options.followMix && audition->energy && audition->revision == project.revision &&
        audition->first == options.firstBar && audition->bars == options.bars && audition->rate == rate;
    auto energy = reuseAnalysis ? audition->energy : nullptr;
    std::optional<Arrangement> backing;
    if (options.followMix && !energy)
    {
        backing = project;
        if (const auto error = Drummer::prepareBacking(*backing, rate, track); error.isNotEmpty())
        {
            view.setStatus(error);
            return false;
        }
    }

    audition->gain = gain;
    const auto cancelled = std::make_shared<std::atomic<bool>>(false);
    audition->cancelled = cancelled;
    const auto revision = project.revision;
    const juce::Component::SafePointer<Editor> safe(this);
    const juce::Component::SafePointer<DrummerView> form(&view);
    if (!juce::Thread::launch([safe, form, audition, cancelled, project = std::move(project), backing = std::move(backing),
                               energy = std::move(energy), options, track, revision, rate]() mutable {
        TimeRange previewRange;
        try
        {
            if (backing)
                energy = std::make_shared<const std::vector<Drummer::BarEnergy>>(Drummer::analyse(*backing, rate, options, *cancelled));
            auto clips = Drummer::generate(project, rate, track, options, *cancelled, energy.get());
            if (!clips.empty() && !cancelled->load(std::memory_order_relaxed))
            {
                const auto timing = project.timing();
                const TimeRange span {timing.timeAtQuarter(clips.front().beat), timing.timeAtQuarter(clips.back().end())};
                if (Drummer::prepareSongPreview(project, track, options, std::move(clips))) previewRange = span;
            }
        }
        catch (const std::exception&) {}
        if (cancelled->load(std::memory_order_relaxed)) return;
        juce::MessageManager::callAsync([safe, form, audition, cancelled, previewRange, project = std::move(project),
                                         energy = std::move(energy), options, track, revision, rate]() mutable {
            auto* editor = safe.getComponent();
            auto* player = form.getComponent();
            if (!editor || !player || !player->isShowing() || cancelled->load(std::memory_order_relaxed)) return;
            if (!previewRange.valid() || !editor->session.setDrummerSongPreview(std::move(project), track, previewRange, audition->gain))
            {
                player->finishSongPreview(false);
                return;
            }
            if (energy)
            {
                audition->energy = std::move(energy);
                audition->revision = revision;
                audition->first = options.firstBar;
                audition->bars = options.bars;
                audition->rate = rate;
            }
            auto ready = true;
            if (std::exchange(audition->startWhenReady, false))
            {
                ready = editor->devices.getCurrentAudioDevice() && editor->session.startDrummerSongPlayback();
                editor->timerCallback();
            }
            player->finishSongPreview(ready);
        });
    }))
    {
        view.setStatus("Could not play the drum preview.");
        return false;
    }
    if (!audition->active)
    {
        audition->active = true;
        audition->wasPlaying = session.isPlaying();
        audition->startWhenReady = true;
        stopSoundPreview();
    }
    view.setStatus("Preparing drum preview...");
    return true;
}

void Editor::previewDrummer(DrummerView& view, const juce::Uuid& track, DrummerOptions options)
{
    if (session.hasRecording() || !devices.getCurrentAudioDevice())
    {
        view.finishPreview(false);
        return;
    }
    auto project = session.arrangement();
    const auto target = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) { return item.id == track; });
    if (target == project.tracks.end() || !target->isMidi || !options.valid() ||
        project.timing().timeAtBar(options.firstBar + options.bars) > Session::maxTime)
    {
        view.setStatus("Choose a bar range within the project timeline.");
        return;
    }
    const auto rate = session.sampleRate();
    auto sound = *target;
    sound.plugins.clear();
    if (!options.builtInKit && sound.instrument && sound.instrument->live)
    {
        juce::String error;
        sound.instrument->live = PluginRuntime::cloneForOffline(*sound.instrument, rate, error, true);
        if (!sound.instrument->live)
        {
            view.setStatus(error);
            return;
        }
    }
    if (options.followMix)
        if (const auto error = Drummer::prepareBacking(project, rate, track); error.isNotEmpty())
        {
            view.setStatus(error);
            return;
        }

    stopSoundPreview();
    const auto request = soundPreviewRequest;
    const auto cancelled = std::make_shared<std::atomic<bool>>(false);
    const juce::Component::SafePointer<Editor> editor(this);
    const juce::Component::SafePointer<DrummerView> form(&view);
    view.beginPreview([editor, cancelled, request] {
        cancelled->store(true, std::memory_order_relaxed);
        if (auto* owner = editor.getComponent(); owner && owner->soundPreviewRequest == request)
            owner->stopSoundPreview();
    }, [editor, request] {
        const auto* owner = editor.getComponent();
        return owner && owner->soundPreviewRequest == request && owner->session.isPreviewingAudio();
    });
    if (!juce::Thread::launch([editor, form, request, cancelled, project = std::move(project),
                               sound = std::move(sound), rate, options]() mutable {
        std::shared_ptr<const AudioSource> audio;
        try { audio = Drummer::renderPreview(project, std::move(sound), rate, options, *cancelled); }
        catch (const std::exception&) {}
        juce::MessageManager::callAsync([editor, form, request, audio = std::move(audio)] {
            auto* owner = editor.getComponent();
            auto* view = form.getComponent();
            if (owner && view && view->isShowing() && owner->soundPreviewRequest == request)
                view->finishPreview(audio && owner->session.previewAudio(audio));
        });
    }))
        view.finishPreview(false);
}

RhythmTracks Editor::backingRhythmTracks(const Arrangement& project, const juce::Uuid& destination)
{
    RhythmTracks tracks;
    for (const auto& track : project.tracks)
        if (!track.isGroup && track.id != destination)
            tracks.emplace_back(track.id, track.name);
    return tracks;
}

void Editor::startDrummer(const juce::Uuid& track, DrummerOptions options)
{
    if (session.hasRecording() || drummerJob)
    {
        setStatus("Finish the current recording or drum generation first.");
        return;
    }
    auto project = session.arrangement();
    if (!options.valid() || project.timing().timeAtBar(options.firstBar + options.bars) > Session::maxTime)
    {
        setStatus("Choose a bar range within the project timeline.");
        return;
    }
    const auto rate = session.sampleRate();
    if (options.followMix)
        if (const auto error = Drummer::prepareBacking(project, rate, track); error.isNotEmpty())
        {
            setStatus(trf("Could not analyse the backing mix. {0}", {tr(error)}));
            return;
        }
    auto job = std::make_unique<DrummerJob>();
    job->revision = project.revision;
    job->backing = std::move(project);
    job->track = track;
    job->options = options;
    job->rate = rate;
    try
    {
        drummerThread = std::thread([job = job.get()] {
            try
            {
                job->clips = Drummer::generate(job->backing, job->rate, job->track, job->options, job->cancelled);
            }
            catch (...)
            {
                job->failed = true;
            }
            job->ready.store(true, std::memory_order_release);
        });
    }
    catch (const std::system_error&)
    {
        setStatus("Could not start generating the drum part.");
        return;
    }
    drummerJob = std::move(job);
    setStatus(options.followMix ? "Analysing the backing mix..." : "Generating the drum part...");
}

void Editor::finishDrummer()
{
    if (!drummerJob || !drummerJob->ready.load(std::memory_order_acquire))
        return;
    drummerThread.join();
    auto job = std::move(drummerJob);
    if (job->failed)
    {
        setStatus("Could not finish generating the drum part.");
        return;
    }
    if (const auto error = session.installDrumPatterns(job->track, job->options, std::move(job->clips), job->revision); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    midiEdited();
    setStatus("Generated an editable MIDI drum part.");
}
}
