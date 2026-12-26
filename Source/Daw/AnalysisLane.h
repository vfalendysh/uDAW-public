#pragma once

#include "MasterVisualizer.h"

namespace studio
{
class AnalysisLane final : public juce::Component
{
public:
    static constexpr int modeCount = MasterVisualizer::analysisModeCount;
    static constexpr int gap = leftPanelPadding;
    AnalysisLane();
    void setPanels(int mask);
    bool hasPanels() const;
    MasterVisualizer* panel(MasterVisualizer::Mode mode) const { return panels[static_cast<size_t>(mode)].get(); }

    void mouseDown(const juce::MouseEvent& event) override;

    std::function<void()> selectOwner, menuRequested;
    std::function<void(MasterVisualizer&)> configurePanel;

    void update(const MasterSpectrum::Snapshot& signal, bool running, const MasterSpectrum::Trace* sharedTrace = nullptr,
                const MasterSpectrum::Detail* detail = nullptr);
    void clear();
    void paint(juce::Graphics&) override;
    void resized() override;
    juce::Rectangle<int> panelBounds(MasterVisualizer::Mode mode) const;

private:
    std::array<std::unique_ptr<MasterVisualizer>, modeCount> panels;
    bool active = false;
};

class AnalysisLaneHeader final : public juce::Component
{
public:
    AnalysisLaneHeader();
    void update(int mask, juce::Colour colour, bool paused = false);
    void setPinned(bool value);
    void resized() override;
    void setSmallTrackIcon(bool enabled);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override;

    MasterVisualizer::ModeButton off;
    TrackIcon reset {TrackIcon::Kind::trash, "Reset analysis", "Reset held readings and spectrogram"};
    TrackIcon hide {TrackIcon::Kind::remove, "Hide analysis", "Hide analysis"};
    TrackResizeGrip grip;
    std::function<void(int)> changed;
    std::function<void()> selectOwner, menuRequested;
    std::function<void(const juce::MouseWheelDetails&)> scroll;

private:
    juce::Label title;
    bool smallTrackIcon = false;
    juce::Colour tint = accent;
    juce::Rectangle<int> badge;
    std::array<std::unique_ptr<MasterVisualizer::ModeButton>, AnalysisLane::modeCount> buttons;
    bool pinned = false;
};
}
