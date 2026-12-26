# Control surfaces and display scaling

[Hardware reference](compatibility.md) · [Troubleshooting](troubleshooting.md)

## Eight faders

Open **Edit → MIDI control → Eight-fader surface** and choose one MIDI input. Choose a feedback output if the controller needs motor or LED updates. Start with a test project. Select a channel on the controller, move its fader and check that the expected track changes. Switch banks before trying the next group of tracks.

The Mackie-style map covers transport, eight banked strips, Master gain, pan, arm, mute, solo and select. Feedback covers fader positions, button lights and pan rings. Extenders, scribble strips, send controls and flip mode are outside this map. Compatibility varies by device.

## Moving between screens

Windows display scaling changes the amount of space available for the arrangement. If the controls at either end of the transport get smaller, maximize the window. At 1,500 logical pixels of available width the side controls switch from 24 to 36 pixels. The center transport stays the same size.

If a floating editor is clipped, try the primary screen and reopen the editor. When reporting a display issue, include the resolution, scaling percentage of each screen, plug-in name and which display held the main window.
