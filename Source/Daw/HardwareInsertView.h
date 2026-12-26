#pragma once

#include "Session.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class HardwareInsertView final : public juce::Component, private juce::Timer
{
public:
    explicit HardwareInsertView(Session&);
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void refresh();

    std::function<TimeRange()> range;
    std::function<void(int)> applied;

private:
    void timerCallback() override;
    void applySettings();
    void showResult(juce::String);
    static void refreshPair(juce::ComboBox&, std::span<const int>, int saved);
    Session& engine;
    HardwareInsertSnapshot latest;
    uint64_t openingRevision = 0;
    bool editing = false;
    std::vector<juce::Uuid> tracks;
    SettingsPage page {"Hardware insert", "Send one audio track through an external processor.", TrackBadge::effects, 3};
    SettingsPanel setup {"Stereo route"}, operation {"Calibration and print"};
    juce::Label targetLabel, sendLabel, returnLabel, hardwareDevice, state, hint, message;
    juce::ComboBox target, send, returns;
    juce::ToggleButton enable {tr("Use hardware insert")};
    juce::TextButton calibrate {tr("Measure")}, arm {tr("Arm")}, print {tr("Print range")}, place {tr("Add print")};
    juce::TextButton close {tr("Close")}, apply {tr("Apply")};
};
}
