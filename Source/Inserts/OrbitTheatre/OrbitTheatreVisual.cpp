#include "OrbitTheatreVisual.h"

namespace studio
{
namespace
{
const std::array sourceColours {juce::Colour(0xff65f0dc), juce::Colour(0xffbd92ff)};
const auto dimText = juce::Colour(0xff9cabc5);
const auto guide = juce::Colour(0xff435977);
const auto warm = juce::Colour(0xffffc88b);

void glow(juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour, float opacity)
{
    juce::ColourGradient light(colour.withAlpha(opacity), centre,
        colour.withAlpha(0.f), centre.translated(radius, 0.f), true);
    light.addColour(.28, colour.withAlpha(opacity * .48f));
    g.setGradientFill(light);
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2, radius * 2);
}

void trace(juce::Graphics& g, juce::Point<float> from, juce::Point<float> to, float thickness = 1.f)
{
    g.drawLine(juce::Line<float>(from, to), thickness);
}
}

OrbitTheatreVisual::OrbitTheatreVisual(OrbitTheatre& effect,
                                       PluginParameterDraft<OrbitTheatre::Sound>& parameters)
    : processor(effect), draft(parameters)
{
    setComponentID("creative-visual");
    setTitle(tr("Orbit field"));
    setTooltip(tr("Drag to edit radius and tilt. The arrow keys adjust the same controls."));
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    startTimerHz(30);
}

OrbitTheatreVisual::~OrbitTheatreVisual()
{
    stopTimer();
    finishDrag();
}

juce::Rectangle<float> OrbitTheatreVisual::stage() const
{
    return getLocalBounds().toFloat().reduced(19.f, 15.f).withTrimmedLeft(154.f);
}

juce::RangedAudioParameter& OrbitTheatreVisual::parameter(size_t id) const
{
    return draft.parameter(processor.control(id));
}

void OrbitTheatreVisual::timerCallback()
{
    const auto motion = processor.motion();
    const size_t latest = (next + trailLength - 1) % trailLength;
    float movement = 0;
    if (used != 0)
        for (size_t i = 0; i < trails.size(); ++i)
        {
            const auto before = trails[i][latest];
            const auto after = motion.sources[i];
            movement += std::abs(after.x - before.x) + std::abs(after.y - before.y) + std::abs(after.z - before.z);
        }
    if (used == 0 || movement > .002f)
    {
        // Never join a reset or a recalled preset to the old trajectory.
        if (movement > .45f) used = 0;
        for (size_t i = 0; i < trails.size(); ++i) trails[i][next] = motion.sources[i];
        next = (next + 1) % trailLength;
        used = std::min(used + 1, trailLength);
    }
    if (isVisible()) repaint();
}

void OrbitTheatreVisual::paint(juce::Graphics& g)
{
    const auto frame = getLocalBounds().toFloat().reduced(.5f);
    const auto field = stage();
    if (field.isEmpty()) return;
    const auto centre = field.getCentre().translated(6.f, -1.f);
    const auto project = [&](Point at) {
        const float perspective = 1.f + at.z * .12f;
        return centre.translated(at.x * perspective * field.getWidth() * .43f,
                                  field.getHeight() * (at.z * .32f - at.y * .37f));
    };
    const auto motion = processor.motion();
    auto guides = motion;
    if (dragging || motion.energy < .0001f)
    {
        auto& width = parameter(xControl);
        auto& inclination = parameter(yControl);
        guides.radius = width.getValue();
        guides.tilt = inclination.convertFrom0to1(inclination.getValue());
    }

    juce::Path clipping;
    clipping.addRoundedRectangle(frame, 13.f);
    {
        const juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(clipping);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff16243b), frame.getTopLeft(),
                                              juce::Colour(0xff080e1a), frame.getBottomRight(), false));
        g.fillRect(frame);
        glow(g, centre.translated(-85.f, -40.f), field.getWidth() * .53f, juce::Colour(0xff145965), .44f);
        glow(g, centre.translated(126.f, 48.f), field.getWidth() * .40f, juce::Colour(0xff3f2777), .40f);

        // A fixed perspective grid makes front and back positions legible.
        g.setColour(guide.withAlpha(.27f));
        for (int line = -4; line <= 4; ++line)
        {
            const float at = static_cast<float>(line) * .22f;
            trace(g, project({at, -.48f, -.76f}), project({at, -.48f, .80f}));
        }
        for (int line = -3; line <= 3; ++line)
        {
            const float at = static_cast<float>(line) * .24f;
            trace(g, project({-.93f, -.48f, at}), project({.93f, -.48f, at}));
        }
        for (int x = -6; x <= 6; ++x)
            for (int y = -3; y <= 3; ++y)
            {
                const auto dot = project({static_cast<float>(x) * .145f, static_cast<float>(y) * .31f, 0.f});
                g.setColour(guide.withAlpha((x % 3 == 0 && y % 3 == 0) ? .55f : .32f));
                g.fillEllipse(dot.x - .7f, dot.y - .7f, 1.4f, 1.4f);
            }
        g.setColour(guide.withAlpha(.48f));
        trace(g, field.getTopLeft().translated(0.f, field.getHeight() * .50f),
              field.getTopRight().translated(0.f, field.getHeight() * .50f));

        // Depth and tilt come from the same scene geometry as the two audio sources.
        const auto drawOrbit = [&](size_t source, bool front) {
            const auto colour = sourceColours[source];
            constexpr int segments = 120;
            for (int segment = 0; segment < segments; ++segment)
            {
                const auto a = OrbitTheatre::positionAt(source, static_cast<float>(segment) / segments, guides);
                const auto b = OrbitTheatre::positionAt(source, static_cast<float>(segment + 1) / segments, guides);
                if (((a.z + b.z) >= 0.f) != front) continue;
                const auto from = project(a);
                const auto to = project(b);
                const float depth = std::clamp((a.z + b.z) * .5f, -1.f, 1.f);
                const float alpha = .24f + .31f * (depth + 1.f) * .5f;
                g.setColour(colour.withAlpha(alpha * .095f));
                trace(g, from, to, front ? 11.f : 7.f);
                g.setColour(colour.withAlpha(alpha * .30f));
                trace(g, from, to, front ? 3.6f : 2.6f);
                g.setColour(colour.withAlpha(alpha));
                trace(g, from, to, front ? 1.5f : 1.05f);
                if (segment % 10 == 0)
                {
                    g.setColour(colour.withAlpha(alpha * .82f));
                    g.fillEllipse(from.x - 1.35f, from.y - 1.35f, 2.7f, 2.7f);
                }
            }
        };
        for (size_t i = 0; i < sourceColours.size(); ++i) drawOrbit(i, false);

        const auto listenerGround = project({0, -.35f, 0});
        glow(g, listenerGround, 38.f, warm, .15f);
        g.setColour(warm.withAlpha(.22f));
        g.drawEllipse(listenerGround.x - 33.f, listenerGround.y - 8.f, 66.f, 16.f, 1.f);
        g.drawEllipse(listenerGround.x - 22.f, listenerGround.y - 6.f, 44.f, 12.f, 1.f);
        g.setColour(warm.withAlpha(.32f));
        trace(g, listenerGround, centre.translated(0, 18.f));

        const auto head = juce::Rectangle<float>(27.f, 34.f).withCentre(centre);
        glow(g, centre, 44.f, warm, .27f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff796370), head.getTopLeft(),
                                               juce::Colour(0xff252538), head.getBottomRight(), false));
        g.fillEllipse(head);
        g.setColour(warm.withAlpha(.81f));
        g.drawEllipse(head, 1.2f);
        juce::Path band;
        band.startNewSubPath(head.getX() - 4.f, centre.y + 5.f);
        band.cubicTo(head.getX() - 8.f, head.getY() - 13.f, head.getRight() + 8.f,
                     head.getY() - 13.f, head.getRight() + 4.f, centre.y + 5.f);
        g.strokePath(band, juce::PathStrokeType(1.7f));
        for (const auto x : {head.getX() - 6.f, head.getRight() + 1.f})
            g.fillRoundedRectangle(x, centre.y - 2.f, 5.f, 13.f, 2.5f);

        for (size_t i = 0; i < sourceColours.size(); ++i) drawOrbit(i, true);
        for (size_t i = 0; i < trails.size(); ++i)
        {
            const auto colour = sourceColours[i];
            for (size_t j = 1; j < used; ++j)
            {
                const size_t index = (next + trailLength - used + j) % trailLength;
                const auto a = project(trails[i][(index + trailLength - 1) % trailLength]);
                const auto b = project(trails[i][index]);
                const float age = static_cast<float>(j) / static_cast<float>(trailLength);
                g.setColour(colour.withAlpha(.12f * age * age));
                trace(g, a, b, 4.f + 5.f * age);
                g.setColour(colour.withAlpha(.78f * age * age));
                trace(g, a, b, 1.f + 1.7f * age);
            }
        }

        std::array<size_t, 2> order {0, 1};
        if (motion.sources[0].z > motion.sources[1].z) std::swap(order[0], order[1]);
        for (const auto i : order)
        {
            const auto node = motion.sources[i];
            const auto point = project(node);
            const auto floor = project({node.x, -.48f, node.z});
            const auto colour = sourceColours[i];
            const float core = 3.8f + 3.5f * motion.energy + 1.4f * node.z;
            g.setColour(colour.withAlpha(.22f));
            trace(g, floor, point);
            g.drawEllipse(floor.x - 8.f, floor.y - 2.5f, 16.f, 5.f, 1.f);
            glow(g, point, core * 6.f, colour, .23f + .12f * motion.energy);
            glow(g, point, core * 2.9f, colour, .53f);
            g.setColour(colour.withAlpha(.59f));
            g.drawEllipse(point.x - core * 1.7f, point.y - core * 1.7f, core * 3.4f, core * 3.4f, 1.f);
            g.setColour(colour.interpolatedWith(juce::Colours::white, .47f));
            g.fillEllipse(point.x - core, point.y - core, core * 2.f, core * 2.f);
            g.setColour(juce::Colours::white.withAlpha(.79f));
            g.fillEllipse(point.x - core * .48f, point.y - core * .57f, core * .73f, core * .73f);
        }

        if (dragging)
        {
            g.setColour(warm.withAlpha(.75f));
            g.drawEllipse(crosshair.x - 6, crosshair.y - 6, 12, 12, 1.f);
            trace(g, crosshair.translated(-12.f, 0), crosshair.translated(-8.f, 0));
            trace(g, crosshair.translated(8.f, 0), crosshair.translated(12.f, 0));
            trace(g, crosshair.translated(0, -12.f), crosshair.translated(0, -8.f));
            trace(g, crosshair.translated(0, 8.f), crosshair.translated(0, 12.f));
        }

        const auto rail = frame.withTrimmedTop(15.f).withTrimmedBottom(15.f).withWidth(151.f);
        g.setColour(juce::Colour(0xff0f1b2b).withAlpha(.92f));
        g.fillRoundedRectangle(rail.withTrimmedLeft(12.f), 10.f);
        g.setColour(guide.withAlpha(.58f));
        g.drawRoundedRectangle(rail.withTrimmedLeft(12.f), 10.f, 1.f);
        auto labels = rail.reduced(21.f, 15.f).withTrimmedLeft(5.f);
        auto title = labels.removeFromTop(28.f);
        g.setFont(juce::FontOptions(16.f).withStyle("Bold"));
        g.setColour(juce::Colour(0xffdfefff));
        g.drawFittedText(tr("Orbit field"), title.toNearestInt(), juce::Justification::centredLeft, 1);
        g.setFont(juce::FontOptions(11.f));
        const auto meter = [&](const juce::String& name, float value, juce::Colour colour) {
            const auto caption = labels.removeFromTop(18.f);
            g.setColour(dimText);
            g.drawFittedText(name, caption.toNearestInt(), juce::Justification::centredLeft, 1);
            const auto bar = labels.removeFromTop(7.f);
            constexpr int steps = 16;
            const auto unit = bar.getWidth() / steps;
            for (int i = 0; i < steps; ++i)
            {
                const auto active = std::clamp(value * steps - static_cast<float>(i), 0.f, 1.f);
                g.setColour(guide.interpolatedWith(colour, active).withAlpha(.44f + active * .49f));
                g.fillRoundedRectangle(bar.getX() + i * unit, bar.getY(), unit - 1.5f, bar.getHeight(), 1.25f);
            }
            labels.removeFromTop(9.f);
        };
        meter(tr("Input energy"), motion.energy, sourceColours[0]);
        meter(tr("Brightness"), motion.brightness, warm);
        labels.removeFromTop(12.f);
        for (size_t i = 0; i < sourceColours.size(); ++i)
        {
            const auto row = labels.removeFromTop(20.f);
            const auto colour = sourceColours[i];
            g.setColour(colour);
            g.fillEllipse(row.getX(), row.getCentreY() - 2.5f, 5.f, 5.f);
            g.setColour(dimText);
            g.drawFittedText(i == 0 ? tr("Left source") : tr("Right source"),
                             row.withTrimmedLeft(10.f).toNearestInt(), juce::Justification::centredLeft, 1);
        }
    }
    g.setColour(hasKeyboardFocus(false) ? warm.withAlpha(.90f) : guide.withAlpha(.81f));
    g.strokePath(clipping, juce::PathStrokeType(hasKeyboardFocus(false) ? 1.8f : 1.f));
}

void OrbitTheatreVisual::edit(juce::Point<float> point)
{
    const auto field = stage().reduced(12.f, 10.f);
    if (field.isEmpty()) return;
    crosshair = field.getConstrainedPoint(point);
    const float x = (crosshair.x - field.getX()) / field.getWidth();
    const float y = 1.f - (crosshair.y - field.getY()) / field.getHeight();
    parameter(xControl).setValueNotifyingHost(x);
    parameter(yControl).setValueNotifyingHost(y);
    repaint();
}

void OrbitTheatreVisual::finishDrag()
{
    if (!dragging) return;
    parameter(yControl).endChangeGesture();
    parameter(xControl).endChangeGesture();
    dragging = false;
}

void OrbitTheatreVisual::mouseDown(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || !stage().contains(event.position)) return;
    grabKeyboardFocus();
    parameter(xControl).beginChangeGesture();
    parameter(yControl).beginChangeGesture();
    dragging = true;
    edit(event.position);
}

void OrbitTheatreVisual::mouseDrag(const juce::MouseEvent& event)
{
    if (dragging) edit(event.position);
}

void OrbitTheatreVisual::mouseUp(const juce::MouseEvent& event)
{
    if (!dragging) return;
    edit(event.position);
    finishDrag();
    repaint();
}

bool OrbitTheatreVisual::keyPressed(const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    const bool horizontal = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey;
    if (!horizontal && code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
    auto& control = parameter(horizontal ? xControl : yControl);
    const float step = key.getModifiers().isShiftDown() ? 10.f : 1.f;
    const float direction = code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey ? -1.f : 1.f;
    const auto value = control.convertFrom0to1(control.getValue()) + step * direction;
    control.beginChangeGesture();
    control.setValueNotifyingHost(control.convertTo0to1(value));
    control.endChangeGesture();
    repaint();
    return true;
}
}
