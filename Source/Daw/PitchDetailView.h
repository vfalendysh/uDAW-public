#pragma once

#include "SoundToolViews.h"
#include "../Shared/Dsp/PitchEditing.h"

namespace studio
{
class PitchDetailView final : public SoundToolView
{
public:
    explicit PitchDetailView(bool hasRange) : SoundToolView("Pitch detail", "Adjust pitch, drift and vibrato in a vocal or other single-note recording.",
                                      TrackBadge::microphone, "Pitch correction")
    {
        constexpr std::array titles {"Pitch correction (%)", "Drift reduction (%)", "Vibrato reduction (%)", "Manual shift (cents)"};
        for (size_t i = 0; i < titles.size(); ++i)
        {
            const bool manual = i == titles.size() - 1;
            configureSlider(amounts[i], manual ? -1200 : 0, manual ? 1200 : 100, 1, i == 0 ? 70 : 0);
            addRow(labels[i], amounts[i], titles[i]);
        }
        if (hasRange)
        {
            configureChoice(scope, std::array{"Entire selected clips", "Ruler selection"}, 1);
            SettingsPanel::styleChoice(scope, "Apply to");
            addRow(scopeLabel, scope, "Apply to");
        }
        layout = [this, hasRange](juce::Rectangle<int> area) {
            if (hasRange) placeRow(area, scopeLabel, scope);
            for (size_t i = 0; i < amounts.size(); ++i) placeRow(area, labels[i], amounts[i]);
        };
        apply = [this] {
            return !submit || submit({amounts[0].getValue() / 100, amounts[1].getValue() / 100, amounts[2].getValue() / 100,
                                     amounts[3].getValue()}, scope.getSelectedId() == 2);
        };
        setPreferredSize(550, SettingsPage::headerHeight + SettingsPanel::heightForRows(hasRange ? 5 : 4) +
                         settingsFooterHeight + 3 * SettingsPanel::padding);
    }

    std::function<bool(PitchDetail, bool)> submit;

private:
    juce::Label scopeLabel;
    juce::ComboBox scope;
    std::array<juce::Label, 4> labels;
    std::array<juce::Slider, 4> amounts;
};
}
