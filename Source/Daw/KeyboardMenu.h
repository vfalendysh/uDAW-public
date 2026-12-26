#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
inline bool isContextMenuKey(const juce::KeyPress& key)
{
    return key == juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0);
}

// Existing menu builders normally anchor to the pointer. Override only while
// the synchronous keyboard request builds its menu, never during its callback.
class KeyboardMenuAnchor
{
public:
    explicit KeyboardMenuAnchor(juce::Point<int> screenPoint)
        : scopedPosition(position, {screenPoint.x, screenPoint.y, 1, 1}) {}

    static juce::PopupMenu::Options apply(const juce::PopupMenu::Options& options)
    {
        return position.isEmpty() ? options : options.withTargetScreenArea(position);
    }

private:
    inline static thread_local juce::Rectangle<int> position;
    const juce::ScopedValueSetter<juce::Rectangle<int>> scopedPosition;
};
}
