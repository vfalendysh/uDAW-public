#pragma once

#include "MemoryMosaic.h"

namespace studio
{
class MemoryMosaicVisual final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr std::size_t xControl = MemoryMosaic::similarity;
    static constexpr std::size_t yControl = MemoryMosaic::variety;

    MemoryMosaicVisual(MemoryMosaic&, PluginParameterDraft<MemoryMosaic::Sound>&);
    ~MemoryMosaicVisual() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    bool keyPressed(const juce::KeyPress&) override;

private:
    using Point = juce::Point<float>;
    using Polygon = std::vector<Point>;
    using Assignments = std::array<int, MemoryMosaic::tileCount>;
    struct Facet { Point centre; Polygon edges; juce::Path outline; };
    struct Link { std::uint32_t generation = 0; double started = 0; };

    void timerCallback() override { repaint(); }
    void updatePoint(Point);
    void finishDrag();
    juce::Rectangle<float> plot() const;
    Point position(const MemoryMosaic::Descriptor&) const;
    Assignments place(const MemoryMosaic::VisualState&) const;
    void drawFacet(juce::Graphics&, const Facet&, const MemoryMosaic::VisualTile*, bool selected, float activity);
    void drawLinks(juce::Graphics&, const MemoryMosaic::VisualState&, const Assignments&, double time);
    void drawControls(juce::Graphics&, const MemoryMosaic::VisualState&) const;

    MemoryMosaic& processor;
    juce::RangedAudioParameter &x, &y;
    juce::ParameterAttachment xEdit, yEdit;
    std::array<Facet, MemoryMosaic::tileCount> facets;
    std::array<Link, 5> links {};
    std::uint32_t lastMatch = 0;
    bool dragging = false;
};
}
