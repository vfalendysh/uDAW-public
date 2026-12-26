# Troubleshooting

[Getting started](getting-started.md) · [Menu map](menu-map.md) · [Beta notes](../CHANGELOG.md)

## The application will not open

Extract the full Windows x64 archive first. Confirm the executable is beside `Plugins`, `languages` and `licenses`. If Windows reports a missing Visual C++ runtime, use the [Microsoft x64 redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist). This beta is unsigned. If you cannot verify the download, stop and check the release page.

## The input meter stays still

![Recording settings with the option to reinitialize audio](images/recording.png)

*If you reconnected your interface, reinitialize audio and check the input again.*

1. Open **Edit → Settings → Recording**. Enable the intended input. Check that Windows allows desktop microphone access.
2. Open the gear on the track and choose **Recording Input**. For a guitar connected to input 1, choose **Mono**, the interface and channel 1. A stereo pair can leave the guitar on one side.
3. Arm the track and play. If the interface shows input but the track stays silent, check its assigned channel. When a device was disconnected, reconnect it and recheck the driver and project sample rates before another take.
4. If the meter moves but you hear two copies, use either the interface's direct monitoring or **Monitor when armed** in uDAW. Check with headphones at low volume.

## There is no playback

Drop a known WAV at the start of an empty project and press **Space**. If the track meter moves but Master does not, check mute, solo and output routing. If Master moves, check **Edit → Settings → Playback**, the selected output pair and the interface volume. For clicks or gaps, try a larger device buffer.

## A plug-in is missing or blocks project startup

Keep the whole `Plugins/Inserts` folder with the executable. Use **Edit → Manage plug-ins** to verify external plug-in folders. Instruments need an instrument slot. Effects go in **Inserts**. If a project hangs during restore, start with `uDAW.exe --safe-start` or choose **File → Open without plug-ins**. Save a copy before replacing or removing devices.

## A project or recording is missing

Choose **File → Open recent → Project browser** and browse to the project folder. Open `Project.udaw` with its `Audio` folder intact. If files were moved, point the relink prompt to the folder containing the original names. For unsaved edits, check **File → Open recent → Recover autosave**. Save recovery work separately and listen before replacing a project. [More about recovery](projects-and-export.md#history-recovery-and-milestones).

## Report a problem

[Open a GitHub issue](https://github.com/vfalendysh/uDAW-public/issues/new). Give the app version from **Help → About uDAW**, Windows version, audio driver, sample rate, buffer size, plug-in versions, steps, expected result and actual result. Explain whether it also happens in a new project using only bundled plug-ins. For layout issues include display scaling and the color scheme.

Issues are public. Crop or redact personal paths, account names and keys. Share a small, disposable example you can distribute. Keep private sessions and credentials off the tracker.
