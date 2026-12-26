#pragma once

#include "MonitorRouting.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class MonitorView final : private juce::Timer
{
public:
    MonitorView();

    SettingsPage page {"Monitor", "Switch sources and adjust the listening output.", TrackBadge::headphones, 2};
    std::function<MonitorSnapshot()> read;
    std::function<juce::StringArray()> channelNames;
    std::function<void(MonitorDestinationChoice)> selectOutput;
    std::function<void(bool)> selectReference;
    std::function<void(MonitorControls)> setControls;
    std::function<void()> setupReference;

    void refresh();

private:
    void timerCallback() override;
    static juce::String pairLabel(const juce::StringArray&, int first);
    SettingsPanel listening {"Monitor only"};
    juce::Label sourceLabel, outputLabel, controlLabel, status, cueNote;
    juce::ComboBox source, output;
    juce::TextButton configure {tr("Reference setup...")};
    juce::ToggleButton mute {tr("Mute")}, dim {tr("Dim (-20 dB)")}, mono {tr("Mono")};
    juce::String device, routeMissingText;
    std::vector<int> pairs;
    juce::StringArray names;
    bool showUnavailable = false;
    static constexpr int defaultId = 1, unavailableId = 2, firstOutputId = 3;
};
}
