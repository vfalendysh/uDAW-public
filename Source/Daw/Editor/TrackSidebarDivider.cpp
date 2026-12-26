#include "TrackSidebarDivider.h"
#include "../../Shared/Ui/UiLanguage.h"
#include <utility>

namespace studio::app
{
TrackSidebarDivider::TrackSidebarDivider()
{
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    setUiTitle(*this, "Track sidebar divider");
    setUiTooltip(*this, "Drag to resize the track sidebar. Double-click to reset.");
}

void TrackSidebarDivider::mouseDown(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu()) return;
    start = std::pair{event.getScreenPosition().x, getRight() - timelineEdge};
    repaintDivider();
}

void TrackSidebarDivider::mouseDrag(const juce::MouseEvent& event)
{
    if (start && onResize) onResize(start->second + event.getScreenPosition().x - start->first);
}

void TrackSidebarDivider::mouseUp(const juce::MouseEvent&)
{
    if (const auto drag = std::exchange(start, {}); drag && getRight() - timelineEdge != drag->second && onFinish) onFinish();
    repaintDivider();
}

void TrackSidebarDivider::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() && onReset) onReset();
}

void TrackSidebarDivider::mouseEnter(const juce::MouseEvent&) { repaintDivider(); }

void TrackSidebarDivider::mouseExit(const juce::MouseEvent&) { repaintDivider(); }

bool TrackSidebarDivider::highlighted() const { return start.has_value() || isMouseOver(); }

void TrackSidebarDivider::repaintDivider()
{
    if (auto* parent = getParentComponent()) parent->repaint(getBounds().expanded(2, 0));
}
}
