#pragma once

#include "AutoBass.h"
#include "RhythmStyleChoice.h"
#include "SoundToolViews.h"

namespace studio
{
class AutoBassView final : public SoundToolView
{
public:
    AutoBassView(RhythmTracks available, AutoBassOptions defaults, RhythmTracks rhythmTracks, bool fixedRange = false)
        : SoundToolView("Auto Bass", "Follow project chords or a MIDI track and play along with its groove.",
                        TrackBadge::bassGuitar, "Performance", "Generate"),
          sources(std::move(available)), rhythms(std::move(rhythmTracks))
    {
        configureRhythmTrack(groove, rhythms, defaults.groove);
        int harmonyChoice = sources.empty() ? 0 : 1;
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const auto number = static_cast<int>(i);
            harmony.addItem(sources[i].second, number + 1);
            if (sources[i].first == defaults.harmony) harmonyChoice = number + 1;
        }
        configureChoice(style, AutoBassOptions::styles, defaults.style);
        addRhythmStyles(style, AutoBassOptions::basicStyles);
        style.setSelectedId(defaults.style + 1, juce::dontSendNotification);
        harmony.setSelectedId(harmonyChoice, juce::dontSendNotification);
        bindRhythmVariations(style, variation, defaults.variation, AutoBassOptions::basicStyles);
        configureChoice(feel, RhythmStyles::feels, defaults.feel);
        configureChoice(fills, RhythmStyles::fills, defaults.fills);
        for (auto* field : {&harmony, &style, &variation, &feel, &fills})
            SettingsPanel::styleChoice(*field, {});
        configureSlider(first, 1, 18000, 1, defaults.firstBar);
        configureSlider(bars, 1, AutoBassOptions::maxBars, 1, defaults.bars);
        configureSlider(complexity, 0, 100, 1, defaults.complexity);
        configureSlider(intensity, 0, 100, 1, defaults.intensity);
        setUiTooltip(complexity, "Lower values play fewer notes and stay on the root.");
        const std::array captions {"Harmony source", "Rhythm source", "Style", "Variation", "Playing feel",
                                   "Complexity (%)", "Intensity (%)", "Fill frequency", "First bar", "Bars"};
        for (size_t i = 0; i < fields.size(); ++i)
            addRow(labels[i], *fields[i], captions[i]);
        for (auto* button : {&sound, &replace})
        {
            setUiCaption(*button, button->getButtonText());
            button->setColour(juce::ToggleButton::textColourId, text);
            button->setColour(juce::ToggleButton::tickColourId, accent);
            panelContent.addAndMakeVisible(*button);
        }
        sound.setToggleState(defaults.warmBassSound, juce::dontSendNotification);
        replace.setToggleState(defaults.replace, juce::dontSendNotification);
        for (auto* control : std::initializer_list<juce::Component*>{&first, &bars, &sound, &replace})
            control->setEnabled(!fixedRange);
        setUiCaption(done, fixedRange ? "Regenerate" : "Generate");
        done.setEnabled(!sources.empty());
        status.setColour(juce::Label::textColourId, red);
        layout = [this](juce::Rectangle<int> area) {
            for (size_t i = 0; i < fields.size(); ++i)
                placeRow(area, labels[i], *fields[i]);
            sound.setBounds(SettingsPanel::nextRow(area));
            replace.setBounds(SettingsPanel::nextRow(area));
        };
        apply = [this] {
            const auto selected = harmony.getSelectedId() - 1;
            if (!juce::isPositiveAndBelow(selected, static_cast<int>(sources.size())))
                return false;
            AutoBassOptions options;
            options.harmony = sources[static_cast<size_t>(selected)].first;
            options.useChords = options.harmony.isNull();
            options.groove = rhythmTrack(groove, rhythms);
            options.firstBar = juce::roundToInt(first.getValue());
            options.bars = juce::roundToInt(bars.getValue());
            options.style = style.getSelectedId() - 1;
            options.warmBassSound = sound.getToggleState();
            options.replace = replace.getToggleState();
            options.variation = variation.getSelectedId() - 1;
            options.feel = feel.getSelectedId() - 1;
            options.complexity = juce::roundToInt(complexity.getValue());
            options.intensity = juce::roundToInt(intensity.getValue());
            options.fills = fills.getSelectedId() - 1;
            if (!options.valid() || !onGenerate) return false;
            const auto error = onGenerate(options);
            if (error.isEmpty()) return true;
            setStatus(error);
            status.setTooltip(tr(error));
            return false;
        };
        setPreferredSize(560, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(static_cast<int>(fields.size()) + 2) + settingsFooterHeight);
    }

    std::function<juce::String(const AutoBassOptions&)> onGenerate;

private:
    RhythmTracks sources, rhythms;
    juce::ComboBox harmony, groove, style, variation, feel, fills;
    juce::Slider first, bars, complexity, intensity;
    std::array<juce::Component*, 10> fields {&harmony, &groove, &style, &variation, &feel, &complexity, &intensity, &fills, &first, &bars};
    std::array<juce::Label, 10> labels;
    juce::ToggleButton sound {"Use the Warm Bass synth patch"}, replace {"Replace existing MIDI clips in this range"};
};
}
