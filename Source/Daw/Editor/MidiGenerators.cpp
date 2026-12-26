#include "Editor.h"
#include "../ContextMenu.h"
#include "../InsertAutomationView.h"
#include "../AutoBassView.h"
#include "../AutoPianoView.h"
#include "../ChordDetectionView.h"
#include "../DrummerView.h"

namespace studio::app
{
void Editor::showMidiGenerator(bool bass, std::optional<MidiClip> region)
{
    if (!enabledCommand(bass ? trackGenerateBass : trackGenerateDrummer)) return;
    const auto track = selectedTrackData();
    if (!track) return;
    const auto project = session.arrangement();
    const auto timing = project.timing();
    const auto first = project.range.valid() ? project.range.start : session.position();
    const auto firstBar = static_cast<int>(std::floor(timing.barAtTime(first) + 1.0e-9));
    const auto requestedBars = project.range.valid()
        ? static_cast<int>(std::ceil(timing.barAtTime(project.range.end) - 1.0e-9)) - firstBar
        : DrummerOptions{}.bars;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto id = track->id;
    if (!bass)
    {
        DrummerOptions defaults;
        defaults.firstBar = firstBar;
        defaults.bars = std::clamp(requestedBars, 1, DrummerOptions::maxBars);
        defaults.style = track->drummerStyle;
        defaults.followMix = track->drummerFollow;
        defaults.builtInKit = !track->instrument || !track->instrument->live || track->instrument->bypassed;
        auto form = std::make_unique<DrummerView>(defaults, Drummer::endBarForContent(project), backingRhythmTracks(project, id));
        form->onPreview = [safe, id](DrummerView& view, const DrummerOptions& options) {
            if (auto* owner = safe.getComponent()) owner->previewDrummer(view, id, options);
        };
        bindDrummerSongPreview(*form, id);
        form->onGenerate = [safe, id](const DrummerOptions& options) {
            if (!safe) return false;
            juce::MessageManager::callAsync([safe, id, options] {
                if (auto* owner = safe.getComponent()) owner->startDrummer(id, options);
            });
            return true;
        };
        midiGeneratorWindow = launchSettingsDialog(std::move(form), *this, tr("Auto Drummer"));
        return;
    }

    std::vector<std::pair<juce::Uuid, juce::String>> sources;
    if (std::any_of(project.chords.begin(), project.chords.end(), [](const ChordEvent& chord) {
            return chord.quality != ChordEvent::noChord;
        }))
        sources.emplace_back(juce::Uuid::null(), tr("Chord Track"));
    for (const auto& source : project.tracks)
        if (source.isMidi && source.id != id &&
            std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
                return clip.track == source.id && !clip.muted && !clip.pattern->notes.empty();
            }))
            sources.emplace_back(source.id, source.name);
    if (sources.empty())
    {
        setStatus("Add chords to the Chord Track or add a MIDI clip with notes on another track.");
        return;
    }
    AutoBassOptions defaults;
    defaults.firstBar = firstBar;
    defaults.bars = std::clamp(requestedBars, 1, AutoBassOptions::maxBars);
    defaults.warmBassSound = !track->instrument && !track->synth && !track->drumKit;
    if (region && region->band)
    {
        const auto& design = *region->band;
        defaults.firstBar = juce::roundToInt(timing.barAtQuarter(region->beat));
        defaults.bars = juce::roundToInt(timing.barAtQuarter(region->end())) - defaults.firstBar;
        defaults.harmony = design.harmony;
        defaults.groove = design.rhythm;
        defaults.style = design.style;
        defaults.variation = design.variation;
        defaults.feel = design.feel;
        defaults.complexity = design.complexity;
        defaults.intensity = design.intensity;
        defaults.fills = design.fills;
        defaults.warmBassSound = false;
    }
    auto form = std::make_unique<AutoBassView>(std::move(sources), defaults, backingRhythmTracks(project, id), region.has_value());
    form->onGenerate = [safe, id, regionId = region ? region->id : juce::Uuid::null(), revision = project.revision]
        (const AutoBassOptions& options) {
        if (auto* owner = safe.getComponent())
        {
            const auto error = regionId.isNull() ? owner->session.createBass(id, options)
                : owner->session.regenerateBandRegion(regionId, options.design(), revision);
            if (error.isEmpty())
            {
                owner->midiEdited();
                owner->setStatus("Generated an editable MIDI bass part.");
            }
            return error;
        }
        return juce::String("The instrument track is unavailable.");
    };
    midiGeneratorWindow = launchSettingsDialog(std::move(form), *this, tr("Auto Bass"));
}

void Editor::showInstrumentAutomation()
{
    if (!enabledCommand(trackInstrumentAutomation)) return;
    const auto track = selectedTrackData();
    if (!track || !track->instrument) return;
    const auto slot = *track->instrument;
    const auto commit = [safe = juce::Component::SafePointer<Editor>(this), id = track->id,
                         revision = session.revision(), slot](std::vector<PluginAutomation> lanes) mutable {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision) return false;
        if (slot.automation == lanes) return true;
        auto edited = slot;
        edited.automation = std::move(lanes);
        if (!editor->session.setMidiInstrument(id, std::move(edited))) return false;
        editor->midiEdited();
        return true;
    };
    showInsertAutomation(*this, slot, session.position(), session.songLength(), commit);
}

void Editor::showAutoPiano(std::optional<MidiClip> region)
{
    if (!enabledCommand(trackGeneratePiano)) return;
    const auto track = selectedTrackData();
    if (!track) return;
    const auto project = session.arrangement();
    const auto timing = project.timing();
    AutoPianoOptions initial;
    const auto from = project.range.valid() ? project.range.start : session.position();
    initial.firstBar = static_cast<int>(std::floor(timing.barAtTime(from) + 1.0e-9));
    if (project.range.valid())
        initial.bars = std::clamp(static_cast<int>(std::ceil(timing.barAtTime(project.range.end) - 1.0e-9)) - initial.firstBar,
                                  1, AutoPianoOptions::maxBars);
    if (region && region->band)
    {
        const auto& design = *region->band;
        initial.firstBar = juce::roundToInt(timing.barAtQuarter(region->beat));
        initial.bars = juce::roundToInt(timing.barAtQuarter(region->end())) - initial.firstBar;
        initial.style = design.style;
        initial.intensity = design.intensity;
        initial.complexity = design.complexity;
        initial.feel = design.feel;
        initial.fills = design.fills;
        initial.rhythm = design.rhythm;
    }
    auto form = std::make_unique<AutoPianoView>(initial, backingRhythmTracks(project, track->id), region.has_value());
    form->onGenerate = [safe = juce::Component::SafePointer<Editor>(this), id = track->id,
                        regionId = region ? region->id : juce::Uuid::null(), revision = project.revision](const AutoPianoOptions& options) {
        if (auto* owner = safe.getComponent())
        {
            const auto error = regionId.isNull() ? owner->session.createPiano(id, options)
                : owner->session.regenerateBandRegion(regionId, options.design(), revision);
            if (error.isEmpty())
            {
                owner->midiEdited();
                owner->setStatus("Generated an editable MIDI piano part.");
            }
            return error;
        }
        return juce::String("The instrument track is unavailable.");
    };
    midiGeneratorWindow = launchSettingsDialog(std::move(form), *this, tr("Auto Piano"));
}

void Editor::showChordDetection()
{
    if (!enabledCommand(trackDetectChords)) return;
    auto project = std::make_shared<const Arrangement>(session.arrangement());
    std::vector<std::pair<juce::Uuid, juce::String>> tracks;
    for (size_t i = 0; i < project->tracks.size(); ++i)
    {
        const auto& track = project->tracks[i];
        if (track.acceptsAudio() && std::any_of(project->clips.begin(), project->clips.end(), [i](const Clip& clip) {
                return clip.track == static_cast<int>(i) && clip.lane == 0 && !clip.muted;
            }))
            tracks.emplace_back(track.id, track.name);
    }
    if (tracks.empty())
    {
        setStatus("Choose an audio track with clips to analyse.");
        return;
    }
    TempoDisplay timing;
    timing.update(project->timing());
    const auto active = selectedTrackData();
    auto form = std::make_unique<ChordDetectionView>(std::move(tracks), active ? active->id : juce::Uuid::null(),
                                                     project->range, std::move(timing));
    const juce::Component::SafePointer<ChordDetectionView> view(form.get());
    form->onAnalyse = [view, project](const juce::Uuid& id, TimeRange selection, int interval,
                                     std::shared_ptr<std::atomic<bool>> request) {
        if (!juce::Thread::launch([view, project, id, selection, interval, request] {
                ChordAnalysis result;
                try { result = detectChords(*project, id, selection, interval, *request); }
                catch (const std::exception&) { result.error = "Could not analyse the audio."; }
                if (request->load(std::memory_order_relaxed)) return;
                juce::MessageManager::callAsync([view, request, result = std::move(result)]() mutable {
                    if (view) view->completed(std::move(result), request);
                });
            }) && view)
        {
            ChordAnalysis error;
            error.error = "Could not start chord detection.";
            view->completed(std::move(error), request);
        }
    };
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project->revision]
                   (TimeRange range, std::vector<ChordEvent> chords) {
        if (auto* owner = safe.getComponent())
        {
            const auto error = owner->session.replaceChordRange(range, std::move(chords), revision);
            if (error.isEmpty())
            {
                if (!owner->chordLane.isVisible()) owner->runCommand(viewChordTrack);
                owner->midiEdited();
                owner->setStatus("Applied the detected chords.");
            }
            return error;
        }
        return juce::String("The project changed after the audio was analysed.");
    };
    chordDetectionWindow = launchSettingsDialog(std::move(form), *this, tr("Detect chords from audio"));
}

void Editor::chooseChord(double beat, bool popup)
{
    if (session.hasRecording())
        return;
    const auto project = session.arrangement();
    const auto local = project.timing().atQuarter(beat);
    const auto step = 4.0 / local.meter.denominator;
    const auto snapped = std::max(0.0, local.quarter + std::floor((beat - local.quarter + 1e-8) / step) * step);
    const auto end = std::upper_bound(project.chords.begin(), project.chords.end(), snapped + 1e-8,
        [](double time, const ChordEvent& chord) { return time < chord.beat; });
    const auto active = end == project.chords.begin() ? std::nullopt : std::optional{*std::prev(end)};
    auto draft = active.value_or(ChordEvent{});
    draft.beat = snapped;
    if (!popup)
    {
        editChord(draft);
        return;
    }
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.primary();
    menu.addItem(1, active && std::abs(active->beat - snapped) < 1e-8 ? "Edit chord..." : "Add chord here...");
    if (active && std::abs(active->beat - snapped) >= 1e-8)
        menu.addItem(2, tr("Edit") + " " + active->label() + "...");
    groups.tools().addItem(trackDetectChords, "Detect chords from audio...", enabledCommand(trackDetectChords));
    if (active) groups.destructive().addItem(3, tr("Remove") + " " + active->label());
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), draft, active, revision = project.revision](int id) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording() || editor->session.revision() != revision)
            return;
        if (id == 1) editor->editChord(draft);
        else if (id == 2 && active) editor->editChord(*active);
        else if (id == 3 && active && editor->session.removeChord(active->beat)) editor->midiEdited();
        else if (id == trackDetectChords) editor->showChordDetection();
    });
}

void Editor::editChord(ChordEvent chord)
{
    const auto project = session.arrangement();
    auto form = std::make_unique<ChordForm>(chord, project.timing().atQuarter(chord.beat).overrides.key);
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = session.revision()](ChordEvent updated) {
        if (auto* editor = safe.getComponent(); editor && editor->session.revision() == revision && editor->session.setChord(updated))
            editor->midiEdited();
    };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Chord");
    options.dialogBackgroundColour = panel;
    options.content.setOwned(form.release());
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.escapeKeyTriggersCloseButton = true;
    options.launchAsync();
}
}
