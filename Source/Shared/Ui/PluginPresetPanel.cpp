#include "PluginPresetPanel.h"
#include "PluginEditorWindow.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace studio
{
void closePluginEditorWindow(juce::Component& editor)
{
    if (auto* window = editor.findParentComponentOfClass<juce::DialogWindow>())
    {
        window->closeButtonPressed();
        return;
    }

   #if JUCE_WINDOWS
    // The VST3 and its host have separate JUCE component trees.
    // Only dismiss the dedicated floating plug-in window.
    const auto child = static_cast<HWND>(editor.getWindowHandle());
    const auto dialog = GetAncestor(child, GA_ROOT);
    if (!dialog || !IsChild(dialog, child)) return;
    if (GetPropW(dialog, hostedPluginEditorProperty) == dialog)
    {
        PostMessageW(dialog, WM_CLOSE, 0, 0);
        return;
    }
    #if defined(JucePlugin_Name)
    if (!GetWindow(dialog, GW_OWNER)) return;
    wchar_t title[256] {};
    GetWindowTextW(dialog, title, static_cast<int>(std::size(title)));
    if (juce::String(title) == JucePlugin_Name)
        PostMessageW(dialog, WM_CLOSE, 0, 0);
    #endif
   #endif
}
}
