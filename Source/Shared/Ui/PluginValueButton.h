#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
// The face shows a value, not an action. Only the menu lists the alternatives.
class PluginValueButton : public juce::TextButton, private juce::AsyncUpdater
{
public:
    PluginValueButton();
    ~PluginValueButton() override;
    void setValueTitle(const juce::String&);
    void setValueHint(const juce::String&);
    void setOnGlass(bool state) { glass = state; repaint(); }
    void addItem(const juce::String&, int id);
    void addItemList(const juce::StringArray&, int firstId);
    void clear(juce::NotificationType = juce::sendNotificationAsync);
    void setTextWhenNothingSelected(const juce::String&);
    void setSelectedId(int, juce::NotificationType = juce::sendNotificationAsync);
    void setSelectedItemIndex(int, juce::NotificationType = juce::sendNotificationAsync);
    int getNumItems() const { return labels.size(); }
    int getSelectedItemIndex() const { return selected; }
    int getSelectedId() const { return ids[selected]; }
    juce::String getText() const { return labels[selected]; }
    juce::String getItemText(int index) const { return labels[index]; }
    int getItemId(int index) const { return ids[index]; }
    void bind(juce::RangedAudioParameter&, const juce::StringArray&, const juce::String& title);
    void unbind();
    bool isBound() const { return attachment != nullptr; }
    std::function<void()> onChange;

private:
    void paintButton(juce::Graphics&, bool, bool) override;
    void handleAsyncUpdate() override;
    void refresh();
    void openMenu();

    juce::StringArray labels;
    juce::Array<int> ids;
    juce::String placeholder, hint;
    int selected = -1;
    bool glass = false;
    juce::RangedAudioParameter* bound = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};
}
