# uDAW Public Beta 1

**0.7.50 · Windows x64 · Portable**

Record and edit audio or MIDI, keep tabs and notation under a track, explore chords in Muse, and switch from the arrangement to the Mixing Console. The Windows archive includes 11 VST3 instruments and 48 effects.

## A first session

[Record a take](docs/getting-started.md#record-your-first-take), save it, reopen the project and export a WAV. Try a bundled effect after checking dry playback. Keep the original recordings and a backup copy of important projects.

## Known limits

- This build is unsigned. Download the complete portable ZIP and extract it before launching. Check [GitHub Releases](https://github.com/vfalendysh/uDAW-public/releases) manually. The online update key is unconfigured.
- Audio interfaces, channel availability, latency and third-party plug-ins vary between systems. Start with the bundled devices. See [troubleshooting](docs/troubleshooting.md) for recovery and reporting.
- Tabs and notation inferred from audio are estimates. Single, clear notes are easier to transcribe than a full mix.
- Use [exchange formats](docs/cubase-migration.md) to move work from Cubase. Native CPR files cannot be opened directly.
- Some workflows require optional software, including Python for certain project exchange formats and a separate setup for stem separation.
- Projects can contain up to 64 tracks. Decoded audio and undo history share a memory budget. See [recording limits](docs/recording-and-editing.md#audio-devices-and-monitoring).
