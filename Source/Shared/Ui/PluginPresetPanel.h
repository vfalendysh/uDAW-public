#pragma once

#include "SoundPresetBrowser.h"
#include "InstrumentPanel.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
void closePluginEditorWindow(juce::Component& editor);

class PluginPresetPanel final
{
public:
    using Patch = SoundPresetBrowser::Patch;
    static constexpr int width = 360;


    PluginPresetPanel(juce::Component& editor, SettingsPage& page, bool& open,
                      std::unique_ptr<SoundPresetBrowser> content, const char* buttonId, const char* panelId)
        : owner(editor), host(page), panelOpen(open), browser(std::move(content))
    {
        cancel.setButtonText(tr("Cancel"));
        apply.setButtonText(tr("OK"));
        host.usePluginHeader();
        browser->setComponentID(panelId);
        auto button = std::make_unique<juce::TextButton>();
        styleButton(*button);
        setUiTitle(*button, "Presets");
        setUiTooltip(*button, "Presets");
        button->setComponentID(buttonId);
        button->setToggleable(true);
        button->setWantsKeyboardFocus(true);
        button->setToggleState(panelOpen, juce::dontSendNotification);
        button->onClick = [this, toggle = button.get()] {
            panelOpen = !panelOpen;
            toggle->setToggleState(panelOpen, juce::dontSendNotification);
            owner.setSize(owner.getWidth() + (panelOpen ? width : -width), owner.getHeight());
            show();
            if (!panelOpen && toggle->isShowing()) toggle->grabKeyboardFocus();
        };
        toggleLifetime = button.get();
        host.addHeaderAction(std::move(button));
        host.layoutPresetControls = [this](juce::Rectangle<int>& area) {
            if (!panelOpen) return;
            browser->setBounds(area.removeFromRight(width - SettingsPanel::padding));
            area.removeFromRight(SettingsPanel::padding);
        };
    }

    ~PluginPresetPanel()
    {
        if (pageLifetime != nullptr) pageLifetime->layoutPresetControls = {};
        if (toggleLifetime != nullptr) toggleLifetime->onClick = {};
    }

    void show()
    {
        if (!panelOpen)
        {
            browser->setVisible(false);
            return;
        }
        host.addAndMakeVisible(*browser);
        if (refreshLibrary) refreshLibrary();
        if (!started)
        {
            started = true;
            browser->startBrowsing(current ? current() : std::nullopt);
        }
    }

    void clearPresetSelection() { pending.reset(); }

    void layoutFooter()
    {
        instrumentPanel::layout(owner.getLocalBounds(), host, cancel, apply);
    }

    void usePresetFooter(const juce::String& prefix, std::function<void()> discard, std::function<void()> applyEdits = {})
    {
        host.useInstrumentHeader();
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            owner.addAndMakeVisible(*button);
        }
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(apply, instrumentPanel::FooterAction::accept);
        apply.setComponentID(prefix + "-use");
        cancel.setComponentID(prefix + "-cancel");
        cancel.onClick = [this, discard] {
            discard();
            pending.reset();
            closePluginEditorWindow(owner);
        };
        browser->onClose = cancel.onClick;
        auto preview = std::move(browser->onPreview);
        browser->onPreview = [this, preview, discard](const Patch& patch) {
            auto error = preview(patch);
            if (error.isEmpty()) pending = patch;
            else { discard(); pending.reset(); }
            return error;
        };
        auto commit = std::move(browser->onUse);
        apply.onClick = [this, commit, applyEdits] {
            if (applyEdits) applyEdits();
            if (pending && commit) commit(*pending);
            pending.reset();
            closePluginEditorWindow(owner);
        };
        owner.setSize(owner.getWidth() + (panelOpen ? width : 0), owner.getHeight() + instrumentPanel::footerHeight + 2 * reverbLab::faceplateInset);
        show();
    }

    std::function<std::optional<size_t>()> current;
    std::function<void()> refreshLibrary;

private:
    juce::Component& owner;
    SettingsPage& host;
    juce::Component::SafePointer<SettingsPage> pageLifetime {&host};
    juce::Component::SafePointer<juce::Button> toggleLifetime;
    bool& panelOpen;
    std::unique_ptr<SoundPresetBrowser> browser;
    std::optional<Patch> pending;
    bool started = false;
    instrumentPanel::SwitchButton cancel, apply;
};
}
