#pragma once

#include "InsertActions.h"
#include "PluginCatalog.h"

namespace studio
{
class PluginPicker final : public juce::Component, private juce::ChangeListener
{
public:
    struct Callbacks
    {
        std::function<void(PluginSlot)> chosen;
        std::function<void(const juce::String&)> status;
        std::function<void(int)> builtInChosen;
        double sampleRate = 0;
    };

    explicit PluginPicker(std::shared_ptr<PluginCatalog> installed);
    ~PluginPicker() override;
    void open(juce::Component& anchor, Callbacks callbacks, int selectedBuiltIn = 0);

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { syncCatalog(); }
    void syncCatalog();

    const std::shared_ptr<PluginCatalog> catalog;
    juce::Component::SafePointer<juce::DialogWindow> window;
};
}
