#pragma once

#include "TimelineControls.h"

namespace studio
{

class TrackFolderButton final : public juce::TextButton
{
public:
    static constexpr int rowHeight = trackLaneBadgeSize + 2 * laneFrameInset;

    static constexpr int heightFor(TrackFolder::Size size, bool smallIcons = false)
    {
        if (size == TrackFolder::Size::superCompact) return smallIcons ? trackLaneHeadingHeight : superCompactTrackHeight;
        if (size == TrackFolder::Size::compact) return rowHeight;
        return rowHeight;
    }
    TrackFolderButton()
    {
        styleChannelTitle(title);
        title.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(title);
    }

    void setFolderName(const juce::String& name)
    {
        setButtonText(name);
        title.setText(name, juce::dontSendNotification);
    }

    void resized() override
    {
        const auto start = badgeBounds().getRight() + leftPanelPadding;
        title.setBounds(getLocalBounds().withLeft(start).withTrimmedRight(leftPanelPadding));
    }

    juce::Uuid folderId {juce::Uuid::null()};
    std::function<void()> openMenu;
    std::function<void(const juce::MouseEvent&, bool)> reorder;

    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) == enabled) return;
        resized();
        repaint();
    }

    juce::Rectangle<int> badgeBounds() const
    {
        const auto side = getHeight() == superCompactTrackHeight ? 18 : trackLaneBadgeSize;
        if (smallTrackIcon)
            return trackLaneBadgeBounds(getHeight() / 2, true);
        return {laneFrameInset, (getHeight() - side) / 2, side, side};
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool pressed) override
    {
        const auto fill = panel.interpolatedWith(secondary, highlighted ? (pressed ? 0.24f : 0.18f) : 0.10f);
        g.fillAll(fill);
        g.setColour(grid);
        g.drawRect(getLocalBounds());
        const auto badge = badgeBounds();
        drawBadgeFrame(g, badge, grid.brighter(0.2f));
        const auto small = badge.getWidth() < trackLaneBadgeSize;
        const auto icon = badge.reduced(small ? 3 : 5, small ? 4 : 6).toFloat();
        juce::Path folder;
        folder.startNewSubPath(icon.getBottomLeft());
        folder.lineTo(icon.getX(), icon.getY());
        folder.lineTo(icon.getX() + 5.0f, icon.getY());
        folder.lineTo(icon.getX() + 7.0f, icon.getY() + 3.0f);
        folder.lineTo(icon.getRight(), icon.getY() + 3.0f);
        folder.lineTo(icon.getBottomRight());
        folder.closeSubPath();
        if (getToggleState())
        {
            folder.startNewSubPath(icon.getBottomLeft());
            folder.lineTo(icon.getX() + 3.0f, icon.getY() + 6.0f);
            folder.lineTo(icon.getRight() + 2.0f, icon.getY() + 6.0f);
            folder.lineTo(icon.getBottomRight());
        }
        g.setColour(studio::text);
        g.strokePath(folder, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        dragging = false;
        if (!event.mods.isPopupMenu())
            juce::TextButton::mouseDown(event);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (reorder && event.mods.isLeftButtonDown() && event.mouseWasDraggedSinceMouseDown())
        {
            dragging = true;
            reorder(event, false);
        }
        else juce::TextButton::mouseDrag(event);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
        {
            if (openMenu) openMenu();
            return;
        }
        if (std::exchange(dragging, false))
        {
            setState(juce::Button::buttonNormal);
            if (reorder) reorder(event, true);
        }
        else juce::TextButton::mouseUp(event);
    }

private:
    juce::Label title;
    bool dragging = false, smallTrackIcon = false;
};
}
