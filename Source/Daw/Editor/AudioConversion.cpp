#include "Editor.h"
#include "../RecordingToolsView.h"
#include "../TrackTranscription.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app
{
void Editor::syncAutoScoreHeaders(const Arrangement& project, bool taking)
{
    std::erase_if(autoScoreHeaders, [&](const auto& entry) {
        return std::none_of(project.tracks.begin(), project.tracks.end(), [&](const Track& track) {
            return track.id == entry.first && track.autoScore;
        });
    });
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto& track = project.tracks[i];
        if (!track.autoScore) continue;
        auto& header = autoScoreHeaders[track.id];
        const auto row = static_cast<int>(i);
        if (!header)
        {
            header = std::make_unique<AutoScoreHeader>();
            header->menuRequested = [this, owner = track.id] {
                if (const auto row = trackIndex(owner); row >= 0) showTrackMenu(row);
            };
            header->generate.onClick = [this, id = track.id] { generateAutoScore(trackIndex(id)); };
            header->close.onClick = [this, id = track.id] {
                if (session.setAutoScoreVisible(id, false)) midiEdited();
            };
            header->scroll = [this](const juce::MouseWheelDetails& wheel) {
                viewport.setViewPosition(viewport.getViewPositionX(),
                    viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
            };
            headers.addChildComponent(*header);
        }
        header->update(trackColour(track), timeline.automationVisibility(row) != 0 || timeline.hasPluginLanes(row) ||
                       timeline.showsTakes(row) || !timeline.analysisBounds(row).isEmpty(),
                       !taking && !autoScoreCancel && hasAudioForAutoScore(project, row), !taking);
    }
}

void Editor::generateAutoScore(int row)
{
    if (session.hasRecording() || projectOpenJob || autoScoreCancel) return;
    auto project = session.arrangement();
    if (!hasAudioForAutoScore(project, row)) return;
    const auto id = project.tracks[static_cast<size_t>(row)].id;
    const auto cancel = std::make_shared<std::atomic<bool>>(false);
    autoScoreCancel = cancel;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    setStatus("Detecting notes for the score...");
    if (!juce::Thread::launch([safe, id, row, project = std::move(project), cancel] {
        std::shared_ptr<AutoScore> score;
        juce::String error;
        try
        {
            score = std::make_shared<AutoScore>();
            error = transcribeAutoScore(project, row, *score, *cancel);
        }
        catch (const std::bad_alloc&) { error = "Could not allocate memory to detect notes."; }
        if (cancel->load(std::memory_order_relaxed)) return;
        juce::MessageManager::callAsync([safe, id, revision = project.revision, cancel, score = std::move(score), error] {
            auto* owner = safe.getComponent();
            if (!owner || owner->autoScoreCancel != cancel) return;
            owner->autoScoreCancel.reset();
            if (error.isNotEmpty())
                owner->setStatus(error);
            else if (!owner->projectOpenJob && owner->session.setAutoScore(id, score, revision))
            {
                owner->midiEdited();
                const auto bounds = owner->timeline.autoScoreBounds(owner->trackIndex(id));
                if (!bounds.isEmpty()) owner->scrollTimelineRowsIntoView(bounds.getY(), bounds.getBottom());
                owner->setStatus("Auto score added.");
                return;
            }
            else
                owner->setStatus("The project changed before the score could be added.");
            owner->updateControls();
        });
    }))
    {
        autoScoreCancel.reset();
        setStatus("Could not start note detection.");
    }
    updateControls();
}

void Editor::showAudioToMidi(std::optional<int> audioTrack)
{
    const auto project = session.arrangement();
    std::optional<int> clipIndex;
    if (audioTrack)
    {
        if (stretchBusy || session.hasRecording() || !hasAudioForAutoScore(project, *audioTrack)) return;
    }
    else
    {
        if (!enabledCommand(editAudioToMidi)) return;
        clipIndex = recordingToolTarget(project, false);
        if (!clipIndex) return;
    }
    const auto source = audioTrack ? *audioTrack : project.clips[static_cast<size_t>(*clipIndex)].track;
    const auto next = static_cast<size_t>(source) + 1;
    const auto before = next < project.tracks.size() ? std::optional{project.tracks[next].id} : std::nullopt;
    auto form = std::make_unique<AudioToMidiView>(audioTrack.has_value());
    const juce::Component::SafePointer<AudioToMidiView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    form->submit = [safe, view, source, clipIndex, before, revision = project.revision](TranscriptionSettings settings) {
        auto* editor = safe.getComponent();
        if (!editor) return false;
        if (editor->stretchBusy || editor->session.hasRecording() || editor->projectOpenJob || editor->session.revision() != revision)
        {
            if (view) view->setStatus("The project changed before note detection could start.");
            return false;
        }
        auto live = editor->session.arrangement();
        editor->stretchBusy = true;
        editor->setStatus("Detecting notes...");
        if (juce::Thread::launch([safe, before, source, clipIndex, revision, settings, live = std::move(live)] {
            juce::String failure;
            std::vector<MidiPhrase> phrases;
            try
            {
                if (clipIndex)
                {
                    const auto& clip = live.clips[static_cast<size_t>(*clipIndex)];
                    auto& phrase = phrases.emplace_back();
                    phrase.start = live.timing().midiQuarterAtTime(clip.start);
                    failure = transcribeAudio(clip, live.timing(), settings, phrase.pattern);
                }
                else
                    failure = transcribeTrackToMidi(live, source, settings, phrases);
            }
            catch (const std::bad_alloc&) { failure = "Could not allocate memory to detect notes."; }
            catch (const std::exception&) { failure = "Could not detect notes in this audio."; }
            const auto name = clipIndex ? live.clips[static_cast<size_t>(*clipIndex)].displayName()
                                        : live.tracks[static_cast<size_t>(source)].name;
            juce::MessageManager::callAsync([safe, before, name, revision, phrases = std::move(phrases),
                                              wholeTrack = !clipIndex, failure]() mutable {
                auto* owner = safe.getComponent();
                if (!owner) return;
                owner->stretchBusy = false;
                if (failure.isNotEmpty()) { owner->setStatus(failure); return; }
                if (owner->projectOpenJob || owner->session.revision() != revision || owner->session.hasRecording())
                {
                    owner->setStatus("The project changed before MIDI could be added.");
                    return;
                }
                Arrangement converted;
                auto& track = converted.tracks.emplace_back();
                track.name = name.substring(0, 100) + " (" + tr("MIDI") + ")";
                track.isMidi = true;
                track.badge = TrackBadge::synth;
                int notes = 0;
                for (auto& phrase : phrases)
                {
                    auto pattern = std::make_shared<MidiPattern>(std::move(phrase.pattern));
                    notes += static_cast<int>(pattern->notes.size());
                    converted.midiClips.push_back({juce::Uuid{}, track.id, track.name, phrase.start, pattern->beats, pattern});
                }
                std::vector<juce::Uuid> added;
                if (const auto error = owner->session.pasteTracks(std::move(converted), before, added); error.isNotEmpty())
                    owner->setStatus(error);
                else if (added.empty())
                    owner->setStatus("Could not create a MIDI track.");
                else
                {
                    owner->midiEdited();
                    const auto row = owner->trackIndex(added.front());
                    const auto output = owner->session.arrangement();
                    const auto midi = std::find_if(output.midiClips.begin(), output.midiClips.end(),
                        [&](const MidiClip& item) { return item.track == added.front(); });
                    if (row >= 0 && midi != output.midiClips.end())
                    {
                        owner->timeline.selectMidi(midi->id, row);
                        owner->scrollTrackIntoView(row);
                    }
                    owner->setStatus(trf(wholeTrack ? "Created a MIDI track with {0} notes."
                                                  : "Created a MIDI clip with {0} notes.", {juce::String(notes)}));
                }
            });
        })) return true;
        editor->stretchBusy = false;
        if (view) view->setStatus("Could not start note detection.");
        return false;
    };
    launchRecordingEdit(audioTrack ? "Track to MIDI" : "Audio to MIDI", std::move(form));
}
}
