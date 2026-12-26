# MIDI, instruments, and arrangement

[Documentation index](../README.md#documentation)

## Clip launcher

Open **Tools → Performance tools → Per-track clip launcher** to arrange audio and MIDI clips in scene columns. Click **New scene** and use the scene controls to name or reorder the scene. Select a cell and choose **Use selected clip**, or hold **Ctrl+Alt** while dragging a timeline clip into a cell. Audio goes on an audio track, and MIDI goes on an instrument track.

Use the cell controls to name the clip, choose **Loop** or **One shot**, and save it. **Preview** auditions the stored slice and keeps the arrangement transport separate. Editing or removing the timeline clip leaves the launcher source available. Projects and portable copies save the grid and its available audio. A cell with missing audio shows that it is unavailable. **Scene launcher** still launches named arrangement sections.

Choose **Immediate**, **Next beat**, or **Next bar** under **Launch quantization**. Double-click a cell or choose **Launch clip** to switch that track. **Launch scene** switches the tracks with playable cells in the selected column together. Tracks with empty or unavailable cells keep their current source. Playback starts immediately from the cursor when the transport is stopped. A launch replaces that track's arrangement clips and leaves its mixer and inserts in the signal path. Launching the same cell again restarts it and releases the previous MIDI notes. MIDI follows the project tempo, while audio repeats its stored slice. The grid shows which cells are queued and playing.

**Return track** brings the selected track back to the arrangement at the running playhead. **Return to arrangement** does the same for every launcher track. Both use the selected quantization. A one-shot returns automatically at the end of its slice. Pause holds the launcher position. Stop and seek return all tracks to the arrangement and clear queued actions. An arrangement loop keeps the phase of active clips across its seam. The saved project contains the grid, and mix export renders the arrangement.

Choose a named section and click **Section to scene** to make a launcher column from the compatible main-lane clips. A cell spans the section, including any rests. Tracks with several audio clips are collected into one audio cell, and MIDI events on a track are combined into one pattern. Source clips stay in the arrangement. Use **Use selected clip** to send a single selected event to a cell.

Click **Start capture** before or during playback. Launch cells and scenes, retrigger them or return tracks to the arrangement. Capture records the audio and MIDI sources the transport actually played, including the arrangement on tracks that returned. Pauses add no time. Click **Finish capture**, stop playback and choose **Review capture**. The review shows the destination time range and clip count. **Apply** appends editable clips after the existing arrangement as a single Undo step. **Cancel** keeps the capture for a later review. **Clear capture** discards it. Appending preserves launcher source references and the elapsed playback timing. A tempo-linked audio slice is rendered when its original timing cannot be represented at the append destination with its existing loop settings.

## Instrument tracks and MIDI

![Piano roll with MIDI notes on the beat grid](images/roll.png)

*The height of a note sets pitch. Drag its right edge to change duration.*

In the piano roll, **Shift-drag** to box-select notes, **Ctrl-click** to toggle individual notes, or press **Ctrl+A** to select the active pattern’s notes. Drag selected notes together to move them, or drag a selected note’s right edge to resize them together. **Ctrl+X/C/V** cut, copy, and paste notes. Paste starts at the last grid position you clicked in the active pattern. The velocity slider and Quantize act on the selected notes when a selection exists.

In the arrangement, **Ctrl-click** MIDI patterns to add or remove them from the selection. Drag them together or use the right-click menu to cut, copy, duplicate, split at the playhead, mute, or delete them. Paste a group at the playhead on compatible instrument tracks. The paste preserves its beat spacing and track offsets, and the project remembers the selected patterns.

Choose **Track → Add track → Instrument track**. Double-click an empty lane to create a pattern. Double-click a MIDI clip to open or close the piano roll directly under its track. Click **Close** in the editor header or press **Esc** while the roll has focus to hide it. Right-click the roll for the note grid, editing actions, and view controls. The roll shows every pattern on the track. Click a pattern to edit it, or double-click a gap to create a pattern there. Drag the bottom grip to resize the roll. The note names and grid fill its height, and the slots follow the arrangement's timeline and zoom. Click an empty cell inside a pattern to add a note. Drag the body to move it, or drag the grip at its right end to change its length. Dragging past the end of a regular MIDI clip extends it into empty space up to the next clip. Looped, linked, and position-locked clips keep their existing pattern boundaries. Use the velocity slider for the selected note or use **Quantize** to snap note starts to the piano-roll grid. Drag a clip's right edge to repeat it. Choose **Make repeats independent** from the clip menu to edit a variation.

Track Settings lets you choose a MIDI input and switch from the built-in keys to a VST3 instrument. Select or arm an instrument track to play it, and use the transport's recording and count-in controls to capture a take. MIDI takes retain note velocity, sustain and pitch bend. You can record instrument and audio tracks together. Use **File → Import → MIDI** and **File → Export → MIDI** for Standard MIDI Files. **Export → Mix** renders instrument tracks through their mixer channels and Master.

### Play from the computer keyboard

Select an instrument track and open **View → Virtual keyboard** or press **Ctrl+Shift+K**. Click the keyboard to focus it. The white and black keys show their computer-key assignments. At the default octave, **Z**, **C**, and **B** play a C-major chord. Use the octave buttons to shift the two-octave range, and the **Velocity** slider to set the strength of the next notes.

Arm the selected track and start **Record** before playing to capture MIDI without a hardware MIDI input. The keyboard uses the track's MIDI processors and its chosen recording tap. The saved hardware input stays available. Only mapped, unmodified keys become notes while the keyboard has focus. Text and search fields keep their normal input, and modified shortcuts and the Space transport shortcut remain available. Changing octave, switching tracks, losing keyboard focus, or closing the keyboard releases held notes. Release a held computer key before playing it again after one of those changes.

### Set the MIDI processing and recording tap

Open an instrument track’s **Track Settings → MIDI Processing**. Use **Add** to insert a pass-through slot. Choose **Live Quantize** under **Selected processor** to move incoming notes forward to the next grid line. Choose quarter through thirty-second notes, with **T** for triplets. Notes on a grid line start immediately. The release moves by the same time as the attack. The grid follows tempo, swing and bar boundaries. Raw takes keep the performance and run through the rack on playback. Processed takes keep the resulting timing and skip a second pass.

### Clean Up MIDI

After converting audio to MIDI, select the resulting instrument track. Open **Track → MIDI tools → Clean up MIDI** or use the same submenu on the track header. Choose an editable melodic track and limit the edit to selected clips or note starts in the ruler selection if needed.

**Detect scale** uses Muse on the whole source track. The percentage shows how much of the weighted phrase fits the proposed scale. Check the key and choose **Manual** to override it. If detection is inconclusive, scale edits are skipped. **Project Settings → General → Project key and scale** stores a manual key or automatic detection with this project. In **Project + sections**, keys on the Override Track take precedence. An unspecified project key leaves sections without a key unconstrained in that mode.

- Octave correction looks for a large isolated jump that returns to the previous register. Choose a semitone threshold and keep, correct or delete such jumps. Simultaneous notes are excluded from this check.
- Choose whether to keep, move or delete out-of-scale notes. Protect short passing tones or choose Strict. Pitches are evaluated after clip and section transposition. Low and high limits fold notes by octaves where possible.
- Use minimum duration and velocity to filter weak detections. Zero disables either filter. Duplicate merging keeps the stronger velocity and longer duration. Trim or merge overlapping notes on the same pitch and channel.
- Green notes stay, yellow notes change and red notes will be removed. **Original** and **Cleaned** audition up to 16 beats of notes around the first change at the playhead tempo. This comparison uses the track sound and omits controller automation. **Apply** writes a single undoable edit. Cancel leaves the original intact.

Only active main-lane patterns are eligible. Locked, linked, generated, comp and launcher material is skipped. A loop is edited once at its first iteration and the result repeats. Partial time selections skip repeating clips to protect notes outside the selection.

### MIDI Randomizer

Select an editable instrument track and open **Track → MIDI tools → MIDI randomizer**. The phrase starts at the beginning of the bar containing the ruler selection start or, without a selection, the playhead. The initial key and scale follow the project at that bar. Choose an octave and 1, 2, 4 or 8 bars. Meter changes adjust the number of steps in each bar.

Increase Density for more notes. Syncopation favors offbeats. Variation controls how much later bars depart from the opening motif. Keep the seed to repeat an idea or choose **New seed** for a different one. The first note of each bar anchors the root even at zero density. **Preview** plays the displayed notes through the instrument without track inserts. **Stop** or changing a setting stops the audition.

**Apply** adds one editable MIDI clip. The printed notes bypass MIDI processors so Seeded Melody cannot expand them twice. Undo removes the clip in one step. The project stores the notes, not a live generator. Cancel leaves the arrangement unchanged.

### Live processing

Choose **Seeded Melody** and a seed from 1 to 8 for a one-shot phrase. Play a note to trigger four sixteenths. The same seed repeats the same intervals on each trigger. Use one melody slot per track. Put Live Quantize before it to move the entire phrase or after it to quantize each step. A clip or pattern boundary ends the phrase.

Select a slot to move it up or down, bypass it, or remove it. **OK** keeps the order and tap with the track. **Cancel** restores the opening settings. The track can hold up to eight slots. Projects reopen with unavailable processors listed by ID and passing MIDI through.

**Record MIDI** selects what goes into a take or into **Capture recent MIDI**. **Raw MIDI** records the original note positions, pitches, and controllers and plays those notes through the current chain. **Processed MIDI** records the chain’s output as editable notes. Moving or transposing a processed note keeps it processed. New piano-roll notes start as raw MIDI. Both types can share one pattern. Playback, bounce, and Standard MIDI File export apply the track chain to raw notes and use the stored processed notes directly.

The chain processes notes before the instrument. Controllers and pitch wheel retain their original channel, values, and timestamps. Stop and seek reset the sounding notes. The timeline restores held notes and controller values when playback resumes or loops. Switching monitor tracks or changing the chain releases live notes on the affected track. Up to 192 live messages can wait per track. If this queue fills, uDAW clears it and releases that track’s live notes so an overloaded input cannot leave an instrument sounding.

### Lock pitches to the Override Track scale

In **Track Settings → MIDI Processing**, set **Scale Lock** to **Highlight only**, **Lock note editing**, or **Lock note editing and live input**. The latter two snap entered pitches to the nearest scale note at the edit position. Ties go to the lower pitch. Sections without a key stay chromatic. Named drum rows stay chromatic so their pad assignments keep working.

Click the piano roll to add a note or drag a note to change its position. For keyboard entry, focus the piano keys, use the arrow keys to choose a pitch, and press **Enter** to add it at the last grid position you clicked. Hold **Space** to audition. The track setting also applies to pasted notes, transposition in Transform Notes, and pitches added or changed in the MIDI event list.

With live lock enabled, controller notes snap after the MIDI processor chain. A held note keeps its output pitch until release, even across Override Track sections. **Raw MIDI** captures the original input for later editing. **Processed MIDI** captures the locked sound as editable pitches, which playback, bounce, and MIDI export use directly. Changing the mode leaves existing stored notes intact.

### Strum chords and ramp note timing

Right-click the piano roll and choose **Transform notes with preview**. The transform uses the selected notes in the active pattern. With no note selection, it uses all notes in that pattern. The diagram shows the original outlines over the changed notes. Click **Preview** to listen, **Apply** to keep the edit, or **Cancel** to discard it. One Undo reverses an applied transform.

- **Strum chords** spreads simultaneous notes on each MIDI channel from low to high or high to low. **Maximum spread** sets the time from the first to the last note, in note values. A positive **Curve** puts the first notes closer together. A negative curve puts the last notes closer together. **Move with starts** preserves each note’s length where there is room before the end of the pattern. **Keep fixed** keeps the original end of each note. The strum can narrow to fit the available space.
- **Timing Ramp** opens or closes the gaps progressively across the selected phrase. Choose **Speed up** to bring later notes closer together or **Slow down** to bring earlier notes closer together, then set **Strength**. The first and last starts and the latest end stay fixed, and notes that start together still start together.

### Play Copper Duo with a MIDI controller

Open the instrument editor and click the **Presets** icon to search 100 factory sounds and your saved presets. Filter the list by type. Select a sound to audition it while playing MIDI and adjust its knobs. Choose **Apply** to keep it, or **Cancel** to discard the audition and close the editor. Pitch bend, modulation and sustain work during audition. Mapped knobs and faders edit the sound after you apply it.

Choose **Save…** to store the current sound as a `.udawcopperduo` file. Presets saved under the workspace's `Presets/Copper Duo` folder appear under **My patches**. Use **Open…** to load a preset from any folder. Presets carry the sound and leave your MIDI encoder mode as set.

Connect your MIDI controller. In an instrument track's **Track Settings**, select the controller's MIDI input and choose **uDAW Copper Duo** as the instrument. Select or arm that track to play. Choose the port that sends notes if the controller exposes a separate DAW control port.

Keys send notes and velocity. The pitch strip bends up to two semitones, the modulation strip adds vibrato and filter movement, and a sustain pedal holds released notes. **Mono** plays the last held note through both oscillators. **Duo** sends the lowest held note to oscillator A and the highest to oscillator B. A single key in Duo plays both oscillators at that note. Both share one ladder filter and a pair of envelopes. Try **Duo fifths** and hold two notes to hear the split.

In your controller's user map, assign the eight encoders to CC 74, 71, 76, 77, 93, 18, 19, and 16 for cutoff, resonance, LFO rate, wheel vibrato depth, drive, Wave A, Wave B, and detune. Assign the four faders to CC 82, 83, 85, and 17 for amp attack, decay, sustain, and release. For relative encoders, match the controller's setting in **MIDI encoder mode**. Faders use absolute values.

For a slow cinematic swell, choose **Load preset → Desert Drone** and hold two low notes a fifth apart.

Right-click a pattern and choose **Transpose pattern** to set its semitone offset. Choose **Follow section transposition** in an instrument track’s menu to also apply the MIDI transposition from each Override Track section at note start. Playback and MIDI exports use both settings.

**Modular Mono.** Choose **Track → Add track → Modular synth track** to open the instrument with a four-bar gate region. Click **Run** to play and edit its pattern with the transport stopped. Select a step to change its note, switch it to a rest, add an accent, or glide from the previous note. In **Project** clock mode the gate region controls where the pattern plays. Use **Internal** for a separate tempo. In the patch bay, click an output and then an input to connect them. Click an input with no output selected to disconnect it.

## Analog Synth

On an instrument track, choose **Analog Synth** in Track Settings and click **Edit** for presets and controls. The synth has two oscillators, a resonant four-stage low-pass filter, and an ADSR envelope. The filter LFO and arpeggiator use project-tempo note divisions. The patch is saved with the project and included in WAV export.

## Instruments and sounds

- **Track patches.** Select a track and open **Track → Patches → Track patches**, also available from the track’s right-click menu. Search or filter the factory and user patches by group and type. Selecting a patch loads its instrument and inserts and previews it on the current track. Use **Play** to listen, **OK** to keep the edit, or **Cancel** to restore the opening sound. **Track → Patches → Save patch** opens the save dialog directly. It is also available from the track and mixer right-click menus and from the patch browser. **Full sound** includes any instrument or sampler. **Mix & FX only** works on both audio and instrument tracks and keeps the destination instrument. To transfer a sound directly, choose **Patches → Copy track patch** on the source and **Patches → Paste track patch** on the destination. Pasting between audio and instrument tracks transfers Mix & FX and keeps the destination instrument. Pasting a patch keeps the destination clips and input routing. **Delete patch** moves a user preset to the Recycle Bin.
- **Sound and loop library.** Open **Track → Rhythm loops**. Browse the original Studio Drums collection or add a folder of audio and MIDI files. Search by name or pack and filter by format, BPM and key. Use tags such as `[118bpm] [Am]` in filenames to fill the BPM and key fields. With **Match project tempo** enabled, previews begin on the next beat during playback. uDAW matches the tempo of built-in loops and stretches tagged audio within its supported stretch range. Insert MIDI loops as editable patterns.
    - For a tagged audio loop, move the playhead to the destination and set a key in **Override Track**. The library shows the section key and proposed semitone shift at the snapped insertion point. Turn on **Match section key** to transpose by the proposed offset. For example, a `[120bpm] [C major]` loop suggests `+2` in D major. A single pitch shift can align roots across different scales. In that case, choose a **Semitone override** explicitly.
    - Preview and Insert use the same tempo and pitch settings. Tempo matching preserves pitch and transposition preserves the adjusted loop length. If the file lacks a trusted tempo or key tag, or the target section has no key, the library defaults to plain audio. Pick **Match project tempo** for a tempo-only result when the BPM is known. Inserting a corrected loop saves a new audio source in the project and leaves the input file intact. Undo removes the inserted clip.
- **Sampler.** Drop an audio file on an instrument track or open **Track → Sound tools → Sampler**. Load or drop a source, set its trim and root note, then apply. **Slices** divides the trim evenly into one-shot pads from MIDI note 36 onward. Set it to 0 to play the trimmed sound chromatically. The pads audition the draft before you apply it. Projects and saved patches can carry the sample asset with them.

  **Audio edits → Convert → Send to sampler** analyses the audible clip trim as it prepares a new instrument. When the trim has one stable pitch, Sampler shows the detected note beside **Root MIDI note** and uses it as the starting root. Quiet, percussive, short, and harmonically ambiguous clips keep the C4 default (MIDI note 60). Set the root manually at any time. Previewing the pads keeps your draft root, and Apply saves it with the sampler. The chosen root travels with the project and with full sound patches.

  Open **Keyboard map** from Sampler, drop several audio files into Sampler, or drop them together on an instrument track. The files fill equal ranges across MIDI notes 0–127 in drop order. Select a zone to edit its root, trim and endpoints, or drag the handles on the keyboard strip. Click a key to audition its mapped sound. The first listed matching zone plays when ranges overlap. Keys outside the ranges and keys assigned to unavailable audio are silent. **Apply** saves the map in one Undo step. Full sound patches and portable projects include the available sample audio. If a zone is marked missing after opening a project or patch, select that zone and choose **Relink** to restore its audio while keeping its range, root and trim. Single-source slice and grain patches still open in the regular Sampler.

- **Drum pads.** Select an instrument track and choose **Track > Sound tools > Drum pads**. Banks A through D cover MIDI notes 36-99 in order. Click a pad to select it and double-click or choose **Preview** to hear the draft. Drop one audio file on a pad or use **Load file**. Hold **Shift+Alt** to drag a regular timeline audio clip onto a pad, or choose **Use selected clip** to render the selected timeline clip into the selected pad. Dropping a new sample on an occupied pad offers **Replace** and **Keep pad**. Replacing the sample keeps the pad settings.

  Each pad plays its trimmed audio as a one-shot. Adjust gain, pan, tuning, velocity response and reverse independently. At 0% velocity response every hit uses the same level. At 100% the note velocity controls the level. Pads in the same nonzero choke group release earlier hits when another pad in the group plays. **Apply** commits the kit in one Undo step. Full sound patches and portable projects carry the available pad audio. A missing pad stays assigned and silent until **Relink** restores its audio.
- **Guitar and bass tones.** Start with a factory Track Patch or add Amp Head, Cabinet IR Loader, and the Guitar Pedalboard in Track Settings → Inserts. Edit the processors in the insert chain to shape the sound. On a track with a saved older rig, **Legacy guitar rig** opens its amp, cabinet, microphone, and pedal controls. The Signal Path shows this stage before the inserts.
- **Patch macros.** Adjust brightness, motion, ambience and punch while the project plays. **Store 1–4** saves the current settings into the corners in bottom-left, bottom-right, top-left and top-right order. Drag the pad to blend the four settings. The macro values and corners are part of the track patch.
- **Drummer regions.** Right-click a generated Auto Drummer clip and choose **Edit drummer region** to change style, intensity, complexity, kit pieces and fills. You can edit the resulting notes directly in the piano roll. Direct note edits turn the region into a regular MIDI pattern.
### Factory instrument and sampler patches

Choose **Sliding Bass Steps** and hold a note while the transport runs. The Modular Synth plays a sixteenth-note pattern with accents and slides. Open its inserts to adjust the lower octave, drive and tempo delay.

**Glass Mallets** maps nine original synthesized bars across the keyboard. Open the sampler keyboard map to set the amplitude attack and release for all zones. The filter moves from its start frequency to its end frequency over the decay time. Set decay to zero to bypass it. EQ and chorus remain editable in the insert chain.

**Vowel Steps** puts three synthesized vowel sounds on MIDI notes 36 through 47. Each four-pad row plays the same sound at the original pitch, three semitones up, seven semitones up and an octave up. The pitch variants preserve the vowel sound. The rows start panned left, centre and right. Edit individual pans on the pads.

### Program Bank

Select **Program Bank** as the instrument to play a multichannel MIDI part. The Program dial sets the default voice. A MIDI Program Change selects one of 128 original synthesized sounds on its channel. The dial starts at 1 and MIDI program numbers start at 0. Channel 10 plays percussion on keys 35 through 81.

The event list shows program changes. They follow the notes through MIDI recording, import and export. Starting playback in the middle of a song restores the most recent program on each channel, including changes in previous clips.

## Drums

Choose **Track → Add track → Drums** to load Studio Drum Kit on an instrument track and open the inline drum editor. Double-click an empty spot to create a MIDI pattern. Click the grid to add hits to the named drum rows, right-click a hit and choose **Delete** to remove it, or click a row name to audition its sound. Use **Piano roll** and **Drum grid** to switch views while keeping each note’s timing and velocity.

For a drum plug-in on an existing instrument track, select **Drum grid** in its inline MIDI editor. The rows follow the General MIDI drum map, and the plug-in plays the hits. Drag the editor's bottom grip to resize the rows. The open editor mode is saved with the project and can be recalled in a named editing view.

Open **Drum tools** in the inline editor to generate a part with **Auto Drummer** or open **Drum pads and grooves**. Use **Insert** in the pad window to place an editable groove on the same track. To record what you play on the pads, arm the drum track and start recording from the transport.

**Advanced step sequencer** opens from the clip menu or inline editor. Choose up to 128 steps per pattern. The page selector shows 16 at a time. Click a cell to toggle it, or right-click it to select a hit without changing it.

- **Lane steps** sets an independent cycle. Auto follows the overall pattern length. For example, a 5-step kick and a 7-step snare each repeat until the pattern ends. A partial cycle stops at the end of the pattern. The next pattern repetition starts both cycles at their chosen offsets.
- **Lane direction** runs forward, backward, or back and forth without repeating the endpoints. **Lane offset** advances through this sequence. The grid shows the resulting order. Editing a repeated hit updates every occurrence of that source step.
- Set velocity, repeats, and chance for the selected hit. **Gate** sets the length as a percentage of each repeat. Auto uses the original short drum gate. **Timing shift** moves all repeats of the hit by a percentage of one step. Hits stay inside the pattern. Chance uses the source step, so direction and offset preserve the original decision.
- **Duplicate linked pattern** keeps lane and hit edits together across copies. **Convert steps to MIDI notes** keeps the generated notes and removes the step controls from all linked copies. Make a copy independent first to convert it alone. Undo restores the prior design.

For **Pulse Grid**, load **uDAW Pulse Grid** from the instrument picker in Track Settings. Its plug-in editor holds the A/B patterns. MIDI note 0 gates the internal sequence, and mapped MIDI drum notes trigger individual hits.

## Auto Drummer

Open **Auto Drummer** from an instrument track's settings. Choose one of [60 rhythm styles](../RHYTHM_STYLES.md), a variation, playing feel, complexity, fill frequency, and a bar range. **Follow the backing mix** listens to Master with the drum track excluded and uses changes in energy to shape entrances, accents, and allowed fills. The built-in kit is available on any instrument track. Generated patterns are MIDI clips with editable notes. **Replace** explicitly replaces clips wholly inside the chosen bars.

With **Play with song** selected, **Play** runs the project transport and auditions a temporary drum part in the selected bars. Change the style, variation, feel, complexity, or fill frequency as the song plays. Adjust **Preview level** to balance the audition. Use **Pause** to hold the playhead and **Stop** to return to the start. **Generate** commits the part. Turn off **Play with song** to hear a short drum-only audition of up to four bars.

**Fill to end of longest track** sets Bars from First bar through the last bar containing an audio or MIDI clip. Turn it off to restore the manual bar count.

## Auto Bass

Open **Auto Bass** on an instrument track and choose the Chord Track or a MIDI track for harmony. Pick a shared rhythm style or one of the Held Roots, Pulse, and Walking shortcuts. Choose an optional Groove track to follow its kick drum rhythm. Lower **Complexity** for a simple root part. The notes are editable MIDI, and you can choose the Warm Bass patch or keep the destination instrument.

## Song sections

Set a ruler range and choose **Name Ruler Range as Song Section** from the ruler menu. To arrange a section, put the playhead at an empty destination and right-click the named section. **Move Section to Playhead** and **Duplicate Section to Playhead** place its audio and MIDI together at the nearest bar. Clips crossing the section boundaries are split where needed. One Undo reverses the operation.

Drag a named section’s ruler label onto another section to reorder them. A leftward drag places it before the target and a rightward drag places it after. Audio, MIDI, chord changes, markers, and track automation move together. Tempo and meter stay anchored to the ruler.

## Chord track

Choose **View → Timeline → Chord track** to show the chord lane below the ruler. Double-click a beat to add or edit its chord and right-click for more editing options. A chord carries forward until the next change or a **No chord** entry. Auto Bass can use the chord lane as its harmony source, and song sections carry their chord changes with them.

## Muse

![Muse showing the chromatic wheel and fretboard](images/wheel.png)

*Use the highlighted pitches on the wheel to find the same notes along the neck.*

![Muse fretboard and progression choices](images/guitar.png)

*Try a progression, then use the fretboard to look for another way to play it.*

Use **Chromatic wheel** next to the source note controls to see the twelve pitches arranged clockwise from C. Select a scale note to see its chord. Drag or use the arrow keys to step through the scale, then press Enter to listen. Enable **Transpose scale** to shift the whole scale by semitones. This leaves the notes in the project unchanged.

Click **Muse** in the transport, between the Mixing Console and Tuner buttons. If the full console is in the main window, return to the arrangement first. Choose a source track on the left to analyze its MIDI notes or transcribe single-note audio. The key and scale list shows how much of the phrase fits each result. Use the **Piano** and **Guitar** icons to switch between three octaves of keys and a 24-fret neck. The piano colors the entire key face for scale tones, and the fretboard centers labels inside note circles. The root has its own marker in both views. Use **A**, **iv**, or **A / iv** to select note names, scale degrees, or both. The **Source notes** icon adds amber markings for the notes used by the selected track. Choose **Triads** for three-note chords or **Full (7ths)** to add the diatonic seventh. Scale notes are blue. Highlighted triads are coral and highlighted seventh chords are green. Use the scale icon above the diagram to show the whole scale, or select a Roman numeral to show the chord for that degree. Hover a numeral to see the chord name. Hover a chord in a progression card to highlight its tones, or click it to select the same degree and browse fretboard positions or piano inversions. Click **Refresh** after changing the source track's notes or recording another take.

In Guitar view, use the two small toggles to switch between the full-neck **Fretboard** and **Chord shapes**. Chord shapes shows the playable seventh chords side by side, with the low E string at the bottom of each horizontal diagram. The open position uses the first four frets and allows open strings. Move the arrows to change position one fret at a time. Hollow circles mark open strings, and crosses mark muted strings.

Use **Detected scale** or choose Ionian, Dorian, Phrygian, Lydian, Mixolydian, Aeolian, or Locrian over the detected tonic. The instrument view, chord choices, and eight progression cards follow the selected mode. Scroll the progression strip horizontally for the other cards.

Open **Ideas** to work with the whole track, a time range, two or four bars, or a named section at the playhead. Pick **Settled**, **Darker**, **Unresolved**, **Open chorus**, or **Darker bridge**, then use **Play idea** to hear it with a loop of the source phrase. Audition uses an isolated preview with a built-in accompaniment. Progression cards have their own play buttons. Select an individual chord and choose **Play chord** to hear it on its own against the phrase.

Use **Use idea**, **+ Chord**, or drag chords from progression cards to build a sketch. Select a sketch chord to change its duration, move it, or remove it. Click **Chord lane** to place the sketch at the playhead, or drag that button onto the Chord Track. **Add MIDI** creates an editable MIDI clip on a new track with held chords or an arpeggio. The project saves your sketch and Muse settings.

Muse shows source notes shared by a chord. With **Follow chords** enabled, the piano and fretboard highlight chord tones during project playback or an audition. Guitar **Easy shapes** favors open strings, fewer fingers, and shorter stretches within the current position.

## Guitar Harmony

Open **Tools → Guitar harmony** while working in the arrangement. Choose a root note and scale, or follow the Override Track key at the playhead. Pick triads or seventh chords and select a scale degree to see standard-tuning guitar shapes. Use the two shape buttons to compare fingerings. The tool follows the project as you navigate and lets you explore chords without editing the arrangement.

## Bounce an instrument to audio

Select an instrument track and choose **Track → Bounce Instrument to Audio**. uDAW renders the instrument and its channel effects to a new stereo audio track, keeps the original notes editable, and mutes the source to avoid doubling the sound. In the track's context menu, **Bounce to Audio → Keep Source Audible** leaves both tracks playing.

Click a track header, then Shift-click another to select the range. Ctrl-click adds or removes individual tracks. Right-click a selected header and choose **Merge tracks**, or use the same command in the **Track** menu. The dialog starts with the selected tracks checked. Merge renders audio or instrument tracks that share an output into a new stereo track. Shared reverb and delay returns stay with the live mix. **Mute source tracks** keeps the original tracks editable and prevents them from doubling the merged audio.

## Override Track

Open **View → Override track** to see the project's settings as sections below the ruler. Right-click in the lane and choose **Split at this bar** to make a section boundary. Double-click a section to edit it. You can restore its project defaults or merge it into the previous section from the same menu.

Each section can use the project tempo and time signature or specify its own. To make a tempo ramp, split at both ends of the section and enter the start and end BPM. The last section has an open end until you split it. Key and scale highlight notes in the piano roll and suggest chords in the chord editor. Eighth-note swing changes MIDI playback timing. The piano roll keeps the original note positions for editing.

Click subdivision sets the number of clicks per beat, and accent groups mark the first beat of each group. For example, enter **2+2+3** in a **7/8** section. The transport metronome uses these settings during playback, and the count-in uses the settings at the recording start.
