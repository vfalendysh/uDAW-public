#pragma once

#include "TimelineControls.h"

namespace studio
{
class TakeLaneHeader final : public juce::Component
{
public:
    TakeLaneHeader()
    {
        styleChannelTitle(name);
        name.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(name);
        for (auto* button : {&audition, &star, &comp})
            addAndMakeVisible(*button);
        audition.setToggleable(true);
        star.setToggleable(true);
    }

    void update(const juce::String& title, juce::Colour trackTint, bool next, bool isStarred,
                bool canAudition, bool canStar, bool canComp)
    {
        name.setText(title, juce::dontSendNotification);
        if (tint != trackTint || continuesBelow != next)
        {
            tint = trackTint;
            continuesBelow = next;
            repaint();
        }
        audition.setEnabled(canAudition);
        star.setToggleState(isStarred, juce::dontSendNotification);
        star.setEnabled(canStar);
        setUiTitle(star, isStarred ? "Unstar take" : "Star take");
        setUiTooltip(star, isStarred ? "Unstar take" : "Star take");
        comp.setEnabled(canComp);
    }

    void setAuditioning(bool active)
    {
        audition.setToggleState(active, juce::dontSendNotification);
        setUiTitle(audition, active ? "Stop audition" : "Audition take");
        setUiTooltip(audition, active ? "Stop audition" : "Audition take");
    }

    void setControlStart(int x)
    {
        if (std::exchange(controlStart, x) != x) resized();
    }

    void setSmallTrackIcon(bool enabled)
    {
        if (std::exchange(smallTrackIcon, enabled) == enabled) return;
        resized();
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(trackLaneHeaderColour(tint));
        g.setColour(trackLaneBorderColour(tint));
        g.drawRect(getLocalBounds());
        drawTrackLaneLink(g, tint, 0, badge.getY(), smallTrackIcon);
        if (continuesBelow) drawTrackLaneLink(g, tint, badge.getBottom(), getHeight(), smallTrackIcon);
        drawBadgeFrame(g, badge, tint);
        g.setColour(text);
        const auto x = static_cast<float>(badge.getCentreX());
        const auto y = static_cast<float>(badge.getCentreY());
        for (int offset = -3; offset <= 3; offset += 3)
            g.drawLine(x - 4.0f, y + static_cast<float>(offset), x + 4.0f, y + static_cast<float>(offset), 1.15f);
    }

    void resized() override
    {
        auto row = getLocalBounds().withTrimmedTop(laneFrameInset).removeFromTop(channelButtonSize)
            .withTrimmedLeft(trackLaneTitleX(smallTrackIcon)).withTrimmedRight(laneFrameInset);
        badge = trackLaneBadgeBounds(laneBadgeCentre, smallTrackIcon);
        constexpr int controlsWidth = 3 * channelButtonSize + 2 * channelButtonGap;
        const auto first = juce::jlimit(row.getX(), std::max(row.getX(), row.getRight() - controlsWidth), controlStart);
        auto buttons = row.withLeft(first);
        name.setBounds(row.withRight(first).withTrimmedRight(leftPanelPadding));
        for (auto* button : {&audition, &star, &comp})
        {
            button->setBounds(buttons.removeFromLeft(channelButtonSize));
            buttons.removeFromLeft(channelButtonGap);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && menuRequested) menuRequested();
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (scroll) scroll(wheel);
    }

    TrackIcon audition{TrackIcon::Kind::takeAudition, "Audition take", "Audition take"},
              star{TrackIcon::Kind::takeStar, "Star take", "Star take"},
              comp{TrackIcon::Kind::takeComp, "Use in comp", "Use in comp"};
    std::function<void()> menuRequested;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    juce::Label name;
    bool smallTrackIcon = false;
    juce::Colour tint;
    juce::Rectangle<int> badge;
    int controlStart = 0;
    bool continuesBelow = false;
};
}
