#pragma once

#include "SilenceScan.h"
#include "SoundToolViews.h"

namespace studio
{
class RemoveSilenceView final : public SoundToolView
{
    class Preview final : public juce::Component
    {
    public:
        SilenceScan scan;
        std::vector<TimeRange> regions;

        void paint(juce::Graphics& g) override
        {
            g.fillAll(panel);
            const auto area = getLocalBounds().reduced(1);
            if (scan.peaks.empty() || area.isEmpty()) return;
            g.setColour(accent.withAlpha(0.17f));
            for (auto span : regions)
            {
                const auto left = area.getX() + static_cast<float>(span.start / scan.duration * area.getWidth());
                const auto right = area.getX() + static_cast<float>(span.end / scan.duration * area.getWidth());
                g.fillRect(juce::Rectangle<float>::leftTopRightBottom(left, static_cast<float>(area.getY()),
                           right, static_cast<float>(area.getBottom())));
            }
            const auto centre = area.getCentreY();
            g.setColour(secondary);
            for (int x = 0; x < area.getWidth(); ++x)
            {
                const auto from = static_cast<size_t>(x) * scan.peaks.size() / area.getWidth();
                const auto to = std::max(from + 1, static_cast<size_t>(x + 1) * scan.peaks.size() / area.getWidth());
                const auto peak = *std::max_element(scan.peaks.begin() + from, scan.peaks.begin() + to);
                const auto height = std::clamp(peak, 0.0f, 1.0f) * area.getHeight() * 0.5f;
                g.drawVerticalLine(area.getX() + x, centre - height, centre + height + 1.0f);
            }
        }
    };

public:
    RemoveSilenceView()
        : SoundToolView("Remove silence", "The highlighted regions will remain at their original times.",
                        TrackBadge::microphone, "Silence detection")
    {
        configureSlider(threshold, -90, -6, 1, -45);
        configureSlider(gap, 20, 2000, 5, 140);
        configureSlider(padding, 0, 300, 5, 20);
        addRow(thresholdLabel, threshold, "Threshold (dB)");
        addRow(gapLabel, gap, "Minimum gap (ms)");
        addRow(paddingLabel, padding, "Edge padding (ms)");
        panelContent.addAndMakeVisible(preview);
        for (auto* field : {&threshold, &gap, &padding})
            field->onValueChange = [this] { updateRegions(); };
        layout = [this](juce::Rectangle<int> area) {
            preview.setBounds(SettingsPanel::nextRow(area, previewHeight));
            placeRow(area, thresholdLabel, threshold);
            placeRow(area, gapLabel, gap);
            placeRow(area, paddingLabel, padding);
        };
        apply = [this] { return onApply && onApply(preview.regions); };
        setStatus("Analyzing audio...");
        done.setEnabled(false);
        setPreferredSize(560, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(4) - SettingsPanel::rowHeight + previewHeight + settingsFooterHeight);
    }

    void setScan(SilenceScan scan)
    {
        preview.scan = std::move(scan);
        if (preview.scan.peaks.empty()) setStatus("Could not analyze the clip.");
        else updateRegions();
    }

    std::function<bool(const std::vector<TimeRange>&)> onApply;

private:
    void updateRegions()
    {
        if (preview.scan.peaks.empty()) return;
        preview.regions = preview.scan.keep(static_cast<float>(threshold.getValue()), gap.getValue() * 0.001, padding.getValue() * 0.001);
        const auto changed = preview.regions.size() != 1 || preview.regions.front().length() < preview.scan.duration - 1.0e-9;
        done.setEnabled(changed);
        setStatus(changed ? (preview.regions.empty() ? "The whole clip will be removed." : "Review the highlighted regions.") :
                           "No gaps match these settings.");
        preview.repaint();
    }

    static constexpr int previewHeight = 100;
    Preview preview;
    juce::Slider threshold, gap, padding;
    juce::Label thresholdLabel, gapLabel, paddingLabel;
};
}
