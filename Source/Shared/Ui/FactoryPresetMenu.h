#pragma once

#include "SettingsPanel.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
class FactoryPresetMenu final : public juce::TextButton
{
public:
    template <typename Catalog>
    FactoryPresetMenu(const Catalog& catalog, std::function<void(size_t)> loadPreset)
        : load(std::move(loadPreset))
    {
        styleButton(*this);
        setUiTitle(*this, "Presets");
        setUiTooltip(*this, "Choose a factory preset.");
        setComponentID("factory-presets-menu");
        setWantsKeyboardFocus(true);
        for (const auto& entry : catalog) names.add(tr(entry.name));
        onClick = [this] {
            juce::PopupMenu menu;
            for (int i = 0; i < names.size(); ++i) menu.addItem(i + 1, names[i]);
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this),
                [safe = juce::Component::SafePointer<FactoryPresetMenu>(this)](int result) {
                    if (safe != nullptr && result > 0) safe->selectPreset(result - 1);
                });
        };
    }

    int numPresets() const { return names.size(); }
    void selectPreset(int index) const
    {
        if (juce::isPositiveAndBelow(index, names.size())) load(static_cast<size_t>(index));
    }

private:
    juce::StringArray names;
    std::function<void(size_t)> load;
};

inline void applyFactoryValue(juce::RangedAudioParameter& control, float value)
{
    const auto normalized = control.convertTo0to1(value);
    if (control.getValue() == normalized) return;
    control.beginChangeGesture();
    control.setValueNotifyingHost(normalized);
    control.endChangeGesture();
}

template <size_t N>
void applyFactoryValues(const std::array<juce::RangedAudioParameter*, N>& controls, const std::array<float, N>& values)
{
    for (size_t i = 0; i < N; ++i) applyFactoryValue(*controls[i], values[i]);
}
}
