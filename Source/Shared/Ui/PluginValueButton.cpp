#include "PluginValueButton.h"
#include "ReverbLab.h"

namespace studio
{
PluginValueButton::PluginValueButton()
{
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    onClick = [this] { openMenu(); };
}

PluginValueButton::~PluginValueButton() { cancelPendingUpdate(); }

void PluginValueButton::setValueTitle(const juce::String& title)
{
    setTitle(title);
    refresh();
}

void PluginValueButton::setValueHint(const juce::String& text)
{
    hint = text;
    refresh();
}

void PluginValueButton::refresh()
{
    const auto text = selected < 0 ? placeholder : getText();
    setButtonText(text);
    setDescription(text);
    const auto name = getTitle();
    const auto value = text.isEmpty() || name == text ? name : name + " / " + text;
    setTooltip(hint.isEmpty() ? value : value + "\n" + hint);
}

void PluginValueButton::addItem(const juce::String& text, int id)
{
    jassert(id != 0 && !ids.contains(id));
    labels.add(text);
    ids.add(id);
}

void PluginValueButton::addItemList(const juce::StringArray& items, int firstId)
{
    for (const auto& item : items) addItem(item, firstId++);
}

void PluginValueButton::clear(juce::NotificationType notify)
{
    labels.clear();
    ids.clear();
    setSelectedItemIndex(-1, notify);
}

void PluginValueButton::setTextWhenNothingSelected(const juce::String& text)
{
    placeholder = text;
    refresh();
}

void PluginValueButton::setSelectedId(int id, juce::NotificationType notify)
{
    setSelectedItemIndex(ids.indexOf(id), notify);
}

void PluginValueButton::setSelectedItemIndex(int index, juce::NotificationType notify)
{
    const int next = juce::isPositiveAndBelow(index, labels.size()) ? index : -1;
    if (selected == next) return;
    selected = next;
    refresh();
    cancelPendingUpdate();
    if (notify == juce::sendNotificationSync) handleAsyncUpdate();
    else if (notify != juce::dontSendNotification) triggerAsyncUpdate();
}

void PluginValueButton::handleAsyncUpdate()
{
    juce::Component::SafePointer<PluginValueButton> safe(this);
    if (attachment && selected >= 0 && labels.size() > 1)
    {
        const auto normalized = static_cast<float>(selected) / static_cast<float>(labels.size() - 1);
        attachment->setValueAsCompleteGesture(bound->convertFrom0to1(normalized));
    }
    if (safe && onChange) onChange();
}

void PluginValueButton::unbind()
{
    cancelPendingUpdate();
    attachment.reset();
    bound = nullptr;
}

void PluginValueButton::bind(juce::RangedAudioParameter& parameter, const juce::StringArray& choices,
                             const juce::String& title)
{
    unbind();
    clear(juce::dontSendNotification);
    addItemList(choices, 1);
    setValueTitle(title);
    bound = &parameter;
    attachment = std::make_unique<juce::ParameterAttachment>(parameter, [this](float current) {
        const auto index = juce::roundToInt(bound->convertTo0to1(current) * static_cast<float>(labels.size() - 1));
        setSelectedItemIndex(index, juce::dontSendNotification);
    });
    attachment->sendInitialUpdate();
}

void PluginValueButton::openMenu()
{
    if (!isEnabled() || labels.isEmpty()) return;
    juce::PopupMenu menu;
    for (int i = 0; i < labels.size(); ++i)
        menu.addItem(ids[i], labels[i], true, i == selected);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this)
                           .withMinimumWidth(getWidth()).withItemThatMustBeVisible(getSelectedId()),
        [safe = juce::Component::SafePointer<PluginValueButton>(this)](int id) {
            if (safe && safe->isEnabled() && id != 0 && safe->ids.contains(id))
                safe->setSelectedId(id, juce::sendNotificationSync);
        });
}

void PluginValueButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    if (glass)
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.6f);
        const auto tint = down ? 0.25f : over ? 0.16f : 0.075f;
        g.setColour(reverbLab::glass.interpolatedWith(reverbLab::mint, isEnabled() ? tint : 0.02f));
        g.fillRoundedRectangle(bounds, 3.f);
        g.setColour(hasKeyboardFocus(false) ? reverbLab::amber : reverbLab::mint.withAlpha(over ? 0.75f : 0.35f));
        g.drawRoundedRectangle(bounds, 3.f, 1.f);
    }
    else reverbLab::switchFace(g, *this, over, down);
    const auto ink = glass ? reverbLab::mint : juce::Colour(0xfff5f2e7);
    g.setColour(ink.withAlpha(isEnabled() ? 1.f : 0.55f));
    g.setFont(juce::FontOptions(getHeight() >= 32 ? 14.f : 13.f, juce::Font::bold));
    g.drawFittedText(getButtonText(), getLocalBounds().reduced(5, 2), juce::Justification::centred,
                     getHeight() >= 32 ? 2 : 1, 0.78f);
}
}
