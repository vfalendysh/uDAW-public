#include "Editor.h"

namespace studio::app
{
void Editor::setMuseVisible(bool visible, bool animate)
{
    const auto target = visible ? 1.0 : 0.0;
    if (animate && appPreferences.smoothAnimation && museProgress != target)
    {
        museMotion = LayoutMotion{museProgress, target, juce::Time::getMillisecondCounterHiRes()};
        muse.setVisible(true);
        layoutTimer.start();
    }
    else
    {
        museMotion.reset();
        museProgress = target;
        muse.setVisible(visible);
    }
    museButton.setToggleState(visible, juce::dontSendNotification);
    setUiTooltip(museButton, visible ? "Hide Muse" : "Show Muse");
    if (visible)
    {
        muse.updateSources(session.arrangement());
        analyseMuse();
    }
    else
    {
        muse.cancelAnalysis();
        stopMuseAudition();
    }
}

TimeRange Editor::musePhrase(const Arrangement& project, bool audition) const
{
    const auto time = musePlayback ? musePlayback->range.start : session.position();
    auto result = museRange(project, time, muse.phraseScope(), audition);
    if (audition && result.valid()) result.end = std::min(result.end, result.start + 60.0);
    return result;
}

void Editor::analyseMuse()
{
    auto project = session.arrangement();
    const auto scope = musePhrase(project, false);
    const auto phrase = musePhrase(project, true);
    const auto timing = project.timing();
    muse.setIdeaRange(timing.quarterAtTime(phrase.start), timing.quarterAtTime(phrase.end));
    stopMuseAudition();
    muse.analyze(std::move(project), scope);
}

void Editor::auditionMuse(const MuseSketch& steps, bool arpeggio, bool includePhrase)
{
    if (session.hasRecording() || steps.empty() || devices.getCurrentAudioDevice() == nullptr)
    {
        muse.auditionEnded();
        setStatus("Stop recording and connect an output to audition Muse.");
        return;
    }
    auto project = session.arrangement();
    const auto phrase = musePhrase(project, true);
    if (!phrase.valid())
    {
        muse.auditionEnded();
        setStatus("Choose a phrase to audition.");
        return;
    }
    const auto timing = project.timing();
    const auto source = includePhrase ? muse.selectedTrack() : juce::Uuid::null();
    const auto request = ++soundPreviewRequest;
    const auto outputRate = session.sampleRate();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto start = timing.quarterAtTime(phrase.start);
    auto pattern = museMidiPattern(steps, arpeggio);
    const auto chords = museChordEvents(steps, 0);
    const auto length = pattern.beats;
    musePlayback = MusePlayback{request, phrase, start, length, chords, true};
    if (!juce::Thread::launch([safe, request, project = std::move(project), source, phrase, outputRate, pattern = std::move(pattern)]() mutable {
        auto audio = Session::renderMusePreview(std::move(project), source, phrase, std::move(pattern), outputRate);
        juce::MessageManager::callAsync([safe, request, audio = std::move(audio)] {
            auto* editor = safe.getComponent();
            if (!editor || !editor->musePlayback || editor->soundPreviewRequest != request) return;
            if (!audio || editor->session.hasRecording() || editor->session.sampleRate() != audio->rate)
            {
                editor->stopMuseAudition();
                editor->setStatus("Could not audition this Muse phrase.");
                return;
            }
            if (editor->session.isPlaying())
            {
                const auto cursor = editor->session.position();
                editor->session.stop();
                editor->session.seek(cursor);
            }
            if (!editor->session.previewAudio(std::move(audio), false, true))
            {
                editor->stopMuseAudition();
                editor->setStatus("Could not play the Muse preview.");
                return;
            }
            editor->musePlayback->pending = false;
        });
    }))
    {
        stopMuseAudition();
        setStatus("Could not start the Muse preview.");
    }
}

void Editor::stopMuseAudition()
{
    if (musePlayback && musePlayback->request == soundPreviewRequest) stopSoundPreview();
    musePlayback.reset();
    muse.auditionEnded();
    muse.updateTransport({}, 0);
}

void Editor::updateMusePlayback(double time)
{
    const auto timing = bar.timing();
    const auto tonesAt = [](const std::vector<ChordEvent>& chords, double beat) {
        const auto after = std::upper_bound(chords.begin(), chords.end(), beat,
            [](double at, const ChordEvent& chord) { return at < chord.beat; });
        return after == chords.begin() ? 0u : museChordTones(*std::prev(after));
    };
    if (musePlayback && musePlayback->request == soundPreviewRequest && !session.hasRecording())
    {
        if (musePlayback->pending) return;
        if (const auto played = session.audioPreviewPosition())
        {
            const auto at = timing.quarterAtTime(musePlayback->range.start + *played);
            const auto offset = std::fmod(std::max(0.0, at - musePlayback->firstBeat), musePlayback->beats);
            muse.updateTransport(at, tonesAt(musePlayback->chords, offset));
            return;
        }
    }
    if (musePlayback) stopMuseAudition();
    const auto beat = timing.quarterAtTime(time);
    muse.updateTransport(session.isPlaying() || session.isRecording() ? std::optional{beat} : std::nullopt,
                         tonesAt(museTimelineChords, beat));
}

void Editor::writeMuseSketch(const MuseSketch& steps, double beat, bool asMidi, bool arpeggio)
{
    if (steps.empty() || session.hasRecording()) return;
    const auto project = session.arrangement();
    const auto timing = project.timing();
    if (asMidi)
    {
        if (!session.addMuseMidi(museMidiPattern(steps, arpeggio), beat, project.revision))
        {
            setStatus("Could not create a MIDI clip from the Muse sketch.");
            return;
        }
        midiEdited();
        setStatus("Added the Muse harmony MIDI clip.");
        return;
    }

    auto events = museChordEvents(steps, beat);
    const TimeRange target {timing.timeAtQuarter(beat), timing.timeAtQuarter(beat + museDuration(steps))};
    const auto error = session.replaceChordRange(target, std::move(events), project.revision);
    if (error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    if (!chordLane.isVisible()) runCommand(viewChordTrack);
    midiEdited();
    setStatus("Placed the Muse chords on the Chord Track.");
}

void Editor::restoreMuse(const Arrangement& project, const ProjectView& view)
{
    stopMuseAudition();
    museTimelineChords = project.chords;
    muse.updateSources(project);
    muse.restoreIdeas(view.museIdeas, view.museEasyShapes, decodeMuseSketch(view.museSketch), view.musePhraseScope,
                      view.museMood, view.museFollowChords, view.museArpeggio);
    muse.restore(juce::Uuid(view.museTrack), view.museGuitar,
                     view.museLabels, view.museSourceNotes, view.museFullChords,
                     view.museChordShapes, view.museGuitarPosition, view.museScaleMode, view.museTuning, view.museWheel);
    setMuseVisible(view.showMuse);
}
}
