#pragma once

#include "GuitarHarmony.h"

namespace studio
{
struct GuitarNeck
{
    explicit GuitarNeck(juce::Rectangle<int> bounds, int fretCount = guitarLastFret)
        : area(bounds.toFloat().reduced(4).withTrimmedBottom(14)),
          neck(area.withTrimmedLeft(20).withWidth(std::min(area.getWidth() - 20, area.getHeight() * 10.5f))),
          nut(neck.getX() + std::clamp(neck.getWidth() * 0.04f, 28.0f, 48.0f)),
          lastFret(fretCount), length((neck.getRight() - nut) / fraction(lastFret)),
          stringArea(neck.reduced(0, 13)), spacing(stringArea.getHeight() / 5.0f) {}

    float wireX(int fret) const { return nut + length * fraction(fret); }
    juce::Point<float> position(int string, int fret) const
    {
        const float x = ((fret == 0 ? neck.getX() : wireX(fret - 1)) + wireX(fret)) * .5f;
        return {x, stringArea.getY() + (string - 1) * spacing};
    }
    void paint(juce::Graphics&, const GuitarTuning&) const;

    const juce::Rectangle<float> area, neck;
    const float nut;
    const int lastFret;
    const float length;
    const juce::Rectangle<float> stringArea;
    const float spacing;

private:
    static float fraction(int fret) { return 1.0f - std::exp2(-static_cast<float>(fret) / 34.0f); }
};
}
