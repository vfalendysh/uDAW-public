#include "Editor.h"
#include "../HardwareInsertView.h"

namespace studio::app
{
void Editor::showHardwareInsert()
{
    if (!enabledCommand(viewHardwareInsert)) return;
    if (!hardwareInsertWindow || !hardwareInsertWindow->isVisible())
    {
        auto view = std::make_unique<HardwareInsertView>(session);
        const juce::Component::SafePointer<Editor> safe(this);
        view->range = [safe] {
            if (auto* editor = safe.getComponent())
                return editor->timeline.hasEditRange() ? editor->timeline.editRange : editor->bar.range;
            return TimeRange{};
        };
        view->applied = [safe](int track) {
            if (auto* editor = safe.getComponent())
            {
                editor->midiEdited();
                if (track >= 0)
                {
                    editor->timeline.select(-1, track);
                    editor->scrollTrackIntoView(track);
                }
            }
        };
        hardwareInsertWindow.reset(createSettingsDialog(std::move(view), *this, tr("Hardware insert")));
    }
    hardwareInsertWindow->setVisible(true);
    hardwareInsertWindow->toFront(true);
}
}
