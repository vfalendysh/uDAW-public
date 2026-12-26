#include "Editor.h"
#include "../ProjectExchange.h"
#include "../ExchangeReviewView.h"

namespace studio::app
{
Editor::ExchangeOpening Editor::currentExchangeOpening() const
{
    return {projectFile, session.revision(), session.projectSettingsRevision()};
}

bool Editor::reviewProjectExchange(const juce::File& file, PreparedProject&& prepared, const juce::String& error,
                                   ExchangeOpening opening)
{
    if (error.isNotEmpty())
        return finishOpenProject(file, false, {}, false, juce::Uuid::null(), {}, true, prepared.info, error);
    const auto format = projectExchange::fromFile(file);
    if (!format || editorClosing || confirming || writingProject || projectOpenJob ||
        session.hasRecording() || takeFinishThread.joinable())
        return false;
    if (projectFile != opening.project || session.revision() != opening.revision ||
        session.projectSettingsRevision() != opening.settingsRevision)
    {
        setStatus("The current project changed while reading the exchange. Open it again to review.");
        return false;
    }

    auto staged = std::make_shared<PreparedProject>(std::move(prepared));
    auto content = std::make_unique<ExchangeReviewView>(file, *format, *staged);
    auto* review = content.get();
    auto* dialog = createSettingsDialog(std::move(content), *this, tr("Review project exchange"));
    dialog->setComponentID("exchange-review-window");
    confirming = true;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, file, staged, opening](int result) {
        if (!safe) return;
        safe->confirming = false;
        if (result != 1 || safe->editorClosing) return;
        if (safe->projectFile != opening.project || safe->session.revision() != opening.revision ||
            safe->session.projectSettingsRevision() != opening.settingsRevision)
        {
            safe->setStatus("The current project changed during review. Open the exchange again.");
            return;
        }
        safe->confirmBeforeReplacing([staged, file, opening](Editor& editor) {
            editor.installReviewedExchange(file, *staged, opening);
        });
    }), true);
    review->focusCancel();
    return true;
}

void Editor::installReviewedExchange(const juce::File& file, PreparedProject& prepared, ExchangeOpening opening)
{
    if (editorClosing || projectOpenJob || writingProject || session.hasRecording() || takeFinishThread.joinable() ||
        session.revision() != opening.revision || session.projectSettingsRevision() != opening.settingsRevision)
    {
        setStatus("The current project changed during review. Open the exchange again.");
        return;
    }
    computerKeyboard.releaseAll();
    effectsRack.setDeviceEditorsSuspended(true);
    const auto error = session.installProject(std::move(prepared), true);
    finishOpenProject(file, false, {}, false, juce::Uuid::null(), {}, true, prepared.info, error);
}
}
