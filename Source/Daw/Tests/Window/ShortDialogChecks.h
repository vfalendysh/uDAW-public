#pragma once

#include "DispatchWindowMessages.h"
#include <cstdio>

namespace studio::app
{
// Settings windows are fixed-width. Emulate the height clamp on a short display,
// using the real controls and JUCE's Tab/Shift+Tab keyboard traversal.
inline bool checkShortDialog(juce::Component& form, const char* title)
{
   #if JUCE_WINDOWS
    const auto fail = [&](const char* step) {
        std::fprintf(stderr, "%s short dialog: %s\n", title, step);
        return false;
    };
    auto* window = form.findParentComponentOfClass<juce::DialogWindow>();
    if (!window || !window->getPeer()) return fail("missing window");
    wchar_t caption[256] {};
    GetWindowTextW(static_cast<HWND>(window->getPeer()->getNativeHandle()), caption, 256);
    if (window->getName() != tr(title) || juce::String(caption) != tr(title))
        return fail("native caption");

    const auto outerViewport = [](auto&& find, juce::Component& component) -> juce::Viewport* {
        if (auto* view = dynamic_cast<juce::Viewport*>(&component)) return view;
        for (auto* child : component.getChildren())
            if (child->isVisible())
                if (auto* found = find(find, *child)) return found;
        return nullptr;
    };
    const auto checkGutter = [&] {
        auto* scroll = outerViewport(outerViewport, form);
        if (!scroll || !scroll->getViewedComponent()) return false;
        const auto& bar = scroll->getVerticalScrollBar();
        int right = 0;
        for (auto* child : scroll->getViewedComponent()->getChildren())
            if (child->isVisible())
                right = std::max(right, scroll->getLocalArea(child, child->getLocalBounds()).getRight());
        const auto gap = (bar.isVisible() ? bar.getX() : scroll->getWidth()) - right;
        std::fprintf(stderr, "%s: height %d, scrollbar %d, content gap %d px\n",
                     title, form.getHeight(), bar.isVisible(), gap);
        return gap == (bar.isVisible() ? SettingsPanel::padding : 0);
    };
    if (!checkGutter()) return fail("full height scrollbar gutter");
    const auto original = form.getBounds();
    juce::Component::SafePointer<juce::Component> oldFocus(juce::Component::getCurrentlyFocusedComponent());
    const auto restore = juce::ScopeGuard{[&] {
        window->setContentComponentSize(original.getWidth(), original.getHeight());
        if (oldFocus && oldFocus->isShowing() && oldFocus->isEnabled()) oldFocus->grabKeyboardFocus();
    }};
    window->setContentComponentSize(original.getWidth(), std::min(420, original.getHeight()));
    if (!checkGutter()) return fail("short height scrollbar gutter");
    juce::TextButton* footer = nullptr;
    for (auto* child : form.getChildren())
        if (auto* action = dynamic_cast<juce::TextButton*>(child); action && action->isShowing() &&
            action->isEnabled() && (!footer || action->getRight() > footer->getRight()))
            footer = action;
    if (!footer || footer->getWidth() != 75 || footer->getHeight() != 32 ||
        form.getHeight() - footer->getBottom() != 12)
        return fail("footer bounds");

    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_DIALOG_REVIEW", {});
    const auto capture = [&](const char* suffix) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        auto file = juce::File(folder).getChildFile(juce::String(title).replaceCharacter(' ', '-') + suffix + ".png");
        auto stream = file.createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *stream);
    };
    if (!capture("-short")) return fail("top capture");
    footer->grabKeyboardFocus();
    if (!footer->hasKeyboardFocus(false)) return fail("initial focus");
    for (const auto forward : {true, false})
    {
        juce::Component* current = footer;
        int stops = 0;
        do
        {
            current->moveKeyboardFocusToSibling(forward);
            current = juce::Component::getCurrentlyFocusedComponent();
            if (!current || !window->isParentOf(current) || ++stops > 120) return fail("Tab cycle");
            if (auto* scroll = current->findParentComponentOfClass<juce::Viewport>())
            {
                if (!dispatchWindowMessagesUntil([&] {
                    const auto bounds = scroll->getLocalArea(current, current->getLocalBounds());
                    return bounds.getHeight() > scroll->getHeight() ||
                           (bounds.getY() >= 0 && bounds.getBottom() <= scroll->getHeight());
                }))
                {
                    std::fprintf(stderr, "%s focus outside viewport: %s\n", title, current->getTitle().toRawUTF8());
                    return false;
                }
            }
        } while (current != footer);
        std::fprintf(stderr, "%s: %dx%d, %s %d stops\n", title, form.getWidth(), form.getHeight(),
                     forward ? "Tab" : "Shift+Tab", stops);
        if (stops < 4) return fail("too few reachable controls");
        if (forward && !capture("-bottom")) return fail("bottom capture");
    }
   #else
    juce::ignoreUnused(form, title);
   #endif
    return true;
}
}
