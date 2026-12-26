#include "../../Editor/Editor.h"
#include "../../../Shared/UserWorkspace.h"
#include "../../NewProjectView.h"
#include "../../RecordingEditDialog.h"
#include "../../TrackPatchBrowser.h"
#include "../../UserWorkspaceView.h"
#include "FindSettingsControl.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app
{
bool Editor::closeTestNewProjectDialog()
{
    if (newProjectWindow == nullptr ||
        dynamic_cast<NewProjectView*>(newProjectWindow->getContentComponent()) == nullptr)
        return false;
    const auto* name = findSettingsControl<juce::TextEditor>(*newProjectWindow->getContentComponent(), "Project name");
    if (!name || !name->isShowing()) return false;
    newProjectWindow->exitModalState(0);
    return true;
}

bool Editor::testWorkspaceSetup(const juce::File& testDirectory)
{
    const auto config = testDirectory.getChildFile("Workspace.json");
    const auto expected = testDirectory.getChildFile("Custom uDAW");
    UserWorkspaceView form(config);
    auto* locations = findSettingsControl<juce::ComboBox>(form, tr("Location"));
    auto* path = findSettingsControl<SettingsTextEditor>(form, tr("Workspace folder"));
    auto* apply = findSettingsControl<juce::TextButton>(form, tr("Apply"));
    if (!locations || !path || !apply || locations->getSelectedId() != 1 || !path->isReadOnly()) return false;
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_PEDALBOARD_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(capture))
    {
        auto stream = juce::File(capture).getSiblingFile("Workspace Setup.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *stream))
            return false;
    }
    locations->setSelectedId(3, juce::sendNotificationSync);
    if (path->isReadOnly()) return false;
    path->setText("relative path", false);
    apply->onClick();
    if (config.existsAsFile()) return false;
    path->setText(expected.getFullPathName(), false);
    apply->onClick();
    if (!config.existsAsFile() || userWorkspace::root(config) != expected) return false;
    for (const auto* directory : userWorkspace::folders)
        if (!expected.getChildFile(directory).isDirectory()) return false;
    const auto namFolder = expected.getChildFile(userWorkspace::namCaptures).getChildFile("Amps");
    const auto irFolder = expected.getChildFile(userWorkspace::impulseResponses).getChildFile("Cabinets");
    if (userWorkspace::lastFileFolder(userWorkspace::namCaptures, config) != namFolder.getParentDirectory() ||
        namFolder.createDirectory().failed() || irFolder.createDirectory().failed() ||
        !userWorkspace::rememberFileFolder(userWorkspace::namCaptures, namFolder, config) ||
        !userWorkspace::rememberFileFolder(userWorkspace::impulseResponses, irFolder, config) ||
        userWorkspace::lastFileFolder(userWorkspace::namCaptures, config) != namFolder ||
        userWorkspace::lastFileFolder(userWorkspace::impulseResponses, config) != irFolder) return false;
    const auto capturePath = namFolder.getChildFile("Amp.NAM").getFullPathName();
    if (userWorkspace::droppedAudioFile({capturePath}, ".nam") == juce::File{} ||
        userWorkspace::droppedAudioFile({capturePath}, ".wav") != juce::File{} ||
        userWorkspace::droppedAudioFile({capturePath, capturePath}, ".nam") != juce::File{}) return false;
    auto savedPatch = expected.getChildFile(userWorkspace::patches).getChildFile("Example.udawpatch");
    if (!savedPatch.replaceWithText("existing patch") || userWorkspace::initialize(expected, config).isNotEmpty() ||
        savedPatch.loadFileAsString() != "existing patch") return false;
    const auto blocked = testDirectory.getChildFile("Blocked");
    if (!blocked.replaceWithText("file") || userWorkspace::initialize(blocked, config).isEmpty() ||
        userWorkspace::root(config) != expected) return false;
    return true;
}

int Editor::testTrackPatchBrowser(const juce::File& folder)
{
   #if JUCE_WINDOWS
    const auto row = session.addTrack();
    if (row < 0) return 171;
    midiEdited();
    selectTrack(row);
    const auto opening = session.arrangement().tracks[static_cast<size_t>(row)];
    const auto revision = session.revision();
    const auto dispatchUntil = [](const auto& ready, uint32_t timeout = 5000) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < timeout)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else juce::Thread::sleep(1);
        }
        return ready();
    };
    pluginCatalog->scanBundled();
    if (!dispatchUntil([&] { return !pluginCatalog->isScanning(); }, 90000)) return 194;
    if (!enabledCommand(trackSavePatch)) return 189;
    showSaveTrackPatch(folder);
    auto* directSave = trackPatchSaveWindow
        ? dynamic_cast<RecordingEditDialog*>(trackPatchSaveWindow->getContentComponent()) : nullptr;
    auto* directName = directSave ? findSettingsControl<SettingsTextEditor>(*directSave, "Patch name") : nullptr;
    auto* directMode = directSave ? findSettingsControl<juce::ComboBox>(*directSave, "Patch contents") : nullptr;
    auto* directButton = directSave ? findSettingsControl<juce::TextButton>(*directSave, "Save") : nullptr;
    if (patchWindow || !directName || directName->getText() != opening.name || !directMode || !directButton ||
        enabledCommand(trackSavePatch)) return 190;
    directName->setText("Direct save", false);
    directMode->setSelectedId(2, juce::dontSendNotification);
    directButton->onClick();
    Track directTrack;
    TrackPatchScope directScope = TrackPatchScope::full;
    if (!dispatchUntil([&] { return !trackPatchSaveWindow || !trackPatchSaveWindow->isVisible(); }) ||
        session.revision() != revision ||
        Session::readTrackPatch(folder.getChildFile("Direct save.udawpatch"), directTrack,
                                session.audioMemoryAvailable(), &directScope).isNotEmpty() ||
        directTrack.name != "Direct save" || directScope != TrackPatchScope::mixAndFx) return 191;
    int previewError = 0;
    const auto previewPatch = [&](const juce::String& name, bool factory, size_t inserts = 4) -> TrackPatchBrowser* {
        previewError = 172;
        showTrackPatches(folder);
        auto* view = patchWindow ? dynamic_cast<TrackPatchBrowser*>(patchWindow->getContentComponent()) : nullptr;
        if (!view) return nullptr;
        auto* list = findSettingsControl<juce::ListBox>(*view, "Track patches");
        auto* search = findSettingsControl<SettingsTextEditor>(*view, "Search");
        const auto* use = findSettingsControl<juce::TextButton>(*view, "Use");
        previewError = 173;
        auto* group = findSettingsControl<juce::ComboBox>(*view, "Group");
        auto* type = findSettingsControl<juce::ComboBox>(*view, "Patch type");
        auto* cancel = findSettingsControl<juce::TextButton>(*view, "Cancel");
        if (!list || !search || !group || !type || !use || !cancel ||
            view->getWidth() != presetBrowserWidth || view->getHeight() != presetBrowserHeight ||
            group->getWidth() != type->getWidth() || group->getY() != type->getY() ||
            search->getY() >= group->getY() || cancel->getY() != use->getY() ||
            view->getHeight() - use->getBottom() != SettingsPanel::padding ||
            view->getLocalPoint(list, juce::Point<int>{0, list->getHeight()}).y + SettingsPanel::padding != use->getY() ||
            !dispatchUntil([&] { return list->getListBoxModel()->getNumRows() > 0; }))
            return nullptr;
        search->setText(name, false);
        search->onTextChange();
        previewError = 174;
        if (list->getListBoxModel()->getNumRows() != 1 || list->getSelectedRow() != 0)
        {
            const auto enabled = pluginCatalog->enabledEntries();
            const auto names = scanTrackPatches(folder, {}, &enabled);
            std::fprintf(stderr, "Patch browser search '%s': %d rows, selection %d, %d enabled plug-ins, %d available patches.\n",
                name.toRawUTF8(), list->getListBoxModel()->getNumRows(), list->getSelectedRow(), enabled.size(),
                static_cast<int>(names.size()));
            return nullptr;
        }
        previewError = 175;
        if (!dispatchUntil([&] { return use->isEnabled(); }) || session.revision() != revision)
            return nullptr;
        const auto* erase = findSettingsControl<juce::TextButton>(*view, "Delete patch...");
        const auto track = session.arrangement().tracks[static_cast<size_t>(row)];
        previewError = 176;
        if (!erase || erase->isEnabled() == factory || track.plugins.size() != inserts || std::any_of(track.plugins.begin(), track.plugins.end(),
                [](const PluginSlot& slot) { return !slot.live; })) return nullptr;
        return view;
    };
    {
        auto* vocal = previewPatch("Shortwave Radio Voice", true, 2);
        if (!vocal) return previewError;
        const auto track = session.arrangement().tracks[static_cast<size_t>(row)];
        auto* cancel = findSettingsControl<juce::TextButton>(*vocal, "Cancel");
        if (!cancel || track.plugins.back().live->description().name != "uDAW Robot Voice") return 193;
        cancel->onClick();
        if (session.revision() != revision || session.arrangement().tracks[static_cast<size_t>(row)].plugins != opening.plugins ||
            !dispatchUntil([&] { return !patchWindow || !patchWindow->isVisible(); })) return 193;
    }
    auto* preview = previewPatch("Warm Jazz", true);
    if (!preview) return previewError;
    {
        const auto track = session.arrangement().tracks[static_cast<size_t>(row)];
        const auto& cabinet = *track.plugins[2].live;
        const auto description = cabinet.description();
        if (description.pluginFormatName != "VST3" || description.name != "uDAW Cabinet IR Loader") return 192;
        const auto saved = cabinet.captureState();
        const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        const auto* component = xml ? xml->getChildByName("IComponent") : nullptr;
        juce::MemoryBlock payload;
        if (!component || !payload.fromBase64Encoding(component->getAllSubText())) return 192;
        constexpr std::string_view factory = "Studio Clean 1x12";
        const auto* begin = static_cast<const char*>(payload.getData());
        const auto* end = begin + payload.getSize();
        if (std::search(begin, end, factory.begin(), factory.end()) == end) return 192;
    }
    auto* save = preview ? findSettingsControl<juce::TextButton>(*preview, "Save patch...") : nullptr;
    if (!save) return 177;
    save->onClick();
    auto* saveWindow = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* saveForm = saveWindow ? dynamic_cast<RecordingEditDialog*>(saveWindow->getContentComponent()) : nullptr;
    auto* patchName = saveForm ? findSettingsControl<SettingsTextEditor>(*saveForm, "Patch name") : nullptr;
    auto* patchGroup = saveForm ? findSettingsControl<SettingsTextEditor>(*saveForm, "Group") : nullptr;
    auto* saveFile = saveForm ? findSettingsControl<juce::TextButton>(*saveForm, "Save") : nullptr;
    if (!patchName || !patchGroup || !saveFile) return 178;
    patchName->setText("Saved Jazz chain", false);
    patchGroup->setText("Guitar", false);
    saveFile->onClick();
    if (!folder.getChildFile("Guitar").getChildFile("Saved Jazz chain.udawpatch").existsAsFile() ||
        !dispatchUntil([&] { return juce::Component::getCurrentlyModalComponent() == patchWindow.getComponent(); }))
        return 179;
    auto* cancelPatch = preview ? findSettingsControl<juce::TextButton>(*preview, "Cancel") : nullptr;
    if (!cancelPatch) return 180;
    cancelPatch->onClick();
    if (session.revision() != revision || session.arrangement().tracks[static_cast<size_t>(row)].plugins != opening.plugins ||
        !dispatchUntil([&] { return !patchWindow || !patchWindow->isVisible(); }))
        return 181;
    preview = previewPatch("Saved Jazz chain", false);
    if (!preview) return previewError + 10;
    auto* keepPatch = preview ? findSettingsControl<juce::TextButton>(*preview, "Use") : nullptr;
    if (!keepPatch) return 187;
    keepPatch->onClick();
    if (!dispatchUntil([&] { return !patchWindow || !patchWindow->isVisible(); }) || session.revision() == revision || !session.undo() ||
        session.arrangement().tracks[static_cast<size_t>(row)].plugins != opening.plugins)
        return 188;
    if (!session.redo()) return 201;
    const auto sound = session.arrangement().tracks[static_cast<size_t>(row)];
    const auto audioRow = session.addTrack("Patch test input");
    const auto drumsRow = session.addTrack({}, true, false, true);
    if (audioRow < 0 || drumsRow < 0) return 201;
    midiEdited();
    selectTrack(row);
    if (!enabledCommand(trackCopyPatch) || enabledCommand(trackPastePatch)) return 201;
    const auto beforeCopy = session.revision();
    runCommand(trackCopyPatch);
    if (session.revision() != beforeCopy || !enabledCommand(trackPastePatch)) return 201;
    for (const auto destination : {audioRow, drumsRow})
    {
        selectTrack(destination);
        const auto before = session.arrangement().tracks[static_cast<size_t>(destination)];
        runCommand(trackPastePatch);
        if (!dispatchUntil([&] { return !pastingTrackPatch; })) return 202;
        const auto pasted = session.arrangement().tracks[static_cast<size_t>(destination)];
        if (pasted.name != before.name || pasted.inputDevice != before.inputDevice ||
            pasted.drumKit != before.drumKit || pasted.instrument != before.instrument ||
            pasted.mix != sound.mix || pasted.plugins.size() != sound.plugins.size())
            return 202;
        for (size_t i = 0; i < pasted.plugins.size(); ++i)
            if (!pasted.plugins[i].live || pasted.plugins[i].live == sound.plugins[i].live ||
                pasted.plugins[i].live->description().name != sound.plugins[i].live->description().name)
                return 202;
        if (!session.undo() || session.arrangement().tracks[static_cast<size_t>(destination)].plugins != before.plugins)
            return 202;
    }
    trackPatchClipboard.reset();
    removeTrackById(session.arrangement().tracks[static_cast<size_t>(drumsRow)].id);
    removeTrackById(session.arrangement().tracks[static_cast<size_t>(audioRow)].id);
    removeTrackById(opening.id);
   #endif
    juce::ignoreUnused(folder);
    return 0;
}
}
