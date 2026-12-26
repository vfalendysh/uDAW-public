# Built-in devices

[Plug-in library](README.md) · [Mixing](../mixing-and-effects.md)

These 25 effects and five instruments are part of the application. They have no separate VST3 files. Click an editor image to enlarge it.

[Instruments](#instruments) · [Effects](#effects)

## Instruments

Create an instrument track. Right-click its header and choose **Select instrument**. Find the device by name and use **Edit instrument** to open its controls.

| Editor | What to try |
| --- | --- |
| [![Electric Piano controls](images/host-electric-piano.png)](images/host-electric-piano.png) | **Electric Piano** · Expressive keyboard<br><br>Use Pickup bite to shape the attack. Add a little Tremolo depth, set Tremolo rate, then increase Stereo chorus for width. |
| [![Layered Keys controls](images/host-layered-keys.png)](images/host-layered-keys.png) | **Layered Keys** · Keys and pads<br><br>Choose a Sound, sustain a note and sweep Layer mix. Adjust Filter cutoff, then shorten Release if successive notes blur together. |
| [![Modular Mono controls](images/host-modular-mono.png)](images/host-modular-mono.png) | **Modular Mono** · Monophonic synth<br><br>Start with a simple oscillation and a low-pass filter. Change Cutoff and Resonance before adding modulation. Use the patch bay to trace how a source reaches a destination. |
| [![Program Bank controls](images/host-program-bank.png)](images/host-program-bank.png) | **Program Bank** · Program-based sounds<br><br>Select a Program, play across the keyboard and adjust Brightness. Change Attack and Release to fit the part and set Output last. |
| [![Wavetable Synth controls](images/host-wavetable-synth.png)](images/host-wavetable-synth.png) | **Wavetable Synth** · Changing timbre<br><br>Move Wave position while holding a note, then add Motion. Lower Filter cutoff for a rounder tone and compare at the same Output trim. |

## Effects

In the expanded track or Master header, select **+** next to **Inserts**. Search by name, add the device and click the pencil on its row to reopen it.

| Editor | What to try |
| --- | --- |
| [![Amp Head controls](images/host-amp-head.png)](images/host-amp-head.png) | **Amp Head** · Guitar amplifier stage<br><br>Choose a clean amp first. Add Drive and balance Bass, Mid and Treble. Follow it with a cabinet response if the direct output sounds too bright. |
| [![Compressor controls](images/host-compressor.png)](images/host-compressor.png) | **Compressor** · Uneven dynamics<br><br>Start with a low Ratio. Lower Threshold until only the loud notes change. Leave enough Attack for the first transient and match the level with Makeup. |
| [![Console Drive controls](images/host-console-drive.png)](images/host-console-drive.png) | **Console Drive** · Channel saturation<br><br>Pick a Circuit and increase Drive. Set Tone for the mix, then use Mix and Output trim to retain the original level and definition. |
| [![De-Esser controls](images/host-de-esser.png)](images/host-de-esser.png) | **De-Esser** · Harsh consonants<br><br>Loop a phrase with strong S sounds. Set Sibilance frequency and Bandwidth to isolate them. Lower Threshold and limit Maximum reduction to preserve the rest of the voice. |
| [![Dynamic EQ controls](images/host-dynamic-eq.png)](images/host-dynamic-eq.png) | **Dynamic EQ** · Occasional harsh notes<br><br>Choose the band that contains the resonance. Set its dynamic gain below zero, then adjust Threshold and Release so quieter notes stay clear. |
| [![Gain controls](images/host-gain.png)](images/host-gain.png) | **Gain** · Level between devices<br><br>Place Gain before a drive to change how hard it is hit, or after it to match the bypassed volume. Check the meter before the next processor. |
| [![Graphic EQ controls](images/host-graphic-eq.png)](images/host-graphic-eq.png) | **Graphic EQ** · Broad frequency balance<br><br>Move a single frequency band while listening to the whole mix. Reset it before adjusting adjacent bands. Scroll to reach the higher frequencies. |
| [![Limiter controls](images/host-limiter.png)](images/host-limiter.png) | **Limiter** · Peak control<br><br>Place it after the loudest insert. Lower Threshold until hard accents stop jumping out. Lengthen Release if you hear distortion on sustained low notes. |
| [![Live Loop FX controls](images/host-live-loop-fx.png)](images/host-live-loop-fx.png) | **Live Loop FX** · Short repeat effects<br><br>Choose a capture length and Repeat. Use Capture / Release during playback. Bring up Loop mix, then release the buffer to return to live sound. |
| [![Master Finish controls](images/host-master-finish.png)](images/host-master-finish.png) | **Master Finish** · Finishing a stereo mix<br><br>Start with gentle Bus compression and neutral Tonal tilt. Set Output ceiling and raise Input gain conservatively. Compare against a level-matched bypass. |
| [![Mix Enhancer controls](images/host-mix-enhancer.png)](images/host-mix-enhancer.png) | **Mix Enhancer** · Parallel dynamics<br><br>Select a Character and raise Amount slowly. Match Output trim to the bypassed volume. Listen to the drum attack and bass balance together. |
| [![Modulation Rack controls](images/host-modulation-rack.png)](images/host-modulation-rack.png) | **Modulation Rack** · Movement and width<br><br>Choose Chorus, start slow and increase Depth until a held sound widens. Use Mix to keep the dry attack and compare in mono. |
| [![Noise Gate controls](images/host-noise-gate.png)](images/host-noise-gate.png) | **Noise Gate** · Silence between phrases<br><br>Set Threshold just above the idle noise, then lengthen Release until the end of a held note decays naturally. Shorten Attack if the pick sounds late. |
| [![Parametric EQ controls](images/host-parametric-eq.png)](images/host-parametric-eq.png) | **Parametric EQ** · Focused cuts and shelves<br><br>Engage Low cut below the useful range of the instrument. Sweep a low-mid band to locate boxiness, then make a small cut and compare in context. |
| [![Reference A/B controls](images/host-reference-a-b.png)](images/host-reference-a-b.png) | **Reference A/B** · Level-matched listening<br><br>Load a reference you can use. Select the matching mode, compare the mix with the reference and trim the reference level as needed. Reference audio is excluded from offline renders. |
| [![Reverb controls](images/host-reverb.png)](images/host-reverb.png) | **Reverb** · Simple room ambience<br><br>Set a small Room size and a low Mix. Increase Damping if the room makes consonants or pick attacks too bright. |
| [![Spectral Tamer controls](images/host-spectral-tamer.png)](images/host-spectral-tamer.png) | **Spectral Tamer** · Busy frequency ranges<br><br>Set Focus low and Focus high around the rough part of the sound. Lower Threshold on loud phrases and limit Maximum reduction before increasing Mix. |
| [![Studio Channel Strip controls](images/host-studio-channel-strip.png)](images/host-studio-channel-strip.png) | **Studio Channel Strip** · One channel at a time<br><br>Set Input trim and Low cut first. Make small shelf changes before setting Threshold and Ratio. Compare with the original using Output trim. |
| [![Studio Clipper controls](images/host-studio-clipper.png)](images/host-studio-clipper.png) | **Studio Clipper** · Short peaks<br><br>Start with low Drive. Set Ceiling, increase Softness and compare the loudest hits at equal volume using Output trim. |
| [![Studio Room controls](images/host-studio-room.png)](images/host-studio-room.png) | **Studio Room** · Early reflections<br><br>Choose a small room and start with Early reflections. Add Decay until short notes connect, then reduce Mix until the room sits behind the source. |
| [![Tape and Tube Saturation controls](images/host-tape-and-tube-saturation.png)](images/host-tape-and-tube-saturation.png) | **Tape and Tube Saturation** · Harmonic color<br><br>Select Tape or Tube. Increase Drive until the texture changes, then compensate with Output trim. Reduce Mix for a cleaner attack. |
| [![Tempo Ducker controls](images/host-tempo-ducker.png)](images/host-tempo-ducker.png) | **Tempo Ducker** · Beat-synced dips<br><br>Choose a one-beat cycle, lower Mix and bring up Depth. Move Phase offset to place the dip on the beat. Use Recovery to set when the sound returns. |
| [![Tube Shelf EQ controls](images/host-tube-shelf-eq.png)](images/host-tube-shelf-eq.png) | **Tube Shelf EQ** · Low end and air<br><br>Choose Bass frequency and apply a little Bass boost. Fine-tune with Bass cut, then try Air boost and level-match with Output trim. |
| [![Vintage Space controls](images/host-vintage-space.png)](images/host-vintage-space.png) | **Vintage Space** · Modulated reverb<br><br>Select a space and start with low Mix. Adjust Pre-delay to keep the attack clear, then raise Modulation slightly for a moving tail. |
| [![Volume Pattern controls](images/host-volume-pattern.png)](images/host-volume-pattern.png) | **Volume Pattern** · Rhythmic level changes<br><br>Lower alternate steps. Increase Smoothing to soften the transitions, then move the pattern with Phase offset. Scroll for the remaining steps. |

[Back to plug-ins](README.md)
