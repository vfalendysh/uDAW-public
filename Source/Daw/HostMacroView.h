#pragma once

#include "HostMacros.h"
#include "SoundToolViews.h"

namespace studio
{
class HostMacroView final : public SoundToolView, private juce::Timer
{
public:
    struct TargetChoice { AutomationTargetId id; juce::String label; };
    struct ChannelChoice { juce::String name; std::vector<TargetChoice> targets; };

    explicit HostMacroView(juce::String channel, bool midiAvailable);
    ~HostMacroView() override;
    void sync();
    void acceptMidi(SurfaceKey);
    bool learning() const { return waiting; }

    std::function<std::optional<HostMacroBank>()> read;
    std::function<std::vector<ChannelChoice>()> targetChoices;
    std::function<AutomationTargetStatus(const AutomationTargetId&)> targetStatus;
    std::function<bool(const std::optional<HostMacroBank>&, HostMacroBank)> write;
    std::function<bool(size_t, float, bool)> move;
    std::function<void(bool)> learn;

private:
    void timerCallback() override;
    void refresh();
    void finishLearn();
    void enterMapping();
    void exitMapping();
    void refreshTargets();
    bool commit();
    void changeValue(size_t index);
    void resizeForMode();
    void addMapping();
    void editMapping();
    void layoutPanel(juce::Rectangle<int>);
    HostMacro& editedMacro() { return draft.controls[static_cast<size_t>(selectedMacro)]; }
    HostMacroAssignment* selectedMapping();

    juce::String trackName;
    bool midiAvailable, mapping = false, waiting = false, dragging = false, checkpointed = false;
    int selectedMacro = 0;
    std::optional<HostMacroBank> current, opening;
    HostMacroBank draft;
    std::vector<ChannelChoice> channels;

    SettingsPanel bankSection {"Macro bank"}, mappingSection {"Mappings"}, midiSection {"MIDI"};
    juce::ComboBox macro, assignment, channel, target, curve;
    juce::Label trackLabel, trackValue, macroLabel, valueLabel, nameLabel, channelLabel, targetLabel, assignmentLabel, lowLabel, highLabel, curveLabel;
    juce::Label midiLabel, midiBinding;
    juce::Slider value, low, high;
    std::array<juce::Label, HostMacroBank::count> liveLabels;
    std::array<juce::Slider, HostMacroBank::count> liveValues;
    SettingsTextEditor name;
    juce::ToggleButton bypass, reverse;
    juce::TextButton edit {"Edit mappings"}, add {"Add target"}, remove {"Remove target"}, midi {"MIDI Learn"},
        clearMidi {"Clear MIDI"}, discard {"Discard draft"};
    std::vector<juce::Component*> mappingRows;
};
}
