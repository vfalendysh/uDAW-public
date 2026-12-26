#pragma once

#include "SoundToolViews.h"
#include "SpectralRepair.h"

namespace studio
{
class SpectralRepairView final : public SoundToolView
{
    using Grid = SettingsPanel;
    class Plot final : public juce::Component
    {
    public:
        Plot(TimeRange display, double maximum) : visible(display), selected(display), nyquist(maximum) {}
        void paint(juce::Graphics& g) override
        {
            g.fillAll(panel);
            if (image.isValid()) g.drawImage(image, getLocalBounds().toFloat());
            const auto x = [&](double seconds) { return static_cast<float>((seconds - visible.start) / visible.length() * getWidth()); };
            const auto y = [&](double hz) {
                return static_cast<float>((1 - spectral::frequencyFraction(hz, nyquist)) * getHeight());
            };
            const juce::Rectangle<float> region(x(selected.start), y(high), x(selected.end) - x(selected.start), y(low) - y(high));
            g.setColour(accent.withAlpha(0.16f));
            g.fillRect(region);
            g.setColour(accent);
            g.drawRect(region, 1);
        }
        void mouseDown(const juce::MouseEvent& event) override { anchor = event.position; }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!change || getWidth() <= 0 || getHeight() <= 0 || anchor.getDistanceFrom(event.position) < 4) return;
            const auto time = [&](float x) { return visible.start + visible.length() * std::clamp(x / getWidth(), 0.0f, 1.0f); };
            const auto hz = [&](float y) { return spectral::frequencyAt(1.0 - y / getHeight(), nyquist); };
            change({time(std::min(anchor.x, event.position.x)), time(std::max(anchor.x, event.position.x))},
                   hz(std::max(anchor.y, event.position.y)), hz(std::min(anchor.y, event.position.y)));
        }
        juce::Image image;
        const TimeRange visible;
        TimeRange selected;
        const double nyquist;
        double low = 200, high = 2000;
        std::function<void(TimeRange, double, double)> change;
    private:
        juce::Point<float> anchor;
    };

public:
    SpectralRepairView(TimeRange selection, double rate)
        : SoundToolView("Spectral repair", "Select a time and frequency region to attenuate unwanted sound.",
                        TrackBadge::waveform, "Time and frequency"), plot(selection, rate * 0.5)
    {
        configureSlider(low, 20, rate * 0.5, 1, 200);
        configureSlider(high, 20, rate * 0.5, 1, 2000);
        low.setSkewFactorFromMidPoint(std::sqrt(20 * rate * 0.5));
        high.setSkewFactorFromMidPoint(std::sqrt(20 * rate * 0.5));
        configureSlider(reduction, 1, 60, 1, 18);
        addRow(lowLabel, low, "Low frequency (Hz)");
        addRow(highLabel, high, "High frequency (Hz)");
        addRow(amountLabel, reduction, "Reduction (dB)");
        panelContent.addAndMakeVisible(plot);
        setUiTitle(plot, "Spectrogram");
        Grid::styleLabel(rangeLabel, {});
        panelContent.addAndMakeVisible(rangeLabel);
        low.onValueChange = high.onValueChange = [this] { refresh(); };
        plot.change = [this](TimeRange span, double first, double last) {
            if (span.valid()) plot.selected = span;
            if (last - first >= 1)
            {
                low.setValue(first, juce::dontSendNotification);
                high.setValue(last, juce::dontSendNotification);
            }
            refresh();
        };
        for (auto* button : {&reset, &preview, &removed})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        setUiTooltip(removed, "Listen to the sound the repair subtracts.");
        reset.onClick = [this] { plot.selected = plot.visible; refresh(); };
        preview.onClick = [this] { if (audition) audition(plot.selected, settings(), false); };
        removed.onClick = [this] { if (audition) audition(plot.selected, settings(), true); };
        apply = [this] { return submit && submit(plot.selected, settings()); };
        layout = [this](juce::Rectangle<int> area) {
            plot.setBounds(area.removeFromTop(190));
            area.removeFromTop(Grid::padding);
            rangeLabel.setBounds(Grid::nextRow(area));
            placeRow(area, lowLabel, low);
            placeRow(area, highLabel, high);
            placeRow(area, amountLabel, reduction);
            auto controls = Grid::nextRow(area);
            reset.setBounds(controls.removeFromLeft(110));
            removed.setBounds(controls.removeFromRight(132));
            controls.removeFromRight(Grid::padding);
            preview.setBounds(controls.removeFromRight(94));
        };
        refresh();
        const auto height = 190 + 5 * (Grid::rowHeight + Grid::padding);
        setPreferredContentSize(640, height, height);
    }

    ~SpectralRepairView() override { if (stopPreview) stopPreview(); }
    void showImage(juce::Image image)
    {
        plot.image = std::move(image);
        plot.repaint();
    }

    std::function<bool(TimeRange, SpectralBand)> submit;
    std::function<void(TimeRange, SpectralBand, bool)> audition;
    std::function<void()> stopPreview;

private:
    SpectralBand settings() const { return {low.getValue(), high.getValue(), reduction.getValue()}; }
    void refresh()
    {
        plot.low = low.getValue();
        plot.high = high.getValue();
        plot.repaint();
        rangeLabel.setText(trf("Time range {0}–{1} s", {juce::String(plot.selected.start, 3), juce::String(plot.selected.end, 3)}),
                           juce::dontSendNotification);
        const auto valid = plot.selected.valid() && plot.high > plot.low;
        preview.setEnabled(valid);
        removed.setEnabled(valid);
        done.setEnabled(valid);
    }

    Plot plot;
    juce::Label lowLabel, highLabel, amountLabel, rangeLabel;
    juce::Slider low, high, reduction;
    juce::TextButton reset {tr("Reset range")}, preview {tr("Preview")}, removed {tr("Play removed audio")};
};
}
