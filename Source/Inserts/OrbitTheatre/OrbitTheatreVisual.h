#pragma once

#include "OrbitTheatre.h"
#include "../../Shared/Ui/PluginParameterDraft.h"

namespace studio
{
class OrbitTheatreVisual final : public juce::Component,
                                 public juce::SettableTooltipClient,
                                 private juce::Timer
{
public:
    static constexpr size_t xControl = OrbitTheatre::radius;
    static constexpr size_t yControl = OrbitTheatre::tilt;

    OrbitTheatreVisual(OrbitTheatre&, PluginParameterDraft<OrbitTheatre::Sound>&);
    ~OrbitTheatreVisual() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    using Point = OrbitTheatre::Point;
    static constexpr size_t trailLength = 34;
    using Trail = std::array<Point, trailLength>;

    juce::Rectangle<float> stage() const;
    juce::RangedAudioParameter& parameter(size_t) const;
    void edit(juce::Point<float>);
    void finishDrag();
    void timerCallback() override;

    OrbitTheatre& processor;
    PluginParameterDraft<OrbitTheatre::Sound>& draft;
    std::array<Trail, OrbitTheatre::sourceCount> trails {};
    size_t next = 0, used = 0;
    juce::Point<float> crosshair;
    bool dragging = false;
};
}
