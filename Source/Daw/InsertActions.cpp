#include "InsertActions.h"
#include "../Shared/Ui/PluginEditorWindow.h"

#if JUCE_WINDOWS
 #include <windows.h>

namespace studio
{
void attachNativePlugInOwner(juce::Component& owner, juce::Component& window)
{
    const auto handle = static_cast<HWND>(owner.getWindowHandle());
    const auto dialog = static_cast<HWND>(window.getWindowHandle());
    if (dialog)
    {
        SetPropW(dialog, hostedPluginEditorProperty, dialog);
        if (handle) SetWindowLongPtrW(dialog, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(handle));
    }
}

void unmarkNativePlugInWindow(juce::Component& window)
{
    if (const auto handle = static_cast<HWND>(window.getWindowHandle()))
        RemovePropW(handle, hostedPluginEditorProperty);
}
}
#endif

namespace studio
{
void HostedPluginWindow::closeButtonPressed()
{
    if (std::exchange(closing, true)) return;
    plugin->editorPosition = getPosition();
    const auto wasModal = isCurrentlyModal(false);
    const auto returnFocus = wasModal ? (modalOwner ? modalOwner : ownerWindow) : juce::Component::SafePointer<juce::Component>{};
    if (wasModal) exitModalState(0);
    #if JUCE_WINDOWS
    // Transfer focus while the editor is still the active HWND. Hiding it first
    // lets Windows activate an unrelated window, and a deferred activation can
    // steal focus from an editor opened during the close callback.
    else if (auto* owner = ownerWindow.getComponent(); owner && isShowing() &&
             owner->isShowing() && owner->isEnabled() && !owner->isCurrentlyBlockedByAnotherModalComponent())
    {
        const auto dialog = static_cast<HWND>(getWindowHandle());
        const auto target = static_cast<HWND>(owner->getWindowHandle());
        if (dialog && target && GetForegroundWindow() == dialog && IsWindowEnabled(target) && !IsIconic(target))
            if (auto* peer = owner->getPeer()) peer->grabFocus();
    }
    #endif
    setVisible(false);
    // Release the editor before another Edit action asks the processor for it.
    clearContentComponent();
    auto finish = std::move(closed);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<HostedPluginWindow>(this),
                                    finish = std::move(finish), returnFocus] {
        if (!safe) return;
        const auto parent = safe->ownerWindow;
        delete safe.getComponent();
        if (!parent) return;
        if (finish) finish();
        if (returnFocus && returnFocus->isShowing() && !returnFocus->isCurrentlyBlockedByAnotherModalComponent())
            returnFocus->toFront(true);
    });
}
}
