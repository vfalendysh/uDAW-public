#include "MuseWheel.h"

namespace studio
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
float angleAt(juce::Point<float> delta) { return std::atan2(delta.x, -delta.y); }
}

MuseWheelButton::MuseWheelButton(bool isTranspose)
    : juce::Button(isTranspose ? "Transpose scale" : "Chromatic wheel"), transpose(isTranspose)
{
    setComponentID(isTranspose ? "muse-wheel-transpose" : "muse-wheel-toggle");
    setUiTitle(*this, isTranspose ? "Transpose scale" : "Chromatic wheel");
    if (isTranspose)
        setUiTooltip(*this, "Transpose the entire scale in semitones. Turn off to rotate within the scale.");
    else
        setUiTooltip(*this, "Chromatic wheel. Drag to rotate chords within the scale.");
    setToggleable(true);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
}

void MuseWheelButton::paintButton(juce::Graphics& g, bool hovered, bool pressed)
{
    const auto bounds = getLocalBounds();
    drawChannelButtonFace(g, bounds, getToggleState(), isEnabled(), hovered, pressed, interfaceColours.active);
    g.setColour(studio::text);
    const auto c = bounds.toFloat().getCentre();
    const auto circle = juce::Rectangle<float>(13, 13).withCentre(c);
    if (transpose)
    {
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, 5.5f, 5.5f, 0, 1.6f, 6.9f, true);
        g.strokePath(arc, juce::PathStrokeType(1.5f));
        juce::Path arrow;
        arrow.addTriangle(c.x + 6, c.y - 1.5f, c.x + 5.5f, c.y - 7, c.x + 0.5f, c.y - 4);
        g.fillPath(arrow);
    }
    else
    {
        g.drawEllipse(circle, 1.f);
        juce::Path triangle;
        triangle.addTriangle(c.x, c.y - 6, c.x + 5.2f, c.y + 3, c.x - 3, c.y + 5.2f);
        g.strokePath(triangle, juce::PathStrokeType(1.3f));
    }
    if (hasKeyboardFocus(false))
    {
        g.setColour(accent);
        g.drawRoundedRectangle(bounds.toFloat().reduced(.75f), 4, 1.5f);
    }
}

MuseWheel::MuseWheel()
{
    setComponentID("muse-wheel");
    setUiTitle(*this, "Chromatic wheel");
    setUiTooltip(*this, "Drag or use arrow keys to rotate. Press Enter to audition.");
    setWantsKeyboardFocus(true);
    previous.setComponentID("muse-wheel-previous");
    next.setComponentID("muse-wheel-next");
    audition.setComponentID("muse-wheel-play");
    previous.onClick = [this] { step(-1); };
    next.onClick = [this] { step(1); };
    audition.onClick = [this] { previewChord(); };
    transpose.onClick = [this] {
        transpose.setToggleState(!transpose.getToggleState(), juce::dontSendNotification);
        wheelTravel = 0;
        repaint();
    };
    for (auto* button : {&previous, &audition, &next}) addAndMakeVisible(*button);
    addAndMakeVisible(transpose);
}

void MuseWheel::setPlaying(bool active)
{
    audition.setToggleState(active, juce::dontSendNotification);
    setUiTooltip(audition, active ? "Stop the Muse preview." : "Hear the selected chord against the source phrase.");
    setUiTitle(audition, active ? "Stop" : "Play chord");
}

void MuseWheel::previewChord()
{
    if (audition.getToggleState())
    {
        if (stop) stop();
    }
    else if (degree >= 0 && play)
    {
        setPlaying(true);
        play();
    }
}

void MuseWheel::update(const std::array<GuitarChord, 7>& harmony, int selected, int preview, const MuseChart& chart)
{
    chords = harmony;
    degree = selected;
    shown = preview >= 0 ? preview : selected;
    labels = chart.labels;
    source = chart.showSource ? chart.sourcePitches : 0;
    playing = chart.playingChordTones;
    chordTint = chart.chordColour();
    audition.setEnabled(degree >= 0 || audition.getToggleState());
    setDescription(shown < 0 ? tr("Scale notes") : chords[static_cast<size_t>(shown)].label + "   " + spelledNotes());
    repaint();
}

int MuseWheel::degreeAt(int pitch) const
{
    for (size_t i = 0; i < chords.size(); ++i)
        if (chords[i].root == pitch) return static_cast<int>(i);
    return -1;
}

void MuseWheel::choose(int index)
{
    if (degree == index) return;
    if (audition.getToggleState() && stop) stop();
    if (selectDegree) selectDegree(index);
}

void MuseWheel::step(int direction)
{
    if (transpose.getToggleState())
    {
        if (audition.getToggleState() && stop) stop();
        if (transposeScale) transposeScale(direction);
    }
    else
        choose(degree < 0 ? (direction < 0 ? 6 : 0) : (degree + direction + 7) % 7);
}

void MuseWheel::selectPitch(int pitch)
{
    if (pitch < 0) return;
    if (transpose.getToggleState())
    {
        const auto root = chords[static_cast<size_t>(std::max(0, degree))].root;
        if (pitch != root) step(pitch - root);
    }
    else if (const auto index = degreeAt(pitch); index >= 0) choose(index);
}

bool MuseWheel::keyPressed(const juce::KeyPress& key)
{
    if (key.getModifiers().isAnyModifierKeyDown()) return false;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey) step(-1);
    else if (code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey) step(1);
    else if (code == juce::KeyPress::returnKey) previewChord();
    else return false;
    return true;
}

juce::Point<float> MuseWheel::pitchCentre(int pitch) const
{
    const auto angle = turn * static_cast<float>(pitch) / 12;
    return centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * radius;
}

int MuseWheel::pitchAt(juce::Point<float> point) const
{
    for (int pitch = 0; pitch < 12; ++pitch)
        if (point.getDistanceFrom(pitchCentre(pitch)) <= node + 1) return pitch;
    return -1;
}

void MuseWheel::hover(int pitch)
{
    if (std::exchange(hovered, pitch) == pitch) return;
    setMouseCursor(pitch >= 0 && (degreeAt(pitch) >= 0 || transpose.getToggleState()) ?
        juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void MuseWheel::mouseMove(const juce::MouseEvent& event) { hover(pitchAt(event.position)); }
void MuseWheel::mouseExit(const juce::MouseEvent&) { hover(-1); }

void MuseWheel::mouseDown(const juce::MouseEvent& event)
{
    dragging = event.mods.isLeftButtonDown() && !event.mods.isPopupMenu();
    moved = false;
    downPitch = pitchAt(event.position);
    lastAngle = angleAt(event.position - centre);
    rotation = 0;
}

void MuseWheel::mouseDrag(const juce::MouseEvent& event)
{
    if (!dragging || !event.mouseWasDraggedSinceMouseDown() || event.position.getDistanceFrom(centre) < node) return;
    moved = true;
    const auto angle = angleAt(event.position - centre);
    rotation += std::remainder(angle - lastAngle, turn);
    lastAngle = angle;
    const auto unit = turn / (transpose.getToggleState() ? 12.f : 7.f);
    while (std::abs(rotation) >= .58f * unit)
    {
        const auto direction = rotation > 0 ? 1 : -1;
        rotation -= direction * unit;
        step(direction);
    }
}

void MuseWheel::mouseUp(const juce::MouseEvent& event)
{
    if (dragging && !moved && pitchAt(event.position) == downPitch) selectPitch(downPitch);
    dragging = false;
}

void MuseWheel::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (wheel.isInertial) return;
    const float amount = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    if (amount == 0) return;
    if (wheelTravel * amount < 0) wheelTravel = 0;
    wheelTravel += amount;
    if (!wheel.isSmooth || std::abs(wheelTravel) >= .14f)
    {
        step(wheelTravel > 0 ? 1 : -1);
        wheelTravel = 0;
    }
}
}
