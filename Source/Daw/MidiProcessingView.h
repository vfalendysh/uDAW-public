#pragma once

#include "MidiProcessors.h"
#include "MidiScaleLock.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class MidiProcessingView final : public juce::Component, private juce::ListBoxModel
{
public:
    MidiProcessingView(MidiProcessorSettings&, ScaleLockMode&, bool pitchInstrument);
    ~MidiProcessingView() override;
    void resized() override;

    std::function<void()> changed;

private:
    int getNumRows() override;
    juce::String getNameForRow(int) override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void selectedRowsChanged(int) override;
    void updateRows(int selection);
    void move(int step);

    MidiProcessorSettings& settings;
    ScaleLockMode& scaleLock;
    SettingsPage page {"MIDI processing", "Set scale lock, processor order, and the MIDI recording tap.",
                       TrackBadge::piano, 4};
    SettingsPanel chain {"MIDI processing"};
    juce::Viewport scroll;
    juce::Component rows;
    juce::Label tapLabel, scaleLabel, processorLabel, empty;
    juce::ComboBox tap, scale, processor;
    juce::ListBox slots {"MIDI processors", nullptr};
    juce::TextButton add {tr("Add")}, up {tr("Move up")}, down {tr("Move down")}, remove {tr("Remove")},
                     bypass {tr("Bypass")};
};
}
