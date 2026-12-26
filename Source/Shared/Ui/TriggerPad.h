#pragma once

#include "InstrumentPanel.h"

namespace studio
{
class MomentaryTrigger
{
public:
    struct Block { bool fire, held; };

    void reset(const juce::AudioParameterChoice& parameter)
    {
        state.fetch_and(~pulse);
        wasHeld = parameter.getIndex() != 0;
    }

    template<class Write>
    void changePad(bool pressed, Write write)
    {
        // Publish the host gate and the editor pulse as one change to the
        // audio reader, even if a callback runs within the host gesture.
        state.fetch_or(updating);
        write();
        if (pressed) state.store(pulse);
        else state.fetch_and(~updating);
    }

    Block read(const juce::AudioParameterChoice& parameter)
    {
        auto pending = state.load();
        if ((pending & updating) != 0) return {false, wasHeld};
        const bool held = parameter.getIndex() != 0;
        if (!state.compare_exchange_strong(pending, 0)) return {false, wasHeld};
        const auto fire = (pending & pulse) != 0 || (held && !wasHeld);
        wasHeld = held;
        return {fire, held};
    }

private:
    static constexpr unsigned pulse = 1, updating = 2;
    std::atomic<unsigned> state {0};
    bool wasHeld = false;
};

// A momentary control writes the host parameter immediately, even when the
// surrounding preset editor auditions a draft. Preserve quick taps between blocks.
class TriggerPad final : public juce::Component
{
public:
    TriggerPad(juce::RangedAudioParameter& parameter, MomentaryTrigger& gate,
               const char* componentId, const char* tooltip)
        : trigger(gate), attachment(parameter, [this](float v) { button.setToggleState(v > .5f, juce::dontSendNotification); })
    {
        setTitle(parameter.getName(128));
        button.setComponentID(componentId);
        button.setTitle(getTitle());
        button.setButtonText(getTitle());
        button.setTooltip(tr(tooltip));
        button.setWantsKeyboardFocus(true);
        button.icon = [](juce::Graphics& g, int) {
            juce::Path play;
            play.addTriangle(-6.f, -9.f, -6.f, 9.f, 9.f, 0.f);
            g.fillPath(play);
        };
        button.onStateChange = [this] {
            if (pressed == button.isDown()) return;
            if (!button.isDown()) { release(); return; }
            pressed = true;
            trigger.changePad(true, [this] {
                attachment.beginGesture();
                attachment.setValueAsPartOfGesture(1.f);
            });
        };
        addAndMakeVisible(button);
        attachment.sendInitialUpdate();
    }

    ~TriggerPad() override
    {
        button.onStateChange = {};
        release();
    }

    void resized() override
    {
        const auto size = reverbLab::selectorSize;
        button.setBounds(getLocalBounds().withHeight(size).withSizeKeepingCentre(size, size));
    }

    void paint(juce::Graphics& g) override { instrumentPanel::drawSelectorCaption(g, *this); }

private:
    void release()
    {
        if (!pressed) return;
        pressed = false;
        trigger.changePad(false, [this] {
            attachment.setValueAsPartOfGesture(0.f);
            attachment.endGesture();
        });
    }

    instrumentPanel::SwitchButton button;
    MomentaryTrigger& trigger;
    juce::ParameterAttachment attachment;
    bool pressed = false;
};
}
