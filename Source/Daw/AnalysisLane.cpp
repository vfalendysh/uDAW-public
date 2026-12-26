#include "AnalysisLane.h"
#include "SidebarLayout.h"

namespace studio
{
AnalysisLane::AnalysisLane()
{
    setUiTitle(*this, "Signal analysis");
    setInterceptsMouseClicks(true, true);
}

void AnalysisLane::setPanels(int mask)
{
    for (int i = 0; i < modeCount; ++i)
    {
        if ((mask & (1 << i)) == 0) panels[i].reset();
        else if (!panels[i])
        {
            panels[i] = std::make_unique<MasterVisualizer>(static_cast<MasterVisualizer::Mode>(i));
            panels[i]->resetReadings();
            if (configurePanel) configurePanel(*panels[i]);
            addAndMakeVisible(*panels[i]);
        }
    }
    resized();
}

bool AnalysisLane::hasPanels() const
{
    return std::any_of(panels.begin(), panels.end(), [](const auto& panel) { return panel != nullptr; });
}

void AnalysisLane::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        if (menuRequested) menuRequested();
    }
    else if (event.mods.isLeftButtonDown() && selectOwner) selectOwner();
}

void AnalysisLane::update(const MasterSpectrum::Snapshot& signal, bool running, const MasterSpectrum::Trace* sharedTrace,
            const MasterSpectrum::Detail* detail)
{
    if (!running)
    {
        if (std::exchange(active, false))
            for (const auto& panel : panels)
                if (panel) panel->pauseReadings();
        return;
    }
    active = true;
    const auto needsSpectrum = std::any_of(panels.begin(), panels.end(),
        [](const auto& panel) { return panel && panel->wantsSpectrum(); });
    const auto trace = needsSpectrum && signal.rate > 0 && !sharedTrace ? std::optional{MasterSpectrum::analyse(signal)} : std::nullopt;
    for (const auto& panel : panels)
        if (panel) panel->update(signal, sharedTrace ? sharedTrace : trace ? &*trace : nullptr, detail);
}

void AnalysisLane::clear()
{
    active = false;
    for (const auto& panel : panels)
        if (panel) panel->resetReadings();
}

void AnalysisLane::paint(juce::Graphics& g)
{
    g.setColour(grid);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
}

void AnalysisLane::resized()
{
    // The sidebar divider paints one pixel over the timeline.
    auto area = getLocalBounds().withTrimmedLeft(smallTrackFrameWidth).reduced(gap, gap + smallTrackFrameWidth);
    const auto count = std::count_if(panels.begin(), panels.end(), [](const auto& panel) { return panel != nullptr; });
    auto slots = std::max(4, static_cast<int>(count));
    for (const auto& panel : panels)
    {
        if (!panel) continue;
        panel->setBounds(area.removeFromLeft(std::max(0, (area.getWidth() - (slots - 1) * gap) / slots)));
        area.removeFromLeft(gap);
        --slots;
    }
}

juce::Rectangle<int> AnalysisLane::panelBounds(MasterVisualizer::Mode mode) const
{
    const auto& panel = panels[static_cast<size_t>(mode)];
    return panel ? panel->getBounds() : juce::Rectangle<int>{};
}

AnalysisLaneHeader::AnalysisLaneHeader()
{
    styleChannelTitle(title);
    setUiCaption(title, "Signal analysis");
    title.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title);
    addAndMakeVisible(reset);
    addAndMakeVisible(hide);
    setUiTitle(off, "Off");
    setUiTooltip(off, "Show or hide the selected analysis panels.");
    addAndMakeVisible(off);
    addAndMakeVisible(grip);
    setUiTooltip(grip, "Drag to resize signal analysis");
    for (int i = 0; i < AnalysisLane::modeCount; ++i)
    {
        auto& button = buttons[static_cast<size_t>(i)];
        button = std::make_unique<MasterVisualizer::ModeButton>(static_cast<size_t>(i));
        setUiTitle(*button, MasterVisualizer::modes[static_cast<size_t>(i)]);
        setUiTooltip(*button, MasterVisualizer::modes[static_cast<size_t>(i)]);
        button->setComponentID("analysis-mode-" + juce::String(i));
        button->onClick = [this, i] { if (changed) changed(i); };
        addAndMakeVisible(*button);
    }
}

void AnalysisLaneHeader::update(int mask, juce::Colour colour, bool paused)
{
    tint = colour;
    for (size_t i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState((mask & (1 << i)) != 0, juce::dontSendNotification);
    off.setToggleState(paused, juce::dontSendNotification);
    reset.setEnabled(mask != 0 && !paused);
    repaint();
}

void AnalysisLaneHeader::setPinned(bool value)
{
    if (std::exchange(pinned, value) != value) resized();
}

void AnalysisLaneHeader::resized()
{
    auto area = getLocalBounds();
    grip.setBounds(pinned ? area.removeFromTop(8) : area.removeFromBottom(8));
    const auto layout = sidebar::analysis(getWidth(), smallTrackIcon, static_cast<int>(buttons.size()) + 1);
    badge = layout.badge;
    hide.setBounds(layout.hide);
    reset.setBounds(layout.reset);
    title.setBounds(layout.title);
    off.setBounds(layout.selectors.at(0));
    for (size_t i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds(layout.selectors.at(static_cast<int>(i) + 1));
}

void AnalysisLaneHeader::setSmallTrackIcon(bool enabled)
{
    if (std::exchange(smallTrackIcon, enabled) == enabled) return;
    resized();
    repaint();
}

void AnalysisLaneHeader::paint(juce::Graphics& g)
{
    g.fillAll(trackLaneHeaderColour(tint));
    g.setColour(trackLaneBorderColour(tint));
    g.drawRect(getLocalBounds());
    g.setColour(tint.brighter(0.38f));
    g.fillRect(badge.getCentreX() - 1, 1, 2, badge.getY() - 1);
    drawBadgeFrame(g, badge, tint);
    const auto x = static_cast<float>(badge.getCentreX() - trackLaneBadgeSize / 2);
    const auto y = static_cast<float>(badge.getCentreY() - trackLaneBadgeSize / 2);
    juce::Path trace;
    trace.startNewSubPath(x + 4.5f, y + 17);
    trace.lineTo(x + 9, y + 15);
    trace.lineTo(x + 12, y + 7);
    trace.lineTo(x + 15, y + 14);
    trace.lineTo(x + 19.5f, y + 11);
    g.strokePath(trace, juce::PathStrokeType(1.45f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void AnalysisLaneHeader::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        if (menuRequested) menuRequested();
    }
    else if (selectOwner) selectOwner();
}

void AnalysisLaneHeader::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (scroll) scroll(wheel);
}
}
