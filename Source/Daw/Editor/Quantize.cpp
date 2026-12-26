#include "Editor.h"
#include "../LinkedTracksView.h"
#include "../RecordingEditDialog.h"

namespace studio::app
{
void Editor::showAudioQuantize(bool groove, std::optional<MidiClip> midi)
{
    const auto project = session.arrangement();
    const auto edits = audioSelection(project);
    if (edits.empty() && !midi) return;
    const auto* title = groove ? "Match groove" : "Quantize audio";
    const auto* description = midi ? "Move MIDI notes toward the reference track's timing." :
                                     "Move detected audio hits toward the selected timing grid.";
    std::vector<int> references;
    juce::StringArray names;
    if (groove)
    {
        for (int i = 0; i < static_cast<int>(project.tracks.size()); ++i)
        {
            const auto& track = project.tracks[static_cast<size_t>(i)];
            if (track.isGroup || (midi && track.id == midi->track) ||
                std::any_of(edits.begin(), edits.end(), [i](const auto& item) { return item.second.track == i; }))
                continue;
            names.add(juce::String(i + 1) + ". " + track.name);
            references.push_back(i);
        }
        if (names.isEmpty())
        {
            setStatus("Choose a separate reference track for groove matching.");
            return;
        }
    }
    auto form = std::make_unique<RecordingEditDialog>(title, description, "Strength (%)", "75", 3, "0123456789");
    form->addTimingChoices(names);
    form->onApply =
        [safe = juce::Component::SafePointer<Editor>(this), project, edits, midi, references](juce::String strength, int gridId, int referenceId) {
            auto* editor = safe.getComponent();
            if (!editor) return;
            const auto amount = parseInteger(strength, 1, 100);
            if (!amount)
            {
                editor->setStatus("Enter a strength between 1% and 100%.");
                return;
            }
            if (gridId < 1 || gridId > 4 || (!references.empty() && !juce::isPositiveAndBelow(referenceId - 1, static_cast<int>(references.size()))))
                return;
            const auto track = references.empty() ? -1 : references[static_cast<size_t>(referenceId - 1)];
            const auto division = 2 << gridId;
            if (midi)
            {
                editor->matchMidiGroove(project, *midi, track, division, *amount / 100.0);
                return;
            }
            editor->startClipRender(edits, project.revision, track < 0 ? "Quantizing audio..." : "Matching groove...",
                [project, timingReference = std::optional<std::map<int64_t, double>>{}, track, division,
                 amount = *amount / 100.0](Clip& clip, int64_t budget) mutable {
                    const auto timing = project.timing();
                    if (track >= 0 && !timingReference)
                        timingReference = grooveReference(project, track, division);
                    return quantizeAudioClip(clip, timing, division, amount, timingReference, budget);
                });
        };
    launchRecordingEdit(title, std::move(form));
}

void Editor::showLinkedTracks()
{
    const auto project = session.arrangement();
    const auto index = timeline.selectedTrack;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ||
        !project.tracks[static_cast<size_t>(index)].acceptsAudio()) return;
    auto form = std::make_unique<LinkedTracksView>(project.tracks, index);
    const auto safeForm = juce::Component::SafePointer<LinkedTracksView>(form.get());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), safeForm,
                     id = project.tracks[static_cast<size_t>(index)].id, revision = project.revision]
                    (const std::vector<juce::Uuid>& members) {
        if (auto* editor = safe.getComponent(); editor && editor->session.setLinkedTracks(id, members, revision))
        {
            editor->midiEdited();
            return true;
        }
        if (safeForm) safeForm->setStatus("The tracks changed. Reopen Linked Editing to try again.");
        return false;
    };
    launchRecordingEdit("Linked editing", std::move(form));
}

void Editor::showLinkedQuantize()
{
    const auto project = session.arrangement();
    std::vector<std::pair<int, Clip>> edits;
    std::set<int> tracks;
    for (const auto index : Session::linkedAudioClips(project, timeline.selected, true))
    {
        const auto& clip = project.clips[static_cast<size_t>(index)];
        if (project.tracks[static_cast<size_t>(clip.track)].frozen || !tracks.insert(clip.track).second)
        {
            setStatus("Choose a single aligned clip per linked track and unfreeze those tracks.");
            return;
        }
        edits.emplace_back(index, clip);
    }
    if (edits.size() < 2) return;
    auto form = std::make_unique<RecordingEditDialog>("Quantize linked tracks",
        "Use the selected clip's timing to quantize matching clips together.", "Strength (%)", "75", 3, "0123456789");
    form->addTimingChoices({});
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), project, edits = std::move(edits)]
                    (juce::String strength, int gridId, int) mutable {
        auto* editor = safe.getComponent();
        if (!editor) return;
        const auto amount = parseInteger(strength, 1, 100);
        if (!amount || gridId < 1 || gridId > 4)
        {
            editor->setStatus("Enter a strength between 1% and 100%.");
            return;
        }
        editor->startAudioEditBatch(std::move(edits), project.revision, "Quantizing linked tracks...",
            [project, division = 2 << gridId, strength = *amount / 100.0](auto& batch, int64_t budget) {
                const auto points = quantizeWarp(batch.front().second, project.timing(), division, strength, {});
                return Session::renderLinkedWarp(batch, points, budget);
            });
    };
    launchRecordingEdit("Quantize linked tracks", std::move(form));
}

int64_t Editor::grooveCell(TempoMap timing, double at, int division)
{
    return std::llround(timing.quarterAtTime(timing.snap(at, division)) * 960);
}

std::map<int64_t, double> Editor::grooveReference(const Arrangement& project, int index, int division)
{
    const auto timing = project.timing();
    const auto& track = project.tracks[static_cast<size_t>(index)];
    std::map<int64_t, double> hits;
    const auto add = [&](double at) {
        const auto key = grooveCell(timing, at, division);
        const auto gridTime = timing.snap(at, division);
        const auto old = hits.find(key);
        if (old == hits.end() || std::abs(at - gridTime) < std::abs(old->second - gridTime))
            hits[key] = at;
    };
    if (track.isMidi)
        for (const auto& clip : project.midiClips)
        {
            if (clip.track != track.id || clip.takeLane > 0 || clip.muted || clip.pattern->notes.empty()) continue;
            for (auto beat = clip.beat; beat < clip.end(); beat += clip.pattern->beats)
                for (const auto& note : clip.pattern->notes)
                    if (beat + note.beat < clip.end()) add(timing.midiTimeAtQuarter(beat + note.beat));
        }
    else
        for (const auto& clip : project.clips)
        {
            if (clip.track != index || clip.muted || clip.lane != (track.frozen ? Clip::frozenLane : 0)) continue;
            add(clip.start);
            for (const auto hit : Session::detectTransients(clip)) add(clip.start + hit);
        }
    return hits;
}

juce::String Editor::quantizeAudioClip(Clip& clip, TempoMap timing, int division, double amount,
                                     const std::optional<std::map<int64_t, double>>& reference, int64_t budget)
{
    if (reference && reference->empty())
        return "The reference track has no usable timing events.";
    return Session::renderWarpedClip(clip, quantizeWarp(clip, timing, division, amount, reference), budget);
}

std::vector<WarpPoint> Editor::quantizeWarp(const Clip& clip, TempoMap timing, int division, double amount,
                                           const std::optional<std::map<int64_t, double>>& reference)
{
    std::vector<WarpPoint> points;
    WarpPoint previous;
    for (const auto hit : Session::detectTransients(clip))
    {
        const auto at = clip.start + hit;
        auto targetTime = timing.snap(at, division);
        if (reference)
        {
            const auto cell = reference->find(grooveCell(timing, at, division));
            if (cell == reference->end()) continue;
            targetTime = cell->second;
        }
        const auto target = hit + (targetTime - at) * amount;
        const auto input = hit - previous.source;
        const auto output = target - previous.target;
        const auto inputTail = clip.duration() - hit;
        const auto outputTail = clip.duration() - target;
        if (output < std::max(0.022, 0.26 * input) || output > 3.9 * input ||
            outputTail < std::max(0.022, 0.26 * inputTail) || outputTail > 3.9 * inputTail)
            continue;
        points.push_back(previous = {hit, target});
    }
    if (std::none_of(points.begin(), points.end(), [](WarpPoint point) { return std::abs(point.source - point.target) > 1e-5; }))
        points.clear();
    return points;
}

void Editor::matchMidiGroove(Arrangement project, MidiClip clip, int referenceTrack, int division, double amount)
{
    if (stretchBusy || referenceTrack < 0 || session.revision() != project.revision || session.hasRecording())
        return;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    stretchBusy = true;
    setStatus("Matching groove...");
    if (!juce::Thread::launch([safe, project = std::move(project), clip = std::move(clip), referenceTrack, division, amount] {
        std::optional<MidiClip> changed;
        juce::String error;
        try
        {
            const auto hits = grooveReference(project, referenceTrack, division);
            if (hits.empty())
                error = "The reference track has no usable timing events.";
            else if (auto region = sliceMidiClip(clip, clip.beat, clip.end(), clip.beat, true, true))
            {
                const auto timing = project.timing();
                auto pattern = std::make_shared<MidiPattern>(*region->pattern);
                bool adjusted = false;
                for (auto& note : pattern->notes)
                {
                    const auto at = timing.midiTimeAtQuarter(clip.beat + note.beat);
                    const auto hit = hits.find(grooveCell(timing, at, division));
                    if (hit == hits.end()) continue;
                    const auto target = timing.midiQuarterAtTime(juce::jmap(amount, at, hit->second)) - clip.beat;
                    const auto beat = std::clamp(target, 0.0, pattern->beats - note.length);
                    adjusted |= std::abs(beat - note.beat) > 1e-8;
                    note.beat = beat;
                }
                if (adjusted)
                {
                    std::stable_sort(pattern->notes.begin(), pattern->notes.end(), [](const MidiNote& a, const MidiNote& b) {
                        return a.beat < b.beat;
                    });
                    region->pattern = std::move(pattern);
                    changed = std::move(*region);
                }
            }
            else
                error = "This repeated pattern has too many events to match.";
        }
        catch (const std::bad_alloc&) { error = "Could not allocate audio for this edit."; }
        juce::MessageManager::callAsync([safe, changed = std::move(changed), revision = project.revision, error]() mutable {
            auto* editor = safe.getComponent();
            if (!editor) return;
            editor->stretchBusy = false;
            if (error.isNotEmpty()) { editor->setStatus(error); return; }
            if (changed && editor->session.revision() == revision && editor->session.putMidiClip(std::move(*changed)))
            {
                editor->midiEdited();
                editor->setStatus("Matched the MIDI pattern to the reference groove.");
            }
            else
                editor->setStatus(changed ? "The project changed before the edit could be applied." :
                                           "The selected clips already match these settings.");
        });
    }))
    {
        stretchBusy = false;
        setStatus("Could not start the audio edit.");
    }
}
}
