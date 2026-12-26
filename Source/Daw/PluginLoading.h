#pragma once

#include "TimelineControls.h"
#include "PluginHost.h"
#include "PluginPreflight.h"
#include "../Shared/Ui/SettingsPanel.h"
#include "../Shared/Ui/UiLanguage.h"

namespace studio
{
using PluginLoaded = std::function<void(PluginSlot, juce::String)>;

inline bool loadPluginAsync(PluginSlot slot, double rate, bool instrument, std::function<bool()> stillWanted, PluginLoaded completed)
{
    return juce::Thread::launch([slot = std::move(slot), rate, instrument, stillWanted = std::move(stillWanted),
                                 completed = std::move(completed)]() mutable {
        juce::String error;
        try
        {
            if (const auto xml = juce::parseXML(slot.description))
            {
                juce::PluginDescription description;
                if (description.loadFromXml(*xml) && PluginRuntime::isExternalFormat(description) &&
                    juce::File::isAbsolutePath(description.fileOrIdentifier))
                {
                    const juce::File module(description.fileOrIdentifier);
                    if (PluginRuntime::isInstalledModule(module) && PluginRuntime::inspect(module, instrument, &error).isEmpty() && error.isEmpty())
                        error = tr("No compatible plug-in was found in this module.");
                    if (error.isEmpty()) preflight::warm(slot, rate);
                }
            }
        }
        catch (...)
        {
            error = trf("Could not load plug-in {0}.", {slot.name});
        }
        juce::MessageManager::callAsync([slot = std::move(slot), error = std::move(error), rate, instrument,
                                         stillWanted = std::move(stillWanted), completed = std::move(completed)]() mutable {
            if (!stillWanted()) return;
            // Plug-in creation and state restoration must run on the host's message thread.
            if (error.isEmpty()) slot.live = PluginRuntime::load(slot, rate, false, error, instrument);
            if (!slot.live && error.isEmpty()) error = trf("Could not load plug-in {0}.", {slot.name});
            completed(std::move(slot), std::move(error));
        });
    });
}

class PluginSpinner final : public juce::Component, private juce::Timer
{
public:
    PluginSpinner() { setInterceptsMouseClicks(false, false); }

    void setActive(bool active)
    {
        setVisible(active);
        if (active) startTimerHz(20);
        else stopTimer();
    }

    void paint(juce::Graphics& g) override
    {
        getLookAndFeel().drawSpinningWaitAnimation(g, findColour(juce::Label::textColourId), 0, 0, getWidth(), getHeight());
    }

private:
    void timerCallback() override { repaint(); }
};

class PluginLoadProgress final : public juce::Component
{
public:
    explicit PluginLoadProgress(const juce::String& name)
    {
        addAndMakeVisible(page);
        message.setText(trf("Loading plug-in {0}...", {name}), juce::dontSendNotification);
        message.setColour(juce::Label::textColourId, text);
        page.addAndMakeVisible(message);
        page.addAndMakeVisible(spinner);
        spinner.setActive(true);
        styleButton(cancel);
        setUiCaption(cancel, "Cancel");
        cancel.onClick = [this] {
            if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->closeButtonPressed();
        };
        addAndMakeVisible(cancel);
        page.layout = [this](juce::Rectangle<int> area) {
            spinner.setBounds(area.removeFromLeft(SettingsPanel::rowHeight));
            message.setBounds(area.withTrimmedLeft(SettingsPanel::padding));
        };
        setSize(440, SettingsPage::headerHeight + SettingsPanel::rowHeight + settingsFooterHeight + 2 * SettingsPanel::padding);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + SettingsPanel::padding).reduced(SettingsPanel::padding, 0);
        cancel.setBounds(footer.removeFromRight(settingsButtonWidth).withHeight(settingsFooterHeight));
        page.setBounds(area);
    }

private:
    SettingsPage page {"Load plug-in", "Prepare an insert or instrument for playback.", TrackBadge::effects, 0};
    PluginSpinner spinner;
    juce::Label message;
    juce::TextButton cancel;
};

inline void loadPluginWithProgress(juce::Component& owner, PluginSlot slot, double rate, bool instrument, PluginLoaded complete)
{
    auto progress = std::make_unique<PluginLoadProgress>(slot.name);
    auto* dialog = launchSettingsDialog(std::move(progress), *owner.getTopLevelComponent(), tr("Load plug-in"));
    const juce::Component::SafePointer<juce::DialogWindow> window(dialog);
    const juce::Component::SafePointer<juce::Component> target(&owner);
    const auto finish = [window, target, complete = std::move(complete)](PluginSlot ready, juce::String error) {
        if (!window || !window->isShowing()) return;
        window->closeButtonPressed();
        if (target) complete(std::move(ready), std::move(error));
    };
    if (!loadPluginAsync(std::move(slot), rate, instrument, [window, target] { return window && window->isShowing() && target; }, finish))
        finish({}, tr("Could not start plug-in loading."));
}
}
