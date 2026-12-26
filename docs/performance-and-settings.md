# Looping, controllers, and preferences

[Documentation index](../README.md#documentation)

## Tuner

Open **Tools → Performance tools → Tuner** and play one string at a time. Mute the others and let the reading settle.

![Tuner needle showing a slightly sharp note](images/tuner.png)

*A positive reading means the note is sharp. Lower the pitch slightly and play the string again.*

## Live looper

Arm one or more audio or instrument tracks, then choose **Transport → Live looper / keep layers**. The looper uses the ruler range rounded out to full bars, or one bar at the playhead. Each pass plays the captured layers alongside the project while you record another. **Stop** keeps the passes as editable clips on the main lanes, and Undo removes the session's new layers together.

Open **Auto Looper** beside the tuner or from **Tools → Performance tools**. The looper and tuner open centered over uDAW. Close either tool to return focus to the main window. The gear opens **Looper Settings** for input and channel, monitoring, gain, pan, EQ, dynamics, reverb, delay, and VST3 inserts. Choose an audio input there before recording. An empty looper starts at the project tempo at the playhead every time you open it. Recorded and loaded takes retain their original tempo. You can change it or choose **Use project tempo** from the tempo menu. The count-in defaults to **1 bar**, with four clicks in 4/4. Use the count-in icon to turn it on or off and its dropdown to pick **1–4 bars**. The looper's transport runs independently of the arrangement and its playback shares the selected audio output.

Choose 1–64 bars and 1–5 new passes, then press **Record**. The other top-row settings persist across app restarts. The looper prints its effects into each new layer. After the last pass it starts recording the performance automatically. **Stop** keeps the takes in the looper. **Play** repeats the layers and plays the performance once over them. Press **Record** again to overdub the existing loop. A new performance replaces the previous performance when captured. **Clear** discards the takes currently in the looper.

In **Looper Settings → Behavior**, enable **Turn off metronome after the base loop** to silence the click when the first pass finishes. The metronome returns when you stop recording if you had enabled it. **Passes** controls the number of layers recorded automatically.

Enable **Count in before performance** to repeat the selected count-in after the last automatic pass. Both count-ins use the selected metronome sound, volume, and output. The loop plays during the performance countdown so you can adjust your instrument before the performance is captured.

Set **Behavior → Loop cleanup** before recording. **Align first strum** moves the whole attack to the bar line. **Fit loop timing** stretches the audio after the first attack to fill the loop at the original pitch. **Smooth loop join** blends the tail into the next repeat. After the chosen passes finish, the cleaned backing switches in at a loop boundary while the looper keeps running. Use **Play preview** to audition a retained take or **Restore original loop** to restore that take while keeping the automatic settings for the next recording.

**Save loop** writes the takes as WAV files and stores the looper settings beside them in the project's **Loops** folder. Before a project is saved, it uses the workspace’s **Loops** folder. Use **Open loop** to load a saved loop and keep overdubbing. **Add to tracks** is a separate action that places the selected takes at the main project’s playhead in one undoable edit.

## Keyboard shortcuts

Press **Ctrl+Shift+P** or choose **View → Command palette** to find and run a command by typing its name. Try `split`, `export MP3`, or `add audio track`. Results show their menu location and current shortcut. Use the arrow keys to select a result, Enter to run it, and Esc to close the palette.

Open **Help → Keyboard shortcuts** or the **Shortcuts** tab in Settings. Search for a workspace command, select it, and choose **Change** to press a new shortcut. The editor identifies the command if the key is already assigned. **Clear** removes the selected binding. **Reset key** restores its key from the current preset, and **Reset all** restores the entire preset. Choose **uDAW Default** to restore the original bindings. Click **Apply** to save.

The **Editing** preset adds single-key shortcuts for tools and markers. The **Recording** preset adds shortcuts for Record, Stop, and recent capture. Menu labels show the active workspace shortcuts.

## MIDI controller and control surface

Open **Edit → MIDI control**, choose the controller input, select a transport or mixer action, and click **Learn**. Move a fader or press a button, then click **Apply** to save its mapping. A mixer mapping can follow the selected track or control a strip in the current bank of eight tracks. Map Previous Track Bank and Next Track Bank to move between banks. Select a feedback output if the device accepts the matching MIDI notes or CC messages for its LEDs or faders.

## AI commands

On Windows, choose **Codex CLI** in **Settings → AI** to use the installed Codex and its existing login. Leave the model field empty to use the CLI default. **Test connection** checks the login and launcher before you use AI Commands, Arrange, or Refine mix. The prompt and project details go to the Codex service.

Open **Settings → AI**, choose GPT, Gemini, Grok, or Claude, and click **Open key page**. Sign in and create an API key in your browser, paste it into uDAW, then click **Load models**. Choose a model or enter its ID yourself. Use **Test connection** to check it before applying. uDAW stores the key in Windows Credential Manager.

Click **AI** at the far right of the transport to open the chat panel. Send a request such as “Add an audio track called Guitar,” “Set the tempo to 110 BPM,” “Move the bass track up,” “Mute the guitars,” or “Play only the vocal track.” You can also ask for playback, pause, stop, solo, gain, pan, mute, and fades on audio clips. Sending clears the input. You can send more messages while one is running. uDAW processes them in order and waits for you to apply or cancel an active edit preview. One **Ctrl+Z** undoes each applied batch. The provider receives the current request, relevant track and clip metadata, and recent conversation for follow-ups. uDAW does not attach recordings or their file paths.

uDAW remembers up to 60 completed exchanges for each saved project on this computer. It stores them as plain text in JSON files under `%APPDATA%\MyDaw\AI History`, keyed by project path. **Save As** copies the conversation to the new path. Moving the project manually or opening it on another computer starts a fresh conversation. An untitled project's history stays in memory until the first save. Raw API traces, pending requests, approval settings and credentials are excluded. Keep secrets out of chat messages.

Each new edit or arrangement request shares up to ten recent exchanges with the selected provider, including whether an edit succeeded, failed or was canceled. Changing providers keeps the conversation. Reopening a project never runs old requests. On supported OpenAI models, uDAW marks large reusable instructions and reference data for prompt caching. The current question and recent conversation stay outside that cache write. Other OpenAI requests use the model’s default caching behavior. If debug mode is enabled, click a reply and look for `usage.input_tokens_details.cached_tokens` in the response to check reuse.

Click **Arrange** to shape the whole song, including tracks outside the selection. Leave the prompt blank or give it a direction like “Let the solo and street sounds carry the middle eight bars.” The AI provider receives a summary of timing, markers, chords, track names, instruments, levels, repeated audio sources, approximate waveform peaks and MIDI pattern lengths and note counts. It receives no recordings. Peaks describe source audio before effects and can be missing for uncached clips.

Review each section’s starting bar and relative level changes, then click **Apply**. Enable **Auto apply changes** before clicking **Arrange** to skip review. A track marked **Off** fades out for that section. Unlisted tracks play at their original levels. You can edit the resulting mixer gain curves or undo the entire pass with **Ctrl+Z**. Undo before trying another pass on the same tracks.

Arrange leaves the clips, faders, effects and pre- and post-effect automation in place. It skips muted, locked and frozen tracks and protects existing or bypassed mixer gain automation. If the timeline already has range markers or lacks space for all the new sections, it keeps the existing markers and only changes levels.

| Area | AI controls |
| --- | --- |
| Tracks and mix | Add audio tracks, change track order, mute, solo, adjust gain or pan, and play a single track. |
| Transport and tempo | Play, pause, stop, and set the project tempo. |
| Clips | Mute audio clips and MIDI patterns, or add and adjust audio fades. |
| Song arrangement | Create section markers and smooth changes in mixer gain with **Arrange**. |
| File operations, recording, routing and other automation | Use the corresponding controls in the app. |

If the provider returns HTTP 429, wait for the indicated retry interval or check the specific API limit shown. For credit and spending limits, check the provider’s billing settings. uDAW does not automatically retry the failed request.

## Transport appearance

![UI settings for the transport and display](images/ui.png)

*Choose the transport buttons and display style independently.*

In **Edit → Settings → UI**, choose **Transport buttons** and **Transport display** independently. **Deck** gives the center buttons a raised face and illuminated symbols. **Classic** restores flat controls. **Digital** gives the clock and volume meter a glass finish with segmented digits. Choose **Classic** for the original text readout and flat volume meter. Both displays support typing a tempo or using the up and down arrows.

Choose **Apply** to keep these preferences across projects and restarts. **Cancel** leaves the existing settings in place. To use the new buttons with the previous clock, select **Deck** and **Classic**.

## Interface language

Choose **Edit → Settings → UI → Language** for English, French, Spanish, German, Italian, or Ukrainian. The setting applies to the interface and is saved for the next launch. The app reads JSON catalogs from the `languages/` folder next to `uDAW.exe`. Missing catalogs or entries use hardcoded English. Project names and track names stay as entered.

Add a language by placing a UTF-8 file such as `pt-BR.json` in that folder. Give it a `languageName` entry such as `"Português (Brasil)"` and use English UI text as the keys for its translations. Reopen Settings to find the new language in the dropdown.

## Software updates on Windows

This portable beta uses manual downloads. **Help → Software updates** can report that online updates are unavailable because the signing key is unconfigured. Check [GitHub Releases](https://github.com/vfalendysh/uDAW-public/releases) for a new version. Extract the complete ZIP into a fresh folder and keep your projects separate. Open a backup copy of a project to check playback before retiring the previous folder.
