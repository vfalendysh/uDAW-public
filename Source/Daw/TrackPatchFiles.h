#pragma once

#include "RecordingEditDialog.h"
#include "TrackPatchBrowser.h"

namespace studio::trackPatchFiles
{
using Browser = juce::Component::SafePointer<TrackPatchBrowser>;

inline void refresh(Browser browser, const juce::File& folder, const juce::File& previous = {})
{
    if (!browser) return;
    const auto request = browser->beginCatalogRefresh();
    auto enabled = browser->enabledPlugins ? std::optional{browser->enabledPlugins()} : std::nullopt;
    if (!juce::Thread::launch([browser, folder, previous, request, enabled = std::move(enabled)] {
        std::vector<TrackPatchEntry> entries;
        juce::String error;
        try { entries = scanTrackPatches(folder, previous, enabled ? &*enabled : nullptr); }
        catch (const std::exception&) { error = "Could not read the patch library."; }
        juce::MessageManager::callAsync([browser, request, entries = std::move(entries), error]() mutable {
            if (!browser || !browser->currentCatalogRefresh(request)) return;
            if (error.isEmpty()) browser->replace(std::move(entries));
            else browser->setStatus(error);
        });
    }))
        browser->setStatus("Could not read the patch library.");
}

inline void confirmDelete(Browser browser, const juce::File& folder, const TrackPatchEntry& entry, const juce::File& previous = {})
{
    const auto inLibrary = entry.file.isAChildOf(folder) || (previous != juce::File{} && entry.file.isAChildOf(previous));
    if (!browser || entry.builtIn() || !inLibrary || !entry.file.hasFileExtension("udawpatch")) return;
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Delete patch?"),
        trf("Move \"{0}\" to the Recycle Bin?", {entry.name}), tr("Delete"), tr("Cancel"), browser.getComponent(),
        juce::ModalCallbackFunction::create([browser, folder, previous, file = entry.file](int result) {
            if (!browser || result == 0) return;
            if (!file.moveToTrash())
            {
                browser->setStatus("Could not delete the patch.");
                return;
            }
            refresh(browser, folder, previous);
            browser->setStatus("Patch deleted.");
        }));
}

using Save = std::function<juce::String(const juce::File&, const juce::String&, TrackPatchScope)>;

inline juce::DialogWindow* showSave(juce::Component& parent, const juce::String& currentName, const juce::File& folder,
                                    const juce::String& initialGroup, Save save, std::function<void()> saved)
{
    auto form = std::make_unique<RecordingEditDialog>("Save track patch", "Save the current sound in your patch library.",
        "Patch name", currentName, 120, juce::String{}, "Save");
    form->addMode("Patch contents", {tr("Full sound"), tr("Mix & FX only")}, {});
    form->addTextField("Group", 64, initialGroup);
    form->onSubmit = [parent = juce::Component::SafePointer<juce::Component>(&parent), folder,
                      save = std::move(save), saved = std::move(saved)]
        (const juce::String& name, int mode, const juce::String& group) -> juce::String {
        if (name.isEmpty()) return "Enter a valid patch name.";
        if (group == "." || group == ".." || group.endsWithChar('.') || juce::File::createLegalFileName(group) != group)
            return "Enter a valid patch group name.";
        if (!parent) return "This track is no longer available for editing.";
        const auto destination = group.isEmpty() ? folder : folder.getChildFile(group);
        const auto base = juce::File::createLegalFileName(name).trimCharactersAtEnd(" .");
        const auto file = destination.getNonexistentChildFile(base.isEmpty() ? "Patch" : base, ".udawpatch");
        const auto scope = mode == 2 ? TrackPatchScope::mixAndFx : TrackPatchScope::full;
        if (const auto error = save(file, name, scope); error.isNotEmpty()) return error;
        saved();
        return {};
    };
    return launchSettingsDialog(std::move(form), parent, tr("Save track patch"));
}
}
