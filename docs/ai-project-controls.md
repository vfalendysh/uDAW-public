# AI project controls

AI Commands proposes edits against a project revision. The project model validates the request before creating an undo checkpoint. The track and Master insert pickers use the same Session::applyProjectEdits entry point for insert-list changes. Other UI commands can use this entry point as their edit operations are added.

The assistant can append, configure, reorder, bypass, and remove inserts on a track or the Master. It can assign catalog instruments to MIDI tracks and open their editor or picker. It can load a Sound Meadow or Guitar Pedalboard factory patch by the two IDs in the advertised catalog. Preparing a preview creates separate plug-in instances for edited settings. Apply checks the project revision and original plug-in state before using the prepared chain. Undo restores the previous chain and settings.

Use **Tools → Refine mix with AI** to measure up to 20 seconds of the selected time range, or an excerpt at the playhead. The provider receives the project context and measurements, including integrated loudness, true peak, stereo correlation, track peaks and broad spectrum estimates. uDAW measures proposed fader and pan changes on a separate render. Review the changes and the measured result in AI Commands, then choose Apply to make one undoable edit.

## Plug-in metadata

Add the base capability record for a bundled plug-in to Source/Inserts/PluginCapabilities.json. The build installs that record in the VST3 bundle's Contents/Resources/udaw-capabilities.json. The assistant also reads the VST3 catalog and the host-reported controls of loaded inserts on the selected channel.

Track operations use track names or the current track selection. A named destination can place a copy, paste, duplicate, or move before or after another track. Paste without a destination appends to the project. Copy and paste share the same track clipboard as the editor. The assistant can also rename, route, lock, create, show, hide, and resize tracks.

Split at playhead uses the position captured when the request was submitted. Name the track when several clips cross that position. Standalone clip copy and paste remain manual. Named markers can be added at the captured playhead, renamed, deleted, or used as seek targets. The assistant also supports bar and time navigation, transport toggles, and the advertised menu commands.

The assistant can also set meter, set an explicit range by bars, name a ruler range as a section, and copy, cut, duplicate, remove, insert a gap, or paste timeline time. Named-track range edits use an explicit bar range or the active ruler range. It can add, adjust, and remove a send to a named group bus.

Independent editor actions are applied one at a time. Compatible mixer and insert changes can still be grouped in a single undoable edit. Open and Import launch their usual file pickers. New Project accepts a name in the request or asks for it in chat. Reply with the name or Cancel. uDAW creates a blank project under the workspace Projects folder using the standard defaults and asks what to do with any unsaved changes.

Enable debug mode in Settings > AI, then click a reply produced while debug mode was active. The request JSON and provider response appear in separate tabs. Credentials and HTTP authorization headers are excluded, and the captured bodies are kept in memory for the current chat.

For extra context, place <CMakeTarget>.agent.json beside the plug-in's source file. For example, Source/Inserts/GuitarPedalboard/uDAWSoundMeadow.agent.json is packaged as Contents/Resources/udaw-agent.json. The JSON name must match the VST3 product name. Description, controls, use, and requirements can describe signal flow, control behavior, and local resources. These fields are reference data. Edit validation uses the actual plug-in and project state.

Use stable parameter IDs for repeatable edits. The assistant can also address a plug-in control by its unambiguous display name. Values are normalized from 0 to 1. Some plug-ins have custom controls that VST3 does not expose as parameters. The patch command can choose a full factory board, while individual pedal placement requires an additional command.
