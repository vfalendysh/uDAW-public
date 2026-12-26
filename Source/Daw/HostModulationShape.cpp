#include "HostModulationView.h"

namespace studio
{
juce::Rectangle<float> HostModulationView::Shape::plot() const { return getLocalBounds().toFloat().reduced(8); }

void HostModulationView::Shape::paint(juce::Graphics& g)
{
    const auto area = plot();
    g.setColour(background);
    g.fillRect(getLocalBounds());
    g.setColour(grid);
    for (int i = 0; i <= 8; ++i)
        g.drawVerticalLine(juce::roundToInt(area.getX() + i * area.getWidth() / 8), area.getY(), area.getBottom());
    for (int i = 0; i <= 4; ++i)
        g.drawHorizontalLine(juce::roundToInt(area.getY() + i * area.getHeight() / 4), area.getX(), area.getRight());
    const auto* row = owner.selected();
    if (!row) return;
    const auto looping = row->kind == HostModulationKind::lfo;
    const auto steps = looping ? row->curve.size() : row->curve.size() - 1;
    juce::Path curve;
    curve.startNewSubPath(area.getX(), area.getBottom() - row->curve[0] * area.getHeight());
    for (size_t i = 1; i <= steps; ++i)
        curve.lineTo(area.getX() + static_cast<float>(i) / steps * area.getWidth(),
                     area.getBottom() - row->curve[i % row->curve.size()] * area.getHeight());
    g.setColour(juce::Colour(0xffe3be75));
    g.strokePath(curve, juce::PathStrokeType(2.f));
}

void HostModulationView::Shape::mouseDown(const juce::MouseEvent& event) { prior = -1; draw(event.position); }
void HostModulationView::Shape::mouseDrag(const juce::MouseEvent& event) { draw(event.position); }

void HostModulationView::Shape::draw(juce::Point<float> point)
{
    auto* row = owner.selected();
    const auto area = plot();
    if (!row || area.isEmpty()) return;
    const auto where = std::clamp((point.x - area.getX()) / area.getWidth(), 0.f, 1.f);
    const auto scale = row->kind == HostModulationKind::lfo ? row->curve.size() : row->curve.size() - 1;
    const auto node = std::min(static_cast<int>(row->curve.size()) - 1, juce::roundToInt(where * scale));
    const auto value = std::clamp((area.getBottom() - point.y) / area.getHeight(), 0.f, 1.f);
    if (prior >= 0 && node != prior)
    {
        const auto from = row->curve[static_cast<size_t>(prior)];
        for (int i = std::min(prior, node); i <= std::max(prior, node); ++i)
            row->curve[static_cast<size_t>(i)] = std::lerp(from, value, static_cast<float>(i - prior) / (node - prior));
    }
    else row->curve[static_cast<size_t>(node)] = value;
    prior = node;
    repaint();
}
}
