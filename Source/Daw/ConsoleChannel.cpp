#include "ConsoleChannel.h"
#include "ConsoleLayout.h"

namespace studio
{
void ConsoleChannel::SlotButton::paintButton(juce::Graphics& g, bool hovered, bool pressed)
{
    const auto bounds = getLocalBounds();
    if (getButtonText().isEmpty())
        TrackIcon::draw(g, bounds, TrackIcon::Kind::add, false, isEnabled(), hovered, pressed);
    else
    {
        const bool rack = getComponentID() == "console-inserts";
        auto fill = rack ? panel.brighter(0.18f) : background;
        if (hovered || pressed) fill = fill.interpolatedWith(accent, pressed ? 0.4f : 0.23f);
        g.setColour(fill);
        g.fillRoundedRectangle(bounds.toFloat(), 3);
        g.setColour((dimmed ? secondary : studio::text).withMultipliedAlpha(isEnabled() ? 1.0f : 0.55f));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(getButtonText(), bounds.reduced(rack ? 0 : 3, 0),
                   rack ? juce::Justification::centred : juce::Justification::centredLeft);
    }
    if (hasKeyboardFocus(false))
    {
        g.setColour(accent);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.75f), 3, 1.5f);
    }
}

void ConsoleChannel::SendLook::drawLinearSlider(juce::Graphics& g, int, int, int, int, float, float, float,
                                                juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto bounds = slider.getLocalBounds();
    const float fraction = static_cast<float>(slider.valueToProportionOfLength(slider.getValue()));
    const auto opacity = slider.isEnabled() ? 1.0f : 0.5f;
    g.setColour(background.withMultipliedAlpha(opacity));
    g.fillRoundedRectangle(bounds.toFloat(), 3);
    auto rail = bounds.reduced(3, 2).removeFromBottom(3).toFloat();
    g.setColour(grid);
    g.fillRoundedRectangle(rail, 1.5f);
    g.setColour(accent.withMultipliedAlpha(opacity));
    if (fraction > 0) g.fillRoundedRectangle(rail.withWidth(rail.getWidth() * fraction), 1.5f);
    g.setColour(text.withMultipliedAlpha(opacity));
    g.setFont(juce::FontOptions(11.0f));
    auto caption = slider.getTitle();
    if (const auto* owner = dynamic_cast<ConsoleChannel*>(slider.getParentComponent()); owner && owner->slim())
        caption = slider.getComponentID() == "console-delay" ? tr("Delay") : tr("Reverb");
    g.drawFittedText(caption, bounds.reduced(2, 0).withTrimmedBottom(4),
                     juce::Justification::centred, 1, 0.75f);
}

ConsoleChannel::ConsoleChannel(int channel, MixerView& source)
    : index(channel), mixer(source), strip(channel, true)
{
    setComponentID("console-channel-" + juce::String(index));
    strip.changed = [this](const MixSettings& mix, bool first) { mixer.changed(index, mix, first); };
    if (mixer.adjusted)
        strip.adjusted = [this](MixSettings::Fader field, float value, bool first) {
            mixer.adjusted(index, field, value, first);
        };
    strip.writeGain = [this](float gain, bool first) { return mixer.writeGain(index, gain, first); };
    strip.selected = [this] { mixer.channelSelected(index); };
    strip.equalizer = [this] { openEq(index); };
    strip.settings = [this] { openSettings(index); };
    strip.contextMenu = [this] { mixer.channelSelected(index); mixer.contextMenu(index); };
    strip.changeWidth = [this](bool) { if (slim() && expand) expand(index); };
    strip.setComponentID("console-strip");
    addAndMakeVisible(strip);
    shortLevel.setFont(juce::FontOptions(11.0f));
    shortLevel.setJustificationType(juce::Justification::centredLeft);
    shortLevel.setBorderSize(juce::BorderSize<int>(0));
    shortLevel.setInterceptsMouseClicks(false, false);
    addChildComponent(shortLevel);
    inserts.setSize(280, 6 * 21 + 24);
    slotScroll.setComponentID("console-slot-scroll");
    setUiTitle(slotScroll, "Inserts");
    slotScroll.setSingleStepSize(1);
    slotScroll.addListener(this);
    addChildComponent(slotScroll);
    addAndMakeVisible(rackButton);
    rackButton.setComponentID("console-inserts");
    setUiTitle(rackButton, "Inserts");
    setUiTooltip(rackButton, "VST3 inserts");
    rackButton.setButtonText("...");
    rackButton.onClick = [this] {
        mixer.channelSelected(index);
        rackBox.reset();
        rackBox = std::make_unique<juce::CallOutBox>(inserts, rackButton.getScreenBounds(), nullptr);
        rackBox->setDismissalMouseClicksAreAlwaysConsumed(true);
        rackBox->enterModalState(true, nullptr, false);
    };
    styleButton(destination);
    destination.setComponentID("console-output");
    destination.onClick = [this] { mixer.channelSelected(index); chooseOutput(index, destination); };
    addAndMakeVisible(destination);
    configure(verb, index < 0 ? "Reverb return" : "Reverb send", false);
    configure(delay, index < 0 ? "Delay return" : "Delay send", true);
}

// Keep existing buttons alive through synchronous edits, even when the chain shrinks.
void ConsoleChannel::ensureRows(int count)
{
    while (static_cast<int>(rows.size()) < count)
    {
        const auto i = static_cast<int>(rows.size());
        auto& row = rows.emplace_back();
        row.name.setComponentID("console-slot-" + juce::String(i));
        row.bypass.setComponentID("console-bypass-" + juce::String(i));
        row.name.onClick = [this, i] {
            mixer.channelSelected(index);
            auto& target = rows[static_cast<size_t>(i)];
            if (!target.occupied) addInsert(index, target.name);
            else inserts.list.requested(i, target.action);
        };
        row.bypass.onClick = [this, i] {
            mixer.channelSelected(index);
            inserts.list.requested(i, InsertAction::bypass);
        };
        addChildComponent(row.name);
        addChildComponent(row.bypass);
    }
}

ConsoleChannel::~ConsoleChannel()
{
    slotScroll.removeListener(this);
    verb.setLookAndFeel(nullptr);
    delay.setLookAndFeel(nullptr);
}

void ConsoleChannel::configure(ValueHintSlider& knob, const char* label, bool echo)
{
    knob.setComponentID(echo ? "console-delay" : "console-reverb");
    setUiTitle(knob, label);
    setUiTooltip(knob, label);
    knob.setLookAndFeel(&look);
    knob.setSliderStyle(juce::Slider::LinearHorizontal);
    knob.setRange(0, 100, 1);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    knob.setTextValueSuffix("%");
    knob.setPopupDisplayEnabled(true, true, nullptr);
    knob.setDoubleClickReturnValue(true, index < 0 ? 100 : 0);
    knob.onDragStart = [this] {
        mixer.channelSelected(index);
        draggingSend = true;
        editedSend = false;
    };
    knob.onDragEnd = [this] { draggingSend = false; };
    knob.onValueChange = [this, &knob, echo] {
        const bool first = !draggingSend || !std::exchange(editedSend, true);
        sendLevel(index, echo, static_cast<float>(knob.getValue() / 100.0), first);
    };
    addAndMakeVisible(knob);
}

void ConsoleChannel::update(const Track& track, const Arrangement& project, bool recording,
                            bool current, bool writing)
{
    channelColour = index < 0 ? masterDivider : trackColour(track);
    const bool newOwner = strip.trackId() != track.id;
    strip.update(track, recording, current, writing && index >= 0,
                 index < 0 ? juce::String{} : vcaMembership(project.vcaGroups, track.id));
    const auto& mix = track.mix;
    const bool editable = !recording && !track.frozen;
    inserts.update(track, editable);
    const bool countChanged = occupiedRows != track.plugins.size();
    occupiedRows = track.plugins.size();
    if (newOwner) firstRow = 0;
    const bool initial = rows.empty();
    ensureRows(std::clamp(static_cast<int>(occupiedRows) + 1, 2, PluginRuntime::maxSlots));
    for (size_t i = 0; i < rows.size(); ++i)
    {
        auto& row = rows[i];
        row.occupied = i < occupiedRows;

        if (i > occupiedRows) continue;
        row.name.setEnabled(editable && (row.occupied || inserts.add.isEnabled()));
        if (row.occupied)
        {
            const auto& slot = track.plugins[i];
            const auto fullName = insertDisplayName(slot);
            const auto shortName = fullName.startsWithIgnoreCase("uDAW ") ? fullName.substring(5) : fullName;
            row.name.setButtonText(shortName.isEmpty() ? tr("Inserts") : shortName);
            row.name.setTitle(fullName);
            row.action = slot.live ? InsertAction::edit : InsertAction::load;
            row.name.setTooltip(fullName + "  " + tr(slot.live ? "Edit..." : "Load") + "  " + insertSignalStatus(mix, slot));
            const bool dim = slot.bypassed || !mix.effectsEnabled;
            if (std::exchange(row.name.dimmed, dim) != dim) row.name.repaint();
            row.bypass.setEnabled(editable);
            row.bypass.setToggleState(slot.bypassed, juce::dontSendNotification);
            const auto hint = tr(slot.bypassed ? "Enable insert" : "Bypass insert") + "  " + fullName;
            row.bypass.setTitle(hint);
            row.bypass.setTooltip(hint);
        }
        else
        {
            row.name.setButtonText({});
            setUiTitle(row.name, "Add insert");
            setUiTooltip(row.name, "Add VST3 insert");
        }
    }
    if (newOwner || countChanged || initial) layoutSlots();
    verb.setValue(100.0 * (index < 0 ? mix.sharedReverbReturn : mix.sharedReverbSend), juce::dontSendNotification);
    delay.setValue(100.0 * (index < 0 ? mix.sharedDelayReturn : mix.sharedDelaySend), juce::dontSendNotification);
    verb.setEnabled(!recording && !track.frozen);
    delay.setEnabled(!recording && !track.frozen);
    auto output = index < 0 ? tr("Output control...") : tr("Master");
    if (index >= 0 && !track.outputGroup.isNull())
        for (const auto& group : project.tracks)
            if (group.id == track.outputGroup && group.isGroup) { output = group.name; break; }
    destination.setButtonText(index < 0 ? tr("Output") : output);
    destination.setTitle(index < 0 ? output : tr("Output to") + " " + output);
    destination.setTooltip(destination.getTitle());
    destination.setEnabled(!recording && !track.isGroup);
    level = juce::Decibels::toString(juce::Decibels::gainToDecibels(mix.gain), 1);
    shortLevel.setText(level, juce::dontSendNotification);
    shortLevel.setColour(juce::Label::textColourId, secondary);
    repaint();
}

void ConsoleChannel::mouseDown(const juce::MouseEvent&)
{
    mixer.channelSelected(index);
}

void ConsoleChannel::setSections(bool insertsVisible, bool extended, ConsoleMode mode)
{
    if (index < 0) mode = ConsoleMode::normal;
    if (mode == ConsoleMode::overview) insertsVisible = extended = false;
    if (showSlots == insertsVisible && extendedControls == extended && presentation == mode) return;
    presentation = mode;
    showSlots = insertsVisible;
    extendedControls = extended;
    resized();
    strip.resized();
    strip.repaint();
}

void ConsoleChannel::layoutSlots()
{
    const int total = std::min(static_cast<int>(occupiedRows) + 1, PluginRuntime::maxSlots);
    auto area = slotArea;
    const bool scrollable = reservedRows > 0 && total > reservedRows;
    if (reservedRows > 0) firstRow = std::clamp(firstRow, 0, std::max(0, total - reservedRows));
    if (scrollable)
    {
        // JUCE suppresses both drawing and dragging below 32 px plus the
        // minimum thumb height. Fit its full interactive range into short lists.
        const auto bar = area.removeFromRight(8);
        const int length = std::max(bar.getHeight(), 32 + 2 * bar.getWidth());
        slotScroll.setBounds(bar.withHeight(length));
        slotScroll.setTransform(juce::AffineTransform::scale(1.0f, static_cast<float>(bar.getHeight()) / length,
                                                             0.0f, static_cast<float>(bar.getY())));
        area.removeFromRight(channelButtonGap);
        slotScroll.setRangeLimits(0, total, juce::dontSendNotification);
        slotScroll.setCurrentRange(firstRow, reservedRows, juce::dontSendNotification);
    }
    slotScroll.setVisible(scrollable);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        const bool visible = i >= firstRow && i < firstRow + reservedRows && i < total;
        row.name.setVisible(visible);
        row.bypass.setVisible(visible && row.occupied && !slim());
        if (!visible) continue;
        auto bounds = area.removeFromTop(channelButtonSize);
        if (row.bypass.isVisible())
        {
            row.bypass.setBounds(bounds.removeFromRight(channelButtonSize));
            bounds.removeFromRight(channelButtonGap);
        }
        row.name.setBounds(bounds);
        area.removeFromTop(channelButtonGap);
    }
}

void ConsoleChannel::scrollBarMoved(juce::ScrollBar*, double start)
{
    if (!slotScroll.isVisible()) return;
    const auto next = juce::roundToInt(start);
    if (std::exchange(firstRow, next) != next) layoutSlots();
}

void ConsoleChannel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (slotScroll.isVisible() && slotArea.contains(e.getPosition()) && std::abs(wheel.deltaY) > std::abs(wheel.deltaX))
    {
        slotScroll.mouseWheelMove(e.getEventRelativeTo(&slotScroll), wheel);
        return;
    }
    juce::Component::mouseWheelMove(e, wheel);
}

bool ConsoleChannel::keyPressed(const juce::KeyPress& key)
{
    if (!slotScroll.isVisible() || key.getModifiers().isAnyModifierKeyDown()) return false;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
    {
        auto& row = rows[static_cast<size_t>(i)];
        const bool power = row.bypass.hasKeyboardFocus(false);
        if (!power && !row.name.hasKeyboardFocus(false)) continue;
        int next = i;
        if (key == juce::KeyPress::upKey) --next;
        else if (key == juce::KeyPress::downKey) ++next;
        else if (key == juce::KeyPress::homeKey) next = 0;
        else if (key == juce::KeyPress::endKey) next = PluginRuntime::maxSlots - 1;
        else return false;
        next = std::clamp(next, 0, std::min(static_cast<int>(occupiedRows), PluginRuntime::maxSlots - 1));
        firstRow = std::clamp(firstRow, next - reservedRows + 1, next);
        layoutSlots();
        auto& target = rows[static_cast<size_t>(next)];
        if (power && target.occupied) target.bypass.grabKeyboardFocus();
        else target.name.grabKeyboardFocus();
        return true;
    }
    return false;
}

void ConsoleChannel::resized()
{
    constexpr auto gap = leftPanelPadding;
    auto area = getLocalBounds();
    const auto compact = getHeight() < ConsoleLayout::separateReadoutHeight && !overview();
    shortLevel.setVisible(compact && !slim());
    tile = compact ? juce::Rectangle<int>{} : area.removeFromBottom(24);
    if (!compact) area.removeFromBottom(gap);
    const auto extra = slim() ? ConsoleLayout::stackedHeader - trackLaneBadgeSize + ConsoleLayout::buttonPitch : 0;
    // A short narrow strip still exposes the rack through its ellipsis.
    const bool rackOnly = slim() && extendedControls && area.getHeight() < 548;
    reservedRows = showSlots && !rackOnly ? ConsoleLayout::insertCapacity(area.getHeight() - extra, extendedControls) : 0;
    strip.setBounds(area);
    const ConsoleLayout layout(area, reservedRows, extendedControls, slim(), overview());
    destination.setVisible(!overview());
    verb.setVisible(!overview());
    delay.setVisible(!overview());
    rackButton.setVisible(!overview());
    shortLevel.setBounds(layout.header.withTrimmedLeft(trackLaneBadgeSize + gap / 2).withTrimmedTop(12));
    destination.setBounds(layout.route);
    slotArea = layout.slots;
    layoutSlots();
    verb.setBounds(layout.sends.withHeight(channelButtonSize));
    delay.setBounds(layout.sends.withTrimmedTop(ConsoleLayout::buttonPitch));
    rackButton.setBounds(layout.button(5));
}

void ConsoleChannel::paint(juce::Graphics& g)
{
    if (tile.isEmpty()) return;
    auto bar = tile;
    g.setColour(panel.interpolatedWith(channelColour, 0.25f));
    g.fillRoundedRectangle(bar.toFloat(), 4.0f);
    g.setColour(channelColour);
    g.fillRoundedRectangle(bar.removeFromLeft(6).toFloat(), 3.0f);
    g.setColour(text);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    if (slim())
    {
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawFittedText(level, bar, juce::Justification::centred, 1);
        return;
    }
    bar = tile.reduced(leftPanelPadding, 0);
    if (index >= 0)
        g.drawText(juce::String(index + 1).paddedLeft('0', 2),
                   bar.removeFromLeft(17), juce::Justification::centredLeft);
    g.drawFittedText(level, bar, juce::Justification::centredRight, 1);
}
}
