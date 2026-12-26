#pragma once

#include "ReverseReverb.h"
#include "SoundToolViews.h"

namespace studio
{
class ReverseReverbView final : public SoundToolView, private juce::Timer
{
    class Waveform final : public juce::Component
    {
    public:
        void show(std::shared_ptr<const AudioSource> source, double marker)
        {
            audio = std::move(source);
            anchor = marker;
            displayPeak = 0.001f;
            if (audio)
                for (const auto& peak : audio->peaks)
                    for (size_t channel = 0; channel < 2; ++channel)
                        displayPeak = std::max({displayPeak, std::abs(peak.low[channel]), std::abs(peak.high[channel])});
            repaint();
        }

        void paint(juce::Graphics& g) override
        {
            const auto outline = getLocalBounds().reduced(1);
            g.setColour(background);
            g.fillRoundedRectangle(outline.toFloat(), 5.f);
            g.setColour(grid);
            g.drawRoundedRectangle(outline.toFloat(), 5.f, 1.f);
            if (!audio || audio->peaks.empty())
            {
                g.setColour(secondary);
                g.setFont(juce::FontOptions(13.f));
                g.drawText(tr("Play the preview to see the waveform."), outline, juce::Justification::centred);
                return;
            }
            auto rows = outline.reduced(6, 4);
            const auto plot = rows;
            const auto bins = static_cast<int>(audio->peaks.size());
            for (size_t channel = 0; channel < 2; ++channel)
            {
                const auto row = rows.removeFromTop(plot.getHeight() / 2);
                const auto middle = static_cast<float>(row.getCentreY());
                const auto scale = row.getHeight() * 0.46f;
                g.setColour(grid.brighter(0.18f));
                g.drawHorizontalLine(row.getCentreY(), static_cast<float>(row.getX()), static_cast<float>(row.getRight()));
                g.setColour(accent);
                for (int x = 0; x < row.getWidth(); ++x)
                {
                    const auto first = x * bins / row.getWidth();
                    const auto last = std::max(first + 1, (x + 1) * bins / row.getWidth());
                    float low = 0, high = 0;
                    for (int bin = first; bin < last; ++bin)
                    {
                        const auto& peak = audio->peaks[static_cast<size_t>(bin)];
                        low = std::min(low, peak.low[channel]);
                        high = std::max(high, peak.high[channel]);
                    }
                    g.drawVerticalLine(row.getX() + x, middle - scale * high / displayPeak,
                                        middle - scale * low / displayPeak);
                }
            }
            const auto marker = plot.getX() + static_cast<int>(std::lround(anchor * std::max(0, plot.getWidth() - 1)));
            g.setColour(text.withAlpha(0.65f));
            g.drawVerticalLine(marker, static_cast<float>(plot.getY()), static_cast<float>(plot.getBottom()));
        }

    private:
        std::shared_ptr<const AudioSource> audio;
        double anchor = 0;
        float displayPeak = 0.001f;
    };

    using Grid = SettingsPanel;
    using Settings = ReverseReverb::Settings;
    using Placement = ReverseReverb::Placement;

public:
    explicit ReverseReverbView(bool syncAvailable)
        : SoundToolView("Reverse reverb", "Render a swell at the clip start or its sync point.", TrackBadge::effects, "Swell")
    {
        configureChoice(length, std::array{"1 bar", "2 bars", "4 bars", "8 bars"}, 0);
        configureChoice(anchor, std::array{"Clip start", "Clip sync point"}, 0);
        configureChoice(placementChoice, std::array{"Swell before anchor", "Mirror around anchor"}, 0);
        anchor.setItemEnabled(2, syncAvailable);
        for (auto* control : {&length, &anchor, &placementChoice})
        {
            Grid::styleChoice(*control, {});
            control->onChange = [this] { settingsChanged(); };
        }
        addRow(lengthLabel, length, "Length");
        addRow(anchorLabel, anchor, "Anchor");
        addRow(placementLabel, placementChoice, "Placement");
        configureSlider(level, -60, 6, 0.1, -9);
        configureSlider(wet, 0, 100, 1, 100);
        level.setTextValueSuffix(" dB");
        wet.setTextValueSuffix(" %");
        for (auto* control : {&level, &wet}) control->onValueChange = [this] { settingsChanged(); };
        addRow(levelLabel, level, "Level");
        addRow(wetLabel, wet, "Wet");

        for (auto* button : {&listen, &stop})
        {
            setUiCaption(*button, button->getButtonText());
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            panelContent.addAndMakeVisible(*button);
        }
        waveform.setComponentID("reverse-reverb-waveform");
        setUiTitle(waveform, "Swell waveform");
        panelContent.addAndMakeVisible(waveform);
        placementChoice.setComponentID("reverse-reverb-placement");
        listen.setComponentID("reverse-reverb-preview");
        done.setComponentID("reverse-reverb-apply");
        cancel.setComponentID("reverse-reverb-cancel");
        status.setComponentID("reverse-reverb-status");

        cancel.onClick = [this] {
            if (cancelled) cancelled->store(true, std::memory_order_relaxed);
            if (stopPreview) stopPreview();
            close();
        };
        listen.onClick = [this] { start(false); };
        stop.onClick = [this] {
            if (previewRender && cancelled)
            {
                cancelled->store(true, std::memory_order_relaxed);
                setStatus("Stopping preview...");
                stop.setEnabled(false);
            }
            if (stopPreview) stopPreview();
            if (!busy)
            {
                stopTimer();
                setStatus({});
                updateControls();
            }
        };
        apply = [this] { start(true); return false; };

        layout = [this](juce::Rectangle<int> area) {
            waveform.setBounds(area.removeFromTop(previewHeight));
            area.removeFromTop(Grid::padding);
            auto actions = Grid::nextRow(area);
            listen.setBounds(actions.removeFromLeft(120));
            actions.removeFromLeft(Grid::padding);
            stop.setBounds(actions.removeFromLeft(settingsButtonWidth));
            placeRow(area, lengthLabel, length);
            placeRow(area, anchorLabel, anchor);
            placeRow(area, placementLabel, placementChoice);
            placeRow(area, levelLabel, level);
            placeRow(area, wetLabel, wet);
        };
        const auto height = previewHeight + Grid::padding + 6 * Grid::rowHeight + 5 * Grid::padding;
        setPreferredContentSize(622, height, height);
    }

    ~ReverseReverbView() override
    {
        if (cancelled) cancelled->store(true, std::memory_order_relaxed);
        if (stopPreview) stopPreview();
    }

    void settingsChanged()
    {
        if (stopPreview) stopPreview();
        waveform.show({}, 0);
        stopTimer();
        const auto bounds = locate ? locate(currentSettings()) : std::nullopt;
        fits = bounds.has_value();
        setStatus(fits ? juce::String{} : juce::String("No preroll at project start. Choose Mirror or another anchor."));
        updateControls();
    }

    void complete(const juce::String& error, bool applied, std::shared_ptr<const AudioSource> audio = {}, double marker = 0)
    {
        busy = false;
        previewRender = false;
        if (audio) waveform.show(std::move(audio), marker);
        if (isPreviewing && isPreviewing()) startTimerHz(10);
        setStatus(error);
        updateControls();
        if (applied) close();
    }

    std::function<std::optional<Placement>(Settings)> locate;
    std::function<bool(Settings, bool, std::shared_ptr<std::atomic<bool>>)> render;
    std::function<void()> stopPreview;
    std::function<bool()> isPreviewing;

private:
    void timerCallback() override
    {
        if (isPreviewing && isPreviewing()) return;
        stopTimer();
        if (!busy)
        {
            setStatus({});
            updateControls();
        }
    }

    Settings currentSettings() const
    {
        return {1 << (length.getSelectedId() - 1), anchor.getSelectedId() == 1 ? ReverseReverb::Anchor::clipStart
                                                                             : ReverseReverb::Anchor::syncPoint,
                placementChoice.getSelectedId() == 2, static_cast<float>(level.getValue()), static_cast<float>(wet.getValue() / 100)};
    }

    void start(bool save)
    {
        if (busy || !fits || !render) return;
        if (stopPreview) stopPreview();
        cancelled = std::make_shared<std::atomic<bool>>(false);
        busy = render(currentSettings(), save, cancelled);
        previewRender = busy && !save;
        if (busy) setStatus("Rendering reverse reverb...");
        updateControls();
    }

    void updateControls()
    {
        for (auto* control : {&length, &anchor, &placementChoice}) control->setEnabled(!busy);
        level.setEnabled(!busy);
        wet.setEnabled(!busy);
        listen.setEnabled(!busy && fits);
        done.setEnabled(!busy && fits);
        stop.setEnabled(previewRender || (isPreviewing && isPreviewing()));
    }

    static constexpr int previewHeight = 118;
    juce::ComboBox length, anchor, placementChoice;
    juce::Slider level, wet;
    juce::Label lengthLabel, anchorLabel, placementLabel, levelLabel, wetLabel;
    juce::TextButton listen {"Play preview"}, stop {"Stop"};
    Waveform waveform;
    std::shared_ptr<std::atomic<bool>> cancelled;
    bool busy = false, previewRender = false, fits = false;
};
}
