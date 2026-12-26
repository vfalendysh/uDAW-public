# Mixing, routing, and effects

[Documentation index](../README.md#documentation)

## Choose your mixer

![Mixer channels and the graphic EQ for Lead](images/channels.png)

*Open EQ on a channel to shape that track while keeping the adjacent faders visible.*

![Integrated Mixing Console above the transport](images/console.png)

*Use the integrated console for longer fader travel. Playback controls stay at the bottom.*

Use **View → Mixer** to keep the arrangement visible while balancing a few tracks. Choose **View → Mixing console** for longer faders and direct access to the channel inserts. The full console can occupy the main workspace or open in a separate window. Return to the arrangement to use the small mixer and Muse in the main window.

Start with the faders low. Bring in one part at a time while watching Master. Use **Pan** or **Balance** to separate overlapping parts. Open **EQ** to shape a channel, then compare it at the same listening level with EQ bypassed. Use **View → Routing and monitoring → Signal path** to trace a quiet channel from source to output.

[Browse the 59 bundled plug-ins online](https://github.com/vfalendysh/uDAW-public/blob/v0.7.50/docs/plugins/README.md) · [Load an insert](#vst3-inserts) · [Automate a mix](#mix-automation)

## VCA groups

Right-click a mixer strip or track and open **VCA groups**. Pick a channel and check one or more of the eight groups. The count beside each group shows its membership. Select another channel to keep assigning members. Mixer labels show membership numbers. No audio is routed to a VCA.

Each level change applies live after member automation and macro adjustments. Offsets add in dB with a combined boost limit of 24 dB per channel. A track and its downstream bus can each apply a trim. Muting any assigned VCA silences that member at its fader. Pre-fader sends and cues remain available. Post-fader and post-pan sends follow the trim. **Reset** clears the group's gain and mute while retaining membership. Close the window and use Undo to reverse individual assignments or fader gestures.

Processed renders include the VCA changes on the rendered channels. Dry range bounces omit them.

## Sidechain sources and taps

Choose **Sidechain** on an insert with an external input. Select an audio track or group bus and choose when the plug-in receives its key. Track Settings offers the same choices for the channel gate and compressor.

- **Pre-effects** reads the audio track input before its channel effects or the group bus sum before bus effects. This is the default for saved routes.
- **Pre-fader** includes source channel effects and bypass changes.
- **Post-fader** also follows source fader moves and automation. It taps the signal before balance, like a post-fader send.

You can mute an audio track in the mix while it supplies a key. A bus can feed a key while muted, using its unmuted members and active sends. uDAW rejects a route that feeds the effect from its own output. If a plug-in's saved source disappears, the insert passes the main signal through and the dialog shows that the source is unavailable. The saved route resumes when its source returns. The channel gate and compressor fall back to the channel input when their source disappears. Playback, processed bounces and audio exports compensate for latency in the key path.

## Device dock

Choose **View > Track views > Device dock** to open the selected channel's inserts beneath the arrangement. The dock follows selection in the arranger and mixer, including Master. Adjust or bypass devices on their cards and scroll sideways for longer chains. Tab to reach cards and their controls. An edit uses the same insert state, automation targets, and Undo history as its rack and plug-in editor.

Built-in editors appear side by side when the available height keeps their controls readable. At smaller window sizes, use the quick controls or the card's **Open plug-in** button. Third-party plug-ins open through their usual editor window. Opening a built-in editor in a separate window releases its inline editor until the floating window closes.

Save an editing view under **View > Workspace** to recall whether the dock is open. The dock follows the current channel when you recall the view. The Record workspace closes the dock to make room for recording controls. The Virtual Keyboard keeps its own row when open.

## Track and master controls

In **Edit → Settings → UI**, choose **Meter colors** and **Meter effect** independently. The stereo preview uses a simulated signal. Choose **Apply** to save the combination, or **Cancel** to discard it. **Standard** in both fields restores the original display.

The **FX** button controls the channel effects chain. A solid button shows active processing and a diagonal slash shows bypass. If you bypass FX with the graphic EQ enabled, both buttons show a slash. Restoring FX restores the saved EQ state. An unfilled **EQ** without a slash means EQ is off. The underline on a Mixer EQ button shows that its panel is open. Opening the panel leaves the EQ setting unchanged.

**Playhead style** controls the moving line in the arrangement separately from the meters. Watch **Playhead preview** before applying a choice. **Standard** keeps the original cursor. **Bold line** widens it and **Soft glow** adds a halo. During playback, **Light trail** leaves a bright fade, **Shadow trail** darkens the area behind the line and **Comet** adds a longer fade with a glowing tip. The trail fades in on Play and fades out on Pause or Stop over half a second. The line remains visible at the current time. **Playhead color** follows the theme by default. Choose a hue or Monochrome independently of the style. The cursor stays aligned across the ruler, tracks, pinned lanes and Master waveform.

**Ocean** blends blue into teal, **Rainbow** runs from violet to green, **Neon Blue** adds a cyan glow, **Sunset** moves from purple to coral and **Aurora** blends green and violet. The upper warning and overload segments stay amber and red. **Peak line** marks the live level, **Soft glow** lights its edge, **Light trail** and **Shadow trail** follow changes in brightness, and **Comet** leaves a longer illuminated trail. These settings affect the display only.

Track headers show inline controls, a rotary **Balance** knob, and **Gain** with a segmented level meter beneath the fader. Hover or drag gain to see its value. The expanded view shows aligned **Tone**, **Reverb**, and **Comp.** sliders, the assigned input, and a scrollable **Inserts** list with a **+** button. **FX** enables or bypasses the entire track effects chain. **Solo** silences tracks that aren't soloed. **Arm** queues a track for the main **Record** button. Open the gear or **Track → Track settings** for the same track controls plus input routing and VST3 inserts. Click the track name there to edit it. Drag the upper edge of the pinned **Master** header or double-click it to expand it. The expanded Master header has the same **Inserts** rack as a track. Its rack and **Master Settings** edit the same chain. The Master waveform is rendered from the arrangement and shares the track timeline, zoom, and playhead.

## Track analysis

Right-click any track or Master and choose **Show analysis**. Spectrum is on by default. Use the icons in the lane header to toggle additional panels, including stereo levels, loudness, and spectrogram. Four panels fill a row. More panels share the available width. Tracks are measured after effects, fader, and pan. Master is measured before device output. Use the close icon to hide a lane or the reset icon to clear its readings. Drag the grip to resize the lane and its gauges. At shorter heights, gauge titles give way to the readings. Double-click the grip to restore the default height. The project view remembers each lane’s size, visibility, and panels. **View → Song overview** toggles the timeline minimap independently.

The mixer’s **Loudness** display measures Master even when a silent track is selected. Momentary LUFS needs 400 ms of playback and short-term LUFS needs 3 seconds. Both keep measuring across loop repeats. To measure one channel, open **Show analysis** on that track and choose **Loudness**. The comparison, stereo frequency, passage and section views in the mixer follow the selected channel, with Master as the default.

- In a Track Analysis **Oscilloscope**, choose **Compare source...** for another track, a bus or Master. The green trace is the selected channel and the amber trace is the comparison. Both show the mono average at the same project time. Click the trigger readout for beat or transient (Attack) triggering, a shared time window and display gain. These controls only affect the display.
- A positive offset means the comparison arrives later. The estimate uses the strongest positive or negative correlation within a sixth of the window, up to 192 samples either way. Periodic material can give several matches. Use a sharp isolated transient to judge polarity. **Clear comparison** restores the stereo trace. The source selection is shared with Compare spectra and saved with the view.
- **Compare spectra** overlays a second track or Master. Click the selector at the top to choose the comparison. The shaded bands mark strong overlapping energy. Click the plot to hear the selected band from the two sources in sequence.
- **Stereo frequency map** plots low to high frequencies vertically and left to right across the stereo field. Brighter marks represent stronger energy, and wider marks indicate more side energy.
- **Transients** shows attacks against the beat grid. Click a marker to audition it. **Pitch and harmony** shows detected pitch-class energy with Chord Track labels above it. Both use project audio and follow the visible timeline. Zoom in when a long passage needs more detail. During playback, **Transients** in the Mixer follows the selected track or Master in a rolling eight-second window. Stop playback to return to the visible timeline.
- **Section loudness** measures integrated loudness, loudness range, and maximum true peak for named song sections. Scroll to see the rest of the list. Click a section to play it from Master or preview its first 20 seconds from a track. Short sections may have too little audio for a loudness range measurement.

## Assignable bus sends

Create a group bus with **Track → Add track → Group bus** and add the effects you want on the return. In the source track's **Track Settings → Sends**, choose the bus and set its level. Each audio or instrument track has four slots. The track keeps its main output and also sends a copy after its fader and pan. The group processes that copy and returns it to Master through its own fader. The source channel's FX bypass also bypasses its sends. Soloing the return lets you hear the signal feeding it.

## Output Control

The project starts with standard playback routing. Choose **View → Output control** and select **Enable advanced output control**. The matrix shows sources down the left and the active device’s physical stereo pairs across the top. Click a connection to set its signal point, level, or balance. For the Master, **Before Master effects** taps the summed mix before master processing. Set the overall level at the top of each output column and use its **Metronome** cell to send the transport click there. **Apply** saves all the edits together.

Enable inactive channels in **Settings → Playback**. The project retains assignments by physical channel number when a pair is inactive. Changing playback devices uses standard routing until the project's configured device returns or you configure the new device. Turning advanced output control off keeps its settings and restores standard playback routing. Mix and stem exports use their regular signal paths.

## Monitor and cue mixes

Open **View → Monitor and cue mixes** or choose it from the mixer menu. **Main** plays the normal listening mix. Use **Reference setup** to open the Reference A/B insert on Master and load a file. Choose **Reference** to hear its level-matched audio during playback. Recording uses Main. The A/B controls in the mixer select the same source.

Choose **Follow Main output** or another available stereo pair on the current playback device. With standard routing, the extra pair must be free of cue sends and the separate metronome. With advanced Output Control, the monitor follows the first active pair fed exclusively by **Master → After fader and pan**. You can select another dedicated Master pair or move the listening signal to an unassigned pair. Other Output Control feeds continue through their assigned pairs. If no dedicated Main pair is active, add one in Output Control.

If a selected pair is lost, assigned to another feed, or on a different device, the monitor follows Main on the current device. Choose an available pair or **Follow Main output** to clear the fallback. Select **Reference** again to resume reference listening. A mono playback device can still play Main. With no active playback device, the monitor is silent.

The listening path receives the selected Main pair after Master effects, fader and pan. Reference A/B substitutes the matched reference on that pair. **Mono** averages left and right, **Dim** lowers monitor level by 20 dB, and **Mute** silences the monitor pair, before the app's overall output volume. These controls leave the mixdown, stems and other output feeds unchanged. Monitor controls apply live. The two cue tabs retain their independent sends, balance and master levels. **Apply** saves cue edits to the project.

## Hardware insert prototype

Open **View → Hardware insert**. The prototype supports one stereo external processor on one unlocked audio track. It sits after the channel's serial effects and before its fader, pan and sends. Enable pairs on the same full-duplex interface and match the device sample rate to the project's working rate. Select a spare stereo line output and return pair. The first packed playback pair, Main, the selected monitor pair, any active cue sends, the separate click and assigned Output Control feeds are reserved for listening. Disarm the recording inputs and disable software and interface direct monitoring for the return. Use the interface's line-level routing to avoid feeding the return back into the send.

Select **Use hardware insert** and **Apply**. With playback stopped, choose **Measure** to send a brief stereo test below −36 dBFS. The app saves a repeatable measurement against the configured device, pairs, sample rate and buffer size. A changed format requires its own measurement. Choose **Arm**, then start playback. Calibration and playback limits are 8,192 samples of hardware delay and 16,384 samples of combined hardware and channel plug-in delay. Program sends are capped at one quarter of full scale. The return is used at its received level. The monitor volume, dim, mono and mute leave the hardware send level alone.

Opening a project or changing the playback device starts disarmed. Stop, seek, route edits, callback interruption, clipping and loss of the playback device disarm an active route. The app returns to dry playback and shows the route status. An extended audible send with a silent return also disarms the insert. For this prototype, use linear playback with loops, punch, scene playback, take audition and input monitoring off. The transport follows the input timeline while the compensated program plays behind it by the live processing delay.

To capture the insert, arm it and select a ruler range of up to 30 seconds. Choose **Print range**, then **Add print** after the capture finishes. The new stereo clip starts at the selection and contains the aligned return before channel fader and pan. The source remains editable. Cancel or disconnection discards incomplete prints. Capture extra time in the selection for effect tails. Use the printed track in place of the original when mixing, then turn off **Use hardware insert** and Apply before exporting, bouncing a processed path or freezing the hardware track. Dry clip rendering stays available.

External MIDI instruments require a dedicated MIDI output port and channel, timestamped note and controller scheduling, an independently assigned audio return, note-off and panic handling, clock and jitter measurement, and a patch recall strategy. A future implementation should measure MIDI-to-audio round trip and print the return in real time. The current hardware insert accepts audio and the existing MIDI controller output is for surface feedback.

## Signal path

![Signal path for a track](images/routing.png)

*Follow the audio path to check where a signal goes next.*

Open **View → Signal path** for the whole project or open **Signal path** from a track or Master context menu. The **Channel** selector narrows the diagram to that channel and its downstream group and Master. Follow files and live inputs through clip processing, monitoring, inserts, mixer faders, post-fader sends, shared returns, and the playback device. The source card shows whether the recording tap writes a dry WAV or prints Input FX. Dim entries mark inactive routes or processing. The window stays open as you make changes.

### Factory channel strips

Choose **Linked Bus**, **Linked Drum Bus** or **Linked Vocal Bus** to apply the same gain reduction to both channels. The drum preset gives transients more time to pass. The vocal preset recovers more slowly.

**Optical Channel Strip** loads Console Drive, Tube Shelf EQ and Optical Level as separate inserts. Drag them in the rack to change the processing order. **Speaker and Room** pairs Cabinet IR Loader with Bloom Reverb. Pick a cabinet, then adjust the room decay.

## Graphic equalizer

Click **EQ** on a track or its mixer strip to open its editor. Clicking **EQ** on Master expands its mixer strip. **Use EQ** switches that channel from Tone to the 12-band EQ. Drag the curve, adjust a band fader directly, or enable **Wave** to move neighboring bands proportionally. The five preset buttons apply Flat, Bass Boost, Mid Cut, Mid Boost, or Treble Boost. Turn on **Spectrum** during playback to see the track’s spectrum in Track EQ or the mix’s spectrum in Master EQ. EQ settings are saved independently per channel, and the FX switch bypasses the channel's effects.

## Host Macros

Select a track and open **Track > Automation > Host macros**, or choose **Host Macros** in the Effects Rack. Each track has four macro controls. Choose **Edit mappings**, select a macro and enter a name. Choose a channel and a mixer or device control, then select **Add target**. A macro can control up to eight targets across the project, including the master mixer. Use **Apply** to commit the draft in one Undo step, or **Discard draft** to leave the bank as it was.

Each assignment has a normalized start and end range, a direction, and a Linear, Smooth, or Exponential curve. The macro position when an assignment is created or re-enabled is its neutral point. For example, assign track Pan and a filter band's Gain, give both a range of 0% to 80%, and turn on **Reverse direction** for the filter. Turning the macro up moves pan right and lowers filter gain. The range sets the amount of travel around the neutral point. **Bypass macro** removes its offsets so the base controls and timeline curves play through. Assignments to missing or bypassed inserts show as suspended and can resume when the same insert and parameter become available.

To assign hardware, configure the input in **MIDI Control**. Click **MIDI Learn** while editing the bank and move a free CC knob or pitch fader. Controls already used by MIDI Control keep their existing function. Click **Apply**, then move the hardware control to drive the macro. **Clear MIDI** removes the binding from the draft. Undo covers the applied draft and live value gestures.

Live playback and export apply the macro offset after the saved base or timeline automation value. Multiple macro offsets add before the destination clamps or snaps to its steps. The controls' saved values and automation points stay intact. Projects keep the bank and its MIDI bindings. Saved or copied track patches carry the macro values and mappings to controls included on that track. Hardware bindings and mappings to other tracks stay with the project.

## Host Modulation

Open **Host Modulation** from the Effects Rack or **Track > Automation**. Add a named **LFO**, **Envelope**, or **Envelope follower**. Drag across the grid to draw the shape. The LFO loops and maps its centre line to zero offset. The envelope plays once, then holds its last value. Set the period in quarter notes and start the phase from the beginning of the project or restart it at each Override Track section. Both follow tempo changes and tempo ramps, including after a seek.

Choose a channel and a mixer or device control, select **Add target**, then adjust the assignment's signed **Depth**. A negative depth reverses the effect. A depth of zero leaves the target untouched. Up to 16 sources can share the project, with up to eight assignments per source. Use **Bypass source** to suspend a source. Changes stay in the draft until **Apply**, which creates one Undo step. Targets that become unavailable remain listed as suspended and resume when the matching channel or insert returns.

The follower measures stereo peak level before effects on the chosen channel. Its attack and release control how quickly it rises and falls. It can drive the mixer and inserts on that channel. A follower cannot drive the instrument producing its own input. The follower starts from silence after a seek, while a drawn curve locates itself immediately from project time. Playback reads the source audio as it runs, and export uses the same processing and project clock.

For a target, the timeline curve supplies the value when enabled and active Touch supplies it during a write gesture. Host Macros and modulation add offsets afterward. The host then clamps or snaps the result to the target range. Touch writes the gesture value before those offsets. Projects save their modulation graph, and full mix, stems, and processed range bounces render it.

## Mix automation

![Mixer gain automation and analysis panels in the arrangement](images/automation.png)

*The gain lane controls level over time. The analysis panels show what happens to the signal.*

Right-click the **Master** header and choose **Automation → Add lane → Gain** or **Pan / Balance**. The new lane appears below Master in both pinned and inline layouts. Click in the lane to add a point and drag to adjust it. Use **Hide lane** to keep the curve active while hiding it, **Show lane** to bring it back, or **Delete lane** to remove it. The **All automation lanes** menu controls visibility and size across tracks.

Open a track's **Automation → Add lane** menu to add Gain, Pan / Balance, Tone, Reverb, or Compression. **Show lane** and the close icon control visibility. Hiding a lane keeps its automation points. Use **Show all automation lanes** to redisplay all existing lanes for the selected track. The power button enables or bypasses playback for its curve, even when the lane is later hidden. **Delete lane** and the trash button remove the lane and ask for confirmation when it has points. Undo and Redo cover these edits.

Double-click the lane header to collapse or expand it, or drag its bottom edge to resize it. Choose Linear, Stepped, or Smooth with the curve buttons. Click to add points, drag to adjust them, or right-click a point and choose **Remove automation point**. The point value appears while you drag. Effects automation carries through playback and WAV export. FX bypass also bypasses the effects automation, and enabling graphic EQ makes the Tone curve inactive until Tone is selected again.

The Gain automation curve sets the track level over time. The mixer and track-header faders apply final gain after that curve. Enable **Transport → Record fader moves** to write the curve from either fader during playback. The gain lane opens and shows the captured points. A continuous drag is one undoable edit. Turn the mode off to resume final gain adjustment.

For a plug-in on a track, right-click the track header and choose **Automation → Plug-in parameters**. Pick an insert or instrument and then a parameter. You can also choose **Show next touched parameter**, then turn a knob in the plug-in editor. A lane opens beneath the track for plug-ins that report their knob gesture to the host.

Enable **Transport > Touch write device automation** and play the project while moving a control in a supported stock or hosted insert editor. The host samples the held value on its control cadence. Releasing the control restores the curve at that playback position and commits the touched span in one Undo step. The lane opens below the track. A disabled lane, bypassed device, locked track, or stopped transport does not accept writes. Touch write starts off when a project opens.

Plug-in lanes follow their device when it moves to a different position or track. Renaming the track and reopening the project preserve the mapping. If the device or parameter is missing, the lane shows **Unavailable** and keeps its points. You can still hide or delete the lane. Point editing and playback resume when the same device and parameter return.

A control starts from its saved base value. An active timeline curve supplies the automation value. A host modulation offset is applied afterward in normalized units, then the result is clamped to the target range and snapped for discrete parameters. Hosted plug-ins expose their normalized control range, default, and discrete steps through the host. Mixer lanes keep their existing units and post-automation gain behavior. Fixed Patch Macros keep their four existing controls and sound offsets.

Click the lane to add a point. Drag a point to change its time or level. Right-click a point to remove it, or right-click the lane header to hide it. Visible lanes and their curves are saved in the project. Hiding a lane keeps the curve playing.

Use **Track → Add track → Group bus**, then right-click any source track or mixer strip and choose **Output to →** the group name. The group's fader, pan, EQ, effects, mute, and solo control the combined signal. Groups feed Master. Deleting a group routes its members back to Master. To render a group as one WAV, use **Export track → WAV** on its strip. Batch stems are individual source tracks.

## VST3 inserts

![Insert chooser listing available effects](images/picker.png)

*Select an effect for the track. Your list depends on which plug-ins are available.*

On an expanded track or Master header, click **+** beside **Inserts** to open the VST3 picker. Search by name, vendor, or category, or filter by type. Select a result to see its version and reported audio channels. uDAW checks stereo compatibility when it loads the plug-in. Use the buttons on each insert row or its right-click menu to load, edit, bypass, move, or remove it. Changes take effect immediately and can be undone.

Track, Master, and Looper Settings also have a **VST3 inserts** rack. Channel settings take effect as you edit them. **OK** keeps the changes and **Cancel** restores the opening settings. The insert chain runs in list order after the built-in effects and before gain and balance. uDAW hosts x64 stereo effects and instruments. Playback and export compensate for up to 16,384 samples of reported plug-in delay per channel chain, including group buses and Master. Live inputs still have their device and instrument latency. Instrument tracks have a separate instrument slot ahead of the channel effects.

Open **View → Effects rack** and **View → Plug-in and preset library** to drag an effect from the library. Drop on the left or right edge of a rack card to insert before or after it. Drag a loaded card by its title. Drop on another card's center in the same rack to swap their exact positions. Drop onto a track or Master header to append to its chain. Hold **Ctrl** while dragging a loaded card to copy it. Keep the pointer near a rack edge to scroll. The highlighted drop target identifies the action or explains why the drop is unavailable.

A move keeps the insert's settings, bypass state, and parameter automation. Both the automation curve and its timeline lane follow the insert, using their original project times. A copy gets an independent plug-in instance with the current serializable settings and bypass state. Set up any automation for the copy separately. The sidechain keeps its source and tap when the new route is valid. A drop that would create feedback is rejected. Missing effects keep their slots and saved settings and can still be moved or copied. Instruments go in the instrument slot on MIDI tracks. Each accepted drop takes one Undo, including a move between two tracks.

Projects save insert order, bypass settings, and effect presets for tracks and the Master. When reopening a project, installed inserts load automatically on tracks and the Master. Click **Edit** to open an insert's controls. If an insert is unavailable, its slot and settings are retained and audio passes through it. Load or bypass any unloaded inserts before exporting. If a plug-in prevents a project from opening, use **File → Open without plug-ins**. If startup already reopens the affected project, launch `uDAW.exe --safe-start`. The project retains its saved slots and settings for later use. VST3 discovery runs in a separate process. Loaded plug-ins run inside uDAW's process.

Use **Reverb Send** and **Delay Send** in Track Settings to send part of the track's post-fader signal to a shared stereo effect. The delay repeats every quarter note at the project tempo. Set each return in Master Settings before the Master's own effects. Sends start at zero, and the existing FX buttons bypass the sends and returns on their respective channels.

To use a bundled VST3 in another Windows DAW, copy its complete `.vst3` bundle into a folder that host scans. The standard system folder is `C:\Program Files\Common Files\VST3`. Rescan plug-ins in that host.

### Bundled VST3s

The plug-in picker shows enabled results from the scan catalog. uDAW discovers the VST3s in its own `Plugins/Inserts` folder in the background at startup. Opening **Manage plug-ins** refreshes the catalog in the background and scans the app, workspace, system, and custom locations. Use search or sort by name to find a folder or plug-in. Uncheck a folder or plug-in to hide it from the picker. Existing inserts keep processing, and their editors become available again when you re-enable them. Open **About** in a bundled plug-in's editor header to see its description, version, vendor, format, and license.

The AI assistant uses descriptions of uDAW plug-ins and pedals to suggest signal chains and explain controls. Select the track to include the current values of its loaded, available insert controls in the request. The assistant describes plug-in adjustments for you to make in the editor. Each bundled VST3 also carries its own description in `Contents/Resources/udaw-capabilities.json`.

- **Stereo Width.** Insert on a stereo channel. At 100% width and 0 dB output the signal is unchanged. At 0% both channels play the mono sum. Choose Space or Drift to expand a narrow image. Check the input and output meters and audition the sum with Mono. Monitor mode stays out of the saved sound and the exported mix.
- **Quickening Echo.** Set the first interval in milliseconds or musical time. Time ratio shortens each following interval. Pitch step adds the same number of semitones per repeat. Feedback sets how quickly the four echoes fade.
- **Spectral Duck.** Choose a sidechain source on the insert. Depth limits attenuation where the source and input overlap. Low edge and High edge restrict the working range. Spread reaches neighboring frequencies. Disconnect the source to hear the unattenuated input.
- **Frequency Shift.** Shift adds a fixed number of hertz to each component. Fine adjusts the offset in small steps. Blend with the dry input for beating or use fully wet to hear the shifted spectrum.
- **Tape Gesture.** Play audio to fill the buffer. Pick Stop, Forward, Reverse or Scratch, set a free or synced length and press Trigger. Hold Stop to remain stopped until release. For automation, return Trigger to Ready between gestures.
- **Motion Filter.** In Manual mode, move Sweep left to cut highs and right to cut lows. The center passes the original sound. Choose Tempo, Input or Key for movement, then set Depth and the cycle or follower timing.
- **Carrier Voice.** Use a vocal as input and select Self, Synth, Noise or External. For External, route the carrier track to the key bus and raise Mix to hear the articulated signal.
- **Beat Repeat.** Trigger a roll on the beat grid. Use Hold for a shorter gesture or Once for eight hits. Set Tighten for progressively shorter repeats and Decay for fading hits.
- **Phase Align.** Measure timing and polarity between stereo channels. Measure a correlated pair first. If the reading is stable, switch to Correct and audition a small offset or polarity change.
- **Optical Level.** Linked optical gain reduction with recovery that responds to sustained input. Set the threshold so only the loudest notes move the meter. Lengthen recovery to smooth the end of a held phrase.
- **Band Drive.** Color four, five or six frequency bands independently. Leave the bass clean and compare Round, Soft, Clip or Fold in the upper bands.
- **Band Image.** Shape stereo width independently in four bands. Use solo to hear each band, narrow the low end and keep an eye on mono compatibility.
- **Band Dynamics.** Three-band upward and downward compression. Lift soft details above the noise floor in one range while controlling peaks in another.
- **Band Envelope.** Shape transient attack and sustain independently in four frequency ranges. Solo a band to isolate the initial hit. Adjust attack and sustain, then release solo and listen to the combined signal.
- **Studio inserts.** Interactive Dynamic EQ, True-Peak Limiter, Tempo Curve Shaper, Pitch Correction, Pitch Harmonizer, Voice Changer, Robot Voice, Bloom Reverb, Stereo Tempo Delay, Counterphrase, Transient Designer, Multiband Drive, Retro Texture, Vinyl Crackle, and Cabinet IR Loader. These effects support stereo, mono-to-stereo, and mono routing. The standalone Pitch Correction and Pitch Harmonizer default to Chromatic. Choose a root and scale manually for a key-specific result in another host.
- **Live waveforms.** Retro Texture, Multiband Drive, and Transient Designer show the processed output below their main response or meters. The waveform follows the current audio and fades when processing pauses.
- **Vinyl Crackle.** Add it to the Master rack for record noise across the whole mix, or to a track for a local effect. The record and its two curved uDAW marks spin when the plug-in receives audio, and the display shows the generated noise. The noise fades out when playback stops or the input goes silent. Set **Crackle density** and **Pop level** to taste, use **Crackle tone** to soften or brighten the pops, and raise **Surface noise** for a steady texture over the audio. Set density and surface noise to zero for dry audio. For an intro, put it after **Radio Across the Room** on the guitar track.
- **Wave Atlas.** Play four wavetable oscillators through either or both filters, or send a voice directly to the mix. Use the four display tabs for oscillator routing, filters, modulation and tempo effects. Save a patch with the disk icon.
- **Vowel Keys.** Use the mouth icons to select a vowel, or turn Morph while a note sustains. Set the unison and spread for a choir. The folder opens a saved patch and the disk saves the current sound.
- **Vocal Slicer.** Load **uDAW Vocal Slicer** on an instrument track. Drop a mono or stereo recording onto the waveform or use the file button. Wait for the new waveform before closing the editor or saving. The plug-in reads the recording in the background and keeps the audio with its settings. Version 1.1.1 accepts up to 160 MiB of decoded 32-bit audio. At 48 kHz that gives you about 7 minutes 17 seconds in stereo or 14 minutes 34 seconds in mono. Higher sample rates use more memory per second. Keep the [project Audio folder](projects-and-export.md#save-open-and-relink) with the project when moving it.
  - Drag the seven cut markers to change the eight slices. Double-click to audition. With the waveform focused, Left and Right select a slice, Shift plus an arrow adjusts its start, and Space or Enter plays it. Audition the same slice again to stop it. Closing the editor fades out the preview while MIDI notes continue. Cancelling a factory preview keeps newer changes from the host.
  - MIDI notes 36–43 trigger the eight slices. Other notes play the first slice chromatically relative to Root Note. Pitch shifts the voice, Formant changes its resonance, and Output controls level.
  - Drag the note button onto an instrument lane to place the four-beat example pattern. Click it to save a MIDI file instead. The factory drawer contains two synthesized vowel sets.
- **Helix 13.** Choose **uDAW Helix 13** on a MIDI track. This instrument ships as a separate VST3 in `Plugins/Inserts`. Keep the complete bundle with the app. When opening a project made with the earlier built-in instrument, uDAW loads the bundled VST3 with the saved patch and automation. Save a copy if you still use the older app. The editor can stay open while you control the transport. The original Level setting is 57%. Higher settings add up to 8 dB of extra output gain with soft peak protection. Play notes to advance a 13-step pitch contour against 20 effect positions. Notes at the same instant share a step. Choose **MIDI** for one step per event or **1/16** to follow the song grid during playback. Both clocks need incoming notes. Hold each effect position for one or three events to repeat after 260 or 780 steps. Drag across the pitch bars to draw a melody in semitones. Choose **Auto**, a specific effect or **Off** for each lane and adjust the amount below it. Choose **Original Orbit** in the preset drawer to restore the initial sound. **Apply** keeps edits and **Cancel** discards them. Projects that used the external Helix Workshop VST3 still need that plug-in.
- **Night Loom.** Add this synth to a MIDI track for eight voices with drifting overtones. Hold notes with the keyboard or choose Latch for a sustained drone. Start with **Last Light** for a soft chord or **Pressure Wave** for a close cluster.
- **Day in Tokyo.** Blend passing trains, crowd murmur, and crossing signals with playable electric keys. Choose **Piyo Piyo** or **Cuckoo** under **Signal type** to synthesize the alternating bird calls used at accessible crossings in Japan. Both have a continuous scene preset. Choose **Mixed**, **Local**, or **Shinkansen** under **Train type** for a mix of services, a three-car local train, or a fast pass. At 50% Motion, the local train runs at 40 km/h. Its four axle strikes per car form two pairs. The strikes in a pair are about 0.20 seconds apart, with 1.04 seconds between pairs on a car and 0.36 seconds from the last axle of one car to the first axle of the next. **Train rate** and **Signal rate** change the gaps between passes and calls independently. **Motion** still controls the pace of the scene. **First Train** starts with street chimes and MIDI-triggered playback. Try **First Platform** for recorded arrivals and station footsteps, **Rain at the Crossing** for rain, vehicles, and crossing calls, or **Quiet Blocks** for a softer night scene.
- **Spirit of Kyoto.** Blend bamboo knocks, running water, and long bells with a breathy, plucked voice. Try **Bamboo at Dawn** for a MIDI performance or **Bell across the Hill** for a continuous scene. On either city instrument, choose **Play keys** to trigger the scene with MIDI notes or **Continuous scene** to run it during playback. Turn **Keys** down to use the scene on its own. Try **Water Harp Court**, **Cicada Path**, or **Evening Bells** for different combinations of recorded water, insects, wind, and temple bells.
- **Reinisfjara.** Mix stereo recordings of North Atlantic surf near Vík and wind at Reynisfjara with modeled waterfalls, melting ice, and geyser eruptions. Choose **Calm**, **Swell**, or **Storm** to change their movement. Play MIDI notes to strike pitched ice resonances or choose **Continuous scene** for ambience during playback. Try **Under the Falls** for Icelandic waterfalls, **Cave at Thaw** for dripping meltwater, or **Storm Headland** for strong coastal winds.

Each instrument has 50 presets. Open the **Field Scenes** preset category for mixes with different recordings, event orders, foreground sounds, and stereo placement. **Field scene** selects the arrangement and the existing level controls change its mix. In Continuous scene mode the recorded layers follow timeline position, including after a seek. They use fixed variation so returning to a position cues the same excerpts. The newest long recordings are embedded as 24 kHz IMA ADPCM and decoded in small blocks.

In uDAW, start transport with **Continuous scene** selected to hear the ambience without a MIDI clip. An audible continuous scene keeps playback going past the last clip, up to the one-hour project limit. Press Stop to end it. Project loops and export ranges still set their own boundaries. Recording credits are in each plug-in's **About** panel and the installed `licenses` folder.

To try live MIDI with a soundscape, add a MIDI track, select the instrument in **Track Settings**, choose your controller's MIDI input, and select or arm the track. You can also click a piano key in the piano roll or play a MIDI clip. Start with **First Train**, **Bamboo at Dawn**, or **Black Sand**. **Keys** controls the pitched part of the city instruments. **Ice** controls Reinisfjara's pitched strikes.
- **Ice Relay.** Freeze a live capture, transpose grains, or reverse them. Start in Flow to build a capture, then select Freeze to hold it while you play.
- **Signal Weather.** Shape a transmission with loss, short packet repeats, and radio bandwidth. **Rain on the Antenna** starts with a filtered signal and intermittent loss.
- **Switchyard.** Click a step to cycle through pass, gate, repeat, and reverse. Choose the step length to align the pattern with the project tempo. Repeat and reverse play audio from the preceding step.
- **Guitar and space.** Guitar Pedalboard, Amp Studio, Echo Chamber, Spring Tank, Reflection Sequencer, Resonance Room, and Acoustic Spaces.
- **Instruments.** Pulse Grid, Copper Duo, and Glass Current. On a MIDI track, choose **Glass Current** for eight-voice polyphony. Click the **Presets** icon to browse 73 factory sounds or find your saved patches. Try **Electric Tines** for keys, **Sine Sub** for bass, or **Blue Hour Pad** for slow chords. Play while selecting patches to audition them. Choose **Apply** to keep the current sound. **Cancel** discards the preview and closes the editor. Choose **Save...** to keep an edited patch. The waveform buttons select saw, pulse, or triangle for Oscillator A. In Glass Current and Copper Duo, the embedded patch list auditions each selection. The Up and Down arrows help you browse while the search field has focus. You can keep playing Glass Current's on-screen keyboard while the list is open. **Digital mix** blends in the phase-modulated oscillator. The modulation wheel and aftertouch add filter motion and digital harmonics.

### Advanced plug-in controls

In the updated VST3s below, click the **sliders** icon immediately left of **Presets** to open **Advanced settings**. The back arrow returns to the quick controls. The preset drawer stays available on either page. Switching pages keeps your edits. Use the check mark to apply them or the X to discard them.

| Plug-in | Version | What to try |
| --- | --- | --- |
| Helix 13 | 1.1.1 | Raise LFO on the quick page, then change the waveform and rate. Set the repeat division and feedback independently, or adjust room decay and stereo spread. |
| Night Loom | 1.1.0 | Leave a knob on Auto to follow the original quick controls. Override attack, release, cutoff, room size, wet mix, damping, drift rate, pitch depth or pan depth. Double-click a dial to restore Auto. |
| Glass Current | 1.3.0 | Give the filter its own envelope. In Advanced, adjust Mod wheel and Pressure separately for cutoff and phase modulation. Depth scales the stronger of the two inputs for each destination. Pressure accepts channel and note aftertouch. Earlier patches start with all four amounts at 100%. |
| Vowel Keys | 1.1.0 | Adjust the bandwidth and level of each of the four formants. Increase Direct source to blend in more of the unfiltered voice. |
| Bloom Reverb | 1.2.0 | Offset the selected mode’s predelay, rebalance early reflections and late reverb, or damp the tail independently. |
| Stereo Tempo Delay | 1.2.0 | Turn up Ducking, then adjust how quickly the repeats recede and return. The display models the detector response to a 160 ms pulse. |
| Interactive Dynamic EQ | 1.1.0 | Set a band’s dynamic range away from zero. Use the shared attack and release to control how fast all four bands respond. The graph shows a test pulse. |
| Optical Level | 1.1.0 | Compare a short hit with a sustained note. Change how much gain reduction the compressor remembers, how quickly memory builds and how slowly it recovers. |

The update preserves existing plug-in identities and reads earlier settings. Keep a copy of older projects and user patches if you also use earlier plug-in versions. Those versions may not be able to read patches saved by the newer plug-ins.

### Playing the creative effects

Add one of these uDAW VST3s to an insert slot. Start playback and open the editor. Drag inside the picture or use the arrow keys with the picture focused. The two readouts above the picture follow the same settings as the knobs. The preset drawer lets you audition alternatives. Use the check mark to apply a sound or the cross to cancel. Offline exports use the applied settings.

| Effect | Try this | Listen for |
| --- | --- | --- |
| Memory Mosaic | Play a few bars of a picked phrase. Drag left for less similarity and up for more variety. | Short pieces of the recent performance replace one another. The tiles represent temporary audio in memory. Saving a project keeps the settings, and playback fills the memory again. |
| Prism Choir | Feed in a held chord. Move horizontally for vowel color and vertically for bloom. Turn down Mix to bring back the attack. | Up to six voices follow the strongest pitches, with adjustable drift and breath. |
| Orbit Theatre | Use headphones. Move right for a larger radius and up to change the tilt. Increase Response. | The two points show the stereo sources moving with the performance. Check mono before committing a wide setting. |
| Glass Comet | Start with Crystal Wake on a short pluck. Move right to extend the echo time and up to increase Fracture. | Bass, midrange and treble arrive at different times. Crossing moves the repeats between channels. |
| Orbit Loom | Start with First Orbit on a held electric piano chord. Drag horizontally for the centre and vertically for depth. | Two strands show the phase cycles. More feedback emphasizes the moving resonances. |

All five effects run locally. They use audio analysis and signal processing without sending track audio to a service.

## Vocal effects

For a complete vocal chain, open **Track → Patches → Track patches** on an audio track and choose the **Vocal FX** group. Try **Natural Lead Tune**, **Hard Tune Lead**, **Vocal Double Close**, **Deep Narrator**, **Classic Robot Vocoder**, or **Shortwave Radio Voice**. Select one to preview it and choose **Use** to keep it. The chains include EQ and dynamics settings alongside the vocal inserts, which you can edit in Track Settings. Tuning presets start in Chromatic mode. Open Pitch Correction to choose the song's key and scale.

- **Pitch Correction.** Add it to a single vocal. Set the musical key and scale to match the song, then choose **Natural tuning**, **Tight tuning**, or **Hard tune**. Hard tune sets correction to 100% and retune time to 0 ms. The style leaves the key, scale, and formant option alone. Adjust amount and retune time to soften or exaggerate the effect.
- **Voice Changer.** Start with **Deep voice**, **Bright voice**, **Giant**, or **Tiny voice**, or select **Manual** for an unshifted starting point. Pitch adjusts the note and formants adjust the resonance that gives the voice its character. Lower Mix to blend the original and shifted voices. The insert reports its processing delay to the host.
- **Robot Voice.** Use **Vocoder** for synth speech with a built-in carrier, **Ring robot** for a metallic voice, or **Radio voice** for a narrow, driven sound. Carrier pitch sets the synth or ring frequency. Use Clarity to bring out consonants in Vocoder mode or adjust drive in Radio voice. Mix blends the effect with your voice.

## Guitar Pedalboard and Amp Studio

With the Guitar Pedalboard window focused, press **Ctrl+Z** to undo a board edit. Press **Ctrl+Y** or **Ctrl+Shift+Z** to redo it.

Browse pedals by category using the tabs above the board. Drag a pedal from the library or your board onto **Favorites** to save its model while keeping the current patch intact. Drag a favorite back to the board to add another copy. Right-click a favorite and choose **Remove from Favorites** to take it out of the library. **Patches...** opens a searchable library. Select a patch to hear it immediately, choose **Use** to keep it, or choose **Cancel** to restore your previous board. The browser remembers the search and filters when you reopen it. The library includes your saved patches and 220 factory presets across 22 styles, including Reggae & Dub, Surf & Instrumental, Punk & Hardcore, Indie & Dream Pop, Psychedelic & Prog, Worship & Modern Clean, Electronic & Glitch, Bass Rock & Metal, and Ukrainian Folk & Fusion. **Ambient** has 20 patches for echoes, modulation, and long reverb tails. **Ambient Swells** has eight patches that soften the attack as you play. Try **Glass Garden** for wide clean chords, **Reverse Bow** for soft reverse echoes, or **Shimmer Horizon** for octave swells. Try **Wide Studio Clean** for a three-voice chorus and parallel compression, **Downstroke Quack** for a reverse envelope sweep, or **Bias Fuzz Wall** for fuzz into optical tremolo and flanged reverb. **Glass Chime Stack** in Blues and **Forged Bloom Lead** in Rock showcase **Glassforge Drive**. Its clean-blend boost feeds the amp stage. Choose Round for softer clipping or Open for more headroom, then Glass for bright breakup or Bloom for a thicker midrange. Either stage can be set to Off. **British Spring** in Rock adds a drive and spring chain to the board. For post-amp spring, put a Spring Tank VST3 after Amp Studio and choose the British Stack with the British 4×12 cabinet in Amp Studio.

- **Expression Pitch** lives in Pitch. Drag the treadle from heel to toe to sweep from the original pitch to the interval you choose. Turn Mix down to blend in the original note. Another VST3 host can send MIDI CC 11 to the plug-in. In uDAW, learn **Pedalboard Expression** in **Edit → MIDI control**, then choose the selected track or a strip in the current control bank.
- **Octave Fuzz** has separate footswitches for fuzz and the octave-up effect. Pair them for sustained octave leads, or leave either stage off. **Resonant Distortion** uses Resonance for low-end punch and Filter to tame the top end.
- **Compact Reverb** offers Spring, Hall, and Flanged modes with a single Level knob. **Bucket Echo** has a separate Input Level for the repeats and an Overload light. **Chorus** has Classic, Wide, and Vibrato voicings. Open **Details** on Phaser or Boost to show the additional controls.

### Scenes, tempo, and the expression pedal

The **Performance** panel above the pedal library holds the controls for playing live.

- **Scenes.** Eight scene buttons each remember which pedals are on and where the knobs sit. A scene you have not used yet starts as a copy of the one you are leaving. The pedals and their order are shared by all scenes.
- **Tempo.** Right-click a time or rate knob on a delay or modulation pedal, or click its label, and choose **Tempo sync** with a note division. The label turns amber and shows the division. Follow the project tempo, or use the BPM box and **Tap**. A division outside the knob's range moves by octaves until it fits.
- **Expression pedal.** Right-click a knob to assign it, then set the heel and toe positions from the knob. Up to four knobs can follow the pedal. Assigned knobs have an amber ring.
- **Drive quality.** **High (4x)** reduces harsh digital overtones from drive and fuzz pedals and adds a very short delay, which the host compensates. **Original** is the sound of boards saved by earlier versions.
- **Echo trails.** Delay and reverb repeats ring out after you switch the pedal off.

A MIDI footswitch can control the VST3:

| Message | Action |
|---|---|
| Program Change 0–7, or CC 69 with value 0–7 | Choose a scene |
| CC 69 with value 8 or 9 | Next or previous scene |
| CC 11 | Expression pedal |
| CC 80 | Tap tempo |
| CC 81 | Looper record, play, overdub |
| CC 82 | Looper stop |

In uDAW, learn **Pedalboard Next Scene**, **Pedalboard Previous Scene**, **Pedalboard Tap Tempo**, **Pedalboard Looper Record / Play / Overdub**, or **Pedalboard Looper Stop** in **Edit → MIDI control**.

### More pedals

- **Parametric EQ** (Utility) has low and high shelves and a movable mid band.
- **Ring Modulator** (Modulation) and **Lo-Fi** (Distortion & fuzz) cover metallic tones and reduced bit depth or sample rate.
- **Looper** (Delay & reverb) records up to 60 seconds, and a board holds one. The loop is not saved with the project.
- **Scale Harmony** (Pitch) adds a third, fourth, fifth, sixth, or octave that follows the key and scale you choose. Play single notes.

**NAM captures.** Add **NAM Loader** from the Inserts list and choose **Open...** to load a Neural Amp Modeler capture (`.nam`). The file picker starts in **NAM Captures** in your uDAW workspace. Use the Input knob to set how hard the capture is driven and the Output knob to match its level to the rest of the track. **OK** keeps the capture and embeds it in the project. **Cancel** restores the previous settings. For a capture that omits the speaker cabinet, put **Cabinet IR Loader** after NAM Loader. A full-rig capture already includes the cabinet sound.

**Guitar effects.** For a direct guitar input, use **Guitar Pedalboard → Amp Head → Cabinet IR Loader**. Amp Head offers 19 amp models in **Clean**, **Crunch**, **High Gain**, and **Bass**, with Drive, Bass, Mid, Treble, Presence, and Master controls. Use the category icons to browse and the amp icons to audition a model. The screen shows the category you are browsing, the active amp, and the preset name when a preset is selected. Open the **Presets** panel to search and audition 22 factory sounds. **OK** keeps the sound and closes the editor. **Cancel** restores the previous sound and closes the editor. In Cabinet IR Loader, open a mono or stereo cabinet WAV and start with Mix at 100%. Add a separate delay or reverb after the cabinet if you want those effects to process the miked sound. The separate **uDAW Guitar Pedalboard.vst3** bundle can also run in a Windows x64 VST3 host.

**Graphic EQ** is under Utility. Its seven octave-spaced bands run from 100 Hz to 6.4 kHz with 15 dB of cut or boost and an independent output level. Under Modulation, **Tri Chorus** blends three staggered modulated delays with adjustable stereo width. Under Pitch, **Dual Pitch** blends two independently pitched voices with dry guitar. Both intervals cover two octaves in either direction.

**Pitch Echo** is under Pitch. Each repeat runs through the pitch shifter again. Use a positive interval for climbing repeats or a negative interval for descending repeats. Feedback sets how long the sequence lasts.

**Bias Fuzz** is under Distortion & fuzz. Turn Stability down and open the gate for self-oscillation. Raise Gate for short, gated notes. Bias changes the asymmetry and feedback pitch.

**Octave Organ** is under Pitch. Blend dry guitar with independently adjustable voices one and two octaves below and above. Attack softens the onset for organ-like swells. The Phaser's **Details** exposes Smooth, Step, Rise and Fall sweeps. The Looper's playback switch selects Forward, Reverse, Half speed or Reverse half speed.

**Strum tuning.** Choose Guitar on the Tuner pedal and strum the open strings. Each detected string has its own pitch marker. Green indicates within five cents. Pluck one string for the numeric readout. Reference pitch and Flat tuning apply to the whole set.

**Build a pedalboard.** Drag a miniature pedal from the palette into any of twelve slots, or select a palette pedal and click an empty slot. Drag a pedal by its face to move it, swap it with another pedal, or drop it outside the slots to remove it. Hover over a library thumbnail to see a larger preview directly over it. Each copy has its own settings and footswitch. Signal runs from right to left. The Guitar Synth tracks single-note playing. Existing presets retain their layout and settings.

**Save a pedalboard patch.** Click **Save patch** in the plug-in header to write a `.udawpedalboard` file. The file stores the pedal order, knob and switch values, and split routing. In another project, add **uDAW Guitar Pedalboard**, open **Patches...**, and choose **My patches**. Use **Open patch** to pick a file elsewhere. The default folder is **Presets → Guitar Pedalboard** in your uDAW workspace.

The **Compressor** pedal has Level, Sustain, Attack, and Tone controls. The switch shows **Dyna** for a quick clamp, **Kly** for a dry blend, **CS-2** for more pick attack, and **Opt** for a slower, level-dependent release. Place it early in the board when you want to even out your playing before it reaches overdrive or distortion.

Choose a folder above the pedal palette to browse by effect type. Braided cables link the center jacks on regular pedals. Slide switches select the mode on pedals such as the Compressor, Wah, and Octave / Drop. **Octave / Drop** transposes chords by semitones or by a full octave. Use fully wet for drop tuning and blend the octave with the dry signal for layering. This pedal reports analysis delay to the host so the mixer can keep recorded tracks aligned.

In **Delay & reverb**, add **Chord Hold**, play a chord, and press its footswitch to sustain it behind your playing. Press again in Latch mode or release the switch in Momentary mode. Level and Release set the held signal and fade-out. A preset saves the controls and placement. The pedal captures fresh audio during playback.

In **Utility**, **Acoustic Simulator** shapes clean electric guitar with Small body, Jumbo, and Piezo voicings. In **Modulation**, **Stereo Detune** blends slightly sharp and flat voices into the left and right channels. Use Mix and Width to dial in the spread.

**Track patches.** In **Track → Patches → Track patches**, search the factory library or filter by group. Try **Lead Vocal Focus**, **Podcast Host**, and **Kick Low Punch** on audio tracks, or **Velvet Tine Piano** and **Slow Horizon Pad** on MIDI tracks. **Mix & FX** patches such as **Tape Softener** preserve the current instrument. Select a patch to preview it, then choose **Use** to keep it or **Cancel** to restore the track's previous settings.

**Guitar tones.** Use the **Guitar** group to find rigs such as Warm Jazz and Blues Lead. Open **Track Settings → Inserts** to edit their pedals, amp, or modeled cabinet.

**Bass DI.** In Guitar Pedalboard, open **Utility** to add the Bass DI preamp. Blend driven upper frequencies with the clean signal, shape the tone with Bass, Mid, and Treble, and match the output with Level. Find **Bass DI Clean**, **Bass DI Warm**, and **Bass DI Grit** in the **Bass** group under Track Patches or in the Record Ready tone picker. Record Ready lets you monitor the patch while storing the dry take.

**Amp Studio.** Add it after the Guitar Pedalboard to select a head or combo in one insert. Heads use a modeled cabinet, an imported WAV impulse response, or Cabinet bypass when routing to a separate loader. A combo uses its matched speakers. Choose a dynamic, ribbon, or condenser microphone and drag its marker to adjust the position and distance. The angle has its own control. Stereo Jazz 2×12 offers stereo chorus and vibrato. Imported WAV impulses are embedded in the insert state.

**Compare two rigs.** Start playback of a dry guitar loop. In Amp Studio, select **A** and choose a **Factory rig** or adjust the controls. Select **B** to copy A on first use, then choose another rig or change its settings. Switch between the two to compare. **Match levels** works from the same input signal and turns down the louder rig during comparison. Close the editor on the rig you want to keep, or choose **Save...** to reuse the current rig as an Amp Studio preset. Wide ’75 Chorus, Warm Bossa Clean, Tweed Edge, and 80s Tight Rhythm are also in the Guitar group in Track Patches.

**Amp and cabinet presets.** Use the **Clean**, **Crunch**, **High Gain**, and **Bass** tabs to browse amp models. Open **Presets...** to search 32 factory rigs by name or sound and browse your saved presets. Play a dry loop, select a rig to hear it, and choose **Use** to keep it in the active A/B slot. **Cancel** returns to the opening rig. **Save...** writes a portable amp preset with microphone placement and any embedded cabinet impulse. **Open...** recalls one from any folder. Cabinet IR Loader also offers 19 factory models for separate cabinet chains.

**Guitar and bass track patches.** Right-click an audio track and choose **Patches > Track patches...**. Filter to **Guitar** or **Bass** and search by patch name or sound description. Try **Midnight Twang** for a clean lead, **Brown Flange Lead** for modulated crunch, or **Relentless Fuzz Bass** for clean lows with fuzz above. Try **Pocket Combo** for close small-amp breakup or **Radio Across the Room** for a quieter, band-limited guitar with a short room reflection. Play the project to hear the selected patch on your track. [Track patch guide](classic-guitar-pedals.md)

**Dotted Eighth Chime** and **Runaway Echo** follow the project's tempo. **Twin Tremolo Drift** uses separate tremolo rates on the left and right. Open the **Expression Pitch** pedal in **Octave Jump Lead** and move its treadle to sweep up two octaves.

**New pedals.** Under **Modulation**, Harmonic Tremolo moves the low and high bands in opposite directions, Pitch Vibrato varies delay to change pitch, and Rhythm Slicer gates the signal in patterns. The slicer follows project beats during playback and uses its Stopped tempo knob during live monitoring with the transport stopped. Under **Pitch**, Feedback Sustain adds a harmonic to a held note, and Octave Mixer blends dry, octave-down, and octave-up voices.

Find **Split** and **Mixer** under **Utility**. Drop Split anywhere on the main row, then place Mixer to its left where you want the paths to rejoin. Drag pedals into either row. Every pedal uses the same enclosure size, with the serial pedals centered between the two rows. An open split rejoins at the board output. **Parallel** sends stereo into both rows and blends them with equal headroom. **Left / Right** sends the left channel through Path A and the right through Path B. Mixer gives each path its own level, mute, pan, and polarity. Set Split to **Cross** to send the lows to Path A and the highs to Path B at the frequency you choose. Pan has no effect in Left / Right mode. The board aligns the two paths before it joins them. Switching Split off sends the full stereo signal through Path A. Removing Split folds the pedals back into the main row if they fit.

Enable **Second microphone** in Amp Studio to blend two independently placed microphones. Ctrl-drag over the cabinet face, Shift-drag to tilt, and double-click a spot to aim the selected mic there. The Room menu offers Small room, Studio, Hall, and Arena. Adjust Room mix to blend the ambience.

## Visual effects

- **Echo Chamber.** Drag reflections to set timing and pan, or Shift-drag for brightness. Set Direct signal to zero for a wet-only return and use Stereo width to narrow or widen the reflections.
- **Spring Tank.** Drag the pickup along the tank to change where it hears the springs. Click a spring to damp it. Drive affects the wet excitation, and Tone and Decay shape the tail.
- **Reflection Sequencer.** Drag the numbered points to set delay time and pan, and Shift-drag for brightness. Right-click any point to toggle it. Choose a subdivision to follow the host tempo.
- **Resonance Room.** Choose a root, chord voicing, and octave. Move the resonators to set pan and level, and hold Shift while dragging to detune each one.
- **Acoustic Spaces.** Click the preset list icon to show or hide the 64 spaces. Search by name or filter by type. Selecting a space changes the sound immediately. **Apply** saves the space and knob changes together. **Cancel** restores the last applied settings and closes the editor. The library includes close spaces, rooms and studios, halls and stages, concrete and stone, outdoor echoes, and metallic effects. Try **Silk Booth** for a close vocal, **Wood Live Room** for drums, or **Canyon Switchback** for distant stereo echoes. **Size** spreads or tightens the reflections, **Absorption** damps the highs and shortens the tail, and **Mix** blends the effect with the original sound. The graph shows the timing and relative strength of the early reflections.

## Production effects

**Effect presets.** In **Vinyl Crackle** and **Reflection Sequencer**, click the **Presets** icon to browse ten factory starting points each. Search by name or filter by group, then select a preset to audition it during live playback. Adjust the knobs while listening. **OK** keeps the edits. **Cancel** discards them and closes the editor.

**Bloom Reverb** and **Echo Chamber** share the Acoustic Spaces preset panel and Cancel / Apply controls. In **Echo Chamber**, use the icon rows to choose reflection timing, room motion, and orbit period. In **Bloom Reverb**, click a mode icon to select Room, Hall, Plate, Spring, Modulate, Delay + reverb, Shimmer, or Dynamic. Hover over an icon to see its name. In **Cabinet IR Loader**, the cabinet preview follows the selected factory model. The waveform shows the current impulse response, including a loaded WAV.

**Interactive Dynamic EQ** combines static gain and level-dependent gain in four draggable bell bands. The spectrum shows the input and EQ response. Choose Stereo, Mid, or Side per band and use **Audition band** to hear the focus while the editor is open.

**Tempo Curve Shaper** has drawable Volume, Filter, and Pan lanes. The cycle follows project beats during playback. The Stopped tempo control supplies the clock for monitored audio when the transport is stopped.

**True-Peak Limiter** uses 4× reconstruction and a reported 5 ms lookahead to catch peaks between samples. Set the output ceiling in dBTP and watch the gain reduction history. [ITU true-peak measurement guidance](https://www.itu.int/rec/R-REC-BS.1770/en)

See the [production effects guide](production-effects.md) for effects grouped by task.

## CLAP plug-ins

Use **Manage plug-ins** to scan installed VST3 and CLAP plug-ins or add an individual .clap file. Effects and instruments appear in their respective pickers and in the plug-in and preset library. uDAW saves the plug-in state with the project. On Windows the editor uses standard uDAW parameter controls. Native plug-in editors are supported by the macOS adapter for plug-ins that provide a Cocoa view.

CLAP hosting uses the [minihost adapter by Shakeeb Alireza](https://github.com/shakfu/minihost) and the [CLAP headers](https://github.com/free-audio/clap). Their license notices are in the installed licenses folder.
