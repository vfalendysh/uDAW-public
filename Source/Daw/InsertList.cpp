#include "KeyboardMenu.h"
#include "TimelineControls.h"

namespace studio
{
bool InsertList::keyPressed(const juce::KeyPress& key)
{
    if (isContextMenuKey(key)) return showKeyboardMenu();
    return juce::ListBox::keyPressed(key);
}

bool InsertList::showKeyboardMenu()
{
    if (!editable || !hasKeyboardFocus(true)) return false;
    auto row = getLastRowSelected();
    // A button on a different row can receive Tab focus without selecting it.
    for (auto* child = getCurrentlyFocusedComponent(); child && child != this; child = child->getParentComponent())
        if (const auto focused = getRowNumberOfComponent(child); focused >= 0)
        {
            row = focused;
            break;
        }
    if (!juce::isPositiveAndBelow(row, getNumRows())) return false;
    scrollToEnsureRowIsOnscreen(row);
    showMenu(row, localPointToGlobal(getRowPosition(row, true).getIntersection(getLocalBounds()).getCentre()));
    return true;
}

InsertList::InsertList(bool compact) : compactRows(compact)
{
    setModel(this);
    setRowHeight(compact ? channelButtonSize + channelButtonGap : 28);
    setColour(backgroundColourId, background);
    if (compact)
    {
        getViewport()->setScrollBarThickness(8);
        getViewport()->setScrollBarsShown(true, false);
    }
    setUiTitle(*this, "VST3 inserts");
}

class InsertList::Row final : public juce::Component, public juce::TooltipClient
{
public:
    explicit Row(InsertList& list) : owner(list)
    {
        setViewportIgnoreDragFlag(true);
        for (const auto& [action, button] : actions())
        {
            if (owner.compactRows && (action == InsertAction::up || action == InsertAction::down)) continue;
            button->onClick = [this, action] {
                // Updating the list can reuse or remove this row.
                owner.invoke(index, action);
            };
            addAndMakeVisible(*button);
        }
    }

    void setIndex(int row)
    {
        index = row;
        const auto& slot = owner.slots[static_cast<size_t>(row)];
        for (const auto& [action, button] : actions())
        {
            button->setEnabled(owner.editable && canRunInsertAction(owner.slots, row, action));
            button->setDescription(insertDisplayName(slot));
        }
        load.setVisible(!owner.compactRows || !slot.live);
        edit.setVisible(!owner.compactRows || slot.live != nullptr);
        bypass.setToggleState(slot.bypassed, juce::dontSendNotification);
        setUiTooltip(bypass, slot.bypassed ? "Enable insert" : "Bypass insert");
        setUiTitle(bypass, slot.bypassed ? "Enable insert" : "Bypass insert");
        resized();
    }

    juce::String getTooltip() override
    {
        if (!juce::isPositiveAndBelow(index, owner.getNumRows()))
            return {};
        const auto& slot = owner.slots[static_cast<size_t>(index)];
        auto hint = insertDisplayName(slot) + stateSuffix(slot);
        if (!insertAvailable(slot)) hint += "\n" + tr(unavailableInsert);
        else if (owner.editable && slot.live) hint += "\n" + tr("Double-click to open the insert editor.");
        if (owner.editable && owner.reordered && owner.getNumRows() > 1) hint += "\n" + tr("Drag to reorder inserts.");
        return hint;
    }

    void resized() override
    {
        constexpr auto size = channelButtonSize;
        auto area = getLocalBounds().withTrimmedRight(owner.compactRows ? channelButtonGap : 5)
                                    .removeFromRight(owner.controlsWidth()).withHeight(size);
        if (!owner.compactRows) area.setCentre(area.getCentreX(), getHeight() / 2);
        for (const auto& [action, button] : actions())
        {
            juce::ignoreUnused(action);
            if (!button->isVisible())
                continue;
            button->setBounds(area.removeFromLeft(size).withSizeKeepingCentre(size, size));
            area.removeFromLeft(channelButtonGap);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        owner.selectRow(index);
        primaryClick = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
        if (event.mods.isPopupMenu())
            owner.showMenu(index, event.getScreenPosition());
        else if (primaryClick && owner.editable && owner.reordered && owner.getNumRows() > 1)
            owner.dragFrom = index;
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (owner.dragFrom < 0 || !event.mouseWasDraggedSinceMouseDown()) return;
        owner.dragPointer = owner.getLocalPoint(this, event.getPosition());
        owner.updateDropPosition();
        if (!owner.isTimerRunning()) owner.startTimerHz(30);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (owner.dragFrom < 0) return;
        const auto from = owner.dragFrom;
        int to = -1;
        if (owner.isTimerRunning())
        {
            owner.dragPointer = owner.getLocalPoint(this, event.getPosition());
            owner.updateDropPosition();
            const auto insertion = owner.dropBefore;
            if (insertion >= 0) to = insertion - (insertion > from ? 1 : 0);
        }
        owner.cancelDrag();
        if (to >= 0 && from != to && owner.reordered) owner.reordered(from, to);
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if ((primaryClick || event.mods.isLeftButtonDown()) && !event.mods.isPopupMenu() &&
            !event.mouseWasDraggedSinceMouseDown())
            owner.invoke(index, InsertAction::edit);
    }

private:
    std::array<std::pair<InsertAction, TrackIcon*>, 6> actions()
    {
        return {{{InsertAction::up, &up}, {InsertAction::down, &down}, {InsertAction::load, &load},
                 {InsertAction::edit, &edit}, {InsertAction::remove, &remove}, {InsertAction::bypass, &bypass}}};
    }

    InsertList& owner;
    int index = -1;
    bool primaryClick = false;
    using Kind = TrackIcon::Kind;
    TrackIcon up {Kind::up, "Move up", "Move insert up"}, down {Kind::down, "Move down", "Move insert down"},
        load {Kind::load, "Load", "Load insert"}, edit {Kind::edit, "Edit", "Open insert editor"},
        remove {Kind::remove, "Remove", "Remove insert"}, bypass {Kind::bypass, "Bypass", "Bypass insert"};
};

int InsertList::controlsWidth() const
{
    // The sidebar shows Load or Edit, Remove and Bypass. The settings dialog
    // also has both move actions and reserves separate slots for Load and Edit.
    const int buttons = compactRows ? 3 : 6;
    return buttons * channelButtonSize + (buttons - 1) * channelButtonGap;
}

void InsertList::paintListBoxItem(int index, juce::Graphics& g, int width, int height, bool selectedRow)
{
    if (!juce::isPositiveAndBelow(index, getNumRows()))
        return;
    if (selectedRow)
        g.fillAll(panel.brighter(0.43f));
    const auto& slot = slots[static_cast<size_t>(index)];
    const auto state = stateSuffix(slot);
    g.setColour(state.isEmpty() ? text : secondary);
    g.setFont(compactRows ? 11.0f : 14.0f);
    g.drawText(juce::String(index + 1) + "  " + insertDisplayName(slot) + state,
               6, 0, std::max(0, width - controlsWidth() - 14), height, juce::Justification::centredLeft, true);
}

juce::Component* InsertList::refreshComponentForRow(int row, bool, juce::Component* existing)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
    {
        delete existing;
        return nullptr;
    }
    auto* controls = existing != nullptr ? static_cast<Row*>(existing) : new Row(*this);
    controls->setIndex(row);
    return controls;
}
}
