#pragma once

#include "SelectedRender.h"
#include "SoundToolViews.h"

namespace studio
{
class SelectedRenderView final : public SoundToolView
{
public:
    explicit SelectedRenderView(bool newTrackAvailable)
        : SoundToolView("Render selected paths", "Render the selected range through the mixer.", TrackBadge::waveform,
                        "Signal path", "Render")
    {
        using Grid = SettingsPanel;
        Grid::styleChoice(destination, "Destination");
        destination.setComponentID("render-destination");
        addRow(destinationLabel, destination, "Destination");
        configureChoice(destination, std::array{"New audio track", "WAV with Master processing"}, newTrackAvailable ? 0 : 1);
        destination.setItemEnabled(1, newTrackAvailable);
        for (auto* toggle : {&groups, &sends, &returns, &tails, &mute})
        {
            toggle->setColour(juce::ToggleButton::textColourId, text);
            toggle->setWantsKeyboardFocus(true);
            setUiTitle(*toggle, toggle->getButtonText());
            setUiCaption(*toggle, toggle->getButtonText());
            panelContent.addAndMakeVisible(*toggle);
        }
        groups.setComponentID("render-groups");
        sends.setComponentID("render-sends");
        returns.setComponentID("render-returns");
        tails.setComponentID("render-tails");
        mute.setComponentID("render-mute");
        done.setComponentID("render-apply");
        cancel.setComponentID("render-cancel");
        hint.setColour(juce::Label::textColourId, secondary);
        hint.setFont(juce::FontOptions(13.0f));
        hint.setJustificationType(juce::Justification::centredLeft);
        hint.setComponentID("render-destination-hint");
        panelContent.addAndMakeVisible(hint);
        const auto syncDestination = [this] {
            const auto toFile = destination.getSelectedId() == 2;
            mute.setEnabled(!toFile);
            hint.setText(tr(toFile
                ? "Export applies Master once and saves a WAV for playback outside this mixer."
                : mute.getToggleState() ? "The new track feeds live Master with sends off."
                    : "The new track starts muted while the sources keep playing. It feeds live Master."),
                juce::dontSendNotification);
        };
        destination.onChange = syncDestination;
        mute.onClick = syncDestination;
        syncDestination();
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, destinationLabel, destination);
            for (auto* toggle : {&groups, &sends, &returns, &tails, &mute}) toggle->setBounds(Grid::nextRow(area));
            hint.setBounds(area.removeFromTop(hintHeight));
        };
        apply = [this] {
            if (!onRender) return false;
            const auto message = onRender({groups.getToggleState(), sends.getToggleState(), returns.getToggleState(),
                                           tails.getToggleState(), mute.isEnabled() && mute.getToggleState(),
                                           destination.getSelectedId() == 2});
            if (message.isEmpty()) return true;
            setStatus(message);
            return false;
        };
        constexpr auto rows = 6 * (Grid::rowHeight + Grid::padding) + hintHeight;
        setPreferredContentSize(572, rows, rows);
    }

    std::function<juce::String(const SelectedRenderOptions&)> onRender;

private:
    static constexpr int hintHeight = 36;
    juce::ComboBox destination;
    juce::Label destinationLabel, hint;
    juce::ToggleButton groups {"Include output groups"}, sends {"Include send buses"},
        returns {"Include shared reverb and delay returns"}, tails {"Include effect tails"}, mute {"Mute source tracks"};
};
}
