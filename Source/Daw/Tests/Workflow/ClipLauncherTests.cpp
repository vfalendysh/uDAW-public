#include "WorkflowCases.h"
#include "../../ClipLauncher.h"

#include <iostream>

namespace workflow_tests
{
int exerciseClipLauncher(const juce::File& root)
{
    const auto fail = [](const char* step) {
        std::cerr << "Clip launcher: " << step << std::endl;
        return 2990;
    };
    Session session;
    auto audio = std::make_shared<AudioSource>();
    audio->name = "Launcher texture";
    audio->rate = rate;
    audio->samples.setSize(2, 4800);
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(0), 0.3f, 4800);
    juce::FloatVectorOperations::fill(audio->samples.getWritePointer(1), -0.2f, 4800);
    Session::buildPeaks(*audio);
    Clip trimmed {audio, 0, 0.015, 0.065};
    trimmed.fadeIn = 0.011;
    trimmed.fadeInOffset = 0.004;
    trimmed.fadeInShape = FadeShape::smooth;
    trimmed.fadeOut = 0.014;
    trimmed.fadeOutOffset = 0.006;
    trimmed.fadeOutShape = FadeShape::fastStart;
    trimmed.gain = 0.8f;
    trimmed.invertedPolarity = true;
    trimmed.loop = AudioLoop{0.005, 0.075, 0.25};
    trimmed.gainEnvelope = {{0, 0.75f}, {0.025, 1.25f}};
    int audioIndex = -1;
    if (session.pasteClip(trimmed, 0, 2, audioIndex).isNotEmpty() || session.addTrack({}, true) != 1)
        return fail("could not stage source tracks");
    const auto tracks = session.arrangement().tracks;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 0.25, 60, 100, 1}, {0.75, 0.25, 67, 96, 1}};
    pattern->controls = {{0.5, 0xb0, 1, 35}};
    pattern->beats = 1;
    const MidiClip note {juce::Uuid(), tracks[1].id, "Launcher notes", 2.5, 1, std::move(pattern)};
    if (!session.putMidiClip(note)) return fail("could not stage a MIDI clip");
    session.setMarker({"Verse", 1, 2});

    const auto older = root.getChildFile("Legacy section launcher").getChildFile("Sections.mydaw");
    Session reopenedOlder;
    if (session.saveProject(older, true).isNotEmpty() || reopenedOlder.openProject(older).isNotEmpty())
        return fail("could not open the project without a clip grid");
    const auto section = reopenedOlder.arrangement();
    if (section.clipLauncher || section.markers.size() != 1 || section.markers.front().name != "Verse" ||
        section.markers.front().time != 1 || section.markers.front().end != 2)
        return fail("a project without a grid lost its named section");

    juce::Uuid first, second;
    if (session.addLauncherScene("Verse texture", session.revision(), first).isNotEmpty() ||
        session.addLauncherScene("Chorus", session.revision(), second).isNotEmpty() || first == second ||
        session.putLauncherClip(first, tracks[0].id, audioIndex, session.revision()).isNotEmpty() ||
        session.putLauncherClip(first, tracks[1].id, note.id, session.revision()).isNotEmpty() ||
        session.putLauncherClip(second, tracks[0].id, audioIndex, session.revision()).isNotEmpty())
        return fail("could not create and reuse launcher sources");
    const auto grid = session.arrangement().clipLauncher;
    const auto* verse = studio::findLauncherScene(*grid, first);
    const auto* chorus = studio::findLauncherScene(*grid, second);
    if (!verse || !chorus || grid->sources.size() != 2 || verse->cells.size() != 2 || chorus->cells.size() != 1)
        return fail("the grid did not reuse a matching audio slice");
    const auto audioCell = *studio::findLauncherCell(*verse, tracks[0].id);
    const auto midiCell = *studio::findLauncherCell(*verse, tracks[1].id);
    if (audioCell.source != chorus->cells.front().source || audioCell.id == midiCell.id)
        return fail("source identities and cell identities were not independent");
    const auto beforeRejection = session.revision();
    if (session.putLauncherClip(first, tracks[0].id, note.id, beforeRejection).isEmpty() ||
        session.putLauncherClip(first, tracks[1].id, audioIndex, beforeRejection).isEmpty() ||
        session.putLauncherClip(first, tracks[0].id, audioIndex, beforeRejection + 1).isEmpty() ||
        session.revision() != beforeRejection)
        return fail("an incompatible or stale drop changed the project");

    if (session.editLauncherScene(first, Session::LauncherSceneEdit::rename, "Renamed scene", session.revision()).isNotEmpty() ||
        session.editLauncherScene(second, Session::LauncherSceneEdit::earlier, {}, session.revision()).isNotEmpty() ||
        session.editLauncherCell(first, tracks[0].id, "Layer texture", false, false, session.revision()).isNotEmpty())
        return fail("scene or cell editing failed");
    const auto edited = session.arrangement().clipLauncher;
    if (edited->scenes.front().id != second || edited->scenes.back().id != first || edited->scenes.back().name != "Renamed scene")
        return fail("renaming or reordering changed scene identity");
    const auto* renamed = studio::findLauncherCell(edited->scenes.back(), tracks[0].id);
    if (!renamed || renamed->id != audioCell.id || renamed->source != audioCell.source || renamed->loop ||
        renamed->name != "Layer texture" || !session.undo() || !session.redo())
        return fail("cell identity or undo and redo did not survive editing");

    for (const auto lock : {EditLock::position, EditLock::all})
    {
        if (!session.setTrackEditLocks({tracks[0].id}, lock)) return fail("could not lock the target track");
        const auto locked = session.revision();
        if (session.putLauncherClip(first, tracks[0].id, audioIndex, locked).isEmpty() ||
            session.editLauncherCell(first, tracks[0].id, "Locked", false, false, locked).isEmpty() ||
            session.editLauncherCell(first, tracks[0].id, {}, false, true, locked).isEmpty() ||
            session.editLauncherScene(first, Session::LauncherSceneEdit::remove, {}, locked).isEmpty() ||
            session.revision() != locked || !session.undo() || session.arrangement().clipLauncher != edited)
            return fail("a track lock did not protect its launcher cells");
    }
    bool insertsNeedReload = false;
    if (session.splitStereoTrack(0, false, insertsNeedReload).isNotEmpty())
        return fail("could not replace the stereo track");
    const auto replaced = session.arrangement().clipLauncher;
    if (studio::findLauncherCell(*studio::findLauncherScene(*replaced, first), tracks[0].id) ||
        studio::findLauncherCell(*studio::findLauncherScene(*replaced, second), tracks[0].id) ||
        replaced->sources.size() != 1 || !session.undo() || session.arrangement().clipLauncher != edited)
        return fail("stereo replacement left a stale target or did not restore it on undo");
    if (!session.removeTracks({tracks[0].id, tracks[1].id}))
        return fail("could not exercise batch track deletion");
    const auto removed = session.arrangement().clipLauncher;
    if (!removed->sources.empty() ||
        std::any_of(removed->scenes.begin(), removed->scenes.end(), [](const auto& scene) { return !scene.cells.empty(); }) ||
        !session.undo() || session.arrangement().clipLauncher != edited)
        return fail("batch track deletion left launcher cells or could not restore them");

    if (!session.editMidiClips({}, {note.id}, session.revision())) return fail("could not remove the timeline MIDI source");
    session.remove(audioIndex);
    const auto snapshot = session.arrangement();
    if (!snapshot.clips.empty() || !snapshot.midiClips.empty()) return fail("the timeline sources are still present");

    const auto project = root.getChildFile("Portable clip launcher").getChildFile("Launcher.mydaw");
    if (session.saveProject(project, true).isNotEmpty()) return fail("portable save did not collect the launcher-only audio");
    const auto collected = Session::projectAudioFiles(project);
    if (collected.size() != 1 || !collected.contains(audio->id) || !collected.at(audio->id).existsAsFile())
        return fail("launcher-only audio is missing from the portable Audio folder");
    Session reopened;
    ProjectLoadInfo info;
    if (reopened.openProject(project, &info).isNotEmpty() || !reopened.arrangement().clipLauncher)
        return fail("the saved launcher could not reopen");
    const auto restored = reopened.arrangement().clipLauncher;
    const auto* restoredVerse = studio::findLauncherScene(*restored, first);
    if (!restoredVerse || restored->scenes.front().id != second || restoredVerse->name != "Renamed scene")
        return fail("scene order or names did not reopen");
    const auto* restoredAudio = studio::findLauncherCell(*restoredVerse, tracks[0].id);
    const auto* restoredMidi = studio::findLauncherCell(*restoredVerse, tracks[1].id);
    if (!restoredAudio || !restoredMidi || restoredAudio->id != audioCell.id || restoredMidi->id != midiCell.id ||
        restoredAudio->loop || restoredAudio->name != "Layer texture")
        return fail("cell names, mode, or identity did not reopen");
    const auto* audioSource = studio::findLauncherSource(*restored, *restoredAudio);
    const auto* midiSource = studio::findLauncherSource(*restored, *restoredMidi);
    const auto* audioClip = audioSource ? std::get_if<studio::LauncherAudio>(audioSource) : nullptr;
    const auto* midiClip = midiSource ? std::get_if<MidiClip>(midiSource) : nullptr;
    if (!audioClip || !audioClip->clip.source || audioClip->clip.in != trimmed.in || audioClip->clip.out != trimmed.out ||
        audioClip->clip.fadeIn != trimmed.fadeIn || audioClip->clip.fadeOut != trimmed.fadeOut ||
        audioClip->clip.fadeInOffset != trimmed.fadeInOffset || audioClip->clip.fadeOutOffset != trimmed.fadeOutOffset ||
        audioClip->clip.fadeInShape != trimmed.fadeInShape || audioClip->clip.fadeOutShape != trimmed.fadeOutShape ||
        audioClip->clip.gain != trimmed.gain || audioClip->clip.invertedPolarity != trimmed.invertedPolarity ||
        audioClip->clip.loop != trimmed.loop || audioClip->clip.gainEnvelope != trimmed.gainEnvelope ||
        audioClip->clip.source->id != audio->id ||
        !midiClip || !midiClip->pattern || midiClip->pattern->notes != note.pattern->notes ||
        midiClip->pattern->controls != note.pattern->controls || info.historyIncomplete)
        return fail("source slices or notes were not independent and durable");

    if (!collected.at(audio->id).deleteFile()) return fail("could not remove the launcher-only test asset");
    Session missing;
    if (missing.openProject(project).isNotEmpty() || !missing.arrangement().clipLauncher)
        return fail("missing launcher-only media blocked the project from opening");
    const auto unlinked = missing.arrangement().clipLauncher;
    const auto* missingVerse = studio::findLauncherScene(*unlinked, first);
    const auto* missingAudio = missingVerse ? studio::findLauncherCell(*missingVerse, tracks[0].id) : nullptr;
    const auto* stillMidi = missingVerse ? studio::findLauncherCell(*missingVerse, tracks[1].id) : nullptr;
    const auto* unavailable = missingAudio ? studio::findLauncherSource(*unlinked, *missingAudio) : nullptr;
    const auto* playable = stillMidi ? studio::findLauncherSource(*unlinked, *stillMidi) : nullptr;
    if (!missingAudio || missingAudio->id != audioCell.id || !unavailable || !playable ||
        studio::launcherSourceAvailable(*unavailable) || !studio::launcherSourceAvailable(*playable))
        return fail("missing audio did not stay disabled while MIDI remained available");

    const auto rejectMalformed = [&](const auto& corrupt) {
        auto manifest = juce::JSON::parse(project);
        auto* launcher = manifest.getProperty("clipLauncher", {}).getDynamicObject();
        if (!launcher) return false;
        const auto* sources = launcher->getProperty("sources").getArray();
        if (!sources) return false;
        juce::DynamicObject* settings = nullptr;
        for (const auto& source : *sources)
            if (auto* row = source.getProperty("audio", {}).getDynamicObject()) settings = row;
        if (!settings) return false;
        corrupt(*settings);
        const auto invalid = project.getSiblingFile("Invalid launcher.mydaw");
        PreparedProject prepared;
        return invalid.replaceWithText(juce::JSON::toString(manifest)) &&
               Session::prepareProject(invalid, prepared).containsIgnoreCase("invalid clip launcher data");
    };
    if (!rejectMalformed([](auto& row) { row.getProperty("loop").getDynamicObject()->setProperty("end", 0.15); }) ||
        !rejectMalformed([](auto& row) { row.setProperty("fadeInShape", 99); }) ||
        !rejectMalformed([](auto& row) {
            row.setProperty("gainEnvelope", juce::Array<juce::var>{juce::Array<juce::var>{0.0, 4.001}});
        }))
        return fail("unavailable media allowed an invalid loop, fade shape, or gain envelope");
    return 0;
}
}
