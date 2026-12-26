# Projects and export

[Documentation index](../README.md#documentation)

## Save, open, and relink

![Save dialog for the First take project](images/save.png)

*Keep the project folder together so that the audio travels with the project.*

![Project Browser showing the saved First take project](images/browser.png)

*Select the project and check its location before opening it again.*

**Keep the entire project folder together.** Large instrument and effect settings, including Vocal Slicer recordings, live in the project's `Audio` folder as `.udawstate` files. These files belong to the project even when you link imported audio. Unchanged settings share a file across edits. A previous save or milestone may still need an older file. Use portable export to move the project. If a file is missing or damaged, restore the named file from a backup of the project.

Projects with these files require a uDAW build that supports project format 71. Earlier inline saves still open. Keep a copy before sharing with someone on an older build.

Use **File → Save** or **Ctrl+S** and enter a project folder name in the Save dialog. uDAW creates the folder if needed, writes `Project.udaw`, and collects audio in its `Audio` subfolder. Copies of unchanged source files retain their original bytes, format, and filename where available. New takes are WAVs at the project's recording rate and bit depth. Turn off **Copy audio files to the project folder** to link imports to their original paths. Existing project copies and recorded takes stay in the project folder. Use **File → Save as** or **Ctrl+Shift+S** to collect audio, edit history, and milestones in a different folder and continue editing there.
Choose **File → Open** or **Ctrl+O** and select the `Project.udaw` file to resume editing. If audio is missing, choose a folder that contains the files with their original names. uDAW searches that folder and its subfolders and asks for a more specific location if several files share the name. Save after relinking to keep the new paths. **File → Open recent** lists up to ten projects you've opened or saved. uDAW prompts before closing or opening another project when you have unsaved edits.

Choose **File → Open recent → Project browser** to see saved projects beyond the ten recent entries. On first open the browser checks your workspace’s Projects folder and its immediate subfolders. **Browse Folder** changes the folder being searched. The browser also includes your recent projects and shows each project file once.

In the project save dialog, double-click a folder to open it. Select a folder and press **F2** or click **Rename folder…** to rename it.

## Import selected tracks

Choose **File > Import > Selected tracks from uDAW project** and open a saved native project. The current project stays open. Select source tracks with Shift or Ctrl, then review the media, automation and dependencies. For an external reference, choose **Include source track**, **Map to existing track** when the destination has a compatible bus or sidechain channel, or **Skip**. The dependency list updates as you include tracks. The report lists cleared references and other contributors left out of imported buses.

Choose whether to reuse the destination's shared reverb and delay, import Clip Launcher cells, or allocate unused VCA slots for imported memberships. Master processing, project tempo, hardware inputs, monitoring, cue routing and MIDI Learn bindings stay with their original project. Imported audio and automation keep their positions in seconds. MIDI keeps its position in beats and follows the destination tempo. Import preserves saved device settings and automation, including unavailable slots. Host Macros and modulation map to the imported controls. Assignments that would change existing destination controls are skipped.

Click **Import** to add the tracks in one Undo step. Save or make a portable copy to collect their audio into the destination. The source project and its files remain where they are. Cancel discards the import draft. If a legacy source predates saved track identities, open and save it in the current uDAW before importing.

## History, recovery, and milestones

Right-click an edit or milestone in **Project History** and choose **Save copy from here…** to save a separate project at that point while keeping the current project open.

Saving a project stores its track heights, timeline zoom and scroll position, selection, playhead, and recent undo and redo history. Open **File / Project Settings** to edit the project memo or clear both history stacks. Click **Apply**, then save the project to keep those changes.

Open **View → Project history**. In **Edit History**, select a retained state and click **Jump to Edit**, or double-click the row. The current state is marked in the list. Select a row for the affected track or clip and changed controls. Gain, pan, and tempo entries include both values. The undo stack retains up to 32 steps. In **Milestones**, save a named version with an optional note. A milestone captures the current session, including unsaved edits. Restoring one first saves your current session as a **Before restoring** milestone and opens the selected version as your working session. Save the project to keep working from that version on reopen. Milestones share the project's Audio folder, and linked inputs used by a milestone are copied there. A portable copy collects the audio, retained edit history, and named milestones. When moving a project manually, keep the `.milestones` folder together with the project file and `Audio` folder.

uDAW takes recovery snapshots about every 15 seconds while the transport is idle and the project has unsaved edits. It offers the snapshot at launch or through **File → Open recent → Recover autosave**. Manual saves retain the original names of newly copied WAVs where possible and append a number when a filename is already in use.

## Portable projects

Use **File → Save a portable copy** to make a ZIP containing the project, audio, samples, retained history, milestones, and project-local Looper takes. Extract the ZIP and open `Project.udaw`. Install any external plug-ins the project uses on the destination computer. Their saved settings travel with the project.

## Export a mix

![Export Mix format page set to 24-bit WAV at 48 kHz](images/export.png)

*Match the sample rate to your project. Choose a destination you can find, then listen to the exported WAV in a separate player.*

Use **File → Export → Mix** to render stereo WAV, FLAC, MP3, AIFF, or Ogg Vorbis. The **Format** tab shows the sample rates and encoding options for the selected format. WAV offers 16- and 24-bit PCM or 32-bit float, and AIFF and FLAC offer 16- and 24-bit audio. MP3 uses Windows Media Foundation at 320 kbps and 44.1 or 48 kHz. Ogg Vorbis offers several variable-bit-rate quality settings. Mix and stem exports show progress and can be cancelled.

Set reusable song tags under **Settings → Metadata**. The New Project wizard starts with these values. When creating a project from a template, the template supplies its filled tags and your defaults fill any blanks.

Set the song title, artist or author, album, year, track number, genre, version, and comments in **File → Project settings → Metadata**. The export dialog pre-fills these fields on its **Metadata** tab. Clear **Use project metadata** to edit the tags for that export. Project memos are separate from the exported comments. Ogg Vorbis includes the version in its Comment tag.

## Selected paths

Select audio or instrument tracks and a ruler or track range. Choose **File > Export > Selected paths** to print each selected channel's inserts, automation, fader and balance to one aligned stereo result. The dry range bounce remains available for audio before channel processing.

Enable **Include output groups** to process selected channels through their group output and **Include send buses** to feed their auxiliary buses at the saved pre-fader, post-fader or post-pan taps. **Include shared reverb and delay returns** includes returns fed by the selected program channels and included buses. A sidechain can still listen to other members of a shared bus while the audible render contains only selected channels. Group and Master effects that respond to a sum process the selected program mix.

Enable **Include effect tails** to extend the result beyond the selection while effects decay. The render stops reading new clip material at the selection end. Use **Mute source tracks** to mute the whole source tracks as part of the same Undo step as the new track. The rendered track feeds the live Master with its sends off. When you keep the sources playing, the result starts muted so the render and original returns play separately until you choose to mix them. For a file that includes the Master chain and fader, choose **WAV with Master processing**. It saves a 32-bit float WAV at the project working rate. Press Escape during rendering to cancel.

## Export stems and MIDI

Use **File → Export → WAV stems** for aligned stereo files for individual tracks over the whole project or ruler selection. Track gain, pan, and effects carry into stems. Master processing and shared returns belong to the mix export. Use **Export track → MIDI** on an instrument track to export its notes and controller data.

## DAWproject interchange

Use **File → Import → DAWproject** or **File → Open** to read a `.dawproject`. The review shows what uDAW can open and lists identified conversions and omissions. **Continue** proceeds to the usual save prompt if the current project has unsaved changes. **Cancel** leaves the project and its recovery snapshot in place. After opening the exchange, use **File → Save** to create a native project. See [Migrating Cubase projects](cubase-migration.md) for the audio, MIDI and fallback workflows. Choose **File → Export → DAWproject** to share the editable arrangement with another DAW. Exports include embedded audio, clip positions and trims, linear fades, MIDI notes and channel controller events, tempo and meter, markers, groups, basic mixer settings, volume and pan automation, and supported song metadata.

Import retains VST3 slots and embedded standard presets. Load the corresponding installed plug-in from **Inserts** or the instrument control in **Track settings**. Load a native project's inserts before exporting if they have never been exchanged. The report lists conversions and omissions, including launcher scenes, unsupported plug-in formats, proprietary instruments and effects, and audio warps that need to be rendered. Imported audio is collected when you save the new native project. Use **Export → WAV stems** when the destination needs the sound of an effect or instrument that cannot be exchanged.

## AAF, OpenTimelineIO, and Ardour sessions

Use **File → Import** or **File → Open** to review an AAF (`.aaf`), OpenTimelineIO (`.otio`), or Ardour session (`.ardour`) before opening it. Use **File → Export** and select the matching format to send an editable audio timeline. The formats exchange audio tracks, clip placement, source trims, and mono or stereo audio. Use DAWproject for MIDI, supported plug-in data, tempo, and automation. The export report identifies omissions such as clip fades, audio loops, and compound clips.

These three formats use the project exchange helper bundled with uDAW. It runs with Python 3.11 or later on your PATH. Set `UDAW_PROJECT_EXCHANGE_PYTHON` to the full path to a specific Python interpreter if you use more than one. For AAF, install `pyaaf2` into that interpreter with `python -m pip install pyaaf2`.

- **AAF** embeds PCM audio on export and reads supported embedded or locally linked audio. Muted clips export as gaps.
- **OpenTimelineIO** stores the edit in the `.otio` file. Keep its adjacent audio folder alongside it. Overlapping audio is split into additional tracks on export.
- **Ardour** reads audio playlists with interleaved media and audio-time edits. Export to a dedicated session folder named after the session and keep its `interchange` directory with the `.ardour` file. Bounce split stereo, beat-locked regions, and mixed-rate audio to a common sample rate before exchange.
