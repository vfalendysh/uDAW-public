# Getting started

[Documentation index](../README.md#documentation)

## Record your first take

Use a new, disposable project for this walkthrough. Keep the Windows package together. Open **uDAW.exe** and save the project outside the app folder.

1. **Choose your devices.** Complete **Initial Setup**. Open **Edit → Settings → Playback** to choose the output you are listening to. Under **Recording**, enable your interface. If you use ASIO, select the same driver for playback and recording.
2. **Create the track.** Choose **File → New**, then **Track → Add track → Audio track** if the project has no audio track. Click the track gear and open **Recording Input**. For one guitar cable, choose **Mono** and the input where it is plugged in.
3. **Check your level.** Arm the track and play the loudest part. Look for a moving input meter with room below overload. Adjust the interface input gain. To hear software effects, use headphones and enable **Monitor when armed**. Turn off direct monitoring on the interface if you hear a doubled signal.
4. **Record.** Set the playhead, click the round **Record** button and play a few bars. Press **Stop**. A waveform should appear. Disarm the track, place the playhead at the start and press **Space** to listen.
5. **Try an edit.** Select the clip, move the playhead inside it and choose **Edit → Split at playhead**. Use **Ctrl+Z** to put the two pieces back together. To hear an effect, expand the track, click **+** beside **Inserts** and search for **uDAW Bloom Reverb**. Compare with the insert bypassed.
6. **Save and reopen.** Press **Ctrl+S** and name the project. Keep audio copying enabled. Open **File → Open recent → Project browser**, select the saved session and play it back. If you move it to another disk, move the whole folder with `Project.udaw` and `Audio`.
7. **Export.** Choose **File → Export → Mix**. Use stereo WAV at the project rate for a first render. Choose a destination you can find, wait for export to finish and play the WAV in a separate player. It should contain the sound you just heard.

**No interface connected?** Drop a local WAV onto the arrangement, press **Space** and continue from step 5. If a meter stays still, use [Troubleshooting](troubleshooting.md).

## Find the next tool

[Edit audio and read tabs](recording-and-editing.md) · [Write MIDI and use Muse](midi-and-arrangement.md) · [Mix tracks](mixing-and-effects.md) · [Browse plug-in editors online](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/docs/plugins/README.md) · [Save and export](projects-and-export.md) · [Keyboard shortcuts](performance-and-settings.md#keyboard-shortcuts)

## Launch and choose a workspace

![Initial Setup with input and output choices](images/setup.png)

*Select the interface you plugged into. The device names on your computer will differ.*

![New project dialog with the project name and save location](images/new-project.png)

*Give your project a name and choose a writable location outside the app folder.*

uDAW is an open-source Windows audio workstation built with C++20 and JUCE. It reopens your last project at launch by default. Use **Edit → Settings** to turn off **Open last project at startup** and start with an empty session instead.

On the first launch, **Initial Setup** lets you choose a workspace, enter an optional artist or author name for future projects, and select your default recording input and playback device. Check **Start a new project after setup** to open New Project when you save. Choose **File → Set up workspace and audio devices** to revisit those choices.

The startup screen shows progress while restoring the last project. When you open a project from the editor, a loading card shows audio progress and the current loading stage. If a saved project stalls while restoring plug-ins, try **File → Open without plug-ins** or launch with `--safe-start` to reopen it with effects bypassed.

Use **File → Choose workspace folder** to choose the default folder for your work. Choose `uDAW` under your user folder, `Documents/uDAW`, or a custom folder. **Apply** creates folders for projects, templates, patches, presets, impulse responses, NAM captures, samples, loops, exports, and `Plugins/Inserts` for your own VST3 bundles. Existing projects, patches, and loops stay in their original locations.

Choose **File → New** or press **Ctrl+N**. Enter a project name and choose a parent folder. Under **Project type**, **Empty Project** starts with no tracks, **Recording Session** adds an audio track, and **MIDI Project** adds an FM Keys instrument track. Set the tempo, time signature, and audio format in **General**. Add song information and the project memo in **Metadata**. Click **Create** to save and open the project.

## Start Hub and first lesson

![Start Hub with project and practice options](images/start-hub.png)

*Use the Start Hub to begin a project or try the guided first session.*

Choose **File → Start hub** to reach recent projects, **New Project**, **New from Template**, playback settings and any available recovery snapshot. Launch `uDAW.exe --start-hub` to open the hub at startup, after the usual project restore and recovery offer. First-run setup still runs when needed. Use **File → Start hub** after creating a project if you choose to do that during setup.

Choose **First lesson** to import a short built-in drum loop, play it through the current audio device, split it at the practice playhead and export a temporary WAV. Use **Tab** and **Shift+Tab** to move between controls, **Enter** to press the focused button and the arrow keys to move the focused playhead. **Restart lesson** starts with fresh practice material. **Cancel** returns to the hub, and **Esc** closes it. The lesson has its own practice session and removes its source and export when you leave. Your open project stays in place.

## Import your first audio

Choose **File → Import → Audio** or drop mono or stereo audio files onto the window. uDAW reads WAV, FLAC, AIFF, MP3, AAC/M4A, Ogg Vorbis, and Opus. Each import adds one track at the playhead. Drag the bottom edge of a track header to resize it, or choose Compact, Standard, or Expanded under **Track → Track size**. Use **All track sizes** in View or in the track-header menu for the whole arrangement. **Tone**, **Reverb**, **Comp.**, and input routing appear one row at a time as space allows. You can also double-click a header or lane to expand or collapse it. Select a track and press **F2** to rename it.

In the Import Audio, Append Audio, and Replace Clip Audio dialogs, select a file and click **Preview** to hear up to its first 20 seconds. Changing the selection or closing the dialog stops playback.

## Playback and navigation

The centered transport shows rewind, fast-forward, stop, play/pause, and record alongside bar/beat, elapsed time, and BPM. Click the BPM value to enter it directly, or use its up/down arrows. **Space** plays or pauses. **Stop** returns to the beginning. Rewind, fast-forward, **Left**, and **Right** jump one bar at the current tempo and time signature. The arrow beside the metronome opens the time-signature menu. Switch on **Snap** to align clip moves and trims to bar lines or **1/2**, **1/4**, **1/8**, or **1/16** notes. **Ctrl+mouse wheel** zooms horizontally. Use **F11** or **View → Full screen** for full-screen mode. In **Edit → Settings**, you can move the transport to the bottom and show elapsed time beside bar numbers on the ruler.

Use **Edit / Settings / General / Show grid lines over tracks** to draw the grid in front of clips and the Master waveform. Uncheck it to draw the grid behind them. The floppy-disk icon at the far left of the transport turns green when the project has unsaved changes. Click it to save. **Show memory and CPU usage** controls the readout beside the save icon.
