#include "MasterVisualizer.h"
#include "SidebarLayout.h"

namespace studio
{
MasterVisualizer::MasterVisualizer(Mode fixedMode) : mode(fixedMode), fixed(true)
{
    enabled = true;
    if (fixedMode == Mode::scope) phase = std::make_unique<PhaseScope>();
    setInterceptsMouseClicks(phase != nullptr || fixedMode >= Mode::compare, false);
    trace.fill(-90);
    spectrogram.clear(spectrogram.getBounds(), heat(0.0f));
    setUiTitle(*this, modes[static_cast<size_t>(mode)]);
}

MasterVisualizer::MasterVisualizer()
{
    for (size_t i = 0; i < selectors.size(); ++i)
    {
        selectors[i] = std::make_unique<ModeButton>(i);
        selectors[i]->onClick = [this, i] { apply(static_cast<int>(i), enabled, true); };
        addAndMakeVisible(*selectors[i]);
    }
    power.onClick = [this] { apply(static_cast<int>(mode), !enabled, true); };
    reset.onClick = [this] {
        if (resetPeakSignal) resetPeakSignal();
        held.fill(0);
        repaint(plot);
    };
    setUiTitle(power, "Off");
    setUiTooltip(power, "Show or hide the master visualization.");
    addAndMakeVisible(power);
    addChildComponent(reset);
    refreshLanguage();
    apply(static_cast<int>(mode), true, false);
}

void MasterVisualizer::refreshLanguage()
{
    if (fixed) return;
    for (size_t i = 0; i < selectors.size(); ++i)
    {
        setUiTitle(*selectors[i], modes[i]);
        setUiTooltip(*selectors[i], modes[i]);
    }
    repaint();
}

bool MasterVisualizer::wantsSpectrum() const
{
    return wantsSignal() && (mode == Mode::spectrum || mode == Mode::spectrogram || mode == Mode::radial ||
                             mode == Mode::compare || mode == Mode::stereoMap || isReactiveScene(mode));
}

void MasterVisualizer::setComparison(std::optional<MasterSpectrum::Trace> values, const juce::String& name, const juce::String& source)
{
    if (reference == values && referenceName == name && sourceName == source) return;
    reference = std::move(values);
    referenceName = name;
    sourceName = source;
    repaint(plot);
}

void MasterVisualizer::setRendered(std::shared_ptr<const AnalyzerRender> value, TimeRange view, double time, bool pending, const juce::String& status,
                 std::shared_ptr<const std::vector<double>> gridTimes)
{
    if (value == rendered && view.start == visibleTime.start && view.end == visibleTime.end &&
        time == cursor && pending == loading && status == analyzerStatus && gridTimes == beats) return;
    rendered = std::move(value);
    beats = std::move(gridTimes);
    visibleTime = view;
    cursor = time;
    loading = pending;
    analyzerStatus = status;
    repaint(plot);
}

void MasterVisualizer::resetReadings()
{
    peak.fill(0);
    rms.fill(0);
    vu.fill(-60);
    held.fill(0);
    trace.fill(-90);
    peakHistory.fill(-90);
    rmsHistory.fill(-90);
    correlation = 0;
    spatial = {};
    reference.reset();
    waveform.rate = 0;
    loudness = {};
    historyNext = 0;
    scene = {};
    spectrogramNext = 0;
    spectrogram.clear(spectrogram.getBounds(), heat(0.0f));
    repaint(plot);
}

void MasterVisualizer::pauseReadings()
{
    peak.fill(0);
    rms.fill(0);
    vu.fill(-60);
    trace.fill(-90);
    spatial = {};
    waveform.rate = 0;
    correlation = 0;
    loudness[0].reset();
    loudness[1].reset();
    scene = {};
    repaint(plot);
}

void MasterVisualizer::update(const MasterSpectrum::Snapshot& input, const MasterSpectrum::Trace* frequencies,
            const MasterSpectrum::Detail* detail)
{
    if (!wantsSignal()) return;
    if (isReactiveScene(mode))
    {
        const auto next = masterVisuals::read(input, frequencies);
        if (scene != next)
        {
            scene = next;
            repaint(plot);
        }
        return;
    }
    if (mode == Mode::spectrum || mode == Mode::radial || mode == Mode::compare)
    {
        if (frequencies && trace == *frequencies) return;
        if (!frequencies && input.rate <= 0 &&
            std::all_of(trace.begin(), trace.end(), [](float v) { return v == -90.0f; })) return;
    }
    if (frequencies)
        trace = *frequencies;
    else if (input.rate <= 0)
        trace.fill(-90.0f);
    if (mode == Mode::stereoMap && detail) spatial = *detail;
    if (mode == Mode::loudness)
    {
        const std::array next {input.momentaryLufs, input.shortTermLufs, input.truePeakDb};
        if (next == loudness) return;
        loudness = next;
    }
    else if (mode == Mode::spectrogram)
    {
        appendSpectrogram();
    }
    else if (mode == Mode::scope || mode == Mode::stereoField)
    {
        waveform = input;
    }
    else if (!wantsSpectrum())
    {
        const auto oldPeak = peak, oldRms = rms, oldHeld = held, oldVu = vu;
        const auto oldCorrelation = correlation;
        measure(input);
        const bool moving = trail.advance({unit(db(peak[0])), unit(db(peak[1]))}, meterAppearance.effect,
                      juce::Time::getMillisecondCounterHiRes());
        if (mode != Mode::history && !moving && peak == oldPeak && rms == oldRms && held == oldHeld &&
            correlation == oldCorrelation && (mode != Mode::vu || vu == oldVu)) return;
        if (mode == Mode::history)
        {
            peakHistory[historyNext] = db(std::max(peak[0], peak[1]));
            rmsHistory[historyNext] = db(std::sqrt((rms[0] * rms[0] + rms[1] * rms[1]) * 0.5f));
            historyNext = (historyNext + 1) % peakHistory.size();
        }
    }
    repaint(plot);
}

void MasterVisualizer::setSmallTrackIcon(bool enabled)
{
    if (std::exchange(smallTrackIcon, enabled) != enabled) resized();
}

void MasterVisualizer::resized()
{
    if (fixed)
    {
        plot = getLocalBounds();
        return;
    }
    const int count = 1 + static_cast<int>(selectors.size()) + (reset.isVisible() ? 1 : 0);
    const auto gridLayout = sidebar::mixerSelectors(getWidth(), smallTrackIcon, count);
    power.setBounds(gridLayout.at(0));
    int index = 1;
    for (const auto& button : selectors) button->setBounds(gridLayout.at(index++));
    if (reset.isVisible()) reset.setBounds(gridLayout.at(index));
    plot = sidebar::mixerPlot(getLocalBounds(), gridLayout.at(count - 1).getBottom());
}

void MasterVisualizer::paint(juce::Graphics& g)
{
    if (!enabled || !hasPlot()) return;
    const auto frame = plot.toFloat().reduced(0.5f);
    const auto colour = modeColours[static_cast<size_t>(mode)];
    auto fill = juce::ColourGradient::vertical(juce::Colour(0xff152339).interpolatedWith(colour, 0.08f), frame.getY(),
                                               juce::Colour(0xff090f19), frame.getBottom());
    fill.addColour(0.45, juce::Colour(0xff101a2a));
    if (isLightScheme()) g.setColour(panel.interpolatedWith(background, .28f));
    else g.setGradientFill(fill);
    g.fillRoundedRectangle(frame, TransportLayout::cornerRadius);
    g.setColour(isLightScheme() ? grid : juce::Colour(0xff3d5272).interpolatedWith(colour, 0.26f));
    g.drawRoundedRectangle(frame, TransportLayout::cornerRadius, 1.0f);
    g.setColour(colour.withAlpha(0.13f));
    g.drawRoundedRectangle(frame.reduced(2.0f), 4.0f, 1.0f);
    juce::Graphics::ScopedSaveState scoped(g);
    auto area = panelInterior();
    if (headingVisible()) drawHeading(g, area);
    if (!g.reduceClipRegion(area)) return;
    if (area.isEmpty()) return;
    constexpr auto chartHeight = 85;
    constexpr auto minimumChartWidth = 140;
    if (fixed && area.getWidth() < minimumChartWidth)
    {
        g.addTransform(juce::AffineTransform::scale(area.getWidth() / static_cast<float>(minimumChartWidth), 1.0f,
            static_cast<float>(area.getX()), 0.0f));
        area.setWidth(minimumChartWidth);
    }
    const int minimumHeight = fixed ? 66 : chartHeight;
    if (mode < Mode::compare && area.getHeight() < minimumHeight)
    {
        g.addTransform(juce::AffineTransform::scale(1.0f, area.getHeight() / static_cast<float>(minimumHeight),
            0.0f, static_cast<float>(area.getY())));
        area.setHeight(minimumHeight);
    }
    switch (mode)
    {
        case Mode::levels: drawLevels(g, area); break;
        case Mode::vu: drawVu(g, area); break;
        case Mode::peaks: drawPeaks(g, area); break;
        case Mode::spectrum: drawSpectrum(g, area); break;
        case Mode::spectrogram: drawSpectrogram(g, area); break;
        case Mode::scope:
            if (phase) phase->draw(g, area);
            if (!phase || !phase->comparing()) drawScope(g, area);
            break;
        case Mode::stereoField: drawStereoField(g, area); break;
        case Mode::correlation: drawCorrelation(g, area); break;
        case Mode::history: drawHistory(g, area); break;
        case Mode::radial: drawRadial(g, area); break;
        case Mode::loudness: drawLoudness(g, area); break;
        case Mode::compare: drawComparison(g, area); break;
        case Mode::stereoMap: drawStereoMap(g, area); break;
        case Mode::transients: case Mode::harmony: drawPassage(g, area); break;
        case Mode::sectionLoudness: drawSections(g, area); break;
        case Mode::tidalRibbons: masterVisuals::drawRibbons(g, area.toFloat(), scene); break;
        case Mode::prismLattice: masterVisuals::drawPrism(g, area.toFloat(), scene); break;
    }
}

void MasterVisualizer::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        if (openMenu) openMenu();
        return;
    }
    if (!event.mods.isLeftButtonDown() || !wantsSignal() || !plot.contains(event.getPosition())) return;
    if (selectOwner) selectOwner();
    const auto area = contentBounds();
    if (phase && event.y < area.getY() + 20)
    {
        if (phase->comparing() && event.x >= area.getRight() - 1 - std::min(100, (area.getWidth() - 2) * 3 / 5))
            phase->options(*this);
        else if (chooseReference) chooseReference(*this);
    }
    else if (mode == Mode::compare)
    {
        auto graph = comparisonBounds(area);
        if ((referenceName.isEmpty() || event.y < graph.getY() || event.mods.isShiftDown()) && chooseReference)
            chooseReference(*this);
        else if (auditionBand && graph.contains(event.getPosition()))
            auditionBand(MasterSpectrum::frequencyAt((event.x - graph.getX()) * (MasterSpectrum::points - 1.0) / graph.getWidth()));
    }
    else if (mode == Mode::transients && rendered && visibleTime.valid() && area.contains(event.getPosition()) && auditionAttack)
    {
        const AnalyzerRender::Attack* best = nullptr;
        auto distance = 9.0;
        const auto graph = passageBounds(area);
        for (const auto& hit : rendered->attacks)
            if (hit.time >= visibleTime.start && hit.time <= visibleTime.end)
                if (const auto gap = std::abs(xForTime(hit.time, graph) - event.x); gap < distance)
                {
                    distance = gap;
                    best = &hit;
                }
        if (best) auditionAttack(best->time);
    }
    else if (mode == Mode::sectionLoudness && rendered && auditionSection)
    {
        const auto graph = sectionBounds(area);
        if (graph.contains(event.getPosition()) && !rendered->sections.empty())
        {
            const auto row = (event.y - graph.getY()) / sectionRowHeight;
            if (row < sectionRowCount(graph)) auditionSection(rendered->sections[sectionOffset(graph) + row].marker);
        }
    }
}

void MasterVisualizer::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (mode != Mode::sectionLoudness || !rendered || rendered->sections.empty() || wheel.deltaY == 0)
    {
        juce::Component::mouseWheelMove(event, wheel);
        return;
    }
    const auto graph = sectionBounds(contentBounds());
    sectionScroll = std::clamp(sectionOffset(graph) + (wheel.deltaY > 0 ? -1 : 1), 0,
        std::max(0, static_cast<int>(rendered->sections.size()) - sectionRowCount(graph)));
    repaint(plot);
}

void MasterVisualizer::drawHeading(juce::Graphics& g, juce::Rectangle<int>& area) const
{
    auto heading = area.removeFromTop(18);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.setColour(isLightScheme() ? studio::text : colourPalettes.front().foreground);
    const auto compactLevels = fixed && mode == Mode::levels && plot.getWidth() < 200;
    const auto unitWidth = fixed && heading.getWidth() < 165 ? 0 :
        mode == Mode::correlation || mode == Mode::loudness ? 0 : mode == Mode::levels ? (compactLevels ? 37 : 82) : 66;
    const auto titleWidth = fixed ? heading.getWidth() - unitWidth : heading.getWidth() * 2 / 3;
    g.drawFittedText(tr(modes[static_cast<size_t>(mode)]), heading.removeFromLeft(titleWidth),
                     juce::Justification::centredLeft, 1, 0.8f);
    g.setColour(isLightScheme() ? studio::secondary : colourPalettes.front().secondary);
    g.setFont(juce::FontOptions(10.0f));
    if (fixed && mode == Mode::levels && !compactLevels && unitWidth > 0)
        g.drawFittedText(tr("Peak") + " / RMS  dBFS", heading, juce::Justification::centredRight, 1);
    else if (!fixed && mode == Mode::loudness)
        g.drawFittedText(tr("Master"), heading, juce::Justification::centredRight, 1);
    else if (!heading.isEmpty())
        g.drawText(phase && phase->comparing() ? "Mono A / B" : units[static_cast<size_t>(mode)],
                   heading, juce::Justification::centredRight);
    area.removeFromTop(5);
}

MasterVisualizer::ModeButton::ModeButton(size_t visual) : juce::Button(visual < modes.size() ? modes[visual] : "Off"), index(visual)
{
    setToggleable(true);
    setWantsKeyboardFocus(true);
}

void MasterVisualizer::ModeButton::paintButton(juce::Graphics& g, bool hovered, bool down)
{
    juce::Graphics::ScopedSaveState iconState(g);
    if (index == modes.size())
    {
        paintAnalysisVisualizationButton(g, *this, secondary, hovered, down, hasKeyboardFocus(false));
        g.drawEllipse(3.0f, 3.0f, 10.0f, 10.0f, 1.15f);
        g.drawLine(4.3f, 11.7f, 11.7f, 4.3f, 1.15f);
        return;
    }
    paintAnalysisVisualizationButton(g, *this, modeColours[index], hovered, down, hasKeyboardFocus(false));
    paintIcon(g);
}

void MasterVisualizer::ModeButton::line(juce::Graphics& g, std::initializer_list<juce::Point<float>> points)
{
    juce::Path path;
    path.startNewSubPath(*points.begin());
    for (auto point = points.begin() + 1; point != points.end(); ++point) path.lineTo(*point);
    g.strokePath(path, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MasterVisualizer::ModeButton::paintIcon(juce::Graphics& g) const
{
    switch (static_cast<Mode>(index))
    {
        case Mode::levels:
            for (int i = 0; i < 4; ++i)
            {
                g.fillRoundedRectangle(1.0f + i * 3.7f, 4.0f, 2.7f, 2.8f, 0.6f);
                if (i < 3) g.fillRoundedRectangle(1.0f + i * 3.7f, 9.1f, 2.7f, 2.8f, 0.6f);
            }
            break;
        case Mode::vu:
        {
            juce::Path arc;
            arc.startNewSubPath(1.2f, 10.5f);
            arc.cubicTo(3.8f, 2.1f, 12.2f, 2.1f, 14.8f, 10.5f);
            g.strokePath(arc, juce::PathStrokeType(1.25f));
            line(g, {{8, 13}, {11.4f, 7.2f}});
            g.fillEllipse(6.9f, 11.9f, 2.2f, 2.2f);
            break;
        }
        case Mode::peaks:
            line(g, {{2, 6}, {2, 3}, {14, 3}, {14, 6}});
            line(g, {{4, 13}, {8, 7}, {12, 13}});
            break;
        case Mode::spectrum:
            line(g, {{1, 13}, {5, 11}, {8, 3}, {10, 9}, {12, 6}, {15, 11}});
            break;
        case Mode::spectrogram:
            for (int x = 0; x < 4; ++x)
                for (int y = 0; y < 3; ++y)
                    if ((x + y + y / 2) % 4 != 0)
                        g.fillRoundedRectangle(1.2f + x * 3.7f, 2.5f + y * 4.2f, 2.6f, 3.0f, 0.5f);
            break;
        case Mode::scope:
            line(g, {{0.8f, 9}, {3, 9}, {5.5f, 3}, {9.3f, 13}, {12.7f, 6}, {15.2f, 6}});
            break;
        case Mode::stereoField:
            g.drawEllipse(1.5f, 1.5f, 13.0f, 13.0f, 1.0f);
            line(g, {{4, 12}, {12, 4}});
            g.fillEllipse(6.1f, 6.1f, 3.8f, 3.8f);
            break;
        case Mode::correlation:
            line(g, {{1, 8}, {15, 8}});
            line(g, {{8, 5}, {8, 11}});
            g.fillRoundedRectangle(11, 4, 2, 8, 0.8f);
            break;
        case Mode::history:
            line(g, {{1, 12}, {4, 6}, {7, 8}, {10, 3}, {14, 5}});
            line(g, {{1, 14}, {5, 11}, {8, 12}, {12, 8}, {15, 9}});
            break;
        case Mode::radial:
            g.drawEllipse(4.4f, 4.4f, 7.2f, 7.2f, 1.2f);
            for (int i = 0; i < 8; ++i)
            {
                const auto angle = juce::MathConstants<float>::twoPi * i / 8;
                const juce::Point<float> direction(std::cos(angle), std::sin(angle));
                const juce::Point<float> origin(8, 8);
                g.drawLine({origin + direction * 5.2f, origin + direction * (i % 3 == 0 ? 7.6f : 6.3f)}, 1.2f);
            }
            break;
        case Mode::loudness:
            for (int i = 0; i < 3; ++i)
                g.fillRoundedRectangle(1.5f, 3.0f + i * 4.5f, 13.0f - i * 3.5f, 2.0f, 0.5f);
            break;
        case Mode::compare:
            line(g, {{1, 12}, {4, 10}, {8, 3}, {11, 9}, {15, 11}});
            line(g, {{1, 9}, {5, 5}, {8, 9}, {12, 4}, {15, 8}});
            break;
        case Mode::stereoMap:
            line(g, {{8, 1}, {8, 15}});
            for (const auto dot : {juce::Point<float>{4, 4}, {11, 7}, {7, 12}})
                g.fillEllipse(dot.x - 1.5f, dot.y - 1.5f, 3, 3);
            break;
        case Mode::transients:
            line(g, {{1, 13}, {15, 13}});
            line(g, {{4, 13}, {4, 7}, {7, 13}, {7, 2}});
            line(g, {{11, 13}, {11, 5}, {14, 13}});
            break;
        case Mode::harmony:
            for (int i = 0; i < 4; ++i)
                g.fillRoundedRectangle((i % 2 ? 5.0f : 1.0f), 2.0f + i * 3, i == 1 ? 9.0f : 6.0f, 1.8f, 0.5f);
            break;
        case Mode::sectionLoudness:
            for (int i = 0; i < 3; ++i)
                g.fillRoundedRectangle(1.0f + i * 5, 14.0f - (i + 1) * 3.5f, 3.5f, (i + 1) * 3.5f, 0.5f);
            break;
        case Mode::tidalRibbons:
            line(g, {{1, 7}, {5, 4}, {9, 7}, {15, 4}});
            line(g, {{1, 11}, {5, 8}, {9, 11}, {15, 8}});
            break;
        case Mode::prismLattice:
            line(g, {{8, 1}, {14, 4.5f}, {14, 11.5f}, {8, 15}, {2, 11.5f}, {2, 4.5f}, {8, 1}});
            line(g, {{2, 4.5f}, {8, 8}, {14, 4.5f}});
            line(g, {{8, 8}, {8, 15}});
            break;
    }
}

bool MasterVisualizer::hasPlot() const
{
    constexpr int minLanePlot = AnalysisPanelLayout::minimumHeight - 2 * (leftPanelPadding + smallTrackFrameWidth);
    return plot.getHeight() >= (fixed ? minLanePlot : 98) && plot.getWidth() >= (fixed ? 12 : 150);
}

juce::Rectangle<int> MasterVisualizer::panelInterior() const
{
    if (headingVisible()) return sidebar::chartArea(plot);
    return plot.reduced(leftPanelPadding + smallTrackFrameWidth);
}

juce::Rectangle<int> MasterVisualizer::contentBounds() const
{
    return panelInterior().withTrimmedTop(headingVisible() ? 23 : 0);
}

juce::Rectangle<int> MasterVisualizer::comparisonBounds(juce::Rectangle<int> area)
{
    return area.reduced(3, 2).withTrimmedTop(20).withTrimmedLeft(25).withTrimmedBottom(16);
}

juce::Rectangle<int> MasterVisualizer::passageBounds(juce::Rectangle<int> area)
{
    return area.reduced(3, 2).withTrimmedTop(16).withTrimmedLeft(24).withTrimmedBottom(17);
}

juce::Rectangle<int> MasterVisualizer::sectionBounds(juce::Rectangle<int> area)
{
    return area.reduced(3, 2).withTrimmedTop(16);
}

double MasterVisualizer::xForTime(double time, juce::Rectangle<int> graph) const
{
    return graph.getX() + graph.getWidth() * ((time - visibleTime.start) / (visibleTime.end - visibleTime.start));
}

int MasterVisualizer::sectionRowCount(juce::Rectangle<int> graph) const
{
    return std::min(static_cast<int>(rendered->sections.size()), graph.getHeight() / sectionRowHeight);
}

int MasterVisualizer::sectionOffset(juce::Rectangle<int> graph) const
{
    return std::min(sectionScroll, static_cast<int>(rendered->sections.size()) - sectionRowCount(graph));
}

void MasterVisualizer::drawComparison(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto graph = comparisonBounds(area);
    if (graph.isEmpty()) return;
    const auto label = referenceName.isEmpty() ? tr("Choose comparison track…") : tr("Compare with") + "  " + referenceName;
    auto control = area.reduced(3, 2).removeFromTop(17);
    g.setColour(grid);
    g.fillRoundedRectangle(control.toFloat(), 3);
    if (control.getWidth() >= 135 && sourceName.isNotEmpty())
        caption(g, sourceName, control.removeFromLeft(static_cast<int>(control.getWidth() * 0.38f)).reduced(3, 0), cool, 10);
    caption(g, label, control.reduced(3, 0), warm, 10);
    glass(g, graph.toFloat(), cool);
    levelGrid(g, graph, graph.withX(graph.getX() - 25).withWidth(25));
    for (const int frequency : {100, 1000, 10000})
    {
        const auto x = graph.getX() + juce::roundToInt(frequencyPosition(frequency) * graph.getWidth());
        const auto text = frequency < 1000 ? juce::String(frequency) : juce::String(frequency / 1000) + "k";
        caption(g, text, juce::Rectangle<int>(24, 12).withCentre({x, graph.getBottom() + 8}), secondary, 9);
    }
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(graph);
    if (reference)
        for (size_t i = 0; i < trace.size(); ++i)
        {
            const auto shared = std::min(trace[i], (*reference)[i]);
            if (shared < -54.0f || std::abs(trace[i] - (*reference)[i]) > 18.0f) continue;
            const auto width = static_cast<float>(graph.getWidth()) / trace.size();
            const auto top = yAt(graph, shared, -90.0f);
            g.setColour(warm.withAlpha(0.20f));
            g.fillRect(graph.getX() + i * width, top, width + 0.4f, graph.getBottom() - top);
        }
    const auto drawTrace = [&](const auto& values, juce::Colour colour) {
        juce::Path line;
        for (size_t i = 0; i < values.size(); ++i)
        {
            const auto x = graph.getX() + static_cast<float>(graph.getWidth() * i) / (values.size() - 1);
            const auto y = yAt(graph, values[i], -90.0f);
            if (i == 0) line.startNewSubPath(x, y);
            else line.lineTo(x, y);
        }
        g.setColour(colour);
        g.strokePath(line, juce::PathStrokeType(1.4f));
    };
    drawTrace(trace, cool);
    if (reference) drawTrace(*reference, warm);
}

void MasterVisualizer::apply(int index, bool active, bool notify)
{
    if (fixed) return;
    const auto next = static_cast<Mode>(juce::jlimit(0, static_cast<int>(selectors.size()) - 1, index));
    if (mode != next || enabled != active)
        resetReadings();
    mode = next;
    enabled = active;
    for (size_t i = 0; i < selectors.size(); ++i)
        selectors[i]->setToggleState(i == static_cast<size_t>(mode), juce::dontSendNotification);
    power.setToggleState(!enabled, juce::dontSendNotification);
    reset.setVisible(enabled && mode == Mode::peaks);
    resized();
    repaint();
    if (notify && changed) changed(static_cast<int>(mode), enabled);
}

float MasterVisualizer::yAt(juce::Rectangle<int> area, float value, float floor)
{
    return area.getBottom() - area.getHeight() * unit(value, floor);
}

void MasterVisualizer::measure(const MasterSpectrum::Snapshot& input)
{
    peak = input.intervalPeaks;
    std::array<double, 2> energy {};
    double cross = 0;
    if (input.rate > 0)
        for (size_t i = 0; i < MasterSpectrum::frames; ++i)
        {
            const auto left = sample(input.channels[0][i]);
            const auto right = sample(input.channels[1][i]);
            cross += left * right;
            const std::array values {left, right};
            for (int channel = 0; channel < 2; ++channel)
            {
                peak[channel] = std::max(peak[channel], std::abs(values[channel]));
                energy[channel] += values[channel] * values[channel];
            }
        }
    for (int channel = 0; channel < 2; ++channel)
    {
        held[channel] = std::max(held[channel], input.intervalPeaks[channel]);
        rms[channel] = static_cast<float>(std::sqrt(energy[channel] / MasterSpectrum::frames));
        const auto reading = db(rms[channel]) + 18.0f;
        vu[channel] += (reading - vu[channel]) * (reading > vu[channel] ? 0.18f : 0.10f);
    }
    correlation = rms[0] > threshold && rms[1] > threshold
        ? static_cast<float>(std::clamp(cross / std::sqrt(energy[0] * energy[1]), -1.0, 1.0)) : 0.0f;
}
}
