#include "Editor.h"

namespace studio::app
{
void Editor::mouseDrag(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu() || trackLaneDrag ||
        projectOpenJob || session.hasRecording() || event.getDistanceFromDragStart() < 4) return;
    if (!inlineDrag)
    {
        auto* source = event.eventComponent;
        if (dynamic_cast<juce::Label*>(source)) source = source->getParentComponent();
        if (!source || !source->isVisible()) return;
        const auto start = event.getEventRelativeTo(source).getMouseDownPosition();
        if (start.y < 0 || start.y >= laneFrameInset + channelTitleHeight) return;

        InlineDrag drag;
        for (const auto& [key, header] : automationHeaders)
            if (header.get() == source && key.first.isNull())
                drag.source = juce::String(static_cast<int>(key.second));
        if (drag.source.isEmpty())
        {
            // Only sibling headers are draggable. Never steal a fader, note,
            // resize grip or automation point gesture from its own component.
            if (source->getParentComponent() != &headers) return;
            const int y = source->getY() + viewport.getViewPositionY();
            const int row = timeline.trackAt(y);
            if (row < 0) return;
            const auto lanes = timeline.inlineLanes(row);
            if (lanes.size() < 2) return;
            for (const auto& [key, bounds] : lanes)
                if (bounds.getY() == y) drag.source = key;
            if (drag.source.isEmpty()) return;
            drag.owner = timeline.trackId(row);
        }
        else if (!timeline.shownMasterLanes[0] || !timeline.shownMasterLanes[1]) return;

        drag.revision = session.revision();
        drag.preview = source->createComponentSnapshot(source->getLocalBounds().removeFromTop(
            laneFrameInset + channelTitleHeight + leftPanelPadding));
        inlineDrag = std::move(drag);
    }
    updateInlineDrag(event.getEventRelativeTo(this).getPosition());
}

void Editor::updateInlineDrag(juce::Point<int> pointer)
{
    auto& drag = *inlineDrag;
    drag.pointer = pointer;
    drag.target.clear();
    const auto consider = [&](const juce::String& key, juce::Rectangle<int> bounds) {
        if (key == drag.source || pointer.y < bounds.getY() || pointer.y >= bounds.getBottom()) return;
        drag.after = pointer.y >= bounds.getCentreY();
        drag.lineY = drag.after ? bounds.getBottom() : bounds.getY();
        drag.target = key;
    };
    if (drag.owner.isNull())
    {
        for (const auto& [key, header] : automationHeaders)
            if (key.first.isNull() && header->isVisible())
                consider(juce::String(static_cast<int>(key.second)), getLocalArea(header.get(), header->getLocalBounds()));
        // A two-lane stack has only one possible alternative order.
        if (drag.target.isNotEmpty() && ((drag.source == "0") != reverseMasterAutomation) != drag.after)
            drag.target.clear();
    }
    else
    {
        const int offset = headers.getY() - viewport.getViewPositionY();
        for (const auto& [key, bounds] : timeline.inlineLanes(trackIndex(drag.owner)))
            consider(key, bounds.translated(0, offset));
    }
    if (!getLocalBounds().contains(pointer) || pointer.x >= viewport.getRight() ||
        ((!drag.owner.isNull() || masterHeader.getParentComponent() == &headers) &&
         !laneDropArea().contains(pointer))) drag.target.clear();
    repaint();
}

void Editor::mouseUp(const juce::MouseEvent& event)
{
    if (!inlineDrag) return;
    updateInlineDrag(event.getEventRelativeTo(this).getPosition());
    const auto drag = std::move(*inlineDrag);
    inlineDrag.reset();
    if (drag.cancelled || drag.target.isEmpty() || projectOpenJob || session.hasRecording() ||
        drag.revision != session.revision()) return;
    if (drag.owner.isNull())
    {
        if (!timeline.shownMasterLanes[0] || !timeline.shownMasterLanes[1]) return;
        reverseMasterAutomation = !reverseMasterAutomation;
    }
    else if (!timeline.moveInlineLane(trackIndex(drag.owner), drag.source, drag.target, drag.after)) return;

    layoutHeaders();
    timeline.repaint();
    rememberProjectPanels();
}

void Editor::scrollInlineDrag()
{
    if (!inlineDrag) return;
    if (projectOpenJob || session.hasRecording() || inlineDrag->revision != session.revision() ||
        !juce::Desktop::getInstance().getMainMouseSource().isDragging())
    {
        inlineDrag.reset();
        repaint();
        return;
    }
    if (inlineDrag->cancelled || (inlineDrag->owner.isNull() && masterHeader.getParentComponent() != &headers)) return;
    const auto area = laneDropArea();
    const auto p = inlineDrag->pointer;
    if (!area.contains(p)) return;
    const int dy = p.y < area.getY() + 20 ? -14 : p.y >= area.getBottom() - 20 ? 14 : 0;
    if (dy == 0) return;
    const int before = viewport.getViewPositionY();
    viewport.setViewPosition(viewport.getViewPositionX(), before + dy);
    if (before != viewport.getViewPositionY()) updateInlineDrag(p);
}

void Editor::paintInlineDrag(juce::Graphics& g) const
{
    const auto& drag = *inlineDrag;
    if (drag.cancelled) return;
    const juce::Graphics::ScopedSaveState state(g);
    const int x = std::max(0, std::min(getWidth() - drag.preview.getWidth(), drag.pointer.x + leftPanelPadding));
    const int y = drag.pointer.y + leftPanelPadding;
    g.setOpacity(0.88f);
    g.drawImageAt(drag.preview, x, y);
    if (drag.target.isEmpty()) return;
    g.setColour(accent);
    g.fillRect(headers.getX(), drag.lineY - 1, viewport.getRight() - headers.getX(), 2);
    g.fillEllipse(static_cast<float>(headers.getX()), static_cast<float>(drag.lineY - 4), 8.0f, 8.0f);
}
}
