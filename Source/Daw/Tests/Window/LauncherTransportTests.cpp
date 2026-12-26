#include "../../Editor/Editor.h"

namespace studio::app
{
bool Editor::testLauncherTransportWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Launcher transport window: %s\n", detail);
        return false;
    };
    const auto opening = session.arrangement();
    if (opening.clips.empty() || opening.clipLauncher) return fail("the opening clip was unavailable");
    session.stop();
    const auto audioRow = opening.clips.front().track;
    const auto audioId = opening.tracks[static_cast<size_t>(audioRow)].id;
    const auto midiRow = session.addTrack({}, true);
    if (midiRow < 0) return fail("could not add the instrument fixture");
    const auto midiId = session.arrangement().tracks[static_cast<size_t>(midiRow)].id;
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 2;
    notes->notes = {{0, 1.5, 57, 100, 1}};
    const MidiClip midi {juce::Uuid{}, midiId, "MIDI pulse", 0, 2, notes};
    juce::Uuid scene;
    if (!session.putMidiClip(midi) ||
        session.addLauncherScene("Mixed launch", session.revision(), scene).isNotEmpty() ||
        session.putLauncherClip(scene, audioId, 0, session.revision()).isNotEmpty() ||
        session.putLauncherClip(scene, midiId, midi.id, session.revision()).isNotEmpty())
        return fail("could not fill both launcher rows");
    midiEdited();
    runCommand(viewClipLauncher);
    auto* view = clipLauncherWindow ? clipLauncherWindow->getContentComponent() : nullptr;
    if (!view || !view->isShowing()) return fail("the normal launcher command was unavailable");
    const auto find = [](auto&& self, juce::Component& component, const char* id) -> juce::Component* {
        if (component.getComponentID() == id) return &component;
        for (auto* child : component.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(find(find, *view, id)); };
    auto* quantize = dynamic_cast<juce::ComboBox*>(find(find, *view, "launcher-quantize"));
    auto* table = dynamic_cast<juce::TableListBox*>(find(find, *view, "launcher-grid"));
    auto* launch = button("launcher-play-scene");
    auto* launchClip = button("launcher-play-cell");
    auto* returnTrack = button("launcher-return-track");
    auto* returnAll = button("launcher-return-arrangement");
    if (!quantize || !table || !launch || !launchClip || !returnTrack || !returnAll || !launch->isEnabled())
        return fail("the launch and return controls are missing");
    const std::array controls {static_cast<juce::Component*>(quantize), static_cast<juce::Component*>(launchClip),
                              static_cast<juce::Component*>(launch), static_cast<juce::Component*>(returnTrack),
                              static_cast<juce::Component*>(returnAll)};
    for (size_t i = 1; i < controls.size(); ++i)
    {
        const auto previous = controls[i - 1]->getScreenBounds();
        const auto current = controls[i]->getScreenBounds();
        if (current.getHeight() != SettingsPanel::rowHeight || current.getWidth() < 90 ||
            previous.getY() != current.getY() || current.getX() - previous.getRight() != SettingsPanel::padding ||
            !view->getScreenBounds().contains(current))
            return fail("launch controls are clipped or miss the shared row spacing");
    }

    const auto caption = [&](int row) {
        const auto* cell = dynamic_cast<juce::TextButton*>(table->getCellComponent(2, row));
        return cell ? cell->getButtonText() : juce::String{};
    };
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_LAUNCHER_TRANSPORT_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream);
    };
    session.seek(0);
    session.togglePlayback();
    quantize->setSelectedId(2, juce::sendNotificationSync);
    launch->onClick();
    if (!caption(audioRow).startsWith(trf("Queued: {0}", {""})) ||
        !caption(midiRow).startsWith(trf("Queued: {0}", {""})) ||
        !returnAll->isEnabled() || !capture("launcher-queued.png"))
        return fail("both queued cells and the return action were not visible");

    juce::AudioBuffer<float> block(2, 127);
    const auto advance = [&] {
        session.audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, block.getNumSamples(), {});
        refreshClipLauncherPlayback();
    };
    for (int i = 0; i < 2000 && !caption(audioRow).startsWith(trf("Playing: {0}", {""})); ++i) advance();
    if (!caption(audioRow).startsWith(trf("Playing: {0}", {""})) ||
        !caption(midiRow).startsWith(trf("Playing: {0}", {""})) || !capture("launcher-playing.png"))
        return fail("the rendered grid did not show both tracks playing");

    if (clipLauncherWindow->isCurrentlyModal() || timeline.isCurrentlyBlockedByAnotherModalComponent() ||
        !session.isPlaying()) return fail("launcher blocked the playing arrangement");
    timeline.select(-1, midiRow);
    if (timeline.selectedTrack != midiRow || !clipLauncherWindow->isShowing()) return fail("arrangement selection");
    auto* midiCell = dynamic_cast<juce::TextButton*>(table->getCellComponent(2, midiRow));
    if (!midiCell) return fail("the MIDI cell is unavailable");
    midiCell->onClick();
    quantize->setSelectedId(1, juce::sendNotificationSync);
    if (!returnTrack->isEnabled()) return fail("the selected track could not return");
    returnTrack->onClick();
    advance();
    if (!caption(audioRow).startsWith(trf("Playing: {0}", {""})) ||
        caption(midiRow).startsWith(trf("Playing: {0}", {""})))
        return fail("returning one track changed the other track's source");
    returnAll->onClick();
    advance();
    if (returnAll->isEnabled() || !session.launcherTrackStates().empty())
        return fail("Return to arrangement did not clear the final launcher track");
    if (juce::File::isAbsolutePath(folder))
        std::fprintf(stderr, "Launcher transport row: %dpx height, %dpx gap, Return to arrangement %dpx wide\n",
                     launch->getHeight(), SettingsPanel::padding, returnAll->getWidth());
    auto* close = button("launcher-close");
    if (!close) return fail("missing close action");
    close->onClick();
    if (clipLauncherWindow->isVisible() || !session.isPlaying() || timeline.isCurrentlyBlockedByAnotherModalComponent())
        return fail("closing the launcher interrupted playback");
    session.stop();
    clipLauncherWindow.reset();
    for (int i = 0; i < 5; ++i)
        if (!session.undo()) return fail("launcher performance unexpectedly changed the fixture history");
    const auto restored = session.arrangement();
    if (restored.clipLauncher || restored.clips != opening.clips || restored.midiClips != opening.midiClips ||
        restored.tracks.size() != opening.tracks.size())
        return fail("could not restore the opening project");
    midiEdited();
   #endif
    return true;
}
}
