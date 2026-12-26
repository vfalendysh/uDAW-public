#pragma once

#include "RecordingTools.h"
#include "SoundToolViews.h"

namespace studio
{
class AudioToMidiView final : public SoundToolView
{
public:
    explicit AudioToMidiView(bool wholeTrack = false)
        : SoundToolView(wholeTrack ? "Track to MIDI" : "Audio to MIDI",
                        wholeTrack ? "Convert unmuted audio on this track to a new instrument track."
                                   : "Convert a melody or chords into editable MIDI notes.",
                        TrackBadge::synth, "Note detection", "Convert")
    {
        configureSlider(threshold, -80, -12, 1, -43);
        configureSlider(minimum, 30, 300, 1, 60);
        threshold.setTooltip(tr("Pitch detection ignores audio below this level."));
        minimum.setTooltip(tr("Discard notes shorter than this duration."));
        SettingsPanel::styleChoice(mode, "Detection mode");
        configureChoice(mode, std::array{"Single notes", "Chords"}, 0);
        addRow(modeLabel, mode, "Detection mode");
        addRow(thresholdLabel, threshold, "Detection threshold (dBFS)");
        addRow(minimumLabel, minimum, "Minimum note (ms)");
        layout = [this](auto area) {
            placeRow(area, modeLabel, mode);
            placeRow(area, thresholdLabel, threshold);
            placeRow(area, minimumLabel, minimum);
        };
        apply = [this] { return submit && submit({static_cast<float>(threshold.getValue()), minimum.getValue() / 1000,
                                                 mode.getSelectedItemIndex() == 1}); };
        setPreferredContentSize(544, 108, 108);
    }

    std::function<bool(TranscriptionSettings)> submit;

private:
    juce::Label thresholdLabel, minimumLabel, modeLabel;
    juce::ComboBox mode;
    juce::Slider threshold, minimum;
};

class RecordingCleanupView final : public SoundToolView
{
public:
    RecordingCleanupView(double duration, TimeRange profile) :
        SoundToolView("Recording cleanup", "Learn steady noise from a quiet part of the clip, then preview the cleanup.",
                      TrackBadge::waveform, "Noise profile and cleanup"), clipDuration(duration)
    {
        const auto width = std::max(0.001, duration);
        configureSlider(start, 0, width, 0.001, profile.valid() ? profile.start : 0);
        configureSlider(length, 0, width, 0.001, profile.valid() ? profile.length() : std::min(0.25, duration));
        configureSlider(reduction, 0, 36, 1, duration >= 0.025 ? 12 : 0);
        SettingsPanel::styleChoice(hum, "Hum filter");
        configureChoice(hum, std::array{"Off", "50 Hz", "60 Hz"}, 0);
        addRow(startLabel, start, "Profile start in clip (s)");
        addRow(lengthLabel, length, "Profile length (s)");
        addRow(reductionLabel, reduction, "Noise reduction (dB)");
        addRow(humLabel, hum, "Hum filter");
        start.setTooltip(tr("Start of the quiet sample, measured from the clip start."));
        length.setTooltip(tr("Length of the quiet sample. Use at least 25 ms."));
        reduction.setTooltip(tr("Set to zero to use only hum or click removal."));
        hum.setTooltip(tr("Reduce power-line hum and its first harmonics."));
        setUiCaption(clicks, "Remove isolated clicks");
        setUiTooltip(clicks, "Correct short spikes that stand out from nearby audio.");
        panelContent.addAndMakeVisible(clicks);
        for (auto* button : {&dry, &wet})
        {
            styleButton(*button);
            panelContent.addAndMakeVisible(*button);
        }
        setUiCaption(dry, "Play original");
        setUiCaption(wet, "Preview cleanup");
        setUiTooltip(dry, "Play up to 20 seconds of the original clip.");
        setUiTooltip(wet, "Play up to 20 seconds with the current cleanup settings.");
        dry.onClick = [this] { if (audition) audition(settings(), false); };
        wet.onClick = [this] { if (audition) audition(settings(), true); };
        start.onValueChange = length.onValueChange = reduction.onValueChange = [this] { refresh(); };
        hum.onChange = clicks.onClick = [this] { refresh(); };
        apply = [this] { return submit && submit(settings()); };
        layout = [this](auto area) {
            placeRow(area, startLabel, start);
            placeRow(area, lengthLabel, length);
            placeRow(area, reductionLabel, reduction);
            placeRow(area, humLabel, hum);
            clicks.setBounds(SettingsPanel::nextRow(area));
            auto row = SettingsPanel::nextRow(area);
            wet.setBounds(row.removeFromRight(132));
            row.removeFromRight(SettingsPanel::padding);
            dry.setBounds(row.removeFromRight(132));
        };
        setPreferredContentSize(570, 216, 216);
        refresh();
    }

    ~RecordingCleanupView() override { if (stopPreview) stopPreview(); }
    std::function<bool(CleanupSettings)> submit;
    std::function<void(CleanupSettings, bool)> audition;
    std::function<void()> stopPreview;

private:
    CleanupSettings settings() const
    {
        constexpr std::array frequencies {0, 50, 60};
        return {start.getValue(), length.getValue(), static_cast<float>(reduction.getValue()),
                frequencies[static_cast<size_t>(std::max(0, hum.getSelectedItemIndex()))], clicks.getToggleState()};
    }

    void refresh()
    {
        const auto current = settings();
        const auto profileFits = current.reduction == 0 ||
            (current.profileLength >= 0.025 && current.profileStart + current.profileLength <= clipDuration + 0.0005);
        const auto active = current.reduction > 0 || current.hum > 0 || current.clicks;
        done.setEnabled(profileFits && active);
        wet.setEnabled(done.isEnabled());
        setStatus(profileFits ? juce::String{} : juce::String("Choose at least 25 ms of quiet audio inside the clip."));
    }

    double clipDuration;
    juce::Label startLabel, lengthLabel, reductionLabel, humLabel;
    juce::Slider start, length, reduction;
    juce::ComboBox hum;
    juce::ToggleButton clicks;
    juce::TextButton dry, wet;
};
}
