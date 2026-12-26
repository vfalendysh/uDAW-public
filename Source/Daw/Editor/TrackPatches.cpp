#include "Editor.h"
#include "../TrackPatchBrowser.h"
#include "../TrackPatchFiles.h"
#include "../TrackPatchLoading.h"

namespace studio::app
{
bool Editor::canUseTrackPatches(const Track& track) const
{
    return !projectOpenJob && !session.hasRecording() && !track.isGroup && !track.frozen &&
           !pastingTrackPatch && (!patchWindow || !patchWindow->isVisible()) &&
           (!trackPatchSaveWindow || !trackPatchSaveWindow->isVisible());
}

void Editor::copyTrackPatch()
{
    const auto track = selectedTrackData();
    if (!track || !canUseTrackPatches(*track)) return;
    auto sound = session.trackPatchSettings(track->id);
    if (!sound) return;

    const auto capture = [](PluginSlot& slot) {
        if (!slot.live) return;
        slot.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
        slot.live.reset();
    };
    try
    {
        if (sound->instrument) capture(*sound->instrument);
        for (auto& slot : sound->plugins) capture(slot);
    }
    catch (const std::exception&)
    {
        setStatus("Could not copy the track patch.");
        return;
    }
    trackPatchClipboard = std::move(sound);
    setStatus("Track patch copied.");
}

void Editor::pasteTrackPatch()
{
    const auto track = selectedTrackData();
    if (!track || !trackPatchClipboard || !canUseTrackPatches(*track)) return;
    auto sound = *trackPatchClipboard;
    const auto scope = track->isMidi == sound.isMidi ? TrackPatchScope::full : TrackPatchScope::mixAndFx;
    if (scope == TrackPatchScope::mixAndFx) sound.instrument.reset();

    const auto rate = session.sampleRate();
    const auto revision = session.revision();
    const auto file = projectFile;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    auto job = std::make_shared<TrackPatchLoad>(rate, [safe] { return safe && !safe->editorClosing; },
        [safe, id = track->id, file, rate, revision](Track patch, TrackPatchScope contents, juce::String error) {
            auto* owner = safe.getComponent();
            if (!owner) return;
            owner->pastingTrackPatch = false;
            if (owner->projectOpenJob || owner->projectFile != file) return;
            if (error.isEmpty() && (owner->session.sampleRate() != rate ||
                !owner->session.applyTrackPatch(id, patch, revision, contents)))
                error = "The patch could not be applied to this track.";
            if (error.isNotEmpty())
            {
                owner->setStatus(error);
                return;
            }
            owner->midiEdited();
            owner->setStatus(contents == TrackPatchScope::full ? "Track patch pasted." : "Mix and effects pasted.");
        });
    pastingTrackPatch = true;
    job->start(std::move(sound), scope);
}

trackPatchFiles::Save Editor::savePatchForTrack(const juce::Uuid& id)
{
    return [safe = juce::Component::SafePointer<Editor>(this), id]
        (const juce::File& file, const juce::String& name, TrackPatchScope scope) -> juce::String {
        if (auto* owner = safe.getComponent()) return owner->session.saveTrackPatch(id, file, name, scope);
        return "This track is no longer available for editing.";
    };
}

void Editor::showSaveTrackPatch(const juce::File& folder)
{
    if (!enabledCommand(trackSavePatch)) return;
    if (const auto track = selectedTrackData())
    {
        const auto safe = juce::Component::SafePointer<Editor>(this);
        trackPatchSaveWindow = trackPatchFiles::showSave(*this, track->name, folder, {}, savePatchForTrack(track->id), [safe] {
            if (auto* owner = safe.getComponent()) owner->setStatus("Patch saved.");
        });
    }
}

void Editor::showPluginLibrary()
{
    if (!enabledCommand(viewPluginLibrary)) return;
    if (pluginLibraryWindow && pluginLibraryWindow->isVisible())
    {
        pluginLibraryWindow->toFront(true);
        return;
    }
    const auto project = session.arrangement();
    const auto index = effectsRackChannel();
    const auto& channel = rackTrack(project);
    const auto editable = channel.editLock == EditLock::none && !channel.frozen;
    const auto allowInstruments = index >= 0 && editable && canChangeTrackInstrument(channel);
    const auto canUsePatch = index >= 0 && editable;
    pluginCatalog->ensureLoaded();
    auto installed = pluginCatalog->enabledEntries();
    installed.addArray(PluginRuntime::stockEffects());
    installed.addArray(PluginRuntime::stockInstruments());
    auto patches = canUsePatch ? scanTrackPatches(patchFolder(), AppPreferences::defaultFile().getSiblingFile("Patches"), &installed)
                               : std::vector<TrackPatchEntry>{};
    auto form = std::make_unique<PluginLibraryView>(installed, std::move(patches), allowInstruments, channel.isMidi, true);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto view = juce::Component::SafePointer<PluginLibraryView>(form.get());
    form->choose = [safe, view, index, id = channel.id](PluginLibraryView::Item item) {
        if (safe && view) safe->usePluginLibraryItem(*view, index, id, std::move(item));
    };
    form->deviceDrag = [safe](const juce::PluginDescription& plugin) -> juce::var {
        if (!safe) return {};
        return DeviceDrag{safe->deviceDragOwner, juce::Uuid::null(), juce::Uuid::null(),
                          safe->session.revision(), 0, plugin}.encode();
    };
    pluginLibraryWindow.reset(createSettingsDialog(std::move(form), *this, tr("Plug-In and Preset Library")));
    pluginLibraryWindow->setVisible(true);
    pluginLibraryWindow->toFront(true);
}

void Editor::usePluginLibraryItem(PluginLibraryView& library, int index, const juce::Uuid& id, PluginLibraryView::Item item)
{
    if (!enabledCommand(viewPluginLibrary)) return;
    const auto project = session.arrangement();
    if (effectsRackChannel() != index || rackTrack(project).id != id)
        return library.setStatus("The channel changed. Reopen the library to continue.");
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto view = juce::Component::SafePointer<PluginLibraryView>(&library);
    const auto revision = project.revision;
    const auto rate = session.sampleRate();
    const auto valid = [safe, view, revision, rate, index] {
        return safe && view && view->isShowing() && safe->session.revision() == revision &&
            safe->session.sampleRate() == rate && !safe->session.hasRecording() && !safe->projectOpenJob &&
            safe->effectsRackChannel() == index;
    };
    const auto wanted = [safe, view] { return safe && view && view->isShowing(); };
    if (!valid()) return;
    if (auto* patch = std::get_if<TrackPatchEntry>(&item))
    {
        view->setBusy(true);
        auto job = std::make_shared<TrackPatchLoad>(rate, wanted,
            [safe, view, id, revision, valid](Track loaded, TrackPatchScope scope, juce::String error) {
                if (!view) return;
                if (!valid()) return view->complete("The channel changed. Choose the item again.");
                if (error.isEmpty() && !safe->session.applyTrackPatch(id, loaded, revision, scope))
                    error = "The patch could not be applied to this track.";
                if (error.isEmpty()) safe->midiEdited();
                view->complete(error);
            }, [catalog = safe->pluginCatalog] { return catalog->enabledEntries(); });
        if (!job->start(std::move(*patch), safe->session.audioMemoryAvailable()))
            view->complete("Could not load the patch.");
        return;
    }
    const auto apply = [safe, view, index, id, revision, valid](PluginSlot slot, int builtIn, bool instrument, juce::String error) {
        if (!view) return;
        if (!valid()) return view->complete("The channel changed. Choose the item again.");
        if (error.isNotEmpty()) return view->complete(error);
        if (builtIn == 0 && (!slot.live || !insertAvailable(slot))) return view->complete(unavailableInsert);
        auto current = safe->session.arrangement();
        auto& target = index == -1 ? current.master : current.tracks[static_cast<size_t>(index)];
        if (target.id != id || target.frozen || target.editLock != EditLock::none)
            return view->complete("The channel changed. Reopen the library to continue.");
        if (instrument)
        {
            target.instrument = builtIn == 0 ? std::optional{std::move(slot)} : std::nullopt;
            target.synth = builtIn == 4 ? std::optional{target.synth.value_or(SynthSettings::preset(0))} : std::nullopt;
            target.drumKit = builtIn == 5;
            target.sampleInstrument.reset();
            if (!safe->session.setTrackSettings(index, target))
                return view->complete("Could not set the instrument on this track.");
            safe->midiEdited();
        }
        else
        {
            const auto latency = PluginRuntime::chainLatency(target);
            target.plugins.push_back(std::move(slot));
            if (!safe->applyTrackInserts(index, target, revision, static_cast<int>(target.plugins.size()) - 1, latency))
                return view->complete("Could not add the selected effect.");
        }
        view->complete({});
    };
    if (const auto* builtIn = std::get_if<PluginLibraryView::BuiltIn>(&item))
        return apply({}, builtIn->id, true, {});
    auto description = std::get<juce::PluginDescription>(std::move(item));
    view->setBusy(true);
    if (!loadPluginAsync({description.name, description.createXml()->toString()}, rate, description.isInstrument, wanted,
            [apply, instrument = description.isInstrument](PluginSlot slot, juce::String error) {
                apply(std::move(slot), 0, instrument, std::move(error));
            }))
        view->complete("Could not start plug-in loading.");
}

void Editor::showTrackPatches(const juce::File& requestedFolder)
{
    const auto opening = selectedTrackData();
    if (!opening || !enabledCommand(trackPatches)) return;
    const auto folder = requestedFolder == juce::File{} ? patchFolder() : requestedFolder;
    const auto previous = requestedFolder == juce::File{} ? AppPreferences::defaultFile().getSiblingFile("Patches") : juce::File{};
    stopSoundPreview();
    auto form = std::make_unique<TrackPatchBrowser>(opening->isMidi, readLibraryPreferences());
    form->enabledPlugins = [catalog = pluginCatalog] {
        catalog->ensureLoaded();
        return catalog->enabledEntries();
    };
    const auto view = juce::Component::SafePointer<TrackPatchBrowser>(form.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto revision = session.revision();
    const auto previewed = std::make_shared<bool>(false);
    form->preview = [safe, view, opening = *opening, revision, previewed](TrackPatchEntry entry, uint64_t request) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return;
        const auto rate = editor->session.sampleRate();
        const auto wanted = [safe, view, request] { return safe && view && view->wants(request); };
        const auto selected = entry.name;
        const auto complete = [safe, view, opening, revision, rate, previewed, selected]
            (Track patch, TrackPatchScope scope, juce::String error) {
            auto* owner = safe.getComponent();
            if (!owner || !view) return;
            if (error.isEmpty() && (owner->session.sampleRate() != rate ||
                !owner->session.applyTrackPatch(opening.id, patch, revision, scope, true, &opening)))
                error = "The patch could not be applied to this track.";
            if (error.isNotEmpty())
            {
                view->finishLoading(false, error);
                return;
            }
            *previewed = true;
            owner->updateControls();
            owner->timeline.repaint();
            view->finishLoading(true, trf("Previewing {0}.", {selected}));
        };
        auto job = std::make_shared<TrackPatchLoad>(rate, wanted, complete, view->enabledPlugins);
        if (!job->start(std::move(entry), editor->session.audioMemoryAvailable()))
            view->finishLoading(false, "Could not load the patch.");
    };
    form->restore = [safe, opening = *opening, previewed] {
        if (auto* owner = safe.getComponent(); owner && *previewed && !owner->editorClosing &&
            owner->session.setTrackSettings(owner->trackIndex(opening.id), opening, true))
            owner->midiEdited();
    };
    form->keep = [safe, view, opening = *opening, revision] {
        auto* owner = safe.getComponent();
        if (!owner || !view) return false;
        if (owner->session.revision() != revision ||
            !owner->session.keepChannelSettingsPreview(owner->trackIndex(opening.id), opening))
        {
            view->finishLoading(false, "The patch could not be applied to this track.");
            return false;
        }
        view->accept();
        owner->midiEdited();
        owner->setStatus("Track patch applied.");
        return true;
    };
    form->togglePlayback = [safe] {
        if (auto* owner = safe.getComponent())
        {
            owner->togglePlayback();
            return owner->session.isPlaying();
        }
        return false;
    };
    form->updatePlaybackCaption(session.isPlaying());
    form->savePreferences = [](const LibraryPreferences& prefs) { prefs.write(libraryFile()); };
    form->save = [view, name = opening->name, folder, previous, save = savePatchForTrack(opening->id)](const juce::String& group) {
        if (!view) return;
        trackPatchFiles::showSave(*view, name, folder, group, save, [view, folder, previous] {
            if (!view) return;
            trackPatchFiles::refresh(view, folder, previous);
            view->setStatus("Patch saved.");
        });
    };
    form->erase = [view, folder, previous](TrackPatchEntry entry) { trackPatchFiles::confirmDelete(view, folder, entry, previous); };
    form->watchPlugins(pluginCatalog, [view, folder, previous] { trackPatchFiles::refresh(view, folder, previous); });
    patchWindow = launchSettingsDialog(std::move(form), *this, tr("Track patches"));
    view->focusResults();
    trackPatchFiles::refresh(view, folder, previous);
}
}
