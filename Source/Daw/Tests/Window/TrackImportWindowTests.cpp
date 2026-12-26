#include "../../Editor/Editor.h"
#include "../../TrackImportView.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testSelectedTrackImport()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* step) { std::fprintf(stderr, "Track Import window: %s\n", step); return false; };
    const juce::TemporaryFile sourceFile(".udaw");
    auto source = std::make_unique<Session>();
    if (source->addTrack() != 0 || source->addTrack({}, false, true) != 1) return fail("fixture tracks");
    source->renameTrack(0, "Selected vocal");
    source->renameTrack(1, "Source mix bus");
    const auto rows = source->arrangement().tracks;
    if (!source->setTrackOutput(rows[0].id, rows[1].id) || source->saveProject(sourceFile.getFile()).isNotEmpty())
        return fail("source fixture");
    auto sourceCatalog = std::make_shared<TrackImportCatalog>();
    if (Session::inspectTrackImport(sourceFile.getFile(), *sourceCatalog).isNotEmpty()) return fail("source inspection");
    source.reset();
    const auto group = session.addTrack({}, false, true);
    if (group < 0) return fail("destination bus");
    session.renameTrack(group, "Destination mix bus");
    const auto before = session.arrangement();
    const auto groupId = before.tracks[static_cast<size_t>(group)].id;
    const auto form = []() -> TrackImportView* {
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        return dialog && dialog->getComponentID() == "selected-track-import-window" ?
            dynamic_cast<TrackImportView*>(dialog->getContentComponent()) : nullptr;
    };
    const juce::ScopeGuard cleanup{[&] {
        if (auto* current = form())
            if (auto* dialog = current->findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }};
    const auto choose = [&] {
        presentTrackImport(sourceCatalog);
        auto* view = form();
        if (!view || !view->isShowing()) return false;
        auto* list = findSettingsControl<juce::ListBox>(*view, tr("Source tracks"));
        if (!list || list->getHeight() != 156) return false;
        list->selectRow(0);
        return true;
    };
    if (!choose()) return fail("could not open the production preview");
    auto* view = form();
    auto* choice = findSettingsControl<juce::ComboBox>(*view, tr("Action"));
    auto* mapping = findSettingsControl<juce::ComboBox>(*view, tr("Map to destination"));
    auto* request = findSettingsControl<juce::TextButton>(*view, tr("Import"));
    auto* cancel = findSettingsControl<juce::TextButton>(*view, tr("Cancel"));
    auto* report = findSettingsControl<juce::TextEditor>(*view, tr("Import preview and warnings"));
    if (!choice || !mapping || !request || !cancel || !report || choice->getNumItems() != 3 ||
        choice->getHeight() != SettingsPanel::rowHeight || mapping->getHeight() != SettingsPanel::rowHeight ||
        choice->getX() != mapping->getX() || report->getHeight() < 110 || request->getHeight() != settingsFooterHeight ||
        request->getWidth() != settingsButtonWidth || request->getX() - cancel->getRight() != SettingsPanel::padding)
        return fail("dependency rows or clickable footer bounds");
    choice->setSelectedId(2, juce::sendNotificationSync);
    if (!report->getText().contains("Tracks to add: 2")) return fail("include did not expand the preview");
    choice->setSelectedId(3, juce::sendNotificationSync);
    for (int i = 0; i < mapping->getNumItems(); ++i)
        if (mapping->getItemText(i) == "Destination mix bus") mapping->setSelectedItemIndex(i, juce::sendNotificationSync);
    if (!mapping->isEnabled() || mapping->getText() != "Destination mix bus" || session.revision() != before.revision)
        return fail("mapping changed project before apply");

    const auto destination = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_IMPORT_SCREENSHOTS", {});
    if (destination.isNotEmpty())
    {
        if (!juce::File::isAbsolutePath(destination)) return fail("screenshot directory must be absolute");
        const juce::File folder(destination);
        const auto image = folder.getChildFile("SelectedTrackImport.png");
        if (folder.createDirectory().failed() || (image.existsAsFile() && !image.deleteFile())) return fail("screenshot path");
        auto stream = image.createOutputStream();
        if (!stream || !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream))
            return fail("screenshot write");
        std::fprintf(stderr, "Track Import client %d x %d, action/mapping rows %d/%d px, footer %d x %d gap %d px\n",
            view->getWidth(), view->getHeight(), choice->getHeight(), mapping->getHeight(), request->getWidth(), request->getHeight(),
            request->getX() - cancel->getRight());
    }
    cancel->onClick();
    if (!dispatchWindowMessagesUntil([&] { return form() == nullptr; }) || session.revision() != before.revision || !choose())
        return fail("cancel changed destination or reopening failed");
    view = form();
    choice = findSettingsControl<juce::ComboBox>(*view, tr("Action"));
    mapping = findSettingsControl<juce::ComboBox>(*view, tr("Map to destination"));
    request = findSettingsControl<juce::TextButton>(*view, tr("Import"));
    if (!choice || !mapping || !request) return fail("reopened controls unavailable");
    choice->setSelectedId(3, juce::sendNotificationSync);
    for (int i = 0; i < mapping->getNumItems(); ++i)
        if (mapping->getItemText(i) == "Destination mix bus") mapping->setSelectedItemIndex(i, juce::sendNotificationSync);
    request->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.arrangement().tracks.size() == before.tracks.size() + 1; }) ||
        session.arrangement().tracks.back().outputGroup != groupId || !session.undo() || session.arrangement().tracks.size() != before.tracks.size())
        return fail("commit did not add the mapped track in one Undo step");
    return true;
   #else
    return true;
   #endif
}
}
