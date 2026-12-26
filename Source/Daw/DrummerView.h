#pragma once

#include "Drummer.h"
#include "RhythmStyleChoice.h"
#include "SoundToolViews.h"
#include "TransportControls.h"

namespace studio
{
class DrummerView final : public SoundToolView, private juce::Timer
{
public:
    explicit DrummerView(DrummerOptions settings, int endBar = 1, RhythmTracks tracks = {})
        : SoundToolView("Auto Drummer", "Generate an editable drum part for the selected bars.",
                        TrackBadge::drums, "Performance", "Generate"), projectEndBar(endBar), manualBars(settings.bars),
          rhythmSources(std::move(tracks))
    {
        addRhythmStyles(style);
        configureRhythmTrack(rhythm, rhythmSources, settings.rhythm);
        rhythm.onChange = [this] { follow.setEnabled(rhythm.getSelectedId() == 1); };
        follow.setEnabled(rhythm.getSelectedId() == 1);
        style.setSelectedId(settings.style + 1, juce::dontSendNotification);
        bindRhythmVariations(style, variation, settings.variation);
        configureChoice(feel, RhythmStyles::feels, settings.feel);
        configureChoice(fills, RhythmStyles::fills, settings.fills);
        for (auto* field : {&style, &variation, &feel, &fills})
            SettingsPanel::styleChoice(*field, {});
        configureSlider(first, 1, 18000, 1, settings.firstBar);
        configureSlider(count, 1, DrummerOptions::maxBars, 1, settings.bars);
        first.setSkewFactorFromMidPoint(std::clamp(endBar, 8, 256));
        count.setSkewFactorFromMidPoint(16);
        configureSlider(complexity, 0, 100, 1, settings.complexity);
        configureSlider(level, 0, 100, 1, 100);
        setUiTooltip(feel, "Change how hard the drummer hits the kit.");
        setUiTooltip(complexity, "Change the amount of rhythmic detail.");
        setUiTooltip(fills, "Play fills every four bars, every two bars, or never.");
        const std::array captions {"Style", "Variation", "Playing feel", "Complexity (%)", "Fill frequency", "Rhythm source",
                                   "First bar", "Bars", "Preview level (%)"};
        for (size_t i = 0; i < fields.size(); ++i)
            addRow(labels[i], *fields[i], captions[i]);
        for (auto* button : {&fillTrack, &follow, &kit, &replace, &withSong})
        {
            const auto caption = button->getButtonText();
            setUiCaption(*button, caption);
            setUiTitle(*button, caption);
            button->setColour(juce::ToggleButton::textColourId, text);
            button->setColour(juce::ToggleButton::tickColourId, accent);
            panelContent.addAndMakeVisible(*button);
        }
        follow.setToggleState(settings.followMix, juce::dontSendNotification);
        kit.setToggleState(settings.builtInKit, juce::dontSendNotification);
        replace.setToggleState(settings.replace, juce::dontSendNotification);
        withSong.setToggleState(true, juce::dontSendNotification);
        withSong.onClick = [this] { stopPreview(false); };
        level.onValueChange = [this] {
            if (songOptions && setSongLevel) setSongLevel(previewLevel());
        };
        fillTrack.onClick = [this] {
            if (fillTrack.getToggleState()) manualBars = juce::roundToInt(count.getValue());
            else count.setValue(manualBars, juce::dontSendNotification);
            updateRange();
        };
        first.onValueChange = [this] { updateRange(); };
        updateRange();
        setUiTooltip(fillTrack, "Fill from First bar through the last bar containing a clip.");
        setUiTooltip(follow, "Use the Master mix to find entrances, quieter bars, and fills.");
        setUiTooltip(replace, "Replace existing MIDI clips wholly inside the chosen bars.");
        setUiTooltip(withSong, "Hear the drum part with your project while you change the groove.");
        setUiTooltip(level, "Set the drum level while previewing with the song.");
        setUiCaption(done, "Generate");
        panelContent.addAndMakeVisible(play);
        panelContent.addAndMakeVisible(stop);
        stop.setEnabled(false);
        stop.onClick = [this] { stopPreview(true); };
        play.onClick = [this] {
            if (withSong.getToggleState() && onSongPreview)
            {
                if (songOptions)
                {
                    if (toggleSongPlayback) toggleSongPlayback();
                    updateSongTransport();
                }
                else if (const auto options = read(); options.valid() && onSongPreview(*this, options, previewLevel()))
                {
                    songOptions = options;
                    stop.setEnabled(true);
                    updateSongTransport();
                    startTimerHz(10);
                }
                return;
            }
            const auto options = read();
            if (options.valid() && onPreview) onPreview(*this, options);
        };
        layout = [this](juce::Rectangle<int> area) {
            for (size_t i = 0; i < fields.size(); ++i)
                placeRow(area, labels[i], *fields[i]);
            for (auto* button : {&fillTrack, &follow, &kit, &replace, &withSong})
                button->setBounds(SettingsPanel::nextRow(area));
            const auto row = area.removeFromTop(TransportLayout::buttonHeight);
            auto controls = row.withSizeKeepingCentre(2 * TransportLayout::regularButton + TransportLayout::buttonGap, row.getHeight());
            stop.setBounds(controls.removeFromLeft(TransportLayout::regularButton));
            controls.removeFromLeft(TransportLayout::buttonGap);
            play.setBounds(controls);
        };
        apply = [this] {
            const auto options = read();
            return options.valid() && onGenerate && onGenerate(options);
        };
        setPreferredSize(540, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(static_cast<int>(fields.size()) + 5) + settingsFooterHeight +
                     SettingsPanel::padding + TransportLayout::buttonHeight);
    }

    ~DrummerView() override { stopPreview(false); }

    void beginPreview(std::function<void()> onStop, std::function<bool()> isPlaying)
    {
        cancelPreview = std::move(onStop);
        previewPlaying = std::move(isPlaying);
        play.setEnabled(false);
        stop.setEnabled(true);
        setStatus("Preparing drum preview...");
    }

    void finishPreview(bool playing)
    {
        if (playing)
        {
            setStatus("Playing drum preview.");
            startTimerHz(10);
        }
        else
        {
            stopPreview(false);
            setStatus("Could not play the drum preview.");
        }
    }

    void finishSongPreview(bool ready)
    {
        if (!ready) stopPreview(false);
        else updateSongTransport();
        setStatus(ready ? "Drum preview ready." : "Could not play the drum preview.");
    }

    std::function<bool(const DrummerOptions&)> onGenerate;
    std::function<void(DrummerView&, const DrummerOptions&)> onPreview;
    std::function<bool(DrummerView&, const DrummerOptions&, float)> onSongPreview;
    std::function<void()> toggleSongPlayback;
    std::function<bool()> songIsPlaying;
    std::function<void(bool)> stopSongPlayback;
    std::function<void(float)> setSongLevel;

private:
    DrummerOptions read() const
    {
        return {juce::roundToInt(first.getValue()), juce::roundToInt(count.getValue()), style.getSelectedId() - 1,
                follow.isEnabled() && follow.getToggleState(), kit.getToggleState(), replace.getToggleState(),
                variation.getSelectedId() - 1, feel.getSelectedId() - 1, juce::roundToInt(complexity.getValue()),
                fills.getSelectedId() - 1, rhythmTrack(rhythm, rhythmSources)};
    }

    void updateRange()
    {
        const auto remaining = projectEndBar - juce::roundToInt(first.getValue());
        const auto available = remaining > 0 && remaining <= DrummerOptions::maxBars;
        if (!available && fillTrack.getToggleState())
        {
            fillTrack.setToggleState(false, juce::dontSendNotification);
            count.setValue(manualBars, juce::dontSendNotification);
        }
        fillTrack.setEnabled(available);
        count.setEnabled(!fillTrack.getToggleState());
        if (fillTrack.getToggleState()) count.setValue(remaining, juce::dontSendNotification);
    }

    float previewLevel() const { return static_cast<float>(level.getValue() / 100.0); }

    void updateSongTransport()
    {
        const auto playing = songOptions && songIsPlaying && songIsPlaying();
        play.setActive(playing);
        setUiTooltip(play, withSong.getToggleState() && onSongPreview
            ? (playing ? "Pause song playback." : "Play the song with the drum preview.")
            : "Preview the first four bars of the drum part.");
        level.setEnabled(withSong.getToggleState());
    }

    void stopPreview(bool explicitStop)
    {
        stopTimer();
        if (auto onStop = std::exchange(cancelPreview, {})) onStop();
        if (std::exchange(songOptions, std::nullopt) && stopSongPlayback) stopSongPlayback(explicitStop);
        previewPlaying = {};
        play.setEnabled(true);
        stop.setEnabled(false);
        updateSongTransport();
        setStatus({});
    }

    void timerCallback() override
    {
        if (songOptions)
        {
            const auto options = read();
            if (options.valid() && options != *songOptions)
            {
                songOptions = options;
                if (onSongPreview) onSongPreview(*this, options, previewLevel());
            }
            updateSongTransport();
        }
        else if (previewPlaying && !previewPlaying()) stopPreview(false);
    }

    const int projectEndBar;
    int manualBars;
    RhythmTracks rhythmSources;
    juce::ComboBox style, variation, feel, fills, rhythm;
    juce::Slider first, count, complexity, level;
    std::array<juce::Component*, 9> fields {&style, &variation, &feel, &complexity, &fills, &rhythm, &first, &count, &level};
    std::array<juce::Label, 9> labels;
    juce::ToggleButton fillTrack {"Fill to end of longest track"}, follow {"Follow the backing mix"}, kit {"Use the built-in drum kit"},
        replace {"Replace existing MIDI clips in this range"};
    juce::ToggleButton withSong {"Play with song"};
    TransportButton stop {TransportButton::Action::stop, "Stop", "Stop the drum preview."};
    TransportButton play {TransportButton::Action::play, "Play", "Preview the first four bars of the drum part."};
    std::function<void()> cancelPreview;
    std::function<bool()> previewPlaying;
    std::optional<DrummerOptions> songOptions;
};
}
