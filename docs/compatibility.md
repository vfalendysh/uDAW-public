# Workflow and hardware reference

[Documentation index](../README.md#documentation)

For Windows controller and display checks, see [Control surfaces and workspace scale](control-surface-and-scaling.md).

## Recording and production workflows

This guide lists the project, recording, editing, and export features available in uDAW.

### Projects and transport

- **Blank project setup**. **Covered** by the New Project dialog with 16-bit PCM, 24-bit PCM, and 32-bit float recording. Project Settings can change the format for future takes and keeps working, recording, and export sample rates independent.
- **Project starters and templates**. **File → New** offers Empty Project, Recording Session with the default audio input, and MIDI Project with FM Keys. **File → Save as template** and **New from template** keep track, instrument, and mixer settings and collect their audio.
- **Project library**. **File → Open recent → Project browser** lists recent projects and can browse a folder. It sorts by name or modification time, shows project details, renames the displayed project, and makes a portable duplicate.
- **Save and recovery**. uDAW supports manual save, idle recovery snapshots, independent workspace restore, and optional **Save after each take**. If the current project file fails to open, uDAW can offer the previous save. That recovery uses the project's existing Audio folder.
- **Portable projects**. **File → Save a portable copy** creates one ZIP with the project, its audio and samples, retained edit history, named milestones, and project-local Looper takes. Extract the ZIP into its own folder and open `Project.udaw`. Install any third-party plug-ins the project uses on the destination computer. The archive includes their saved settings.
- **Transport**. **Covered** by play, pause, stop, record, loop, punch, bar jumps, and hold-to-seek on the transport arrows.
- **Snap and markers**. **Covered** by snap subdivisions, marker add/rename/remove/jump, and direct point-marker movement on the ruler. Marker dragging follows the snap setting. Named song sections retain their existing move command.
- **Metronome**. The transport arrow beside the click selects meter, sound, level, and output. Playback click and count-in can go to a second stereo pair when enabled in **Edit → Settings → Playback**. The click stays out of exports.

### Recording and mixing

- **Multitrack and stereo capture** supports up to 64 arrangement tracks and simultaneous recording from mono inputs and adjacent stereo pairs.
- **Input monitoring** supports armed-track software monitoring through the full mixer, optional printed input effects, and a recording offset. Hardware direct monitoring is managed on the audio interface.
- **Mixer controls and metering** include gain, pan, mute, and solo in the arrangement and mixer. There is a Master waveform and a separate **View → Level meters** window.
- **EQ and dynamics** include track and Master EQ, VST3 inserts, and Quick Comp, compressor, limiter, gate, and bypass modes under **Track Settings → Dynamics**.
- **Shared effects sends**. **Covered** by independent reverb and tempo-synced delay sends with Master returns.
- **Monitor and record through effects** with Peak Cap or Soft Drive in Track Settings. Monitoring can use the selected effect while the take stays dry. **Print FX to recording** applies it to new takes, while VST3 and track effects continue to process playback and mixdown.
- **Reusable effects presets** store shareable named VST3 chains under **Track Settings → Presets**, with insert order, bypass, and saved state.
- **Instrument tuner** can be opened with the tuning-fork button beside Mixer or **Tools → Performance tools → Tuner**. It uses the selected track's assigned input. It shows the note and cents for chromatic, guitar, bass, and alternate tunings, with flat tuning and adjustable A4. The ten icons above the plot select the display. Hover over an icon for its name. The tuner remembers the selection.

### Editing and instruments

- **Audio regions**. uDAW moves, trims, splits, imports, repeats, copies, and deletes clips, with fades, crossfades, and ripple editing. **Repeat Clip** places a chosen number of shared-source copies end to end in one undoable edit.
- **Pitch-preserving stretch**. Choose **Time Stretch** on an audio clip and enter its new duration in seconds or bars, or enter the source BPM to match the project. The stretch renders an undoable audio asset and supports 50% to 200% duration. [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)
- **MIDI and piano roll**. uDAW records and imports MIDI, edits note timing and velocity in the whole-track piano roll, quantizes, repeats patterns, and splits a pattern at the playhead with **S** or its clip menu.
- **Synth and audio conversion**. **Track → Add track → Synth track** creates an instrument with a four-bar tone at the playhead. **Track Settings → Edit** previews waveform, pitch, and layer changes during playback. The synth includes subtractive and FM engines, with FM Bell and FM Keys presets. Keyboard and piano-roll input are optional. uDAW can bounce instrument tracks to audio.
- **Rhythm loop browser**. **Track → Rhythm loops** previews five original drum styles with tempo tags and one-, two-, or four-bar lengths. Place a stereo audio loop at the playhead using the project tempo and meter or the preset tempo.

### External hardware prototype

The hardware insert has deterministic synthetic loopback coverage. A physical interface is still required to verify driver-reported rate and buffer against the measured round trip, repeatability across buffer changes, stereo pair isolation, loss of the input cable or interface, and alignment of an exported print against a dry transient. Record the driver and interface, actual rate and buffer, send and return mappings, measured delay, and sample offset of the printed transient. Repeat with the separate monitor and cue pairs active. Allow one sample for alignment in the fixed-latency synthetic test and record measured drift and repeatability for the physical device.

### Export and software integration

- **Stereo mixdown** exports WAV, FLAC, and MP3 with a progress bar and cancellation.
- **Individual track and stem export**. **File → Export → WAV stems** or **Export track → WAV** in the track menu renders aligned stereo files for the whole project or the ruler selection. Stems include track gain, pan and effects. Track mute and solo are ignored for stem export, clip mute is respected, and Master processing and shared returns stay with the mixdown. **Export track → MIDI** exports the selected instrument track over the same range choices.
- **Control-surface protocol**. **Edit → MIDI control** offers MIDI Learn and Eight-fader surface mode. Eight-fader surface mode maps transport, eight-track banks, channel and Master faders, pan, arm, mute, solo, and selection, with MIDI feedback when an output port is assigned.
- **Accessible operation**. Use **Tab / Shift+Tab** to move through named buttons and faders, **Alt+Up / Alt+Down** to select a track, **Space** for a focused button, and **arrow keys** on a focused fader. The Windows test suite checks the accessibility roles, names, and fader value interface. [Windows UI Automation](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-uiautomationoverview)
- **Remote control**. The **Remote** tab in **Settings** accepts Open Sound Control messages over UDP from a controller app. The listener starts off. Choose **This PC** for localhost or **Local network** with the generated key. Use a trusted local network for OSC. [Open Sound Control specification](https://opensoundcontrol.stanford.edu/spec-1_0.html)
- **Software routing and loopback**. The **Playback** tab in **Settings** selects the global output. The volume slider between Snap and Zoom controls playback, live monitoring, preview, and click. Its device name appears below it. Use the device selector to choose the Master pair and enable a second pair for click and count-in. Enable **System audio (Windows loopback)** in **Recording** and assign it to an audio track to record the default shared-mode Windows output. Loopback uses the first stereo pair and stays out of live input monitoring.

OSC addresses start with `/udaw/<key>/` when a key is set. Without a key in localhost mode, use `/udaw/`.

| Address after the prefix | Argument |
|---|---|
| `play`, `stop`, `record`, `back`, `forward` | None |
| `track/1/mute`, `track/1/solo`, `track/1/arm` | 0 or 1 |
| `track/1/gain` | -36 to +6 dB |
| `track/1/pan` | -1 left to +1 right |

Track numbers follow the current arrangement order.
