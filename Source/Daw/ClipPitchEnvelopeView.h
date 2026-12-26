#pragma once

#include "SoundToolViews.h"
#include "WaveformEdit.h"

namespace studio
{
class ClipPitchEnvelopeView final : public SoundToolView
{
public:
    explicit ClipPitchEnvelopeView(const Clip&);
    ~ClipPitchEnvelopeView() override;
    void finish(const juce::String& error);

    std::function<void(ClipPitchEnvelope, double from)> audition;
    std::function<bool(ClipPitchEnvelope)> submit;
    std::function<void()> stopPreview;

private:
    class Graph final : public juce::Component
    {
    public:
        explicit Graph(ClipPitchEnvelopeView& owner) : owner(owner) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        bool keyPressed(const juce::KeyPress&) override;
    private:
        juce::Rectangle<float> plot() const;
        juce::Point<float> pixel(ClipPitchPoint) const;
        ClipPitchPoint pointAt(juce::Point<float>) const;
        int hit(juce::Point<float>) const;
        void showPointMenu(juce::Point<int>);
        ClipPitchEnvelopeView& owner;
        bool dragging = false;
    };

    void refresh();
    void change();
    void setSelected(int);
    void add(ClipPitchPoint);
    void move(ClipPitchPoint);
    void remove();
    bool changed() const;

    WaveDraft waveform;
    const double duration;
    const ClipPitchEnvelope opening;
    ClipPitchEnvelope points;
    int selected = -1;
    bool busy = false;
    Graph graph{*this};
    juce::Label guidance, pointLabel, positionLabel, shiftLabel;
    juce::ComboBox pointChoice;
    juce::Slider position, shift;
    juce::TextButton addPoint{"Add point"}, removePoint{"Remove point"}, reset{"Reset to zero"},
        preview{"Preview"}, stop{"Stop"};
};
}
