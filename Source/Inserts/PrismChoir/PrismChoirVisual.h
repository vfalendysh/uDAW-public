#pragma once

#include "PrismChoir.h"

namespace studio
{
class PrismChoirVisual final : public juce::Component, private juce::Timer
{
public:
    static constexpr size_t xControl = PrismChoir::vowel, yControl = PrismChoir::bloom;
    PrismChoirVisual(PrismChoir&, PluginParameterDraft<PrismChoir::Sound>&);
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void edit(juce::Point<float>);
    void paintGround(juce::Graphics&, juce::Rectangle<float>) const;
    void paintVoice(juce::Graphics&, juce::Rectangle<float>, PrismChoir::VoiceLight, size_t) const;
    void paintChroma(juce::Graphics&, juce::Rectangle<float>) const;
    float tone() const;
    float depth() const;

    PrismChoir& choir;
    PluginParameterDraft<PrismChoir::Sound>& draft;
    juce::Image ground;
    PrismChoir::Scene active;
    float shimmer = 0;
};
}
