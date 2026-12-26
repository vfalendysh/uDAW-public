#include "Timeline.h"
#include "../AutomationTargets.h"
#include "../TimelineControls.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio::app
{
AutomationLaneMask Timeline::automationVisibility(int track) const
{
    if (track == Session::masterAutomationRow) return masterAutomation.automationVisibility.value_or(0) & Session::masterAutomationBits;
    return juce::isPositiveAndBelow(track, static_cast<int>(automationMasks.size()))
        ? automationMasks[static_cast<size_t>(track)] : 0;
}

std::span<const AutomationLaneMask> Timeline::automationVisibility() const { return automationMasks; }

AutomationLaneMask Timeline::existingAutomationLanes(int track) const
{
    if (track == Session::masterAutomationRow) return masterAutomation.existingAutomationLanes() & Session::masterAutomationBits;
    return juce::isPositiveAndBelow(track, trackCount()) ? existingAutomationMasks[static_cast<size_t>(track)] : 0;
}

bool Timeline::automationEditable(int track, AutomationParameter parameter) const
{
    if (track == Session::masterAutomationRow) return static_cast<size_t>(parameter) < shownMasterLanes.size();
    return juce::isPositiveAndBelow(track, trackCount()) &&
           (!frozenTracks[static_cast<size_t>(track)] || parameter < AutomationParameter::tone);
}

bool Timeline::hasExpandedAutomationLanes() const
{
    for (size_t lane = 0; lane < shownMasterLanes.size(); ++lane)
        if ((automationVisibility(Session::masterAutomationRow) & (1u << lane)) && !masterAutomation.automationLanes[lane].compact)
            return true;
    for (size_t row = 0; row < automationMasks.size(); ++row)
        for (size_t lane = 0; lane < automationLaneCount; ++lane)
            if ((automationMasks[row] & (1u << lane)) != 0 && !automationLayouts[row][lane].compact)
                return true;
    return std::any_of(pluginLaneLayouts.begin(), pluginLaneLayouts.end(), [](const auto& lanes) {
        return std::any_of(lanes.begin(), lanes.end(), [](const auto& lane) { return !lane.compact; });
    });
}

bool Timeline::showsAutomation(int track, AutomationParameter parameter) const
{
    return (track == Session::masterAutomationRow || !trackHidden(track)) && (automationVisibility(track) & automationLaneBit(parameter)) != 0;
}

juce::Rectangle<int> Timeline::automationBounds(int track, AutomationParameter parameter) const
{
    if (!showsAutomation(track, parameter)) return {};
    if (track == Session::masterAutomationRow) return {0, 0, getWidth(), shownMasterLanes[static_cast<size_t>(parameter)]};
    const auto& layout = automationLayouts[static_cast<size_t>(track)][static_cast<size_t>(parameter)];
    return {0, inlineLayouts[static_cast<size_t>(track)].automation[static_cast<size_t>(parameter)],
            getWidth(), layout.compact ? compactAutomationHeight : layout.height};
}

juce::Rectangle<int> Timeline::pluginLaneBounds(int track, int insert, const juce::String& parameter,
                                                        const juce::Uuid& slot) const
{
    if (!hasPluginLanes(track)) return {};
    const auto& lanes = pluginLaneLayouts[static_cast<size_t>(track)];
    for (const auto& lane : lanes)
    {
        if (lane.parameter == parameter && (slot.isNull() ? lane.insert == insert : lane.slot == slot))
            return {0, lane.top, getWidth(), lane.height()};
    }
    return {};
}

bool Timeline::hasPluginLanes(int track) const
{
    return juce::isPositiveAndBelow(track, static_cast<int>(pluginLaneLayouts.size())) &&
        !trackHidden(track) && !pluginLaneLayouts[static_cast<size_t>(track)].empty();
}

int Timeline::automationBottom(int track) const
{
    return inlineLayouts[static_cast<size_t>(track)].bottom;
}

std::optional<PluginLaneKey> Timeline::pluginLaneAt(int track, juce::Point<int> position) const
{
    if (!hasPluginLanes(track) || !juce::isPositiveAndBelow(position.x, getWidth())) return {};
    for (const auto& lane : pluginLaneLayouts[static_cast<size_t>(track)])
        if (position.y >= lane.top && position.y < lane.top + lane.height())
            return PluginLaneKey{trackId(track), lane.insert, lane.parameter, lane.slot};
    return {};
}

std::optional<AutomationParameter> Timeline::automationAt(int track, juce::Point<int> position) const
{
    if (automationVisibility(track) == 0 || !juce::isPositiveAndBelow(position.x, getWidth()))
        return {};
    for (size_t lane = 0; lane < automationLaneCount; ++lane)
        if (const auto parameter = static_cast<AutomationParameter>(lane); automationBounds(track, parameter).contains(position))
            return parameter;
    return {};
}

int Timeline::automationY(int track, AutomationParameter parameter, float value) const
{
    const auto area = automationBounds(track, parameter).reduced(0, 8);
    const auto normal = studio::mixerTargetRange(parameter).normalize(value);
    return area.getBottom() - juce::roundToInt(area.getHeight() * normal);
}

float Timeline::automationValue(int track, AutomationParameter parameter, int y) const
{
    const auto area = automationBounds(track, parameter).reduced(0, 8);
    const auto normal = std::clamp(static_cast<float>(area.getBottom() - y) / std::max(1, area.getHeight()), 0.0f, 1.0f);
    return studio::mixerTargetRange(parameter).denormalize(normal);
}

template<class ValueToY>
void Timeline::drawAutomationCurve(juce::Graphics& g, juce::Rectangle<int> area, const Envelope& points, float baseline,
                                   AutomationShape shape, juce::Colour ink, const ValueToY& y, bool compact,
                                   std::optional<double> moving, AutomationParameter display) const
{
    juce::Path curve;
    float previousX = 0, previousY = y(points.empty() ? baseline : points.front().value);
    curve.startNewSubPath(previousX, previousY);
    for (const auto& point : points)
    {
        const auto nextX = static_cast<float>(xAt(point.time));
        const auto nextY = y(point.value);
        if (shape == AutomationShape::smooth)
        {
            const auto inset = (nextX - previousX) / 3.0f;
            curve.cubicTo(previousX + inset, previousY, nextX - inset, nextY, nextX, nextY);
        }
        else
        {
            if (shape == AutomationShape::stepped) curve.lineTo(nextX, previousY);
            curve.lineTo(nextX, nextY);
        }
        previousX = nextX;
        previousY = nextY;
    }
    curve.lineTo(static_cast<float>(area.getRight()), previousY);
    g.setColour(ink);
    g.strokePath(curve, juce::PathStrokeType(compact ? 1.0f : 1.5f));
    if (compact) return;
    for (const auto& point : points)
        g.fillEllipse(static_cast<float>(xAt(point.time) - 3), y(point.value) - 3, 6, 6);
    if (moving)
    {
        const auto point = std::find_if(points.begin(), points.end(), [&](const auto& entry) { return entry.time == *moving; });
        if (point != points.end())
            drawAutomationValue(g, area, {xAt(point->time), juce::roundToInt(y(point->value))}, display, point->value);
    }
}

void Timeline::drawAutomation(juce::Graphics& g, int index, const Track& track, AutomationParameter parameter) const
{
    const auto area = automationBounds(index, parameter);
    if (!g.getClipBounds().intersects(area))
        return;
    const auto lane = static_cast<size_t>(parameter);
    const auto& settings = track.automationLanes[lane];
    const auto tint = trackColour(track);
    g.setColour(trackLaneBodyColour(tint));
    g.fillRect(area);
    g.setColour(trackLaneBorderColour(tint));
    g.drawHorizontalLine(area.getY(), 0, static_cast<float>(area.getRight()));
    g.drawHorizontalLine(area.getBottom() - 1, 0, static_cast<float>(area.getRight()));
    const auto field = automationParameter(AutomationStage::mixer, parameter);
    const auto mixerLane = automationStage(parameter) == AutomationStage::mixer;
    const auto active = !settings.bypassed && (!track.frozen || (mixerLane && field < AutomationParameter::tone)) &&
        (field < AutomationParameter::tone || (track.mix.effectsEnabled && (!mixerLane ||
            ((field != AutomationParameter::tone || !track.mix.graphicEq.enabled) &&
             (field != AutomationParameter::compression || track.mix.dynamics.usesQuickCompression())))));
    const auto& points = track.automation[lane];
    const auto ink = active ? tint.interpolatedWith(text, 0.58f) : secondary.withAlpha(0.55f);
    const auto y = [&](float value) { return static_cast<float>(automationY(index, parameter, value)); };
    const std::optional<double> moving = automationDrag && automationDrag->track == index &&
        automationDrag->parameter == parameter ? std::optional{automationDrag->previous} : std::nullopt;
    drawAutomationCurve(g, area, points, automationBaseline(track.mix, parameter), settings.shape, ink,
                        y, settings.compact, moving, parameter);
}

float Timeline::pluginLaneY(juce::Rectangle<int> area, float value)
{
    const auto inner = area.reduced(0, 8);
    return static_cast<float>(inner.getBottom()) - inner.getHeight() * value;
}

float Timeline::pluginLaneValue(juce::Rectangle<int> area, int y)
{
    const auto inner = area.reduced(0, 8);
    return std::clamp(static_cast<float>(inner.getBottom() - y) / std::max(1, inner.getHeight()), 0.f, 1.f);
}

const PluginAutomation* Timeline::pluginCurve(const PluginSlot& slot, const juce::String& parameter)
{
    const auto curve = std::find_if(slot.automation.begin(), slot.automation.end(),
        [&](const auto& entry) { return entry.id == parameter; });
    return curve == slot.automation.end() ? nullptr : &*curve;
}

void Timeline::drawPluginLane(juce::Graphics& g, int index, const Track& track, int insert, const juce::String& parameter) const
{
    const auto area = pluginLaneBounds(index, insert, parameter);
    const auto* slot = pluginAutomationSlot(track, insert);
    if (!slot || !g.getClipBounds().intersects(area)) return;
    const auto view = std::find_if(slot->timelineLanes.begin(), slot->timelineLanes.end(),
        [&](const auto& lane) { return lane.id == parameter; });
    if (view == slot->timelineLanes.end()) return;
    const auto tint = trackColour(track);
    g.setColour(trackLaneBodyColour(tint));
    g.fillRect(area);
    g.setColour(trackLaneBorderColour(tint));
    g.drawHorizontalLine(area.getY(), 0, static_cast<float>(area.getRight()));
    g.drawHorizontalLine(area.getBottom() - 1, 0, static_cast<float>(area.getRight()));

    const bool dragging = pluginPointDrag && pluginPointDrag->key == studio::makePluginLaneKey(track, insert, parameter);
    const auto* curve = dragging ? &pluginPointDrag->curve : pluginCurve(*slot, parameter);
    const bool enabled = curve && curve->enabled && slot->live && slot->live->hasAutomationParameter(parameter) &&
        !track.frozen && !slot->bypassed &&
        (insert == -1 || track.mix.effectsEnabled);
    const auto ink = enabled ? tint.interpolatedWith(text, 0.58f) : secondary.withAlpha(0.55f);
    const auto y = [&](float value) { return pluginLaneY(area, value); };
    const std::optional<double> moving = dragging ? std::optional{curve->points[pluginPointDrag->point].time} : std::nullopt;
    const auto shape = curve ? curve->shape : AutomationShape::linear;
    const Envelope empty;
    drawAutomationCurve(g, area, curve ? curve->points : empty, view->baseline, shape, ink, y, view->compact,
                        moving, AutomationParameter::reverb);
}

void Timeline::beginPluginPointEdit(const Arrangement& project, int row, const PluginLaneKey& key, const juce::MouseEvent& event)
{
    const auto& track = project.tracks[static_cast<size_t>(row)];
    const auto address = studio::locatePluginAutomation(project, key);
    const auto* slot = address.track == row ? pluginAutomationSlot(track, address.insert) : nullptr;
    if (!slot) return;
    const auto area = pluginLaneBounds(row, address.insert, key.parameter, key.slot);
    const auto* current = pluginCurve(*slot, key.parameter);
    std::optional<size_t> hit;
    if (current)
    {
        auto closest = 8.f;
        for (size_t i = 0; i < current->points.size(); ++i)
        {
            const auto& point = current->points[i];
            const auto distance = juce::Point<float>(static_cast<float>(xAt(point.time)), pluginLaneY(area, point.value))
                .getDistanceFrom(event.position);
            if (distance < closest)
            {
                closest = distance;
                hit = i;
            }
        }
    }
    if (event.mods.isPopupMenu())
    {
        if (onPluginAutomationMenu)
            onPluginAutomationMenu(key, hit ? std::optional{current->points[*hit].time} : std::nullopt);
        return;
    }
    if (!event.mods.isLeftButtonDown() || session.hasRecording() || track.frozen || preventsEdit(track.editLock, false) ||
        !slot->live || !slot->live->hasAutomationParameter(key.parameter)) return;
    auto curve = current ? *current : PluginAutomation{key.parameter};
    if (!hit)
    {
        const AutomationPoint point {std::clamp(snapTime(timeAt(event.x)), 0.0, Session::maxTime), pluginLaneValue(area, event.y)};
        const auto position = std::lower_bound(curve.points.begin(), curve.points.end(), point.time,
            [](const auto& entry, double time) { return entry.time < time; });
        hit = static_cast<size_t>(position - curve.points.begin());
        if (position != curve.points.end() && position->time == point.time)
            *position = point;
        else if (curve.points.size() < PluginAutomation::maxPoints)
            curve.points.insert(position, point);
        else
            return;
    }
    pluginPointDrag = PluginPointDrag{row, key, std::move(curve), project.revision, *hit};
    repaint(area);
}

void Timeline::drawAutomationValue(juce::Graphics& g, juce::Rectangle<int> area, juce::Point<int> point,
                                   AutomationParameter parameter, float value) const
{
    juce::String display;
    if (parameter == AutomationParameter::gain)
        display = value > 0 ? juce::String(juce::Decibels::gainToDecibels(value), 1) + " dB" : juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e dB");
    else if (parameter == AutomationParameter::tone)
        display = juce::String(value, 1) + " dB";
    else if (parameter == AutomationParameter::balance)
    {
        const auto percent = juce::roundToInt(value * 100);
        display = percent == 0 ? tr("Center") : juce::String(std::abs(percent)) + "% " + tr(percent < 0 ? "Left" : "Right");
    }
    else
        display = juce::String(juce::roundToInt(value * 100)) + "%";
    const juce::Font font(juce::FontOptions(12.0f, juce::Font::bold));
    const auto width = juce::GlyphArrangement::getStringWidthInt(font, display) + 12;
    constexpr int height = 19;
    const auto visible = area.getIntersection(g.getClipBounds());
    auto bubble = juce::Rectangle<int>(point.x + 8, point.y - height - 4, width, height);
    if (bubble.getRight() > visible.getRight() - 4) bubble.setX(point.x - width - 8);
    if (bubble.getY() < area.getY() + 3) bubble.setY(point.y + 5);
    g.setColour(background);
    g.fillRoundedRectangle(bubble.toFloat(), 4.0f);
    g.setColour(accent.withAlpha(0.70f));
    g.drawRoundedRectangle(bubble.toFloat(), 4.0f, 1.0f);
    g.setColour(text);
    g.setFont(font);
    g.drawText(display, bubble, juce::Justification::centred);
}

std::array<int, 2> Timeline::masterLaneHeights() const
{
    std::array<int, 2> heights {};
    for (size_t i = 0; i < heights.size(); ++i)
        if (showsAutomation(Session::masterAutomationRow, static_cast<AutomationParameter>(i)))
        {
            const auto& lane = masterAutomation.automationLanes[i];
            heights[i] = lane.compact ? compactAutomationHeight : lane.height;
        }
    return heights;
}

void Timeline::MasterAutomationPlot::paint(juce::Graphics& g)
{
    g.setOrigin(-scrollX, 0);
    timeline.drawAutomation(g, Session::masterAutomationRow, timeline.masterAutomation, parameter);
}

void Timeline::MasterAutomationPlot::refreshPoints()
{
    timeline.masterAutomation.automation[static_cast<size_t>(parameter)] = timeline.session.masterAutomationPoints(parameter);
    repaint();
}

void Timeline::MasterAutomationPlot::mouseDown(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() && !event.mods.isPopupMenu()) return;
    if (selectMaster) selectMaster();
    timeline.handleAutomationDown(event.withNewPosition(event.position.translated(static_cast<float>(scrollX), 0)),
                                  Session::masterAutomationRow, timeline.masterAutomation, parameter);
    refreshPoints();
}

void Timeline::MasterAutomationPlot::mouseDrag(const juce::MouseEvent& event)
{
    if (!timeline.automationDrag || timeline.automationDrag->track != Session::masterAutomationRow ||
        timeline.automationDrag->parameter != parameter) return;
    timeline.dragAutomationPoint(event.withNewPosition(event.position.translated(static_cast<float>(scrollX), 0)));
    refreshPoints();
}

void Timeline::MasterAutomationPlot::mouseUp(const juce::MouseEvent&)
{
    if (!timeline.automationDrag || timeline.automationDrag->track != Session::masterAutomationRow ||
        timeline.automationDrag->parameter != parameter) return;
    const auto edit = std::exchange(timeline.automationDrag, std::nullopt);
    if (edit->edited && timeline.onEdited) timeline.onEdited();
    repaint();
}

void Timeline::dragAutomationPoint(const juce::MouseEvent& event)
{
    const auto [track, parameter, previous, edited] = *automationDrag;
    const auto time = snappedTime(event.x);
    const auto value = automationValue(track, parameter, event.y);
    if (session.editAutomation(track, parameter, time, value, previous, !edited))
    {
        automationDrag = AutomationDrag{track, parameter, time, true};
        repaint();
    }
}

void Timeline::handleAutomationDown(const juce::MouseEvent& event, int track, const Track& data, AutomationParameter parameter)
{
    if (session.hasRecording())
        return;
    const auto lane = static_cast<size_t>(parameter);
    const auto compact = data.automationLanes[lane].compact;
    const auto& points = data.automation[lane];
    const auto hit = compact ? points.end() : std::find_if(points.begin(), points.end(), [&](const auto& point) {
        return std::abs(event.x - xAt(point.time)) <= 7 &&
               std::abs(event.y - automationY(track, parameter, point.value)) <= 8;
    });
    if (event.mods.isPopupMenu())
    {
        if (onAutomationMenu)
            onAutomationMenu(data.id, parameter, hit == points.end() ? std::nullopt : std::optional{hit->time});
        return;
    }
    if (compact)
        return;
    if (track != Session::masterAutomationRow) select(-1, track);
    if (hit != points.end())
    {
        automationDrag = AutomationDrag{track, parameter, hit->time, false};
        repaint();
    }
    else
    {
        const auto time = snappedTime(event.x);
        if (session.editAutomation(track, parameter, time, automationValue(track, parameter, event.y)))
        {
            automationDrag = AutomationDrag{track, parameter, time, true};
            repaint();
        }
    }
}
}
