#pragma once

#include "../Shared/Ui/SettingsPanel.h"
#include "Session.h"

namespace studio
{
inline void prepareRateChoice(juce::ComboBox& box, const juce::String& title, int rate, bool matchWorking = false)
{
    SettingsPanel::styleChoice(box, title);
    if (matchWorking) box.addItem(tr("Match working rate"), 1);
    for (const auto value : ProjectAudioRates::choices)
        box.addItem(ProjectAudioRates::label(value), value);
    box.setSelectedId(rate == 0 ? 1 : rate, juce::dontSendNotification);
}

inline int selectedRate(const juce::ComboBox& box)
{
    return box.getSelectedId() == 1 ? 0 : box.getSelectedId();
}
}
