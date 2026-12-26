#include "EffectsRack.h"

namespace studio
{
void EffectsRack::Card::mouseDrag(const juce::MouseEvent& event)
{
    if (!editable || event.getMouseDownY() > 27 || event.getDistanceFromDragStart() < 5 || !rack.deviceDrag || !rack.owner)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this); container && !container->isDragAndDropActive())
    {
        const auto payload = rack.deviceDrag(*rack.owner, slot);
        if (!payload.isVoid()) container->startDragging(payload, this, juce::ScaledImage{}, true);
    }
}

bool EffectsRack::isInterestedInDragSource(const SourceDetails& details)
{
    return deviceDrop && owner && DeviceDrag::decode(details.description).has_value();
}

void EffectsRack::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }
void EffectsRack::itemDragMove(const SourceDetails& details)
{
    activeDrag = DeviceDrag::decode(details.description);
    dragPoint = details.localPosition;
    refreshDropHint();
    if (activeDrag && !isTimerRunning()) startTimerHz(30);
}
void EffectsRack::itemDragExit(const SourceDetails&) { clearDropHint(); }

void EffectsRack::clearDropHint()
{
    stopTimer();
    activeDrag.reset();
    dropHint.clear();
    marker = {};
    repaint();
}

DeviceDrop EffectsRack::targetFor(const DeviceDrag& source, bool copy, juce::Point<int> location) const
{
    DeviceDrop result{owner.value_or(juce::Uuid::null()), juce::Uuid::null(), DevicePlacement::append, copy};
    const auto x = cards.getLocalPoint(this, location).x;
    for (size_t i = 0; i < displays.size(); ++i)
    {
        const auto bounds = displays[i]->getBounds();
        if (x >= bounds.getRight()) continue;
        result.anchor = slots[i].id;
        const auto offset = x - bounds.getX();
        if (offset < bounds.getWidth() / 3) result.placement = DevicePlacement::before;
        else if (offset >= bounds.getWidth() * 2 / 3) result.placement = DevicePlacement::after;
        else if (!copy && !source.plugin && source.track == result.track) result.placement = DevicePlacement::swap;
        else result.placement = offset < bounds.getWidth() / 2 ? DevicePlacement::before : DevicePlacement::after;
        break;
    }
    return result;
}

void EffectsRack::refreshDropHint()
{
    if (!activeDrag || !deviceDrop || !owner) return;
    const auto copy = juce::ModifierKeys::getCurrentModifiersRealtime().isCtrlDown();
    const auto target = targetFor(*activeDrag, copy, dragPoint);
    const auto error = deviceDrop(*activeDrag, target, false);
    dropAllowed = error.isEmpty();
    dropHint = dropAllowed ? tr(target.placement == DevicePlacement::swap ? "Swap inserts" :
        activeDrag->plugin ? "Add effect" : copy ? "Copy insert" : "Move insert") : tr(error);
    marker = viewport.getBounds().reduced(1).withTrimmedBottom(8);
    const auto anchor = std::find_if(slots.begin(), slots.end(), [&](const PluginSlot& slot) { return slot.id == target.anchor; });
    if (anchor != slots.end())
    {
        const auto card = getLocalArea(&cards, displays[static_cast<size_t>(anchor - slots.begin())]->getBounds());
        if (target.placement == DevicePlacement::swap) marker = marker.getIntersection(card);
        else
        {
            const auto edge = target.placement == DevicePlacement::before ? card.getX() : card.getRight();
            const auto x = juce::jlimit(marker.getX(), marker.getRight(), edge);
            marker = marker.getIntersection({x - 2, marker.getY(), 4, marker.getHeight()});
        }
    }
    else if (!displays.empty())
    {
        const auto x = getLocalArea(&cards, displays.back()->getBounds()).getRight();
        marker = marker.getIntersection({x - 2, marker.getY(), 4, marker.getHeight()});
    }
    repaint();
}

void EffectsRack::timerCallback()
{
    if (!activeDrag || !viewport.getBounds().contains(dragPoint)) return;
    constexpr int edge = 24, speed = 12;
    const auto area = viewport.getBounds();
    const auto x = dragPoint.x;
    const auto direction = x < area.getX() + edge ? -1 : x >= area.getRight() - edge ? 1 : 0;
    if (direction != 0) viewport.setViewPosition(viewport.getViewPositionX() + direction * speed, 0);
    refreshDropHint();
}

void EffectsRack::itemDropped(const SourceDetails& details)
{
    const auto source = DeviceDrag::decode(details.description);
    if (source && deviceDrop && owner && viewport.getBounds().contains(details.localPosition))
    {
        const auto copy = juce::ModifierKeys::getCurrentModifiersRealtime().isCtrlDown();
        deviceDrop(*source, targetFor(*source, copy, details.localPosition), true);
    }
    clearDropHint();
}

void EffectsRack::paintOverChildren(juce::Graphics& graphics)
{
    if (!activeDrag) return;
    graphics.setColour(dropAllowed ? accent : red);
    if (marker.getWidth() <= 4) graphics.fillRect(marker);
    else graphics.drawRect(marker, 2);
    const auto hint = title.getBounds();
    graphics.setColour(panel);
    graphics.fillRect(hint);
    graphics.setColour(dropAllowed ? accent : red);
    graphics.setFont(juce::FontOptions(12.0f));
    graphics.drawFittedText(dropHint, hint, juce::Justification::centredLeft, 1);
}

bool TrackHeader::isInterestedInDragSource(const SourceDetails& details)
{
    return deviceDrop && DeviceDrag::decode(details.description).has_value();
}

void TrackHeader::itemDragEnter(const SourceDetails& details) { itemDragMove(details); }

void TrackHeader::itemDragMove(const SourceDetails& details)
{
    const auto source = DeviceDrag::decode(details.description);
    if (!source || !deviceDrop) return;
    const auto copy = juce::ModifierKeys::getCurrentModifiersRealtime().isCtrlDown();
    const auto error = deviceDrop(*source, copy, false);
    deviceDropAllowed = error.isEmpty();
    deviceDropHint = deviceDropAllowed ? tr(source->plugin ? "Add effect" : copy ? "Copy insert" : "Move insert") : tr(error);
    repaint();
}

void TrackHeader::itemDragExit(const SourceDetails&)
{
    deviceDropHint.clear();
    repaint();
}

void TrackHeader::itemDropped(const SourceDetails& details)
{
    if (const auto source = DeviceDrag::decode(details.description); source && deviceDrop)
        deviceDrop(*source, juce::ModifierKeys::getCurrentModifiersRealtime().isCtrlDown(), true);
    itemDragExit(details);
}

void TrackHeader::paintOverChildren(juce::Graphics& graphics)
{
    if (deviceDropHint.isEmpty()) return;
    graphics.setColour(deviceDropAllowed ? accent : red);
    graphics.drawRect(getLocalBounds(), 2);
    auto hint = getLocalBounds().reduced(5).removeFromTop(19);
    graphics.setColour(panel);
    graphics.fillRect(hint);
    graphics.setColour(deviceDropAllowed ? accent : red);
    graphics.setFont(juce::FontOptions(11.0f));
    graphics.drawFittedText(deviceDropHint, hint, juce::Justification::centred, 1);
}
}
