#pragma once

#include "ContextMenu.h"
#include "KeyboardMenu.h"

namespace studio::pointMenu
{
enum class Action { edit = 1, remove };

template<class Graph, class Callback>
void show(Graph& graph, juce::Point<int> location, const char* primary, bool canEdit,
          const char* removal, Callback callback)
{
    ContextMenu groups;
    groups.primary().addItem(static_cast<int>(Action::edit), primary, canEdit);
    groups.destructive().addItem(static_cast<int>(Action::remove), removal);
    const auto point = graph.localPointToGlobal(location);
    groups.build().showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({point.x, point.y, 1, 1}),
        [safe = juce::Component::SafePointer<Graph>(&graph), callback](int result) {
            if (auto* view = safe.getComponent(); result != 0 && view && view->isShowing() && view->isEnabled())
                callback(*view, static_cast<Action>(result));
        });
}
}
