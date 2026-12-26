#include "MixerView.h"
#include "ConsoleLayout.h"
#include "ConsoleChannel.h"
#include "SidebarLayout.h"

namespace studio
{
void paintMixerChannelFrame(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour fill, bool selected)
{
    const auto frame = bounds.toFloat().reduced(0.5f);
    if (selected)
        fill = isLightScheme() ? panel.overlaidWith(sidebar::selectionOverlay()) : fill.brighter(0.15f);
    g.setColour(fill);
    g.fillRoundedRectangle(frame, 6.0f);
    g.setColour(selected ? accent.withAlpha(0.78f) : grid);
    g.drawRoundedRectangle(frame.expanded(selected ? 0.2f : 0.0f), 6.0f, selected ? 1.4f : 1.0f);
}

namespace
{
class ConsoleFaderLook final : public juce::LookAndFeel_V4
{
public:
    int getSliderThumbRadius(juce::Slider&) override { return 18; }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto centre = x + width * 0.5f;
        const auto alpha = slider.isEnabled() ? 1.0f : 0.55f;
        // Leave the live meter visible behind the cap, as on a compact strip.
        g.setFont(juce::FontOptions(10.0f));
        for (int db = 6; db >= -36; db -= 3)
        {
            const bool major = db % 6 == 0;
            const int row = juce::roundToInt(slider.getPositionOfValue(db));
            g.setColour((db == 0 ? text : secondary).withMultipliedAlpha((major ? 1.0f : 0.55f) * alpha));
            for (const auto side : {-1, 1})
                g.drawHorizontalLine(row, centre + side * 18 - (major ? 3 : 1), centre + side * 18 + (major ? 3 : 1));
            if (width >= 76 && major && (height >= 105 || db % 12 == 0))
                g.drawText(db == 6 ? "+6" : juce::String(db), juce::roundToInt(centre) + 22, row - 6,
                           18, 12, juce::Justification::centredLeft);
        }
        FaderLook::drawFaderCap(g, {centre - 19, position - 15, 38.0f, 30.0f}, false, slider, alpha);
        for (int offset : {-10, -7, 6, 9})
        {
            const int row = juce::roundToInt(position) + offset;
            g.setColour(juce::Colours::black.withAlpha(0.32f * alpha));
            g.drawHorizontalLine(row, centre - 14, centre + 14);
            g.setColour(juce::Colours::white.withAlpha(0.26f * alpha));
            g.drawHorizontalLine(row + 1, centre - 14, centre + 14);
        }
    }
};
}

MixerView::Strip::Strip(int slot, bool fixedWidth) : index(slot)
{
    setUiCaption(balanceLabel, panControlLabel(index < 0));
    styleChannelTitle(name);
    name.setMinimumHorizontalScale(1.0f);
    badge.setInterceptsMouseClicks(false, false);
    badge.addMouseListener(this, false);
    addAndMakeVisible(badge);
    collapse.addMouseListener(this, false);
    collapse.onClick = [this] { if (changeWidth) changeWidth(true); };
    addChildComponent(collapse);
    collapse.setVisible(!fixedWidth);
    for (auto* label : {&balanceLabel, &toneLabel, &reverbLabel, &compressionLabel})
    {
        label->setFont(juce::FontOptions(10.0f));
        label->setColour(juce::Label::textColourId, secondary);
        label->setJustificationType(juce::Justification::centred);
        label->setBorderSize(juce::BorderSize<int>(0));
    }
    for (auto* label : {&name, &balanceLabel, &toneLabel, &reverbLabel, &compressionLabel})
    {
        addAndMakeVisible(*label);
        label->addMouseListener(this, false);
    }
    for (auto* label : {&toneLabel, &reverbLabel, &compressionLabel})
        setUiCaption(*label, label->getText());
    for (auto* button : buttons())
    {
        addAndMakeVisible(*button);
        button->addMouseListener(this, false);
    }
    eqButton.onClick = [this] { if (equalizer) equalizer(); };
    solo.setVisible(index >= 0);
    if (index < 0)
    {
        setUiTitle(gear, "Master settings");
        setUiTooltip(gear, "Master settings");
        setUiTitle(eqButton, "Master EQ");
        setUiTooltip(eqButton, "Expand or collapse the Master equalizer");
    }
    mute.onClick = [this] { mix.muted = !mix.muted; send(true); };
    solo.onClick = [this] { mix.solo = !mix.solo; send(true); };
    fx.onClick = [this] { mix.effectsEnabled = !mix.effectsEnabled; send(true); };
    constexpr auto rotary = juce::Slider::RotaryHorizontalVerticalDrag;
    configure(gain, "Gain", juce::Slider::LinearVertical, -36, 6, 0.1, " dB", Fader::gain);
    if (fixedWidth)
    {
        name.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        name.setBorderSize(juce::BorderSize<int>(0));
        name.setMinimumHorizontalScale(0.8f);
        for (auto* caption : {&balanceLabel, &toneLabel, &reverbLabel, &compressionLabel})
            caption->setFont(juce::FontOptions(11.0f));
        static ConsoleFaderLook consoleFader;
        gain.setLookAndFeel(&consoleFader);
        gain.setComponentID("console-gain");
    }
    configure(balance, balanceLabel.getText(), rotary, -100, 100, 1, "%", Fader::balance);
    faderLook.centreArcOnZero(balance);
    // A meter repaint should not rasterize gradients on unchanged controls.
    for (auto* knob : {&balance, &tone, &reverb, &compression}) knob->setBufferedToImage(true);
    badge.setBufferedToImage(true);
    configure(tone, toneLabel.getText(), rotary, -12, 12, 0.1, " dB", Fader::tone);
    configure(reverb, reverbLabel.getText(), rotary, 0, 100, 1, "%", Fader::reverb);
    configure(compression, compressionLabel.getText(), rotary, 0, 100, 1, "%", Fader::compression);
    if (fixedWidth)
    {
        balance.setComponentID("console-pan");
        tone.setComponentID("console-tone");
        compression.setComponentID("console-compression");
        reverb.setComponentID("console-room");
    }
    gear.onClick = [this] { if (settings) settings(); };
}

MixerView::Strip::~Strip()
{
    for (auto* slider : {&gain, &balance, &tone, &reverb, &compression})
        slider->setLookAndFeel(nullptr);
}

void MixerView::Strip::showFaders(const MixSettings& settings)
{
    mix = settings;
    if (dragging) return;
    gain.setValue(juce::Decibels::gainToDecibels(mix.gain), juce::dontSendNotification);
    balance.setValue(mix.pan * 100, juce::dontSendNotification);
    tone.setValue(mix.eq, juce::dontSendNotification);
    reverb.setValue(mix.reverb * 100, juce::dontSendNotification);
    compression.setValue(mix.compression * 100, juce::dontSendNotification);
}

void MixerView::Strip::update(const Track& track, bool taking, bool isSelected, bool faderWrite, const juce::String& groups)
{
    if (id != track.id)
    {
        levels.peaks = {};
        heldPeaks.fill({});
        trail = {};
        repaint(meter);
    }
    id = track.id;
    showFaders(track.mix);
    highlighted = isSelected;
    const auto channelName = index < 0 ? tr("Master") : track.name;
    name.setText(track.frozen ? trf("{0} (frozen)", {channelName}) : channelName, juce::dontSendNotification);
    if (groups.isNotEmpty()) name.setText(groups + " / " + name.getText(), juce::dontSendNotification);
    name.setTooltip(name.getText());
    bool automated = false;
    for (size_t lane = 0; lane < automationLaneCount; ++lane)
        automated |= !track.activeAutomation(static_cast<AutomationParameter>(lane)).empty();
    gain.setEnabled(!taking);
    setUiTooltip(gain, faderWrite ? "Move during playback to record gain automation." :
                 track.hasGainAutomation() ? "Set the level after Gain automation." : "Gain");
    balance.setEnabled(!taking && track.activeAutomation(AutomationParameter::balance).empty());
    const auto configureEffect = [&](juce::Slider& knob, AutomationParameter field) {
        const auto followsEnvelope = !track.activeAutomation(field).empty();
        const auto usesEq = field == AutomationParameter::tone && mix.graphicEq.enabled;
        const auto usesDynamics = field == AutomationParameter::compression && !mix.dynamics.usesQuickCompression();
        knob.setEnabled(!taking && !track.frozen && !usesEq && !usesDynamics && !followsEnvelope);
        knob.setTooltip(usesEq ? tr("EQ in use") :
                        usesDynamics ? tr("Set Dynamics in Track Settings") :
                        followsEnvelope ? trf("{0} automation", {knob.getTitle()}) : knob.getTitle());
    };
    configureEffect(tone, AutomationParameter::tone);
    configureEffect(reverb, AutomationParameter::reverb);
    configureEffect(compression, AutomationParameter::compression);
    mute.setToggleState(mix.muted, juce::dontSendNotification);
    solo.setToggleState(mix.solo, juce::dontSendNotification);
    mute.setEnabled(!taking);
    solo.setEnabled(!taking);
    fx.setEnabled(!taking && !track.frozen);
    gear.setEnabled(!taking);
    eqButton.setChannelEffect(mix.graphicEq.enabled, mix.effectsEnabled,
                              tr(index < 0 ? "Expand or collapse the Master equalizer" : "Open the track equalizer"));
    eqButton.setEnabled(!taking);
    juce::StringArray hint {tr("Toggle channel effects")};
    if (track.plugins.empty())
        hint.add(tr("No inserts"));
    for (const auto& slot : track.plugins)
        hint.add(slot.name + (slot.bypassed ? " (" + tr("Bypassed") + ")" :
                              !slot.live ? " (" + tr("Unloaded") + ")" : juce::String{}));
    if (automated)
        hint.add(tr("Automation active"));
    fx.setChannelEffect(mix.effectsEnabled, mix.effectsEnabled, hint.joinIntoString("\n"));
    if (index < 0)
    {
        badge.update(BusBadge::output, track.colourPreset >= 0 ? paletteColour(track.colourPreset) : masterDivider);
    }
    else
    {
        const auto trimmed = track.name.trimStart();
        const auto initial = trimmed.isEmpty() ? juce::String(index + 1) : trimmed.substring(0, 1).toUpperCase();
        badge.update(track.badge, initial, trackColour(track));
    }
    updateBadgeHint();
    repaint();
}

void MixerView::Strip::focusFromEqualizer()
{
    (compact ? static_cast<juce::Component&>(*this) : static_cast<juce::Component&>(eqButton)).grabKeyboardFocus();
}

bool MixerView::Strip::setCompact(bool enabled)
{
    if (compact == enabled) return false;
    const auto refocus = enabled ? collapse.hasKeyboardFocus(false) : hasKeyboardFocus(false);
    compact = enabled;
    for (auto* label : {&name, &balanceLabel, &toneLabel, &reverbLabel, &compressionLabel})
        label->setVisible(!compact);
    for (auto* knob : {&balance, &tone, &reverb, &compression})
        knob->setVisible(!compact);
    mute.setVisible(!compact);
    solo.setVisible(!compact && index >= 0);
    fx.setVisible(!compact);
    eqButton.setVisible(!compact);
    collapse.setVisible(!compact);
    badge.setInterceptsMouseClicks(compact, false);
    faderLook.setVerticalMeter(compact);
    gain.setDoubleClickReturnValue(!compact, 0);
    gain.setSliderSnapsToMousePosition(!compact);
    setWantsKeyboardFocus(compact);
    updateBadgeHint();
    if (refocus)
        (compact ? static_cast<juce::Component&>(*this) : static_cast<juce::Component&>(collapse)).grabKeyboardFocus();
    return true;
}

void MixerView::Strip::setLevels(const TrackLevels& updated, double now)
{
    if (updated.stereo != levels.stereo)
    {
        heldPeaks.fill({});
        trail = {};
        const auto* label = panControlLabel(updated.stereo);
        setUiCaption(balanceLabel, label);
        balance.setTitle(label);
    }
    const auto oldMarkers = peakMarkers();
    heldPeaks[0].update(meterFraction(updated.stereo ? updated.peaks[0] : updated.maximum()), now);
    if (updated.stereo) heldPeaks[1].update(meterFraction(updated.peaks[1]), now);
    const bool moving = trail.advance({meterFraction(updated.stereo ? updated.peaks[0] : updated.maximum()),
                                       meterFraction(updated.peaks[1])}, meterAppearance.effect,
                                      juce::Time::getMillisecondCounterHiRes());
    if (levels == updated && oldMarkers == peakMarkers() && !moving) return;
    levels = updated;
    repaint(meter);
}

void MixerView::Strip::paint(juce::Graphics& g)
{
    paintMixerChannelFrame(g, getLocalBounds(), index < 0 ? masterPanel : panel, highlighted);
    paintLevelGauge(g, meter, levels, LevelGaugeStyle::vertical, 1.0f, peakMarkers(), trail.positions);
    if (!badge.isVisible())
    {
        if (auto* channel = dynamic_cast<ConsoleChannel*>(getParentComponent()))
        {
            const auto box = badge.getBounds();
            drawBadgeFrame(g, box, channel->tint(), false);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawText(juce::String(index + 1).paddedLeft('0', 2), box, juce::Justification::centred);
        }
    }
    if (compact && hasKeyboardFocus(false))
    {
        // Keep the channel outline exclusively for selection. The focus mark
        // lives in the existing padding above the badge in either theme.
        g.setColour(studio::text);
        g.fillRoundedRectangle(getLocalBounds().removeFromTop(mixerPanelPadding)
            .withSizeKeepingCentre(mixerPanelPadding, 2).toFloat(), 1.0f);
    }
}

void MixerView::Strip::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
    {
        if (contextMenu) contextMenu();
    }
    else if (event.mods.isLeftButtonDown() && selected)
        selected();
}

void MixerView::Strip::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (!event.mods.isLeftButtonDown() || event.mods.isPopupMenu()) return;
    if (compact)
    {
        if (changeWidth && (event.eventComponent == this || event.eventComponent == &badge || event.eventComponent == &gain))
            changeWidth(false);
    }
    else if (changeWidth && !badge.isVisible() && (event.eventComponent == &name ||
             (event.eventComponent == this && event.y < name.getBottom())))
        changeWidth(false);
    else if (settings && (event.eventComponent == this || dynamic_cast<juce::Label*>(event.eventComponent) != nullptr))
        settings();
}

bool MixerView::Strip::keyPressed(const juce::KeyPress& key)
{
    if (compact && key.getKeyCode() == juce::KeyPress::returnKey && changeWidth)
    {
        changeWidth(false);
        return true;
    }
    return false;
}

void MixerView::Strip::resized()
{
    auto area = getLocalBounds().reduced(mixerPanelPadding);
    if (compact)
    {
        badge.setBounds(area.removeFromTop(mixerBadgeSize).withSizeKeepingCentre(mixerBadgeSize, mixerBadgeSize));
        area.removeFromTop(mixerPanelPadding);
        gear.setBounds(area.removeFromTop(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        area.removeFromTop(mixerPanelPadding);
        meter = area.withSizeKeepingCentre(20, area.getHeight()).withTrimmedBottom(frameWidth);
        constexpr int inset = FaderLook::verticalRailPixelInset;
        gain.setBounds(meter.expanded(8, inset));
        return;
    }
    if (!collapse.isVisible())
    {
        const auto* console = dynamic_cast<ConsoleChannel*>(getParentComponent());
        const bool extended = console && console->hasExtendedControls();
        const auto slim = console && console->slim();
        const auto overview = console && console->overview();
        ConsoleLayout layout(getLocalBounds(), console ? console->visibleInsertRows() : 0, extended, slim, overview);
        badge.setVisible(!slim);
        gear.setVisible(!overview);
        name.setJustificationType(slim ? juce::Justification::centred : juce::Justification::centredLeft);
        name.setFont(juce::FontOptions(slim ? 11.0f : 13.0f, juce::Font::bold));
        if (slim)
        {
            badge.setBounds(layout.header.removeFromTop(trackLaneBadgeSize).withSizeKeepingCentre(trackLaneBadgeSize, trackLaneBadgeSize));
            name.setBounds(layout.header.expanded(6, 0).withTrimmedTop(4));
        }
        else
        {
            badge.setBounds(layout.header.removeFromLeft(trackLaneBadgeSize));
            if (console && console->getHeight() < ConsoleLayout::separateReadoutHeight)
                layout.header.setHeight(12);
            name.setBounds(layout.header.withTrimmedLeft(leftPanelPadding / 2));
        }
        for (auto* slider : {&tone, &compression, &reverb}) slider->setVisible(extended);
        for (auto* label : {&toneLabel, &compressionLabel, &reverbLabel}) label->setVisible(extended);
        layout.dial(balance, balanceLabel);
        if (extended)
        {
            layout.dial(tone, toneLabel);
            layout.dial(reverb, reverbLabel);
            layout.dial(compression, compressionLabel);
        }
        int slot = 0;
        for (auto* button : buttons()) button->setBounds(layout.button(slot++));
        meter = layout.fader.withSizeKeepingCentre(24, layout.fader.getHeight());
        gain.setBounds(layout.fader.withSizeKeepingCentre(getWidth() - 2 * frameWidth, layout.fader.getHeight()));
        return;
    }
    collapse.positionIn(getLocalBounds());
    badge.setBounds(layoutMixerPanelHeading(area, name));
    name.setBounds(name.getBounds().withRight(collapse.getX() - 2));
    area.reduce(expandedControlInset - mixerPanelPadding, 0);
    auto toggles = area.removeFromTop(channelButtonSize);
    for (auto* button : buttons())
    {
        button->setBounds(toggles.removeFromLeft(channelButtonSize));
        toggles.removeFromLeft(channelButtonGap);
    }
    area.removeFromTop(mixerPanelPadding);
    constexpr int knobSize = 28, captionAnchor = 26;
    const auto knobs = area.removeFromRight(knobSize).translated(knobShift, 0);
    meter = area.removeFromLeft(20).withTrimmedBottom(frameWidth);
    constexpr int gainWidth = 41;
    const auto gainLeft = juce::roundToInt(fx.getBounds().getCentreX() - gainWidth * FaderLook::verticalRailRatio);
    const auto railInset = FaderLook::verticalRailPixelInset;
    gain.setBounds(gainLeft, meter.getY() - railInset, gainWidth, meter.getHeight() + 2 * railInset);
    // Anchor the first ring and last caption to the meter. Round each
    // position independently so a partial pixel never accumulates.
    constexpr int effectLabelHeight = 11;
    const int span = meter.getHeight() - knobSize - effectLabelHeight;
    const auto placeKnob = [&](int row, juce::Slider& knob, juce::Label& label, int labelHeight) {
        const int top = meter.getY() + (row * span + 1) / 3;
        knob.setBounds(knobs.withY(top).withHeight(knobSize));
        // Keep captions on their existing grid as the outer rings grow.
        const int captionSpan = meter.getHeight() - captionAnchor - effectLabelHeight;
        const int captionY = meter.getY() + captionAnchor + (row * captionSpan + 1) / 3;
        const auto column = knobs.withLeft(knobs.getRight() - captionAnchor);
        label.setBounds(column.withY(captionY).withHeight(labelHeight).withSizeKeepingCentre(42, labelHeight));
    };
    placeKnob(0, balance, balanceLabel, 13);
    placeKnob(1, tone, toneLabel, effectLabelHeight);
    placeKnob(2, reverb, reverbLabel, effectLabelHeight);
    placeKnob(3, compression, compressionLabel, effectLabelHeight);
}

bool MixerView::Strip::hasAlignedButtons() const
{
    if (compact)
        return !name.isVisible() && !collapse.isVisible() && !mute.isVisible() && !eqButton.isVisible() &&
               !balance.isVisible() && gain.isVisible() && badge.isVisible() && gear.isVisible() &&
               gain.getBounds().getCentreX() == meter.getCentreX() && badge.getBounds().getCentreX() == meter.getCentreX() &&
               gear.getBounds().getCentreX() == meter.getCentreX() && meter.getY() - gear.getBottom() == mixerPanelPadding &&
               getHeight() - frameWidth - meter.getBottom() == mixerPanelPadding;
    const std::array controls {&mute, &solo, &fx, &eqButton, &gear};
    constexpr auto pad = mixerPanelPadding;
    const auto gainRail = gain.getX() + gain.getWidth() * FaderLook::verticalRailRatio;
    if (badge.getBounds() != juce::Rectangle<int>(pad, pad, mixerBadgeSize, mixerBadgeSize) ||
        name.getX() - badge.getRight() != pad / 2 || name.getBounds().getCentreY() != badge.getBounds().getCentreY() ||
        collapse.getY() != getWidth() - collapse.getRight() || collapse.getWidth() != collapse.getHeight() ||
        mute.getY() - badge.getBottom() != pad || getWidth() - gear.getRight() != expandedControlInset ||
        mute.getBounds().getCentreX() != badge.getBounds().getCentreX() || meter.getCentreX() != mute.getBounds().getCentreX() ||
        solo.isVisible() != (index >= 0) || compressionLabel.getBottom() != meter.getBottom() ||
        getWidth() - frameWidth - balance.getRight() != pad || balance.getY() - gear.getBottom() != pad ||
        meter.getY() != balance.getY() || std::abs(gainRail - fx.getBounds().getCentreX()) > 0.5f ||
        meter.getWidth() != 20 || meter.getRight() > gain.getX() ||
        meter.getY() - mute.getBottom() != pad || getHeight() - frameWidth - meter.getBottom() != pad ||
        meter.getY() != gain.getY() + FaderLook::verticalRailPixelInset ||
        meter.getBottom() != gain.getBottom() - FaderLook::verticalRailPixelInset ||
        gain.getRight() > balanceLabel.getX())
        return false;
    int x = expandedControlInset;
    for (const auto* button : controls)
    {
        if (button->getBounds() != juce::Rectangle<int>(x, mute.getY(), channelButtonSize, channelButtonSize))
            return false;
        x += channelButtonSize + channelButtonGap;
    }
    return true;
}

void MixerView::Strip::updateBadgeHint()
{
    setTitle(name.getText());
    if (compact)
    {
        badge.setTooltip(name.getText());
        setTitle(tr("Expand mixer strip") + " - " + name.getText());
    }
}

void MixerView::Strip::configure(juce::Slider& slider, const juce::String& title, juce::Slider::SliderStyle style,
               double low, double high, double step, const juce::String& suffix, Fader field)
{
    slider.setTitle(title);
    slider.setLookAndFeel(&faderLook);
    slider.setSliderStyle(style);
    slider.setRange(low, high, step);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setTextValueSuffix(suffix);
    slider.setPopupDisplayEnabled(true, true, nullptr);
    slider.setDoubleClickReturnValue(true, 0);
    slider.onDragStart = [this] { dragging = true; edited = false; };
    slider.onDragEnd = [this] { dragging = false; };
    slider.onValueChange = [this, &slider, field] {
        const auto first = !dragging || !std::exchange(edited, true);
        const auto value = static_cast<float>(slider.getValue());
        if (field == Fader::gain && writeGain && writeGain(juce::Decibels::decibelsToGain(value), first))
            return;
        if (adjusted) return adjusted(field, value, first);
        TrackHeader::setMixValue(mix, field, value);
        send(first);
    };
    slider.addMouseListener(this, false);
    addAndMakeVisible(slider);
}
}
