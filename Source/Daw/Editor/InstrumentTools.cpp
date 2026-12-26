#include "Editor.h"
#include "../DrumToolViews.h"
#include "../DrumStepsView.h"
#include "../SoundLibraryView.h"
#include "../SoundToolViews.h"

namespace studio::app
{
void Editor::showGuitarRig()
{
    const auto track = selectedTrackData();
    if (!track || !enabledCommand(trackGuitarRig)) return;
    auto form = std::make_unique<GuitarRigView>(track->guitarRig);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto project = session.arrangement();
    const auto index = timeline.selectedTrack;
    const auto clip = std::find_if(project.clips.begin(), project.clips.end(), [index](const Clip& item) {
        return item.track == index && item.lane == 0 && !item.muted;
    });
    const auto backing = clip == project.clips.end() ? std::optional<Clip>{} : std::optional{*clip};
    form->audition = [safe, track = *track, backing](GuitarRig value) {
        if (auto* editor = safe.getComponent())
        {
            auto patch = track;
            patch.guitarRig = value;
            patch.mix.effectsEnabled = true;
            editor->previewTrackSound(std::move(patch), backing);
        }
    };
    form->commit = [safe, id = track->id, revision = project.revision](std::optional<GuitarRig> rig) {
        auto* editor = safe.getComponent();
        if (!editor || !editor->session.setGuitarRig(id, std::move(rig), revision)) return false;
        editor->midiEdited();
        return true;
    };
    launchRecordingEdit("Legacy guitar rig", std::move(form));
}

void Editor::showPatchMacros()
{
    const auto track = selectedTrackData();
    if (!track || !enabledCommand(trackPatchMacros)) return;
    auto form = std::make_unique<PatchMacroView>(track->patchMacros.value_or(PatchMacros{}));
    form->commit = [safe = juce::Component::SafePointer<Editor>(this), id = track->id, revision = session.revision()]
                   (const PatchMacros& value, bool undoable) mutable {
        auto* editor = safe.getComponent();
        if (!editor || !editor->session.setPatchMacros(id, value, revision, undoable)) return false;
        revision = editor->session.revision();
        editor->refreshDirty();
        return true;
    };
    launchLiveSoundTool("Patch macros", std::move(form), macroWindow);
}

void Editor::auditionDrumPattern(const juce::Uuid& destination, MidiPattern pattern)
{
    const auto project = session.arrangement();
    const auto target = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& track) { return track.id == destination && track.isMidi; });
    if (target == project.tracks.end()) return;
    auto sound = *target;
    sound.plugins.clear();
    if (sound.instrument && !sound.instrument->bypassed)
    {
        juce::String error;
        if (sound.instrument->live)
            sound.instrument->live = PluginRuntime::cloneForOffline(*sound.instrument, session.sampleRate(), error, true);
        if (!sound.instrument->live)
        {
            setStatus(error.isNotEmpty() ? error : tr("Could not preview the sound."));
            return;
        }
    }
    previewTrackSound(std::move(sound), {}, std::make_shared<const MidiPattern>(std::move(pattern)), true, true);
}

bool Editor::placeDrumDesign(const DrumSteps& design, const std::optional<juce::Uuid>& openRegion,
                     const juce::Uuid& destination, uint64_t revision)
{
    const auto project = session.arrangement();
    if (project.revision != revision || session.hasRecording()) return false;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) {
        return item.id == destination && item.isMidi;
    });
    if (track == project.tracks.end()) return false;
    auto pattern = patternFromSteps(design);
    auto id = juce::Uuid::null();
    if (openRegion)
    {
        auto existing = findMidiClip(openRegion);
        if (!existing || existing->track != destination) return false;
        existing->pattern = std::make_shared<MidiPattern>(std::move(pattern));
        existing->drummer.reset();
        existing->band.reset();
        existing->steps = std::make_shared<const DrumSteps>(design);
        id = existing->id;
        if (!session.putMidiClip(*existing)) return false;
    }
    else if (!session.placeLoopPattern(tr("Drum pattern"), std::move(pattern), timeline.snapTime(session.position()),
                                      destination, false, revision, id, design))
        return false;
    timeline.selectMidi(id, static_cast<int>(track - project.tracks.begin()));
    midiEdited();
    return true;
}

void Editor::showDrumSteps(std::optional<MidiClip> region)
{
    if (session.hasRecording()) return;
    const auto target = region ? std::optional{region->track}
                               : pianoRollOwner;
    if (!target) return;
    const auto project = session.arrangement();
    DrumSteps design;
    design.beats = project.timing().atTime(session.position()).meter.quartersPerBar();
    if (region && region->steps) design = *region->steps;
    auto form = std::make_unique<DrumStepsView>(design);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->commit = [safe, revision = project.revision, open = region ? std::optional{region->id} : std::nullopt,
                    destination = *target](const DrumSteps& steps) {
        if (auto* editor = safe.getComponent()) return editor->placeDrumDesign(steps, open, destination, revision);
        return false;
    };
    form->audition = [safe, id = *target](MidiPattern pattern) {
        if (auto* editor = safe.getComponent()) editor->auditionDrumPattern(id, std::move(pattern));
    };
    form->hit = [safe, id = *target](int note, int velocity) {
        if (auto* editor = safe.getComponent()) editor->session.previewMidi(id,
            juce::MidiMessage::noteOn(10, note, static_cast<juce::uint8>(velocity)));
    };
    launchRecordingEdit("Drum step sequencer", std::move(form));
}

void Editor::showDrummerRegion(MidiClip region)
{
    if (!region.drummer || session.hasRecording()) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<DrummerRegionView>(*region.drummer, backingRhythmTracks(project, region.track));
    form->refreshRhythm = [project, beat = region.beat](DrummerRegion& settings) {
        const auto bar = std::max(1, static_cast<int>(std::floor(project.timing().barAtQuarter(beat) + 1e-8)));
        Drummer::setRegionRhythm(settings, bandRhythm(project, settings.rhythm, bar, 1).front());
    };
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->audition = [safe, id = region.track](MidiPattern pattern) {
        if (auto* editor = safe.getComponent()) editor->auditionDrumPattern(id, std::move(pattern));
    };
    form->commit = [safe, region = std::move(region), revision = project.revision](DrummerRegion settings) mutable {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.revision() != revision || !settings.valid()) return false;
        if (region.drummer == settings) return true;
        region.drummer = settings;
        region.pattern = std::make_shared<MidiPattern>(Drummer::renderRegion(settings));
        if (!editor->session.putMidiClip(region)) return false;
        editor->midiEdited();
        return true;
    };
    launchRecordingEdit("Edit drummer region", std::move(form));
}

void Editor::showDrumPads()
{
    if (session.hasRecording()) return;
    const auto track = selectedTrackData();
    if (!track || !track->isMidi) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<DrumPadsView>(project.timing().atTime(session.position()).meter.quartersPerBar());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->hit = [safe, id = track->id](int note, int velocity) {
        if (auto* editor = safe.getComponent()) editor->session.playInstrumentPad(id,
            velocity > 0 ? juce::MidiMessage::noteOn(10, note, static_cast<juce::uint8>(velocity))
                         : juce::MidiMessage::noteOff(10, note));
    };
    form->audition = [safe, id = track->id](MidiPattern pattern) {
        if (auto* editor = safe.getComponent()) editor->auditionDrumPattern(id, std::move(pattern));
    };
    form->commit = [safe, id = track->id](DrumSteps design) {
        if (auto* editor = safe.getComponent()) return editor->placeDrumDesign(design, {}, id, editor->session.revision());
        return false;
    };
    launchLiveSoundTool("Drum pads and grooves", std::move(form), drumPadWindow);
}

void Editor::showRhythmLoops()
{
    if (session.hasRecording()) return;
    if (rhythmLoopWindow && rhythmLoopWindow->isVisible())
    {
        rhythmLoopWindow->toFront(true);
        return;
    }
    const auto project = session.arrangement();
    auto browser = std::make_unique<SoundLibraryView>(readLibraryPreferences(),
                                                      project.timing().bpmAtTime(session.position()));
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto view = juce::Component::SafePointer<SoundLibraryView>(browser.get());
    browser->save = [view](const LibraryPreferences& prefs) {
        if (!prefs.write(libraryFile()))
            if (auto* panelView = view.getComponent()) panelView->setStatus("Could not save library preferences.");
    };
    browser->manage = [safe, view] {
        if (auto* editor = safe.getComponent()) editor->manageLibraryFolders(view);
    };
    browser->destination = [safe] { return safe ? safe->soundLibraryDestination() : LibraryDestination{}; };
    browser->audition = [safe, view](const LibrarySound& item, LibraryHandoffOptions options, int bars) {
        if (auto* editor = safe.getComponent()) editor->loadLibraryLoop(view, item, options, bars, true);
    };
    browser->insert = [safe, view](const LibrarySound& item, LibraryHandoffOptions options, int bars) {
        if (auto* editor = safe.getComponent()) editor->loadLibraryLoop(view, item, options, bars, false);
        return false;
    };
    browser->stopped = [safe, view] {
        if (auto* editor = safe.getComponent(); editor && view &&
            view->previewRequest != 0 && view->previewRequest == editor->soundPreviewRequest)
            editor->stopSoundPreview();
    };
    launchLiveSoundTool("Sound and loop library", std::move(browser), rhythmLoopWindow);
    refreshLoopLibrary(view);
}
}
