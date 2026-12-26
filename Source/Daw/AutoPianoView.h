#pragma once

#include "AutoPiano.h"
#include "RhythmStyleChoice.h"
#include "SoundToolViews.h"

namespace studio
{
class AutoPianoView final : public SoundToolView
{
public:
    AutoPianoView(AutoPianoOptions defaults, RhythmTracks tracks, bool fixedRange = false)
        : SoundToolView("Auto Piano", "Generate an editable piano part from the Chord Track.",
                        TrackBadge::piano, "Performance", "Generate"), rhythmSources(std::move(tracks))
    {
        SettingsPanel::styleChoice(style, "Style");
        configureChoice(style, AutoPianoOptions::styles, defaults.style);
        configureRhythmTrack(rhythm, rhythmSources, defaults.rhythm);
        configureChoice(feel, RhythmStyles::feels, defaults.feel);
        configureChoice(fills, RhythmStyles::fills, defaults.fills);
        SettingsPanel::styleChoice(feel, "Playing feel");
        SettingsPanel::styleChoice(fills, "Fill frequency");
        configureSlider(first, 1, 18000, 1, defaults.firstBar);
        configureSlider(bars, 1, AutoPianoOptions::maxBars, 1, defaults.bars);
        configureSlider(intensity, 0, 100, 1, defaults.intensity);
        configureSlider(complexity, 0, 100, 1, defaults.complexity);
        constexpr std::array captions {"Style", "Rhythm source", "Playing feel", "Intensity (%)", "Complexity (%)", "Fill frequency",
                                       "First bar", "Bars"};
        for (size_t i = 0; i < fields.size(); ++i)
            addRow(labels[i], *fields[i], captions[i]);
        setUiCaption(replace, "Replace MIDI clips in this range");
        replace.setColour(juce::ToggleButton::textColourId, text);
        replace.setColour(juce::ToggleButton::tickColourId, accent);
        panelContent.addAndMakeVisible(replace);
        replace.setToggleState(defaults.replace, juce::dontSendNotification);
        for (auto* control : std::initializer_list<juce::Component*>{&first, &bars, &replace})
            control->setEnabled(!fixedRange);
        setUiCaption(done, fixedRange ? "Regenerate" : "Generate");
        layout = [this](juce::Rectangle<int> area) {
            for (size_t i = 0; i < fields.size(); ++i)
                placeRow(area, labels[i], *fields[i]);
            replace.setBounds(SettingsPanel::nextRow(area));
        };
        apply = [this] {
            AutoPianoOptions options {juce::roundToInt(first.getValue()), juce::roundToInt(bars.getValue()),
                style.getSelectedId() - 1, juce::roundToInt(intensity.getValue()), juce::roundToInt(complexity.getValue()),
                replace.getToggleState()};
            options.feel = feel.getSelectedId() - 1;
            options.fills = fills.getSelectedId() - 1;
            options.rhythm = rhythmTrack(rhythm, rhythmSources);
            if (!onGenerate || !options.valid()) return false;
            const auto error = onGenerate(options);
            if (error.isEmpty()) return true;
            setStatus(error);
            status.setTooltip(tr(error));
            return false;
        };
        const auto bodyHeight = static_cast<int>(fields.size() + 1) * (SettingsPanel::rowHeight + SettingsPanel::padding) -
            SettingsPanel::padding;
        setPreferredContentSize(610, bodyHeight, bodyHeight);
    }
    std::function<juce::String(const AutoPianoOptions&)> onGenerate;

private:
    RhythmTracks rhythmSources;
    juce::ComboBox style, rhythm, feel, fills;
    juce::Slider first, bars, intensity, complexity;
    juce::ToggleButton replace;
    std::array<juce::Component*, 8> fields {&style, &rhythm, &feel, &intensity, &complexity, &fills, &first, &bars};
    std::array<juce::Label, 8> labels;
};
}
