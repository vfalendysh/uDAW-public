#include "TimelineControls.h"
#include "SidebarLayout.h"
#include "SettingsSliderRail.h"

namespace studio
{
namespace
{
constexpr int headerGap = leftPanelPadding / 2;
constexpr int thumbWidth = 13, thumbHeight = 12;
constexpr int indicatorHeight = thumbHeight;
constexpr int rowPitch = thumbHeight + leftPanelPadding;

void alignTrackTitle(juce::Label& name, juce::Rectangle<int> title)
{
    // Fitted titles drop the normal one-pixel leading bearing.
    if (juce::GlyphArrangement::getStringWidthInt(name.getFont(), name.getText()) <= title.getWidth())
        title.setLeft(title.getX() - 1);
    name.setBounds(title);
}

int headerSliderRight(int width)
{
    return width - laneFrameInset - primaryBadgeSize - leftPanelPadding + faderInset;
}
}

// The meter adds one row to Compact. A track adds an Input row to Master.
const int superCompactTrackHeight = thumbHeight + 2 * (smallTrackFrameWidth + headerGap);
const int compactTrackHeight = 2 * laneFrameInset + channelButtonSize + rowPitch;
const int collapsedTrackHeight = compactTrackHeight + rowPitch;
const int minimumExpandedTrackHeight = 219;
const int minimumInsertRackTrackHeight = minimumExpandedTrackHeight + rowPitch;
const int defaultExpandedTrackHeight = minimumInsertRackTrackHeight;
const int maximumTrackHeight = 304;

bool TrackHeader::isCompact() const { return getHeight() < collapsedTrackHeight; }

juce::Rectangle<int> TrackHeader::gaugeBounds() const
{
    if (usesTrackLayout()) return levelGauge;
    if (embeddedSettings && levels.stereo) return levelGauge.expanded(0, 2);
    return !isCompact() && levels.stereo ? levelGauge.withHeight(levelGauge.getHeight() + 4) : levelGauge;
}

int TrackHeader::HeaderFaderLook::getSliderThumbRadius(juce::Slider&)
{
    return faderInset;
}

void TrackHeader::HeaderFaderLook::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
    float position, float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto centre = y + height / 2;
    const auto opacity = slider.isEnabled() ? 1.0f : 0.55f;
    // Compact gain has a live level meter in place of the rail.
    const auto* row = dynamic_cast<TrackHeader*>(slider.getParentComponent());
    if (row && !row->isCompact())
        paintFaderRail(g, {static_cast<float>(x), centre - horizontalFaderRailHeight * 0.5f,
                           static_cast<float>(width), horizontalFaderRailHeight}, opacity);
    // Include the outline in the cap size. Keep the shadow out of the row gap.
    const juce::Rectangle<int> thumb(juce::roundToInt(position) - thumbWidth / 2, centre - thumbHeight / 2,
                                     thumbWidth, thumbHeight);
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(thumb);
    FaderLook::drawFaderCap(g, thumb.toFloat().reduced(0.5f), true, slider, opacity);
}

void TrackInsertPanel::paint(juce::Graphics& g)
{
    if (list.getHeight() == 0) return;
    const auto frame = getLocalBounds().withTop(add.getBottom() + channelButtonGap).toFloat().reduced(0.5f);
    g.setColour(background);
    g.fillRoundedRectangle(frame, 3.0f);
    g.setColour(grid);
    g.drawRoundedRectangle(frame, 3.0f, 1.0f);
}

void TrackInsertPanel::resized()
{
    const auto* track = dynamic_cast<TrackHeader*>(getParentComponent());
    const bool large = consoleLayout || (track && track->usesTrackLayout());
    auto area = getLocalBounds();
    auto header = area.removeFromTop(large ? channelButtonSize : trackCaptionRowHeight);
    if (large)
        add.setBounds(header.removeFromRight(channelButtonSize));
    else
        add.setBounds(header.removeFromRight(18).withSizeKeepingCentre(16, std::min(16, header.getHeight())));
    title.setBounds(header);
    // One pixel below Add, one frame stroke, then one pixel above the first row.
    area.setTop(add.getBottom() + channelButtonGap);
    list.setBounds(area.reduced(1).withTrimmedTop(channelButtonGap));
    empty.setBounds(list.getBounds().withTrimmedLeft(headerGap).removeFromTop(list.getRowHeight()));
}

void TrackHeader::layoutSettings()
{
    using Grid = SettingsGrid;
    static SettingsFaderLook settingsLook;
    for (auto* fader : {&gain, &tone, &reverb, &compression})
        if (&fader->getLookAndFeel() != &settingsLook)
        {
            fader->setLookAndFeel(&settingsLook);
            SettingsFaderLook::enableValueEntry(*fader);
        }
    auto rows = getLocalBounds();
    auto identity = Grid::fieldBounds(Grid::nextRow(rows), settingsNameLabel);
    const auto balanceArea = identity.removeFromRight(trackBadgeSize + 2 * panLabelOverhang);
    pan.setBounds(balanceArea.withSizeKeepingCentre(trackBadgeSize, trackBadgeSize).withY(balanceArea.getY()));
    panLabel.setBounds(balanceArea.withY(pan.getBottom() + 2).withHeight(15));
    identity.removeFromRight(Grid::padding);
    badge = identity.removeFromLeft(Grid::rowHeight);
    badgeButton.setBounds(badge);
    identity.removeFromLeft(Grid::padding);
    name.setBounds(identity);

    auto actions = Grid::fieldBounds(Grid::nextRow(rows), settingsActionsLabel);
    for (auto* button : {&mute, &solo, &arm, &monitor, &fx, &equalizer})
        if (button->isVisible())
        {
            button->setBounds(actions.removeFromLeft(Grid::rowHeight));
            actions.removeFromLeft(channelButtonGap);
        }

    const auto place = [&](juce::Label& label, juce::Slider& control) {
        control.setBounds(Grid::fieldBounds(Grid::nextRow(rows), label).withTrimmedRight(SettingsFaderLook::actionColumn));
    };
    place(gainLabel, gain);
    const auto meter = Grid::fieldBounds(Grid::nextRow(rows), settingsMeterLabel)
                           .withRight(gain.getX() + juce::roundToInt(gain.getPositionOfValue(gain.getMaximum())));
    levelGauge = meter.withSizeKeepingCentre(meter.getWidth(), meterHeight);
    place(toneLabel, tone);
    place(reverbLabel, reverb);
    auto dynamics = Grid::fieldBounds(Grid::nextRow(rows), compressionLabel);
    dynamicsShortcut.setBounds(dynamics.removeFromRight(Grid::rowHeight));
    dynamics.removeFromRight(Grid::padding);
    compression.setBounds(dynamics);
    compressionModeLabel.setBounds(dynamics);
    inputLabel.setVisible(index >= 0);
    source.setVisible(index >= 0);
    if (index >= 0)
        source.setBounds(Grid::fieldBounds(Grid::nextRow(rows), inputLabel));
}

void TrackHeader::layoutInstrumentButtons(juce::Rectangle<int>& row)
{
    for (auto* button : {&instrumentEdit, &instrumentSelect})
    {
        if (!button->isVisible()) continue;
        const auto bounds = row.removeFromRight(channelButtonSize);
        button->setBounds(bounds.withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        row.removeFromRight(channelButtonGap);
    }
}

void TrackHeader::layoutCompactMeter()
{
    const auto rail = gainRail();
    levelGauge = rail.withSizeKeepingCentre(rail.getWidth(), 6);
}

juce::Rectangle<int> TrackHeader::gainRail() const
{
    return gain.getBounds().reduced(faderInset, 0);
}

juce::Rectangle<int> TrackHeader::channelBounds() const
{
    if (!isCompact())
        return getLocalBounds().reduced(leftPanelPadding);
    const auto area = getLocalBounds().reduced(leftPanelPadding, 0);
    const auto centred = area.withSizeKeepingCentre(area.getWidth(), std::min(trackBadgeSize, area.getHeight()));
    return centred.withY(std::min(centred.getY(), leftPanelPadding));
}

void TrackHeader::paint(juce::Graphics& g)
{
    if (!embeddedSettings)
    {
        // Composite the selection behind text, FX faces, faders and the meter.
        // Preserve the distinct unselected Master background.
        const auto fill = showSelection && showSelection(index)
            ? panel.overlaidWith(sidebar::selectionOverlay())
            : index < 0 ? masterPanel : panel;
        g.fillAll(fill);
        g.setColour(grid);
        g.drawRect(getLocalBounds());
        if (childLaneAttached)
        {
            const int top = badgeButton.isVisible() ? badge.getBottom() : getHeight() - 4;
            if (badgeButton.isVisible())
            {
                g.setColour(tint.brighter(0.38f));
                g.fillRect(badge.getCentreX() - 1, top, 2, getHeight() - top - 1);
            }
            else
                drawTrackLaneLink(g, tint, top, getHeight(), smallTrackIcon);
        }
        if (index < 0)
        {
            drawMasterLaneDividers(g, getLocalBounds(), smallTrackIcon);
        }
    }
    else
    {
        const auto field = name.getBounds().toFloat().reduced(0.5f);
        g.setColour(background);
        g.fillRoundedRectangle(field, 4.0f);
        g.setColour(name.hasKeyboardFocus(true) ? accent : grid.brighter(0.15f));
        g.drawRoundedRectangle(field, 4.0f, 1.0f);
    }
    paintLevelGauge(g, gaugeBounds(), levels,
                    isCompact() ? LevelGaugeStyle::compact : LevelGaugeStyle::horizontal,
                    gain.isEnabled() ? 1.0f : 0.55f, {}, trail.positions);
    if (isSuperCompact())
    {
        const auto circleDiameter = static_cast<float>(trackBadgeSize - 1);
        const auto rail = pan.getBounds().toFloat().withSizeKeepingCentre(circleDiameter, horizontalFaderRailHeight);
        paintFaderRail(g, rail, pan.isEnabled() ? 1.0f : 0.55f);
    }
}

void TrackHeader::layoutSuperCompact()
{
    auto row = getLocalBounds().reduced(laneFrameInset, 0);
    row = row.withSizeKeepingCentre(row.getWidth(), compactFaderHeight);
    pan.setBounds(row.withRight(getWidth() - leftPanelPadding).removeFromRight(trackBadgeSize).expanded(superCompactPanPadding, 0));

    // The title occupies the badge column. Keep Gain aligned with the taller views.
    auto title = row.withRight(trackLaneTitleX(smallTrackIcon) + channelLabelWidth - folderIndent);
    gain.setBounds(row.withLeft(title.getRight()).withRight(headerSliderRight(getWidth())));
    if (instrumentSelect.isVisible())
        layoutInstrumentButtons(title);
    else
        title.setRight(gainRail().getX() - leftPanelPadding);
    alignTrackTitle(name, title.withSizeKeepingCentre(title.getWidth(), trackCaptionRowHeight));
    layoutCompactMeter();
}

void TrackHeader::resized()
{
    if (embeddedSettings)
    {
        layoutSettings();
        return;
    }
    if (isSuperCompact())
    {
        if (!std::exchange(superCompactLayout, true))
        {
            for (auto* child : getChildren())
                if (child != &instrumentSelect && child != &instrumentEdit)
                    child->setVisible(child == &name || child == &gain || child == &pan);
            gain.setLookAndFeel(&headerFaders.get());
            pan.setLookAndFeel(&headerFaders.get());
            pan.setSliderStyle(juce::Slider::LinearHorizontal);
        }
        badgeButton.setVisible(false);
        layoutSuperCompact();
        return;
    }
    if (std::exchange(superCompactLayout, false))
    {
        pan.setLookAndFeel(&faderLook);
        pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        for (auto* child : std::array<juce::Component*, 10>{&badgeButton, &name, &mute, &fx, &equalizer,
                                                          &settings, &gain, &gainLabel, &pan, &resizeGrip})
            child->setVisible(true);
        solo.setVisible(index >= 0);
        arm.setVisible(index >= 0);
        monitor.setVisible(index >= 0 && showMonitor);
    }
    const auto compact = isCompact();
    // A 2 px grip centred in an odd box rounds toward the top. Mirror the
    // bottom grip's one clear pixel at the top of Compact Master.
    const auto gripHeight = compact ? (index < 0 ? 6 : 5) : 8;
    if (resizeGrip.isVisible())
        resizeGrip.setBounds(index < 0 ? getLocalBounds().removeFromTop(gripHeight) : getLocalBounds().removeFromBottom(gripHeight));
    const bool lane = usesTrackLayout();
    // These captions extend across the blank space up to each fader. Let the
    // header handle selection, drag and context clicks over the whole caption.
    if (lane)
        for (auto* caption : {&gainLabel, &panLabel, &toneLabel, &reverbLabel, &compressionLabel, &inputLabel})
            caption->setInterceptsMouseClicks(false, false);
    for (auto* slider : {&gain, &tone, &reverb, &compression})
    {
        juce::LookAndFeel* style = compact && slider == &gain ? &compactGainLook : &faderLook;
        if (lane) style = &headerFaders.get();
        if (&slider->getLookAndFeel() != style) slider->setLookAndFeel(style);
    }
    // Only the badge changes size. All other offsets use the same frame edges.
    auto area = lane ? getLocalBounds().reduced(laneFrameInset, 0)
                                       .withTrimmedTop(laneFrameInset).withTrimmedBottom(compact ? 0 : laneFrameInset)
                     : channelBounds();
    const int iconSize = lane ? (smallTrackIcon ? trackLaneBadgeSize : primaryBadgeSize) : trackBadgeSize;
    badge = area.removeFromLeft(iconSize).removeFromTop(iconSize);
    badgeButton.setBounds(badge);
    const int dialSize = lane ? primaryBadgeSize : trackBadgeSize;
    const auto right = area.removeFromRight(dialSize).removeFromTop(dialSize);
    pan.setBounds(right);
    panLabel.setBounds(right.getX() - panLabelOverhang, pan.getBottom() + (lane ? leftPanelPadding : 2),
                       dialSize + 2 * panLabelOverhang, lane ? indicatorHeight : 15);
    panLabel.setVisible(panLabel.getBottom() <= area.getBottom());
    area = area.reduced(leftPanelPadding, 0);
    auto title = area.removeFromTop(lane || compact ? channelButtonSize : channelTitleHeight);
    for (auto* button : { &settings, &equalizer, &fx, &monitor, &arm, &solo, &mute })
    {
        if (!button->isVisible())
            continue;
        button->setBounds(title.removeFromRight(channelButtonSize).removeFromTop(channelButtonSize));
        title.removeFromRight(channelButtonGap);
    }
    layoutInstrumentButtons(title);
    title.removeFromRight(6);
    takeStack.setVisible(takeCount > 0 && title.getWidth() >= 32);
    if (takeStack.isVisible())
    {
        const auto wide = title.getWidth() >= 120;
        const auto number = juce::String(takeCount);
        takeStack.setButtonText(wide ? (takeCount == 1 ? tr("1 take") : trf("{0} takes", {number})) : number);
        takeStack.setBounds(title.removeFromRight(wide ? 62 : 22).withHeight(channelButtonSize));
        title.removeFromRight(4);
    }
    if (lane) alignTrackTitle(name, title);
    else name.setBounds(title);
    // Indent the badge and name only. Preserve the shared control columns.
    if (lane && folderIndent > 0) area.setLeft(area.getX() - folderIndent);
    // Measure the gaps from the painted cap while preserving the full hit area.
    constexpr int thumbMargin = (trackCaptionRowHeight - thumbHeight) / 2;
    area.removeFromTop(lane ? leftPanelPadding - thumbMargin : compact ? 1 : gainGap);
    const auto place = [&](juce::Label& label, juce::Slider& slider, int height) {
        auto line = area.removeFromTop(height);
        auto caption = line.removeFromLeft(channelLabelWidth);
        // The 36 px badge extends into the Gain row. Start its label at
        // the indented name without shortening the fader.
        if (folderIndent > 0 && &label == &gainLabel)
            caption.removeFromLeft(folderIndent);
        label.setBounds(caption);
        const int end = lane ? headerSliderRight(getWidth()) : std::min(right.getX(), line.getRight() + faderInset);
        slider.setBounds(line.withRight(end));
    };
    place(gainLabel, gain, lane ? trackCaptionRowHeight : compact ? compactFaderHeight : expandedGainHeight);
    const auto rail = gainRail();
    if (compact)
        layoutCompactMeter();
    else
    {
        area.removeFromTop(lane ? leftPanelPadding - thumbMargin : meterGap);
        const auto gaugeRow = area.removeFromTop(lane ? indicatorHeight : meterHeight);
        levelGauge = {rail.getX(), gaugeRow.getY(), rail.getWidth(), gaugeRow.getHeight()};
    }
    bool room = !compact;
    const int rowHeight = insertPanel ? trackCaptionRowHeight : effectRowHeight;
    const auto optionalFader = [&](juce::Label& label, juce::Slider& slider, int gap) {
        room = room && area.getHeight() >= gap + rowHeight;
        label.setVisible(room);
        slider.setVisible(room);
        if (room)
        {
            area.removeFromTop(gap);
            place(label, slider, rowHeight);
        }
    };
    constexpr int betweenThumbs = rowPitch - trackCaptionRowHeight;
    optionalFader(toneLabel, tone, lane ? leftPanelPadding - thumbMargin : gaugeToToneGap);
    optionalFader(reverbLabel, reverb, lane ? betweenThumbs : trackEffectGap);
    optionalFader(compressionLabel, compression, lane ? betweenThumbs : trackEffectGap);
    const int inputHeight = insertPanel ? trackCaptionRowHeight : inputRowHeight;
    const int inputGap = lane ? betweenThumbs : trackEffectGap;
    const bool showInput = index >= 0 && room && area.getHeight() >= inputGap + inputHeight;
    inputLabel.setVisible(showInput);
    source.setVisible(showInput);
    if (showInput)
    {
        area.removeFromTop(inputGap);
        auto row = area.removeFromTop(inputHeight);
        inputLabel.setBounds(row.removeFromLeft(channelLabelWidth));
        source.setBounds(row.withX(rail.getX()).withRight(rail.getRight()));
    }
    if (insertPanel)
    {
        insertPanel->setVisible(getHeight() >= (index < 0 ? minimumExpandedTrackHeight : minimumInsertRackTrackHeight));
        if (insertPanel->isVisible())
        {
            // The Inserts heading is two pixels taller than a caption row.
            constexpr int gap = rowPitch - (trackCaptionRowHeight + channelButtonSize) / 2;
            insertPanel->setBounds(area.withTop(area.getY() + gap).withBottom(getHeight() - laneFrameInset)
                                       .withRight(right.getRight()));
        }
    }
}
}
