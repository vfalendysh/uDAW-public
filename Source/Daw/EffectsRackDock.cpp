#include "EffectsRack.h"

namespace studio
{
namespace
{
constexpr int compactCardWidth = 178;
constexpr int cardInset = leftPanelPadding / 2;
constexpr int bodyInset = 2 * cardInset + channelTitleHeight;
constexpr int minimumEditorBody = 136;
}

EffectsRack::Card::~Card()
{
    releaseEditor();
    for (auto& knob : knobs) knob.setLookAndFeel(nullptr);
    for (size_t i = 0; i < starts.size(); ++i)
        if (starts[i])
        {
            runtime->patchParameterGesture(parameterIds[i], false);
            if (rack.commitDeviceEdit && runtime->captureState() != *starts[i])
                rack.commitDeviceEdit(channel, {runtime, std::make_shared<const juce::MemoryBlock>(*starts[i])});
        }
}

void EffectsRack::Card::update(const PluginSlot& candidate, int position, bool canEdit)
{
    index = position;
    editable = canEdit;
    refreshResponse();
    setExplicitFocusOrder(position + 1);
    setComponentID("rack-device-" + juce::String(position));
    name.setText(insertDisplayName(candidate), juce::dontSendNotification);
    bypass.setEnabled(canEdit);
    bypass.setToggleState(candidate.bypassed, juce::dontSendNotification);
    open.setEnabled(canEdit && insertAvailable(candidate));
    for (auto& knob : knobs) knob.setEnabled(canEdit && !candidate.bypassed);
    for (const auto& toggle : toggles)
        if (toggle) toggle->setEnabled(canEdit && !candidate.bypassed);
    if (dockEditor) dockEditor->setEnabled(canEdit && !candidate.bypassed);
}

int EffectsRack::Card::layoutWidth(int cardHeight)
{
    const auto body = cardHeight - bodyInset;
    const auto useDock = rack.dockMode && !rack.dockEditorsSuspended && dockable && open.isEnabled() && body >= minimumEditorBody;
    if (!useDock)
        releaseEditor();
    else if (!dockEditor && body > rejectedBodyHeight && !runtime->hasActiveEditor())
    {
        auto editor = std::make_unique<DeviceDockEditor>(runtime, [this](const PluginHistoryEdit& edit) {
            if (rack.commitDeviceEdit) rack.commitDeviceEdit(channel, edit);
        });
        if (editor->ready() && editor->fittedWidth(body) > 0)
        {
            dockEditor = std::move(editor);
            dockEditor->setEnabled(!bypass.getToggleState());
            addAndMakeVisible(*dockEditor);
            resized();
        }
        else rejectedBodyHeight = body;
    }
    if (!dockEditor) return rack.dockMode && !dockable && runtime ? 232 : compactCardWidth;
    if (const auto width = dockEditor->fittedWidth(body); width > 0)
        return std::max(compactCardWidth, width + 2 * cardInset);
    rejectedBodyHeight = body;
    releaseEditor();
    return compactCardWidth;
}

bool EffectsRack::Card::needsDockLayout(int cardHeight) const
{
    const auto body = cardHeight - bodyInset;
    return dockable && open.isEnabled() && !dockEditor && body >= minimumEditorBody &&
        body > rejectedBodyHeight && !runtime->hasActiveEditor();
}

bool EffectsRack::Card::releaseEditor(const PluginRuntime* which)
{
    if (!dockEditor || (which && runtime.get() != which)) return false;
    dockEditor.reset();
    refreshValues();
    resized();
    return true;
}

void EffectsRack::Card::ResponsePlot::paint(juce::Graphics& g)
{
    if (!preview) return;
    auto bounds = getLocalBounds();
    g.setColour(accent.withAlpha(.06f));
    g.fillRoundedRectangle(bounds.toFloat(), 4);
    bounds.reduce(cardInset, 2);
    if (bounds.getHeight() >= 42)
    {
        g.setColour(text);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawFittedText(getTitle(), bounds.removeFromTop(18), juce::Justification::centredLeft, 1);
    }
    const auto plot = bounds.toFloat();
    const auto centre = plot.getCentreY();
    g.setColour(grid);
    for (int i = 1; i < 4; ++i)
    {
        const auto x = plot.getX() + i * plot.getWidth() / 4;
        g.drawLine(x, plot.getY(), x, plot.getBottom());
    }
    g.drawLine(plot.getX(), centre, plot.getRight(), centre);
    g.setColour(accent);
    for (size_t i = 0; i < preview->peaks.size(); ++i)
    {
        const auto x = plot.getX() + (static_cast<float>(i) + .5f) * plot.getWidth() / preview->peaks.size();
        const auto half = std::min(1.f, std::sqrt(preview->peaks[i])) * plot.getHeight() * .46f;
        g.drawLine(x, centre - half, x, centre + half, 1.4f);
    }
}

void EffectsRack::Card::refreshResponse()
{
    const auto preview = runtime ? runtime->cabinetResponse() : nullptr;
    if (preview == (response ? response->preview : nullptr)) return;
    if (!preview) response.reset();
    else
    {
        if (!response)
        {
            response = std::make_unique<ResponsePlot>();
            response->setComponentID("rack-cabinet-response");
            response->setInterceptsMouseClicks(false, false);
            addChildComponent(*response);
        }
        response->preview = preview;
        response->setTitle(preview->name.isEmpty() ? tr("Impulse response") : tr(preview->name));
        response->repaint();
    }
    resized();
}

void EffectsRack::Card::resized()
{
    auto area = getLocalBounds().reduced(cardInset);
    auto top = area.removeFromTop(channelTitleHeight);
    open.setBounds(top.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
    top.removeFromRight(channelButtonGap);
    bypass.setBounds(top.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
    top.removeFromRight(cardInset);
    name.setBounds(top);
    if (dockEditor) dockEditor->setBounds(area);

    const auto dock = rack.dockMode;
    constexpr int captionHeight = 15;
    const auto showValues = dock && area.getHeight() >= 58;
    if (response)
    {
        const auto show = dock && !dockEditor && area.getHeight() >= 80;
        response->setVisible(show);
        if (show)
        {
            const auto controls = std::clamp(area.getHeight() - 30, 58, 74);
            response->setBounds(area.removeFromTop(area.getHeight() - controls - cardInset));
            area.removeFromTop(cardInset);
        }
    }
    if (dock && !dockEditor)
        area = area.withSizeKeepingCentre(area.getWidth(), std::min(84, area.getHeight()));
    const auto width = area.getWidth() / static_cast<int>(knobs.size());
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto show = !dockEditor && parameterIds[i].isNotEmpty();
        const auto showToggle = show && dock && toggles[i] != nullptr;
        knobs[i].setVisible(show && !showToggle);
        knobs[i].setLookAndFeel(dock ? &dockKnobLook : nullptr);
        labels[i].setVisible(show);
        labels[i].setFont(juce::FontOptions(dock ? 12.0f : 10.0f));
        values[i].setVisible(show && showValues && !showToggle);
        if (toggles[i]) toggles[i]->setVisible(showToggle);
        auto column = area.removeFromLeft(width);
        if (showValues) values[i].setBounds(column.removeFromBottom(captionHeight));
        labels[i].setBounds(column.removeFromBottom(dock ? captionHeight : 14));
        const auto size = std::min({44, column.getWidth(), column.getHeight()});
        knobs[i].setBounds(dock ? column.withSizeKeepingCentre(size, size)
                                : column.withSizeKeepingCentre(44, std::min(42, column.getHeight())));
        if (showToggle) toggles[i]->setBounds(column.withSizeKeepingCentre(std::min(size, 22), std::min(size, 22)));
    }
}

void EffectsRack::Card::setParameter(size_t i, float value)
{
    if (!rack.changeParameter) return;
    if (starts[i])
        rack.changeParameter(index, runtime, parameterIds[i], value, nullptr);
    else
    {
        const auto before = runtime->captureState();
        runtime->patchParameterGesture(parameterIds[i], true);
        rack.changeParameter(index, runtime, parameterIds[i], value, nullptr);
        runtime->patchParameterGesture(parameterIds[i], false);
        rack.changeParameter(index, runtime, parameterIds[i], value, &before);
    }
    if (const auto reading = runtime->describeAutomationParameter(parameterIds[i]))
        updateParameter(i, *reading);
}

void EffectsRack::Card::updateParameter(size_t i, const PluginRuntime::ParameterDetails& parameter)
{
    auto display = parameter.displayValue;
    if (parameter.unit.isNotEmpty() && !display.endsWithIgnoreCase(parameter.unit))
        display += " " + parameter.unit;
    knobs[i].setTooltip(display);
    if (toggles[i])
    {
        toggles[i]->setToggleState(parameter.value >= 0.5f, juce::dontSendNotification);
        toggles[i]->setTooltip(parameter.name + ": " + display);
    }
    values[i].setText(display, juce::dontSendNotification);
}

void EffectsRack::Card::refreshValues()
{
    if (dockEditor || !runtime || !knobs.front().getParentComponent()) return;
    refreshResponse();
    const auto state = runtime->describeParameters(knobs.size());
    for (size_t i = 0; i < state.size(); ++i)
        if (!starts[i])
        {
            knobs[i].setValue(state[i].value, juce::dontSendNotification);
            updateParameter(i, state[i]);
        }
}

void EffectsRack::Card::flushEditor()
{
    if (dockEditor) dockEditor->flush();
}

void EffectsRack::Card::focusOfChildComponentChanged(FocusChangeType)
{
    if (hasKeyboardFocus(true)) rack.revealCard(*this);
}

void EffectsRack::replaceCards(const Track& channel, bool editable, bool differentTrack)
{
    const auto scroll = differentTrack ? 0 : viewport.getViewPositionX();
    auto previous = std::move(displays);
    displays.clear();
    owner = channel.id;
    slots = channel.plugins;
    canEdit = editable;
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const auto& slot = slots[i];
        auto match = differentTrack ? previous.end() : std::find_if(previous.begin(), previous.end(), [&](const auto& card) {
            return card && card->matches(slot);
        });
        auto card = match == previous.end() ? std::make_unique<Card>(*this, slot, static_cast<int>(i), editable)
                                            : std::move(*match);
        card->update(slot, static_cast<int>(i), editable);
        if (card->getParentComponent() != &cards) cards.addAndMakeVisible(*card);
        displays.push_back(std::move(card));
    }
    previous.clear();
    viewport.setViewPosition(scroll, 0);
}

void EffectsRack::layoutCards(juce::Rectangle<int> area, int gap)
{
    const auto count = static_cast<int>(displays.size());
    const auto compactWidth = std::max(0, count * (compactCardWidth + gap) - gap);
    const auto scrollbar = dockMode || compactWidth > area.getWidth() ? viewport.getScrollBarThickness() : 0;
    const auto cardHeight = std::max(0, area.getHeight() - scrollbar);
    int width = 0;
    for (auto& card : displays)
    {
        const auto cardWidth = card->layoutWidth(cardHeight);
        card->setVisible(cardHeight >= 55);
        card->setBounds(width, 0, cardWidth, cardHeight);
        width += cardWidth + gap;
    }
    cards.setSize(std::max(0, width - gap), cardHeight);
}

void EffectsRack::setDockMode(bool enabled)
{
    if (dockMode == enabled) return;
    dockMode = enabled;
    closeDock.setVisible(enabled);
    setUiTitle(*this, enabled ? "Device dock" : "Effects rack");
    if (!enabled)
        for (auto& card : displays) card->releaseEditor();
    else
        viewport.setViewPosition(0, 0);
}

bool EffectsRack::setDeviceEditorsSuspended(bool suspended)
{
    if (dockEditorsSuspended == suspended) return false;
    dockEditorsSuspended = suspended;
    if (suspended)
        for (auto& card : displays) card->releaseEditor();
    if (isVisible()) resized();
    return true;
}

void EffectsRack::refreshDeviceEditors()
{
    if (!isVisible() || !dockMode || dockEditorsSuspended) return;
    const auto body = viewport.getHeight() - viewport.getScrollBarThickness();
    if (std::any_of(displays.begin(), displays.end(), [body](const auto& card) { return card->needsDockLayout(body); }))
        resized();
}

void EffectsRack::releaseDeviceEditor(const PluginRuntime& runtime)
{
    for (auto& card : displays) card->releaseEditor(&runtime);
}

void EffectsRack::flushDeviceEditors()
{
    for (auto& card : displays) card->flushEditor();
}

void EffectsRack::clearDisplayedDevices()
{
    displays.clear();
    slots.clear();
    owner.reset();
    viewport.setViewPosition(0, 0);
}

juce::Uuid EffectsRack::displayedSlot(int index) const
{
    return juce::isPositiveAndBelow(index, slots.size()) ? slots[static_cast<size_t>(index)].id : juce::Uuid::null();
}

void EffectsRack::revealCard(const Card& card)
{
    const auto scroll = viewport.getViewPositionX();
    const auto width = viewport.getViewWidth();
    if (card.getX() < scroll) viewport.setViewPosition(card.getX(), 0);
    else if (card.getRight() > scroll + width)
        viewport.setViewPosition(std::min(card.getX(), card.getRight() - width), 0);
}
}
