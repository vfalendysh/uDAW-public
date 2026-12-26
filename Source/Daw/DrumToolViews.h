#pragma once

#include "SoundToolViews.h"
#include "RhythmStyleChoice.h"

namespace studio
{
class DrummerRegionView final : public SoundToolView
{
public:
    explicit DrummerRegionView(DrummerRegion item, RhythmTracks tracks = {})
        : SoundToolView("Edit drummer region", "Change how the drummer plays this region.", TrackBadge::drums, "Drummer"),
          current(std::move(item)), rhythmSources(std::move(tracks))
    {
        SettingsPanel::styleChoice(style, "Style");
        addRhythmStyles(style);
        style.setSelectedId(current.style + 1, juce::dontSendNotification);
        SettingsPanel::styleChoice(variation, "Variation");
        bindRhythmVariations(style, variation, std::max(0, current.grooveVariation));
        addRow(styleLabel, style, "Style");
        addRow(variationLabel, variation, "Variation");
        configureSlider(intensity, 1, 150, 1, current.intensity);
        configureSlider(complexity, 0, 100, 1, current.complexity);
        addRow(intensityLabel, intensity, "Intensity (%)");
        addRow(complexityLabel, complexity, "Complexity (%)");
        configureRhythmTrack(rhythm, rhythmSources, current.rhythm);
        addRow(rhythmLabel, rhythm, "Rhythm source");
        setUiCaption(fill, "Play a fill");
        fill.setToggleState(current.fill, juce::dontSendNotification);
        panelContent.addAndMakeVisible(fill);
        styleButton(preview);
        panelContent.addAndMakeVisible(preview);
        preview.onClick = [this] { if (audition) audition(Drummer::renderRegion(read())); };
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            setUiCaption(pieces[i], drumNames[i]);
            pieces[i].setToggleState((current.kit & (1 << i)) != 0, juce::dontSendNotification);
            panelContent.addAndMakeVisible(pieces[i]);
        }
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, styleLabel, style);
            placeRow(area, variationLabel, variation);
            placeRow(area, intensityLabel, intensity);
            placeRow(area, complexityLabel, complexity);
            placeRow(area, rhythmLabel, rhythm);
            auto fillRow = SettingsPanel::nextRow(area);
            preview.setBounds(fillRow.removeFromRight(90));
            fill.setBounds(fillRow);
            for (size_t row = 0; row < 4; ++row)
            {
                auto pair = SettingsPanel::nextRow(area);
                pieces[row].setBounds(pair.removeFromLeft(pair.getWidth() / 2));
                pieces[row + 4].setBounds(pair.withTrimmedLeft(SettingsPanel::padding));
            }
        };
        apply = [this] { return commit && commit(read()); };
        setPreferredSize(540, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(10) + settingsFooterHeight);
    }
    std::function<bool(DrummerRegion)> commit;
    std::function<void(MidiPattern)> audition;
    std::function<void(DrummerRegion&)> refreshRhythm;
private:
    DrummerRegion read() const
    {
        auto result = current;
        result.style = style.getSelectedId() - 1;
        result.grooveVariation = variation.getSelectedId() - 1;
        if (result.style < RhythmStyles::legacyCount && result.grooveVariation == RhythmStyles::main)
            result.grooveVariation = -1;
        result.intensity = juce::roundToInt(intensity.getValue());
        result.complexity = juce::roundToInt(complexity.getValue());
        result.fill = fill.getToggleState();
        if (refreshRhythm)
        {
            result.rhythm = rhythmTrack(rhythm, rhythmSources);
            refreshRhythm(result);
        }
        result.kit = 0;
        for (size_t i = 0; i < pieces.size(); ++i)
            if (pieces[i].getToggleState()) result.kit |= 1 << i;
        return result;
    }
    DrummerRegion current;
    RhythmTracks rhythmSources;
    juce::ComboBox style, variation, rhythm;
    juce::Slider intensity, complexity;
    juce::Label styleLabel, variationLabel, intensityLabel, complexityLabel, rhythmLabel;
    juce::ToggleButton fill;
    juce::TextButton preview {"Preview"};
    std::array<juce::ToggleButton, drumNotes.size()> pieces;
};

class DrumPadsView final : public SoundToolView
{
public:
    explicit DrumPadsView(double quarters)
        : SoundToolView("Drum pads and grooves", "Play the pads live or build an editable groove from the controls.",
                        TrackBadge::drums, "Kit pieces", "Insert"), beats(quarters)
    {
        const std::array defaults {78, 72, 52, 24, 0, 0, 0, 14};
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto& row = rows[i];
            setUiCaption(row.pad, drumNames[i]);
            styleButton(row.pad);
            row.pad.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
            configureSlider(row.intensity, 0, 100, 1, defaults[i]);
            configureSlider(row.complexity, 0, 100, 1, i == 2 ? 75 : 35);
            setUiTitle(row.intensity, "Intensity (%)");
            setUiTitle(row.complexity, "Complexity (%)");
            panelContent.addAndMakeVisible(row.pad);
            panelContent.addAndMakeVisible(row.intensity);
            panelContent.addAndMakeVisible(row.complexity);
            row.pad.onStateChange = [this, i] {
                auto& button = rows[i];
                const auto down = button.pad.isDown();
                if (button.down == down) return;
                button.down = down;
                if (hit) hit(drumNotes[i], down ? juce::jlimit(20, 127, juce::roundToInt(40 + button.intensity.getValue() * 0.87)) : 0);
            };
        }
        SettingsPanel::styleLabel(intensityTitle, "Intensity (%)");
        SettingsPanel::styleLabel(complexityTitle, "Complexity (%)");
        panelContent.addAndMakeVisible(intensityTitle);
        panelContent.addAndMakeVisible(complexityTitle);
        styleButton(preview);
        panelContent.addAndMakeVisible(preview);
        preview.onClick = [this] { if (audition) audition(patternFromSteps(build())); };
        layout = [this](juce::Rectangle<int> area) {
            auto header = SettingsPanel::nextRow(area);
            header.removeFromLeft(132);
            intensityTitle.setBounds(header.removeFromLeft(header.getWidth() / 2));
            complexityTitle.setBounds(header.withTrimmedLeft(SettingsPanel::padding));
            for (auto& row : rows)
            {
                auto line = SettingsPanel::nextRow(area);
                row.pad.setBounds(line.removeFromLeft(120));
                line.removeFromLeft(SettingsPanel::padding);
                row.intensity.setBounds(line.removeFromLeft((line.getWidth() - SettingsPanel::padding) / 2));
                row.complexity.setBounds(line.withTrimmedLeft(SettingsPanel::padding));
            }
            preview.setBounds(SettingsPanel::nextRow(area).withWidth(100));
        };
        apply = [this] { return commit && commit(build()); };
        setPreferredSize(570, 3 * SettingsPanel::padding + SettingsPage::headerHeight +
                     SettingsPanel::heightForRows(10) + settingsFooterHeight);
    }
    ~DrumPadsView() override
    {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].down && hit) hit(drumNotes[i], 0);
    }
    std::function<void(int, int)> hit;
    std::function<void(MidiPattern)> audition;
    std::function<bool(DrumSteps)> commit;
private:
    DrumSteps build() const
    {
        DrumSteps pattern;
        pattern.beats = beats;
        for (size_t row = 0; row < rows.size(); ++row)
        {
            const auto strength = rows[row].intensity.getValue();
            const auto details = rows[row].complexity.getValue();
            if (strength == 0) continue;
            for (int step = 0; step < pattern.columns; ++step)
            {
                const auto downbeat = row == 0 ? step % 8 == 0 : row == 1 ? step % 8 == 4 :
                    row == 2 ? step % 4 == 0 : row == 3 ? step % 8 == 6 :
                    row == 7 ? step == 0 : step == 11 + static_cast<int>(row - 4);
                const auto detail = ((step * 11 + static_cast<int>(row) * 7) % 31) * (100.0 / 31.0);
                if (downbeat || (step % 2 != 0 && details > 30 + 0.65 * detail))
                    pattern.rows[row][static_cast<size_t>(step)] = {juce::jlimit(1, 127,
                        juce::roundToInt(strength * (downbeat ? 1.27 : 0.78))), 1, downbeat ? 100 : 85};
            }
        }
        return pattern;
    }
    struct Piece
    {
        juce::TextButton pad;
        juce::Slider intensity, complexity;
        bool down = false;
    };
    double beats;
    std::array<Piece, drumNotes.size()> rows;
    juce::Label intensityTitle, complexityTitle;
    juce::TextButton preview {"Preview"};
};
}
