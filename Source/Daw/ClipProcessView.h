#pragma once

#include "ClipProcessRender.h"
#include "SoundToolViews.h"

namespace studio
{
class ClipProcessView final : public SoundToolView
{
public:
    explicit ClipProcessView(const Clip& clip)
        : SoundToolView("Clip processing history", "Edit the saved steps or listen to the original audio.", TrackBadge::waveform, "Processing steps"),
          steps(clip.processHistory->steps)
    {
        SettingsPanel::styleChoice(stepChoice, "Processing step");
        addRow(stepLabel, stepChoice, "Processing step");
        SettingsPanel::styleChoice(hum, "Hum removal");
        for (const auto* item : {"Off", "50 Hz", "60 Hz"}) hum.addItem(tr(item), hum.getNumItems() + 1);
        configureSlider(amount, -24, 24, 0.01, 0);
        configureSlider(profileStart, 0, 1, 0.001, 0);
        configureSlider(profileLength, 0, 1, 0.001, 0.25);
        addRow(amountLabel, amount, "Semitones");
        configureSlider(cents, -99, 99, 1, 0);
        for (auto* slider : {&strength, &drift, &vibrato}) configureSlider(*slider, 0, 100, 1, 0);
        addRow(centsLabel, cents, "Cents");
        addRow(strengthLabel, strength, "Correction strength (%)");
        addRow(driftLabel, drift, "Drift reduction (%)");
        addRow(vibratoLabel, vibrato, "Vibrato reduction (%)");
        cents.setComponentID("pitch-history-cents");
        enabled.setComponentID("pitch-history-enable");
        transitions.setComponentID("pitch-history-transitions");
        done.setComponentID("pitch-history-apply");
        addRow(startLabel, profileStart, "Noise profile start (s)");
        addRow(lengthLabel, profileLength, "Noise profile length (s)");
        addRow(humLabel, hum, "Hum removal");
        for (auto* toggle : {&enabled, &clicks, &transitions})
        {
            setUiCaption(*toggle, toggle->getButtonText());
            panelContent.addAndMakeVisible(*toggle);
        }
        for (auto* button : {&earlier, &later, &remove, &original, &processed, &stop})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        stepChoice.onChange = [this] { showStep(); };
        enabled.onClick = [this] { if (auto* step = selected()) step->enabled = enabled.getToggleState(); validate(); };
        clicks.onClick = [this] { if (auto* step = selected()) step->cleanup.clicks = clicks.getToggleState(); validate(); };
        const auto detailSlider = [this](juce::Slider& slider, float NotePitchDetail::* member, float scale) {
            slider.onValueChange = [this, &slider, member, scale] {
                if (auto* step = selected(); step && step->noteDetail)
                    (*step->noteDetail).*member = static_cast<float>(slider.getValue()) * scale;
                validate();
            };
        };
        detailSlider(cents, &NotePitchDetail::cents, 1);
        detailSlider(strength, &NotePitchDetail::strength, 0.01f);
        detailSlider(drift, &NotePitchDetail::drift, 0.01f);
        detailSlider(vibrato, &NotePitchDetail::vibrato, 0.01f);
        transitions.onClick = [this] {
            if (auto* step = selected(); step && step->noteDetail)
                step->noteDetail->preserveTransitions = transitions.getToggleState();
            validate();
        };
        hum.onChange = [this] {
            if (auto* step = selected()) step->cleanup.hum = hum.getSelectedId() == 1 ? 0 : (hum.getSelectedId() == 2 ? 50 : 60);
            validate();
        };
        amount.onValueChange = [this] {
            if (auto* step = selected())
            {
                if (step->kind == ClipProcessKind::cleanup) step->cleanup.reduction = static_cast<float>(amount.getValue());
                else step->semitones = static_cast<float>(amount.getValue());
            }
            validate();
        };
        profileStart.onValueChange = [this] {
            if (auto* step = selected()) step->cleanup.profileStart = profileStart.getValue();
            validate();
        };
        profileLength.onValueChange = [this] {
            if (auto* step = selected()) step->cleanup.profileLength = profileLength.getValue();
            validate();
        };
        earlier.onClick = [this] { move(-1); };
        later.onClick = [this] { move(1); };
        remove.onClick = [this] {
            const auto index = stepChoice.getSelectedItemIndex();
            if (selected()) steps.erase(steps.begin() + index);
            populate(std::max(0, index - 1));
        };
        original.onClick = [this] { if (audition) audition({}); };
        processed.onClick = [this] { if (audition) audition(steps); };
        stop.onClick = [this] { if (stopPreview) stopPreview(); };
        apply = [this] { return submit && submit(steps); };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, stepLabel, stepChoice);
            enabled.setBounds(SettingsPanel::nextRow(area));
            if (amount.isVisible()) placeRow(area, amountLabel, amount);
            if (profileStart.isVisible())
            {
                placeRow(area, startLabel, profileStart);
                placeRow(area, lengthLabel, profileLength);
                placeRow(area, humLabel, hum);
                clicks.setBounds(SettingsPanel::nextRow(area));
            }
            if (cents.isVisible())
            {
                placeRow(area, centsLabel, cents);
                placeRow(area, strengthLabel, strength);
                placeRow(area, driftLabel, drift);
                placeRow(area, vibratoLabel, vibrato);
                transitions.setBounds(SettingsPanel::nextRow(area));
            }
            auto row = SettingsPanel::nextRow(area);
            for (auto* button : {&earlier, &later, &remove})
            {
                button->setBounds(row.removeFromLeft(145));
                row.removeFromLeft(SettingsPanel::padding);
            }
            row = SettingsPanel::nextRow(area);
            for (auto* button : {&original, &processed, &stop})
            {
                button->setBounds(row.removeFromLeft(145));
                row.removeFromLeft(SettingsPanel::padding);
            }
        };
        constexpr auto heightForTenRows = 10 * SettingsPanel::rowHeight + 9 * SettingsPanel::padding;
        setPreferredContentSize(650, heightForTenRows, heightForTenRows);
        populate(0);
    }

    ~ClipProcessView() override { if (stopPreview) stopPreview(); }
    std::function<bool(std::vector<ClipProcessStep>)> submit;
    std::function<void(std::vector<ClipProcessStep>)> audition;
    std::function<void()> stopPreview;

private:
    ClipProcessStep* selected()
    {
        const auto i = stepChoice.getSelectedItemIndex();
        return juce::isPositiveAndBelow(i, static_cast<int>(steps.size())) ? &steps[static_cast<size_t>(i)] : nullptr;
    }

    void move(int direction)
    {
        const auto i = stepChoice.getSelectedItemIndex();
        if (!selected() || !juce::isPositiveAndBelow(i + direction, static_cast<int>(steps.size()))) return;
        std::swap(steps[static_cast<size_t>(i)], steps[static_cast<size_t>(i + direction)]);
        populate(i + direction);
    }

    void populate(int selection)
    {
        stepChoice.clear(juce::dontSendNotification);
        for (const auto& step : steps)
        {
            const auto* name = step.kind == ClipProcessKind::cleanup ? "Recording cleanup" :
                               step.kind == ClipProcessKind::notePitch ? "Note pitch" :
                               step.kind == ClipProcessKind::pitchEnvelope ? "Transposition envelope" : "Transpose audio";
            stepChoice.addItem(tr(name) + "   " + juce::String(step.first, 2) + " - " + juce::String(step.last, 2) + " s",
                               stepChoice.getNumItems() + 1);
        }
        stepChoice.setSelectedItemIndex(selection, juce::dontSendNotification);
        showStep();
    }

    void showStep()
    {
        const auto* step = selected();
        const auto isCleanup = step && step->kind == ClipProcessKind::cleanup;
        const auto* detail = step && step->noteDetail ? &*step->noteDetail : nullptr;
        enabled.setEnabled(step != nullptr);
        amount.setEnabled(step != nullptr);
        amount.setVisible(!step || step->kind != ClipProcessKind::pitchEnvelope);
        amountLabel.setVisible(amount.isVisible());
        remove.setEnabled(step != nullptr);
        earlier.setEnabled(stepChoice.getSelectedItemIndex() > 0);
        later.setEnabled(step && stepChoice.getSelectedItemIndex() + 1 < static_cast<int>(steps.size()));
        for (auto* field : std::array<juce::Component*, 7>{&startLabel, &profileStart, &lengthLabel, &profileLength, &humLabel, &hum, &clicks})
            field->setVisible(isCleanup);
        for (auto* field : std::array<juce::Component*, 9>{&centsLabel, &cents, &strengthLabel, &strength,
                       &driftLabel, &drift, &vibratoLabel, &vibrato, &transitions})
            field->setVisible(detail != nullptr);
        amount.setRange(isCleanup ? 0 : -24, isCleanup ? 36 : 24, detail ? 1 : 0.01);
        setUiCaption(amountLabel, isCleanup ? "Noise reduction (dB)" : "Semitones");
        if (step)
        {
            enabled.setToggleState(step->enabled, juce::dontSendNotification);
            amount.setValue(isCleanup ? step->cleanup.reduction : step->semitones, juce::dontSendNotification);
            if (isCleanup)
            {
                for (auto* slider : {&profileStart, &profileLength}) slider->setRange(0, step->last - step->first, 0.001);
                profileStart.setValue(step->cleanup.profileStart, juce::dontSendNotification);
                profileLength.setValue(step->cleanup.profileLength, juce::dontSendNotification);
                hum.setSelectedId(step->cleanup.hum == 0 ? 1 : (step->cleanup.hum == 50 ? 2 : 3), juce::dontSendNotification);
                clicks.setToggleState(step->cleanup.clicks, juce::dontSendNotification);
            }
        }
        if (detail)
        {
            cents.setValue(detail->cents, juce::dontSendNotification);
            strength.setValue(detail->strength * 100.0, juce::dontSendNotification);
            drift.setValue(detail->drift * 100.0, juce::dontSendNotification);
            vibrato.setValue(detail->vibrato * 100.0, juce::dontSendNotification);
            transitions.setToggleState(detail->preserveTransitions, juce::dontSendNotification);
        }
        validate();
        if (layout) layout(panelContent.getLocalBounds());
    }

    void validate()
    {
        const auto valid = std::all_of(steps.begin(), steps.end(), [](const auto& step) { return step.valid(step.last); });
        done.setEnabled(valid);
        processed.setEnabled(valid);
        setStatus(valid ? juce::String{} : juce::String("Choose a quiet noise profile inside the clip."));
    }

    std::vector<ClipProcessStep> steps;
    juce::Label stepLabel, amountLabel, startLabel, lengthLabel, humLabel, centsLabel, strengthLabel, driftLabel, vibratoLabel;
    juce::ComboBox stepChoice, hum;
    juce::ToggleButton enabled{"Enable step"}, clicks{"Remove clicks"}, transitions{"Preserve transitions"};
    juce::Slider amount, profileStart, profileLength, cents, strength, drift, vibrato;
    juce::TextButton earlier{"Move earlier"}, later{"Move later"}, remove{"Remove step"}, original{"Listen to original"},
                     processed{"Listen with edits"}, stop{"Stop preview"};
};
}
