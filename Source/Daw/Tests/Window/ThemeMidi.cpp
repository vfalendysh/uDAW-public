#include "DialogAudit.h"
#include "../../Editor/Editor.h"
#include "../../AudioPreviewPane.h"
#include "../../AutoBassView.h"
#include "../../AutoPianoView.h"
#include "../../AutoLooperView.h"
#include "../../DrummerView.h"
#include "../../DrumStepsView.h"
#include "../../DrumToolViews.h"
#include "../../ChordDetectionView.h"
#include "../../ChordTrackView.h"
#include "../../OverrideTrackView.h"
#include "../../ClipLauncherView.h"
#include "../../GuitarHarmony.h"
#include "../../MidiEventListView.h"
#include "../../MuseIdeasView.h"
#include "../../NoteTransformView.h"
#include "../../RecordingEditDialog.h"
#include "../../SamplerView.h"
#include "../../SamplerKeyboardView.h"
#include "../../SamplerPadView.h"
#include "../../SceneLauncherView.h"
#include "../../SongSectionsView.h"
#include "../../SoundLibraryView.h"
#include "../../SynthView.h"

namespace studio::app
{
namespace
{
void prompts(DialogAudit& audit)
{
    RecordingEditDialog fades("Batch fades", "Set fade lengths on the selected audio clips.", "Fade in (ms)", "10", 12, "0123456789.");
    fades.addTextField("Fade out (ms)", 12, "10");
    audit.capture("Batch Fades", fades);
    RecordingEditDialog loop("Audio loop", "Choose a source range to repeat. Drag the clip edge to set its length.",
                             "Source loop start (s)", "0", 24, "0123456789.");
    loop.addTextField("Source loop end (s)", 24, "1.5", "0123456789.");
    audit.capture("Audio Loop", loop);
    RecordingEditDialog stretch("Time Stretch", "Set a new length or match the clip tempo to this project.",
                                "Value", "2", 12, "0123456789.,", "Stretch");
    stretch.addMode("Stretch by", {tr("Length in seconds"), tr("Length in bars"), tr("Source BPM")},
                    [](int mode) { return juce::String(mode == 2 ? 120 : 2); });
    audit.capture("Time Stretch", stretch);
    const auto field = [&](const char* name, const char* detail, const char* label, const char* value) {
        RecordingEditDialog form(name, detail, label, value, 96, {});
        audit.capture(name, form);
    };
    field("Normalize clip peaks", "Set a peak target for each selected clip, measured after its envelope and fades.", "Peak (dB)", "-1");
    field("Repeat Clip", "Place copies end to end after the selected clip.", "Additional copies", "3");
    field("Follow tempo", "Set the length of one repeat in quarter-note beats. Playback speed and pitch follow tempo.", "Beats", "4");
    field("Slice at transients", "Split the clip at detected attacks, leaving the source audio intact.", "Sensitivity", "50");
    field("Comp transition", "Set the join between two selected comp clips.", "Crossfade (ms)", "15");
    const auto timing = [&](const char* name, const char* title, const char* description, juce::StringArray references) {
        RecordingEditDialog form(title, description, "Strength (%)", "75", 3, "0123456789");
        form.addTimingChoices(references);
        audit.capture(name, form);
    };
    timing("Quantize linked tracks", "Quantize linked tracks",
           "Use the selected clip's timing to quantize matching clips together.", {});
    const auto* audio = "Move detected audio hits toward the selected timing grid.";
    timing("Quantize audio", "Quantize audio", audio, {});
    timing("Match groove", "Match groove", audio, {"2. Instrument 1"});
    timing("Match groove - MIDI", "Match groove", "Move MIDI notes toward the reference track's timing.", {"1. Audio 1"});
    for (auto title : {"Edit marker", "Add marker", "Rename track", "Rename clip", "New track folder"})
        field(title, "Apply a setting to the selected material.", "Name", "Chorus");

    const auto prompt = [&](const char* title, const char* label, const char* value) {
        field(title, "Apply a setting to the selected material.", label, value);
    };
    prompt("Transpose audio", "Semitones (-24 to +24)", "0");
    prompt("Transpose pattern", "Semitones (-24 to +24)", "0");
    prompt("Pitch correction", "Strength (%)", "75");
    prompt("Save editing view", "View name", "Vocals");
    prompt("Rename take", "Take name", "Take 2");
    prompt("Rename pattern", "Clip name", "Melody");
    prompt("Rename selected tracks", "Name prefix", "Vocals");
    prompt("Rename track folder", "Folder name", "Guitars");
    prompt("Save current comp version", "Comp version name", "Version 1");
    for (auto name : {"Rename current alternative", "Duplicate current alternative", "New empty alternative"})
        prompt(name, "Alternative name", "Alt 1");

    juce::ThreadPool worker(1);
    AudioPreviewPane preview(worker, 48000);
    juce::FileBrowserComponent files(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                     audit.folder, nullptr, &preview);
    juce::FileChooserDialogBox chooser("Open audio", {}, files, true, panel);
    chooser.setSize(760, 480);
    audit.capture("Open Audio with Preview", chooser);
}

void instruments(DialogAudit& audit)
{
    SynthView synth({}, false, std::make_shared<bool>(false));
    audit.capture("Analog Synth", synth);
    GuitarRigView rig({});
    audit.capture("Legacy Guitar Rig", rig);
    PatchMacroView macros({});
    audit.capture("Patch Macros", macros);
    SamplerView sampler({}, {}, true);
    audit.capture("Sampler", sampler);
    SamplerKeyboardView keyboard({});
    audit.capture("Sampler Keyboard Map", keyboard);
    SamplerPadView pad({});
    audit.capture("Drum Pads", pad);
    SoundLibraryView library({}, 120);
    audit.capture("Sound and Loop Library", library);
    DrumPadsView grooves(4.0);
    audit.capture("Drum Pads and Grooves", grooves);
    DrumStepsView steps(DrumSteps{});
    audit.capture("Drum Step Sequencer", steps);
    DrummerRegionView region(DrummerRegion{});
    audit.capture("Edit Drummer Region", region);
}
}

void captureMidi(DialogAudit& audit)
{
    const auto& project = audit.project;
    const auto& pattern = *project.midiClips.front().pattern;
    const RhythmTracks tracks {{project.tracks[1].id, project.tracks[1].name}};
    AutoBassView bass(tracks, {}, tracks);
    audit.capture("Auto Bass", bass);
    AutoPianoView piano({}, tracks);
    audit.capture("Auto Piano", piano);
    DrummerView drummer({}, 8, tracks);
    audit.capture("Auto Drummer", drummer);
    MidiEventListView list(pattern, 0);
    audit.capture("MIDI Event List", list);
    NoteTransformView transform(pattern, {0, 1}, .25);
    audit.capture("Transform Notes", transform);
    ChordDetectionView detect({{project.tracks[0].id, "Audio 1"}}, project.tracks[0].id, project.range, {});
    audit.capture("Detect Chords from Audio", detect);
    ChordForm chord(ChordEvent{});
    audit.capture("Chord", chord);
    OverrideSectionForm section(TempoChange{}, {}, 120, 8);
    audit.capture("Section Overrides", section);
    GuitarHarmonyView guitar;
    audit.capture("Guitar Harmony", guitar);
    MuseIdeasView muse;
    muse.setSize(720, 560);
    audit.capture("Muse", muse);
    ClipLauncherView launcher(project);
    audit.capture("Clip Launcher", launcher);
    SceneLauncherView scenes(project);
    audit.capture("Scene Launcher", scenes);
    SongSectionsView sections(project);
    audit.capture("Song Sections", sections);
    AutoLooperView looper;
    looper.setTiming(120, {}, true, 2, 1, 1);
    audit.capture("Auto Looper", looper);
    instruments(audit);
    prompts(audit);
}
}
