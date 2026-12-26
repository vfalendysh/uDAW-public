#include "ClipPitchEnvelopeView.h"
#include "PointMenu.h"
#include <numeric>

namespace studio
{
ClipPitchEnvelopeView::ClipPitchEnvelopeView(const Clip& clip)
    : SoundToolView("Transposition envelope", "Draw a pitch curve over the clip and preview the result.",
                    TrackBadge::waveform, "Pitch over time"),
      waveform(clip), duration(clip.out - clip.in), opening(visibleClipPitchEnvelope(clip)), points(opening)
{
    setComponentID("clip-pitch-envelope");
    graph.setComponentID("pitch-envelope-graph");
    setUiTitle(graph, "Transposition envelope graph");
    graph.setWantsKeyboardFocus(true);
    panelContent.addAndMakeVisible(graph);
    SettingsPanel::styleLabel(guidance, "Preview renders the curve before playing up to 20 seconds. Applied audio adds no pitch-processing latency.");
    panelContent.addAndMakeVisible(guidance);
    SettingsPanel::styleChoice(pointChoice, "Point");
    addRow(pointLabel, pointChoice, "Point");
    configureSlider(position, 0, duration, 0, 0);
    position.setNumDecimalPlacesToDisplay(3);
    position.setTextValueSuffix(" s");
    addRow(positionLabel, position, "Time from clip start");
    configureSlider(shift, -maxClipPitchShift, maxClipPitchShift, .1, 0);
    shift.setTextValueSuffix(" st");
    addRow(shiftLabel, shift, "Semitones");
    for (auto* button : {&addPoint, &removePoint, &reset, &preview, &stop})
    {
        styleButton(*button);
        setUiTitle(*button, button->getButtonText());
        panelContent.addAndMakeVisible(*button);
    }
    addPoint.onClick = [this] {
        double first = 0, last = 1;
        for (size_t i = 0; i <= points.size(); ++i)
        {
            const auto left = i ? points[i - 1].position : 0;
            const auto right = i < points.size() ? points[i].position : 1;
            if (i == 0 || right - left > last - first) { first = left; last = right; }
        }
        const auto at = std::midpoint(first, last);
        add({at, clipPitchAt(points, at)});
    };
    removePoint.onClick = [this] { remove(); };
    reset.onClick = [this] { points.clear(); selected = -1; change(); };
    pointChoice.onChange = [this] { setSelected(pointChoice.getSelectedId() - 1); };
    const auto edit = [this] {
        move({position.getValue() / duration, static_cast<float>(shift.getValue())});
    };
    position.onValueChange = shift.onValueChange = edit;
    preview.onClick = [this] {
        if (!audition) return;
        const auto from = selected >= 0 ? points[static_cast<size_t>(selected)].position * duration : 0;
        audition(points, std::clamp(from - 1.0, 0.0, std::max(0.0, duration - 1.0)));
    };
    stop.onClick = [this] { if (stopPreview) stopPreview(); };
    cancel.setComponentID("pitch-envelope-cancel");
    done.setComponentID("pitch-envelope-apply");
    apply = [this] {
        if (!busy && submit && changed())
        {
            if (stopPreview) stopPreview();
            busy = true;
            setStatus("Rendering transposition envelope...");
            refresh();
            if (!submit(points))
                finish("The clip changed before the transposition envelope could be applied.");
        }
        return false;
    };
    layout = [this](juce::Rectangle<int> area) {
        graph.setBounds(area.removeFromTop(std::max(160, area.getHeight() - 5 * (SettingsPanel::rowHeight + SettingsPanel::padding))));
        area.removeFromTop(SettingsPanel::padding);
        placeRow(area, pointLabel, pointChoice);
        placeRow(area, positionLabel, position);
        placeRow(area, shiftLabel, shift);
        auto row = SettingsPanel::nextRow(area);
        for (auto* button : {&addPoint, &removePoint, &reset, &preview, &stop})
        {
            button->setBounds(row.removeFromLeft(120));
            row.removeFromLeft(SettingsPanel::padding);
        }
        guidance.setBounds(SettingsPanel::nextRow(area));
    };
    setPreferredContentSize(820, 442, 363);
    setSelected(points.empty() ? -1 : 0);
}

ClipPitchEnvelopeView::~ClipPitchEnvelopeView() { if (stopPreview) stopPreview(); }

void ClipPitchEnvelopeView::finish(const juce::String& error)
{
    busy = false;
    if (error.isEmpty()) { close(); return; }
    setStatus(error);
    refresh();
}

bool ClipPitchEnvelopeView::changed() const
{
    return points != opening && (changesClipPitch(points) || changesClipPitch(opening));
}

void ClipPitchEnvelopeView::setSelected(int index)
{
    selected = juce::isPositiveAndBelow(index, static_cast<int>(points.size())) ? index : -1;
    refresh();
}

void ClipPitchEnvelopeView::refresh()
{
    pointChoice.clear(juce::dontSendNotification);
    for (size_t i = 0; i < points.size(); ++i)
        pointChoice.addItem(trf("Point {0} / {1} s", {juce::String(static_cast<int>(i + 1)), juce::String(points[i].position * duration, 3)}),
                            static_cast<int>(i + 1));
    pointChoice.setSelectedId(selected + 1, juce::dontSendNotification);
    const auto point = selected < 0 ? ClipPitchPoint{} : points[static_cast<size_t>(selected)];
    position.setValue(point.position * duration, juce::dontSendNotification);
    shift.setValue(point.semitones, juce::dontSendNotification);
    position.setEnabled(!busy && selected >= 0);
    shift.setEnabled(position.isEnabled());
    removePoint.setEnabled(position.isEnabled());
    reset.setEnabled(!busy && !points.empty());
    pointChoice.setEnabled(!busy && !points.empty());
    addPoint.setEnabled(!busy && points.size() < maxClipPitchPoints);
    done.setEnabled(!busy && changed());
    preview.setEnabled(!busy);
    stop.setEnabled(!busy);
    graph.setEnabled(!busy);
    graph.repaint();
}

void ClipPitchEnvelopeView::change()
{
    if (stopPreview) stopPreview();
    setStatus({});
    refresh();
}

void ClipPitchEnvelopeView::add(ClipPitchPoint value)
{
    if (busy || points.size() >= maxClipPitchPoints) return;
    const auto next = std::lower_bound(points.begin(), points.end(), value.position,
        [](const auto& point, double at) { return point.position < at; });
    if (next != points.end() && next->position == value.position) return;
    selected = static_cast<int>(next - points.begin());
    points.insert(next, value);
    change();
}

void ClipPitchEnvelopeView::move(ClipPitchPoint value)
{
    if (busy || selected < 0) return;
    const auto index = static_cast<size_t>(selected);
    const auto minimum = index ? std::nextafter(points[index - 1].position, 1.0) : 0;
    const auto maximum = index + 1 < points.size() ? std::nextafter(points[index + 1].position, 0.0) : 1;
    value.position = std::clamp(value.position, minimum, maximum);
    if (points[index] == value) return;
    points[index] = value;
    change();
}

void ClipPitchEnvelopeView::remove()
{
    if (busy || selected < 0) return;
    points.erase(points.begin() + selected);
    selected = std::min(selected, static_cast<int>(points.size()) - 1);
    change();
}

juce::Rectangle<float> ClipPitchEnvelopeView::Graph::plot() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(42).withTrimmedTop(6).withTrimmedRight(10).withTrimmedBottom(22);
}

juce::Point<float> ClipPitchEnvelopeView::Graph::pixel(ClipPitchPoint point) const
{
    const auto area = plot();
    return {area.getX() + static_cast<float>(point.position) * area.getWidth(),
        area.getCentreY() - point.semitones / maxClipPitchShift * area.getHeight() / 2};
}

ClipPitchPoint ClipPitchEnvelopeView::Graph::pointAt(juce::Point<float> point) const
{
    const auto area = plot();
    return {std::clamp(static_cast<double>((point.x - area.getX()) / area.getWidth()), 0.0, 1.0),
        std::clamp(maxClipPitchShift * 2 * (area.getCentreY() - point.y) / area.getHeight(), -maxClipPitchShift, maxClipPitchShift)};
}

int ClipPitchEnvelopeView::Graph::hit(juce::Point<float> where) const
{
    for (size_t i = 0; i < owner.points.size(); ++i)
        if (pixel(owner.points[i]).getDistanceFrom(where) < 8) return static_cast<int>(i);
    return -1;
}

void ClipPitchEnvelopeView::Graph::paint(juce::Graphics& g)
{
    const auto area = plot();
    if (area.isEmpty()) return;
    g.setColour(background);
    g.fillRect(area);
    const auto width = std::max(1, static_cast<int>(area.getWidth()));
    const auto frames = owner.waveform.frames();
    g.setColour(interfaceColours.active.withAlpha(.45f));
    const auto columns = owner.waveform.channels;
    const auto height = area.getHeight() / columns;
    for (int x = 0; x < width; ++x)
        for (int channel = 0; channel < columns; ++channel)
        {
            const auto first = static_cast<int>(static_cast<int64_t>(x) * frames / width);
            const auto last = std::min(frames, std::max(first + 1, static_cast<int>(static_cast<int64_t>(x + 1) * frames / width)));
            const auto peaks = owner.waveform.extrema(channel, first, last);
            const auto centre = area.getY() + (channel + .5f) * height;
            g.drawVerticalLine(static_cast<int>(area.getX()) + x, centre - peaks.getEnd() * height * .45f,
                               centre - peaks.getStart() * height * .45f);
        }
    g.setFont(juce::FontOptions(12.f));
    for (const auto guide : {-24, -12, 0, 12, 24})
    {
        const auto y = pixel({0, static_cast<float>(guide)}).y;
        g.setColour(grid);
        g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
        g.setColour(secondary);
        const auto caption = (guide > 0 ? "+" : "") + juce::String(guide);
        g.drawText(caption, 0, juce::roundToInt(y) - 7, 34, 14, juce::Justification::centredRight);
    }
    g.drawText("0 s", area.toNearestInt().withTop(area.toNearestInt().getBottom()).withHeight(22), juce::Justification::centredLeft);
    g.drawText(juce::String(owner.duration, 2) + " s", area.toNearestInt().withTop(area.toNearestInt().getBottom()).withHeight(22),
               juce::Justification::centredRight);

    juce::Path path;
    path.startNewSubPath(pixel({0, clipPitchAt(owner.points, 0)}));
    for (const auto& point : owner.points) path.lineTo(pixel(point));
    path.lineTo(pixel({1, clipPitchAt(owner.points, 1)}));
    g.setColour(juce::Colour(0xffe3be75));
    g.strokePath(path, juce::PathStrokeType(2));
    for (size_t i = 0; i < owner.points.size(); ++i)
    {
        const auto location = pixel(owner.points[i]);
        const auto size = static_cast<int>(i) == owner.selected ? 10.f : 7.f;
        g.fillEllipse(juce::Rectangle<float>(size, size).withCentre(location));
    }
}

void ClipPitchEnvelopeView::Graph::mouseDown(const juce::MouseEvent& event)
{
    dragging = false;
    if (!isEnabled()) return;
    const auto index = hit(event.position);
    if (index >= 0)
    {
        grabKeyboardFocus();
        owner.setSelected(index);
        if (event.mods.isPopupMenu()) { showPointMenu(event.getPosition()); return; }
    }
    else if (plot().contains(event.position) && !event.mods.isPopupMenu())
    {
        grabKeyboardFocus();
        owner.add(pointAt(event.position));
    }
    else return;
    dragging = true;
}

void ClipPitchEnvelopeView::Graph::mouseDrag(const juce::MouseEvent& event)
{
    if (dragging && isEnabled()) owner.move(pointAt(event.position));
}

void ClipPitchEnvelopeView::Graph::showPointMenu(juce::Point<int> at)
{
    const auto index = owner.selected;
    const auto point = owner.points[static_cast<size_t>(index)];
    pointMenu::show(*this, at, "Edit", true, "Remove point", [index, point](Graph& graph, pointMenu::Action action) {
        auto& view = graph.owner;
        if (view.busy || view.selected != index || static_cast<size_t>(index) >= view.points.size()
            || view.points[static_cast<size_t>(index)] != point) return;
        if (action == pointMenu::Action::remove) view.remove();
        else view.shift.showTextBox();
    });
}

bool ClipPitchEnvelopeView::Graph::keyPressed(const juce::KeyPress& key)
{
    if (!isEnabled() || owner.selected < 0) return false;
    if (isContextMenuKey(key))
    {
        showPointMenu(pixel(owner.points[static_cast<size_t>(owner.selected)]).roundToInt());
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) { owner.remove(); return true; }
    return false;
}
}
