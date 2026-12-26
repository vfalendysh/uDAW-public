#pragma once

#include "MuseChart.h"

namespace studio
{
class MuseWheelButton final : public juce::Button
{
public:
    explicit MuseWheelButton(bool transposeButton = false);
    void paintButton(juce::Graphics&, bool hovered, bool down) override;
private:
    bool transpose;
};

class MuseWheel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MuseWheel();
    std::function<void(int)> selectDegree, transposeScale;
    std::function<void()> play, stop;
    void update(const std::array<GuitarChord, 7>&, int selected, int preview, const MuseChart&);
    void setPlaying(bool);
    juce::Point<float> pitchCentre(int pitch) const;
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    void step(int);
    void selectPitch(int);
    int pitchAt(juce::Point<float>) const;
    int degreeAt(int) const;
    void choose(int);
    void previewChord();
    void hover(int);
    juce::String name(int pitch) const;
    juce::String intervals() const;
    juce::String spelledNotes() const;
    juce::Point<float> centre;
    float radius = 0, node = 0;
    int degree = -1, shown = -1, hovered = -1;
    bool dragging = false, moved = false;
    int downPitch = -1;
    float lastAngle = 0, rotation = 0, wheelTravel = 0;
    std::array<GuitarChord, 7> chords {};
    unsigned source = 0, playing = 0;
    MuseLabels labels = MuseLabels::notes;
    juce::Colour chordTint;
    TrackIcon previous {TrackIcon::Kind::previousFret, "Previous chord", "Rotate counterclockwise."},
              audition {TrackIcon::Kind::takeAudition, "Play chord", "Hear the selected chord against the source phrase."},
              next {TrackIcon::Kind::nextFret, "Next chord", "Rotate clockwise."};
    MuseWheelButton transpose {true};
};
}
