#include "MemoryMosaicVisual.h"

namespace studio
{
namespace
{
using Point = juce::Point<float>;
using Polygon = std::vector<Point>;
constexpr int columns = 16, rows = 6;
static_assert(columns * rows == MemoryMosaic::tileCount);
const juce::Colour glass {0xff0c111e}, silentGlass {0xff1f3442};
const juce::Colour leader {0xff0c1424}, jade {0xff62cbb4}, ruby {0xffc75c72}, amber {0xfff0b368}, violet {0xff816bc4};

float glitter(std::uint32_t index)
{
    const auto hash = (index ^ (index >> 11)) * 2246822519u;
    return static_cast<float>((hash ^ (hash >> 13)) & 1023u) / 1023.f;
}

float squareDistance(Point first, Point second)
{
    const auto distance = first - second;
    return distance.x * distance.x + distance.y * distance.y;
}

Polygon clip(const Polygon& input, Point origin, Point normal)
{
    if (input.empty()) return {};
    Polygon output;
    output.reserve(input.size() + 1);
    const auto project = [origin, normal](Point point) {
        const auto offset = point - origin;
        return offset.x * normal.x + offset.y * normal.y;
    };
    auto previous = input.back();
    auto last = project(previous);
    for (const auto& point : input)
    {
        const auto current = project(point);
        if ((last > 0.f) != (current > 0.f)) output.push_back(previous + (point - previous) * (last / (last - current)));
        if (current <= 0.f) output.push_back(point);
        previous = point;
        last = current;
    }
    return output;
}

juce::Colour pigment(MemoryMosaic::Descriptor descriptor)
{
    const auto body = violet.interpolatedWith(jade, descriptor.brightness);
    const auto flash = ruby.interpolatedWith(amber, descriptor.brightness);
    return body.interpolatedWith(flash, .88f * descriptor.attack).withMultipliedBrightness(.62f + .59f * descriptor.level);
}
}

MemoryMosaicVisual::MemoryMosaicVisual(MemoryMosaic& owner, PluginParameterDraft<MemoryMosaic::Sound>& draft)
    : processor(owner), x(draft.parameter(owner.control(xControl))), y(draft.parameter(owner.control(yControl))),
      xEdit(x, [this](float) { repaint(); }), yEdit(y, [this](float) { repaint(); })
{
    setComponentID("creative-visual");
    setTitle(tr("Similarity and Variety"));
    setDescription(tr("Move left or right for Similarity and up or down for Variety."));
    setTooltip(getDescription());
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    startTimerHz(24);
}

MemoryMosaicVisual::~MemoryMosaicVisual() { finishDrag(); }

juce::Rectangle<float> MemoryMosaicVisual::plot() const
{
    auto area = getLocalBounds().toFloat().reduced(14.f);
    area.removeFromBottom(24.f);
    return area;
}

void MemoryMosaicVisual::resized()
{
    const auto area = plot();
    if (area.isEmpty()) return;
    const float width = area.getWidth() / columns, height = area.getHeight() / rows;
    for (std::size_t i = 0; i < facets.size(); ++i)
    {
        const auto column = static_cast<int>(i) % columns, row = static_cast<int>(i) / columns;
        const auto xOffset = .5f + .59f * (glitter(static_cast<std::uint32_t>(i + 41)) - .5f);
        const auto yOffset = .5f + .65f * (glitter(static_cast<std::uint32_t>(i + 667)) - .5f);
        facets[i].centre = {area.getX() + (column + xOffset) * width, area.getY() + (row + yOffset) * height};
    }
    const Polygon field {area.getTopLeft(), area.getTopRight(), area.getBottomRight(), area.getBottomLeft()};
    for (std::size_t i = 0; i < facets.size(); ++i)
    {
        auto& facet = facets[i];
        facet.edges = field;
        for (std::size_t other = 0; other < facets.size(); ++other)
        {
            if (i == other) continue;
            const auto neighbour = facets[other].centre;
            const auto normal = neighbour - facet.centre;
            if (std::abs(normal.x) > 3.f * width || std::abs(normal.y) > 3.f * height) continue;
            facet.edges = clip(facet.edges, (neighbour + facet.centre) * .5f, normal);
        }
        facet.outline.clear();
        if (facet.edges.empty()) continue;
        facet.outline.startNewSubPath(facet.edges.front());
        for (std::size_t j = 1; j < facet.edges.size(); ++j) facet.outline.lineTo(facet.edges[j]);
        facet.outline.closeSubPath();
    }
}

MemoryMosaicVisual::Point MemoryMosaicVisual::position(const MemoryMosaic::Descriptor& descriptor) const
{
    const auto area = plot().reduced(23.f, 12.f);
    const float horizontal = std::clamp(.24f * (1.f - descriptor.weight) + .76f * descriptor.brightness, 0.f, 1.f);
    const float vertical = .73f * descriptor.attack + .27f * descriptor.level;
    return {area.getX() + area.getWidth() * horizontal, area.getBottom() - area.getHeight() * vertical};
}

MemoryMosaicVisual::Assignments MemoryMosaicVisual::place(const MemoryMosaic::VisualState& sound) const
{
    Assignments result, order;
    result.fill(-1);
    std::size_t count = 0;
    for (std::size_t i = 0; i < sound.tiles.size(); ++i)
        if (sound.tiles[i].generation != 0) order[count++] = static_cast<int>(i);
    std::sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(count), [&sound](int a, int b) {
        return sound.tiles[static_cast<std::size_t>(a)].generation < sound.tiles[static_cast<std::size_t>(b)].generation;
    });
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& tile = sound.tiles[static_cast<std::size_t>(order[i])];
        auto aim = position(tile.descriptor);
        aim.x += 28.f * (glitter(tile.generation * 2u + 509u) - .5f);
        aim.y += 22.f * (glitter(tile.generation * 2u + 510u) - .5f);
        auto nearest = result.size();
        auto distance = std::numeric_limits<float>::infinity();
        for (std::size_t spot = 0; spot < result.size(); ++spot)
        {
            if (result[spot] >= 0) continue;
            const auto d = squareDistance(aim, facets[spot].centre);
            if (d >= distance) continue;
            nearest = spot;
            distance = d;
        }
        if (nearest < result.size()) result[nearest] = order[i];
    }
    return result;
}

void MemoryMosaicVisual::drawFacet(juce::Graphics& g, const Facet& facet, const MemoryMosaic::VisualTile* tile,
                                  bool selected, float activity)
{
    const auto& edges = facet.edges;
    if (edges.empty()) return;
    const auto centre = facet.centre;
    auto colour = silentGlass.withMultipliedBrightness(.61f + .44f * glitter(static_cast<std::uint32_t>(centre.x * 89)));
    if (tile) colour = pigment(tile->descriptor);
    if (selected) colour = colour.interpolatedWith(amber, .39f + .21f * activity);
    const auto bounds = facet.outline.getBounds();
    g.setGradientFill({colour.brighter(.30f), bounds.getTopLeft(), colour.darker(tile ? .39f : .56f),
                       bounds.getBottomRight(), false});
    g.fillPath(facet.outline);
    for (std::size_t i = 0; i < edges.size(); ++i)
    {
        const auto next = (i + 1) % edges.size();
        juce::Path face;
        face.addTriangle(centre, edges[i], edges[next]);
        const auto glint = glitter(static_cast<std::uint32_t>(i * 29 + 197 + (tile ? tile->generation : 0u)));
        g.setColour((glint > .39f ? juce::Colours::white : juce::Colours::black)
            .withAlpha((glint > .39f ? glint : 1.f - glint) * (tile ? .22f : .10f)));
        g.fillPath(face);
    }
    g.setColour((selected ? amber : leader).withAlpha(selected ? .94f : .93f));
    g.strokePath(facet.outline, juce::PathStrokeType(selected ? 1.8f : 1.35f));
    if (tile)
    {
        const auto glint = selected ? 3.1f : 1.25f + 1.4f * tile->descriptor.level;
        g.setColour(juce::Colours::white.withAlpha(selected ? .94f : .42f));
        g.fillEllipse(juce::Rectangle<float>(glint * 2, glint * 2).withCentre(centre));
    }
}

void MemoryMosaicVisual::drawLinks(juce::Graphics& g, const MemoryMosaic::VisualState& state,
                                   const Assignments& assignment, double time)
{
    if (state.matchedGeneration != lastMatch)
    {
        std::move_backward(links.begin(), links.end() - 1, links.end());
        links.front() = {state.matchedGeneration, time};
        lastMatch = state.matchedGeneration;
    }
    if (state.captured == 0 || state.matchedGeneration == 0) return;
    const auto target = position(state.target);
    for (const auto& link : links)
    {
        const auto elapsed = static_cast<float>((time - link.started) * .001);
        if (link.generation == 0 || elapsed > .72f) continue;
        auto spot = facets.size();
        for (std::size_t i = 0; i < assignment.size(); ++i)
        {
            if (assignment[i] < 0 || state.tiles[static_cast<std::size_t>(assignment[i])].generation != link.generation) continue;
            spot = i;
            break;
        }
        if (spot == facets.size()) continue;
        const auto destination = facets[spot].centre;
        const auto bend = (target + destination) * .5f + Point(0.f, -19.f);
        juce::Path path;
        path.startNewSubPath(target);
        path.quadraticTo(bend, destination);
        const auto life = 1.f - elapsed / .72f;
        const auto line = jade.interpolatedWith(amber, 1.f - state.confidence);
        g.setColour(line.withAlpha(.18f * life));
        g.strokePath(path, juce::PathStrokeType(7.f));
        g.setColour(line.withAlpha(.86f * life));
        g.strokePath(path, juce::PathStrokeType(1.45f));
        const auto head = path.getPointAlongPath(path.getLength() * std::min(1.f, elapsed * 2.6f));
        g.fillEllipse(juce::Rectangle<float>(5, 5).withCentre(head));
    }
    const auto halo = 8.f + 7.f * state.activity;
    g.setColour(jade.withAlpha(.19f));
    g.fillEllipse(juce::Rectangle<float>(halo * 2, halo * 2).withCentre(target));
    g.setColour(jade.brighter(.34f));
    g.drawEllipse(juce::Rectangle<float>(halo, halo).withCentre(target), 1.25f);
}

void MemoryMosaicVisual::drawControls(juce::Graphics& g, const MemoryMosaic::VisualState& state) const
{
    const auto area = plot();
    const auto xy = (area.reduced(6.f));
    const Point controlPoint(xy.getX() + xy.getWidth() * x.getValue(), xy.getBottom() - xy.getHeight() * y.getValue());
    const auto strong = dragging || hasKeyboardFocus(false) || isMouseOver();
    juce::Path marker;
    marker.addQuadrilateral(controlPoint.x, controlPoint.y - 6.f, controlPoint.x + 6.f, controlPoint.y,
                            controlPoint.x, controlPoint.y + 6.f, controlPoint.x - 6.f, controlPoint.y);
    g.setColour(glass.withAlpha(.92f));
    g.fillPath(marker);
    g.setColour(amber.withAlpha(strong ? .95f : .69f));
    g.strokePath(marker, juce::PathStrokeType(1.4f));
    if (strong)
    {
        g.setColour(amber.withAlpha(.28f));
        g.drawLine(controlPoint.x - 18.f, controlPoint.y, controlPoint.x - 8.f, controlPoint.y, 1.f);
        g.drawLine(controlPoint.x + 8.f, controlPoint.y, controlPoint.x + 18.f, controlPoint.y, 1.f);
        g.drawLine(controlPoint.x, controlPoint.y - 18.f, controlPoint.x, controlPoint.y - 8.f, 1.f);
        g.drawLine(controlPoint.x, controlPoint.y + 8.f, controlPoint.x, controlPoint.y + 18.f, 1.f);
    }

    auto strip = getLocalBounds().reduced(16, 0).removeFromBottom(31);
    const auto count = state.captured == 0 ? tr("Listening for audio")
        : trf("{0} captured tiles", {juce::String(static_cast<int>(state.captured))});
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.setColour(jade);
    g.drawText(count, strip.removeFromLeft(strip.getWidth() / 2), juce::Justification::centredLeft);
    g.setColour(amber);
    const auto detail = strong || state.matchedGeneration == 0 ? tr("Drag to adjust Similarity and Variety")
        : trf("Match {0}%", {juce::String(juce::roundToInt(state.confidence * 100.f))});
    g.drawFittedText(detail, strip, juce::Justification::centredRight, 1);
}

void MemoryMosaicVisual::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(1.f);
    const auto area = plot();
    if (area.isEmpty()) return;
    const auto state = processor.visualState();
    const auto assigned = place(state);
    g.setGradientFill({juce::Colour(0xff1b2c3b), bounds.getTopLeft(), glass, bounds.getBottomRight(), false});
    g.fillRoundedRectangle(bounds, 12.f);
    g.setColour(hasKeyboardFocus(false) ? amber : juce::Colour(0xff5d706d));
    g.drawRoundedRectangle(bounds, 12.f, 1.4f);
    {
        juce::Graphics::ScopedSaveState saved(g);
        juce::Path mask;
        mask.addRoundedRectangle(area, 7.f);
        g.reduceClipRegion(mask);
        for (std::size_t i = 0; i < assigned.size(); ++i)
        {
            const auto* tile = assigned[i] >= 0 ? &state.tiles[static_cast<std::size_t>(assigned[i])] : nullptr;
            drawFacet(g, facets[i], tile, tile && tile->generation == state.matchedGeneration, state.activity);
        }
        drawLinks(g, state, assigned, juce::Time::getMillisecondCounterHiRes());
    }
    g.setColour(jade.withAlpha(.28f));
    g.drawRoundedRectangle(area, 7.f, .9f);
    drawControls(g, state);
}

void MemoryMosaicVisual::mouseDown(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || !plot().contains(event.position)) return;
    grabKeyboardFocus();
    dragging = true;
    xEdit.beginGesture();
    yEdit.beginGesture();
    updatePoint(event.position);
}

void MemoryMosaicVisual::mouseDrag(const juce::MouseEvent& event)
{
    if (dragging) updatePoint(event.position);
}

void MemoryMosaicVisual::mouseUp(const juce::MouseEvent&) { finishDrag(); }

void MemoryMosaicVisual::finishDrag()
{
    if (!dragging) return;
    dragging = false;
    xEdit.endGesture();
    yEdit.endGesture();
    repaint();
}

void MemoryMosaicVisual::updatePoint(Point point)
{
    const auto xy = plot().reduced(6.f);
    if (xy.isEmpty()) return;
    xEdit.setValueAsPartOfGesture(x.convertFrom0to1(std::clamp((point.x - xy.getX()) / xy.getWidth(), 0.f, 1.f)));
    yEdit.setValueAsPartOfGesture(y.convertFrom0to1(std::clamp((xy.getBottom() - point.y) / xy.getHeight(), 0.f, 1.f)));
    repaint();
}

bool MemoryMosaicVisual::keyPressed(const juce::KeyPress& key)
{
    const auto nudge = [](juce::RangedAudioParameter& parameter, juce::ParameterAttachment& edit, float step) {
        edit.setValueAsCompleteGesture(parameter.convertFrom0to1(std::clamp(parameter.getValue() + step, 0.f, 1.f)));
    };
    const auto delta = key.getModifiers().isShiftDown() ? .01f : .05f;
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey) nudge(x, xEdit, -delta);
    else if (code == juce::KeyPress::rightKey) nudge(x, xEdit, delta);
    else if (code == juce::KeyPress::downKey) nudge(y, yEdit, -delta);
    else if (code == juce::KeyPress::upKey) nudge(y, yEdit, delta);
    else return false;
    return true;
}
}
