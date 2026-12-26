#pragma once

#include "TakeAlignment.h"
#include "SoundToolViews.h"

namespace studio
{
class TakeAlignmentView final : public SoundToolView
{
public:
    TakeAlignmentView(const Clip& a, const Clip& b, bool firstIsGuide)
        : SoundToolView("Align audio takes", "Match attacks in two overlapping clips and preview the timing.",
                        TrackBadge::waveform, "Take alignment")
    {
        guide.addItem(a.displayName(), 1);
        guide.addItem(b.displayName(), 2);
        SettingsPanel::styleChoice(guide, "Reference clip");
        guide.setSelectedId(firstIsGuide ? 1 : 2, juce::dontSendNotification);
        configureSlider(window, 20, 400, 1, 120);
        configureSlider(strength, 0, 100, 1, 100);
        addRow(guideLabel, guide, "Reference clip");
        addRow(windowLabel, window, "Maximum shift (ms)");
        addRow(strengthLabel, strength, "Alignment strength (%)");
        for (auto* button : {&before, &after, &stop})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        before.onClick = [this] { if (preview) preview(guide.getSelectedId() - 1, window.getValue() / 1000, 0, true); };
        after.onClick = [this] { if (preview) preview(guide.getSelectedId() - 1, window.getValue() / 1000, strength.getValue() / 100, false); };
        stop.onClick = [this] { if (stopPreview) stopPreview(); };
        apply = [this] { return submit && submit(guide.getSelectedId() - 1, window.getValue() / 1000, strength.getValue() / 100); };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, guideLabel, guide);
            placeRow(area, windowLabel, window);
            placeRow(area, strengthLabel, strength);
            auto row = SettingsPanel::nextRow(area);
            for (auto* button : {&before, &after, &stop})
            {
                button->setBounds(row.removeFromLeft(145));
                row.removeFromLeft(SettingsPanel::padding);
            }
        };
        setPreferredContentSize(620, 132, 132);
    }

    ~TakeAlignmentView() override { if (stopPreview) stopPreview(); }
    std::function<bool(int, double, double)> submit;
    std::function<void(int, double, double, bool)> preview;
    std::function<void()> stopPreview;

private:
    juce::Label guideLabel, windowLabel, strengthLabel;
    juce::ComboBox guide;
    juce::Slider window, strength;
    juce::TextButton before{"Listen to original"}, after{"Listen aligned"}, stop{"Stop preview"};
};
}
