#pragma once

#include "TimelineControls.h"

namespace studio
{
inline juce::String automationLaneTitle(AutomationParameter parameter)
{
    const auto stage = static_cast<size_t>(automationStage(parameter));
    const auto field = static_cast<size_t>(automationParameter(AutomationStage::mixer, parameter));
    return tr(automationStageNames[stage]) + juce::String::fromUTF8(" \xc2\xb7 ") + tr(automationParameterNames[field]);
}

class AutomationLaneHeader final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit AutomationLaneHeader(AutomationParameter type, juce::String title = {})
        : parameter(type), pluginTitle(std::move(title))
    {
        styleChannelTitle(name);
        setLaneTitle();
        name.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(name);
        for (size_t i = 0; i < shapeButtons.size(); ++i)
        {
            auto& button = shapeButtons[i];
            addAndMakeVisible(button);
            button.onClick = [this, i] { change(settings, [i](auto& value) { value.shape = static_cast<AutomationShape>(i); }); };
        }
        addAndMakeVisible(power);
        addAndMakeVisible(hide);
        addAndMakeVisible(remove);
        power.setComponentID("automation-bypass");
        hide.setComponentID("automation-hide");
        remove.setComponentID("automation-delete");
        setUiTooltip(grip, "Drag to resize automation lane");
        addAndMakeVisible(grip);

        power.onClick = [this] { change(settings, [](auto& value) { value.bypassed = !value.bypassed; }); };
        hide.onClick = [this] { if (hideLane) juce::MessageManager::callAsync(hideLane); };
        remove.onClick = [this] { if (confirmRemove) juce::MessageManager::callAsync(confirmRemove); };
        grip.begin = [this] { dragStart = getHeight(); firstResize = true; };
        grip.doubleClicked = [this] { if (settings.compact) toggleCompact(false); };
        grip.resize = [this](int delta) {
            const auto height = dragStart + delta;
            auto next = settings;
            next.compact = height < AutomationLaneSettings::minimumHeight;
            if (!next.compact)
                next.height = std::min(height, AutomationLaneSettings::maximumHeight);
            if (next != settings && updateSettings && updateSettings(next, firstResize))
                firstResize = false;
        };
    }

    void update(AutomationLaneSettings value, juce::Colour trackTint, bool layoutEditable, bool curveEditable,
                bool canHide, bool canDelete, bool hasNextLane)
    {
        setLaneTitle();
        const auto appearanceChanged = value != settings || trackTint != tint || hasNextLane != continuesBelow;
        if (value.bypassed != settings.bypassed)
            setUiTooltip(power, value.bypassed ? "Enable automation" : "Bypass automation");
        settings = value;
        tint = trackTint;
        continuesBelow = hasNextLane;
        power.setToggleState(!settings.bypassed, juce::dontSendNotification);
        power.setEnabled(curveEditable);
        hide.setEnabled(canHide);
        remove.setEnabled(canDelete);
        grip.setEnabled(layoutEditable);
        for (size_t i = 0; i < shapeButtons.size(); ++i)
        {
            auto& button = shapeButtons[i];
            button.setEnabled(curveEditable);
            button.setToggleState(i == static_cast<size_t>(settings.shape), juce::dontSendNotification);
        }
        if (appearanceChanged) repaint();
    }

    void setPluginTitle(const juce::String& title, bool unavailable)
    {
        if (pluginTitle == title && targetUnavailable == unavailable) return;
        pluginTitle = title;
        targetUnavailable = unavailable;
        setLaneTitle();
        if (auto* handler = getAccessibilityHandler()) handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }

    void setControlStart(int x)
    {
        if (std::exchange(controlStart, x) != x)
            resized();
    }

    void setContinues(bool value) { if (std::exchange(continuesBelow, value) != value) repaint(); }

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
        if (continuesBelow)
            drawTrackLaneLink(g, tint, badge.getBottom(), getHeight(), smallTrackIcon);
        drawBadgeFrame(g, badge, settings.bypassed ? tint.interpolatedWith(panel, 0.45f) : tint);
        drawGlyph(g);
    }

    void resized() override
    {
        grip.setBounds(getLocalBounds().removeFromBottom(6));
        auto row = controlsRow();
        badge = trackLaneBadgeBounds(laneBadgeCentre, smallTrackIcon);
        hide.setBounds(row.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        row.removeFromRight(channelButtonGap);
        remove.setBounds(row.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        row.removeFromRight(leftPanelPadding);
        auto buttons = row.withLeft(buttonStart(row, controlStart));
        name.setBounds(row.withRight(buttons.getX()).withTrimmedRight(leftPanelPadding));
        setLaneTitle();
        const auto place = [&](TrackIcon& button) {
            button.setBounds(buttons.removeFromLeft(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
            buttons.removeFromLeft(channelButtonGap);
        };
        for (auto& shape : shapeButtons)
            place(shape);
        place(power);
    }

    bool hasAlignedControls(int trackControlStart) const
    {
        return badge == trackLaneBadgeBounds(laneBadgeCentre, smallTrackIcon) &&
               name.getX() == trackLaneTitleX(smallTrackIcon) && name.getBounds().getCentreY() == laneActionCentre &&
               shapeButtons.front().getX() == buttonStart(controlsRow().withRight(remove.getX() - leftPanelPadding), trackControlStart) &&
               getWidth() - hide.getRight() == hide.getY() && remove.getRight() + 1 == hide.getX() &&
               std::all_of(shapeButtons.begin(), shapeButtons.end(), [this](const TrackIcon& button) {
                   return button.getBounds().getCentreY() == laneActionCentre;
               });
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu())
        {
            if (menuRequested) menuRequested();
        }
        else if (selectOwner)
            selectOwner();
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && grip.isEnabled()) toggleCompact(!settings.compact);
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (scroll) scroll(wheel);
    }

    std::function<bool(AutomationLaneSettings, bool)> updateSettings;
    std::function<void()> selectOwner, hideLane, confirmRemove, menuRequested;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    juce::Rectangle<int> controlsRow() const
    {
        return getLocalBounds().withTrimmedLeft(trackLaneTitleX(smallTrackIcon)).withTrimmedRight(laneFrameInset)
            .withTrimmedTop(laneFrameInset).removeFromTop(channelButtonSize);
    }

    static int buttonStart(juce::Rectangle<int> available, int preferred)
    {
        constexpr int count = 4;
        constexpr int width = count * channelButtonSize + (count - 1) * channelButtonGap;
        return std::clamp(preferred, available.getX(), std::max(available.getX(), available.getRight() - width));
    }

    void setLaneTitle()
    {
        const auto title = pluginTitle.isEmpty() ? automationLaneTitle(parameter)
            : targetUnavailable ? tr("Unavailable") + " / " + pluginTitle : pluginTitle;
        auto caption = title;
        if (name.getWidth() > 0 && juce::GlyphArrangement::getStringWidthInt(name.getFont(), title) > name.getWidth())
        {
            if (pluginTitle.isEmpty())
                caption = tr(automationParameterNames[static_cast<size_t>(automationParameter(AutomationStage::mixer, parameter))]);
            else if (const auto separator = juce::String::fromUTF8(" \xc2\xb7 "); pluginTitle.contains(separator))
            {
                const auto field = pluginTitle.fromFirstOccurrenceOf(separator, false, false);
                caption = targetUnavailable ? tr("Unavailable") + " / " + field : field;
            }
        }
        name.setText(caption, juce::dontSendNotification);
        if (!pluginTitle.isEmpty()) setTitle(title);
        setTooltip(targetUnavailable ? title + "\n" + tr("Automation resumes when the parameter is available.") : title);
    }

    void drawGlyph(juce::Graphics& g) const
    {
        const juce::Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::translation(static_cast<float>(badge.getX() + 4), static_cast<float>(badge.getY() + 4)));
        const auto line = [&g](float x1, float y1, float x2, float y2) { g.drawLine(x1, y1, x2, y2, 1.45f); };
        juce::Path curve;
        switch (automationParameter(AutomationStage::mixer, parameter))
        {
            case AutomationParameter::gain:
                line(8, 2, 8, 14);
                g.fillRoundedRectangle(4, 5, 8, 4, 1);
                break;
            case AutomationParameter::balance:
                line(2, 8, 14, 8);
                line(2, 5, 2, 11);
                line(14, 5, 14, 11);
                g.fillEllipse(6, 6, 4, 4);
                break;
            case AutomationParameter::tone:
                curve.startNewSubPath(1.5f, 12);
                curve.cubicTo(5, 12, 5, 4, 8, 4);
                curve.cubicTo(11, 4, 11, 12, 14.5f, 12);
                break;
            case AutomationParameter::reverb:
                g.fillEllipse(1.5f, 6.5f, 3, 3);
                curve.startNewSubPath(7, 4);
                curve.quadraticTo(11, 8, 7, 12);
                curve.startNewSubPath(10, 2);
                curve.quadraticTo(16, 8, 10, 14);
                break;
            case AutomationParameter::compression:
                curve.startNewSubPath(2, 14);
                curve.lineTo(8, 7);
                curve.lineTo(14, 5);
                g.fillEllipse(6.5f, 5.5f, 3, 3);
                break;
            default: break;
        }
        g.strokePath(curve, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void toggleCompact(bool value) { change(settings, [value](auto& lane) { lane.compact = value; }); }

    template <typename Edit>
    void change(AutomationLaneSettings next, Edit edit)
    {
        edit(next);
        if (updateSettings) updateSettings(next, true);
    }

    std::array<TrackIcon, 3> shapeButtons {{
        {TrackIcon::Kind::curveLinear, "Linear", "Linear"},
        {TrackIcon::Kind::curveStepped, "Stepped", "Stepped"},
        {TrackIcon::Kind::curveSmooth, "Smooth", "Smooth"}
    }};
    TrackIcon power {TrackIcon::Kind::bypass, "Toggle automation bypass", "Bypass automation"},
        hide {TrackIcon::Kind::remove, "Hide automation lane", "Hide automation lane"},
        remove {TrackIcon::Kind::trash, "Delete automation lane", "Delete automation lane"};
    TrackResizeGrip grip;
    juce::Label name;
    bool smallTrackIcon = false;
    const AutomationParameter parameter;
    juce::String pluginTitle;
    bool targetUnavailable = false;
    AutomationLaneSettings settings;
    juce::Colour tint;
    juce::Rectangle<int> badge;
    int dragStart = AutomationLaneSettings::defaultHeight, controlStart = trackTitleX;
    bool firstResize = true, continuesBelow = false;
};
}
