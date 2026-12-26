#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace studio::app
{
class TrackSidebarDivider final : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int hitWidth = 8, timelineEdge = 1;

    TrackSidebarDivider();
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    bool highlighted() const;

    std::function<void(int)> onResize;
    std::function<void()> onFinish, onReset;

private:
    void repaintDivider();

    std::optional<std::pair<int, int>> start;
};
}
