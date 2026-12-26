#pragma once

#include "NotePitchEditing.h"
#include "SoundToolViews.h"

namespace studio
{
class NotePitchView final : public SoundToolView
{
    class Grid final : public juce::Component
    {
    public:
        explicit Grid(NotePitchView& editor) : owner(editor) {}

        void paint(juce::Graphics& g) override
        {
            g.fillAll(background);
            g.setFont(juce::FontOptions(11.0f));
            for (int pitch = owner.low; pitch <= owner.high; ++pitch)
            {
                const auto y = row(pitch);
                const auto white = std::array{true, false, true, false, true, true, false, true, false, true, false, true}[pitch % 12];
                g.setColour(white ? panel.brighter(0.08f) : panel);
                g.fillRect(plot().getX(), y, plot().getWidth(), rowHeight());
                if (pitch % 12 == 0)
                {
                    g.setColour(secondary);
                    g.drawText("C" + juce::String(pitch / 12 - 1), 3, y, plot().getX() - 6, rowHeight(), juce::Justification::centredRight);
                }
            }
            g.setColour(secondary.withAlpha(0.2f));
            for (int mark = 1; mark < 10; ++mark)
            {
                const auto x = plot().getX() + plot().getWidth() * mark / 10;
                g.drawVerticalLine(x, static_cast<float>(plot().getY()), static_cast<float>(plot().getBottom()));
            }
            for (size_t i = 0; i < owner.notes.size(); ++i)
            {
                const auto& note = owner.notes[i];
                const auto rectangle = bounds(note);
                if (i == owner.active)
                {
                    const auto area = plot();
                    const auto unshifted = rectangle.withY(row(note.midi));
                    g.setColour(secondary.withAlpha(0.45f));
                    g.drawRoundedRectangle(unshifted.toFloat(), 3, 1.0f);
                    g.setColour(accent.withAlpha(0.45f));
                    g.drawVerticalLine(rectangle.getX(), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
                    g.drawVerticalLine(rectangle.getRight(), static_cast<float>(area.getY()), static_cast<float>(area.getBottom()));
                }
                g.setColour(i == owner.active ? accent.brighter(0.2f) : accent.withAlpha(0.55f));
                g.fillRoundedRectangle(rectangle.toFloat(), 3);
                if (i == owner.active && note.detail.preserveTransitions)
                {
                    const auto taper = std::min(rectangle.getWidth() / 2, juce::roundToInt(0.02 * plot().getWidth() / owner.reference.duration()));
                    g.setColour(background.withAlpha(0.38f));
                    g.fillRect(rectangle.withWidth(taper));
                    g.fillRect(rectangle.withLeft(rectangle.getRight() - taper));
                }
            }
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            const auto found = std::find_if(owner.notes.begin(), owner.notes.end(), [&](const auto& note) { return bounds(note).contains(event.getPosition()); });
            if (found == owner.notes.end()) { dragged = false; return; }
            owner.active = static_cast<size_t>(found - owner.notes.begin());
            initial = *found;
            const auto noteBounds = bounds(initial);
            const auto edgeWidth = std::min(6, noteBounds.getWidth() / 4);
            edge = event.x - noteBounds.getX() < edgeWidth ? -1 : (noteBounds.getRight() - event.x <= edgeWidth ? 1 : 0);
            dragged = true;
            owner.refresh();
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!dragged) return;
            auto& note = owner.notes[owner.active];
            if (!edge)
                note.shift = std::clamp(initial.shift - juce::roundToInt(static_cast<float>(event.getDistanceFromDragStartY()) / rowHeight()), -24.0f, 24.0f);
            else
            {
                const auto offset = event.getDistanceFromDragStartX() * owner.reference.duration() / std::max(1, plot().getWidth());
                owner.changeEdge(edge < 0, (edge < 0 ? initial.first : initial.last) + offset);
            }
            owner.refresh();
        }

        void mouseUp(const juce::MouseEvent&) override { dragged = false; owner.expandPitchRange(); }

    private:
        juce::Rectangle<int> plot() const { return getLocalBounds().reduced(5).withTrimmedLeft(28); }
        int rowHeight() const { return std::max(1, plot().getHeight() / (owner.high - owner.low + 1)); }
        int row(int pitch) const { return plot().getY() + (owner.high - std::clamp(pitch, owner.low, owner.high)) * rowHeight(); }
        juce::Rectangle<int> bounds(const EditablePitchNote& note) const
        {
            const auto area = plot();
            const auto x = [&](double time) { return area.getX() + juce::roundToInt(time * area.getWidth() / owner.reference.duration()); };
            const auto position = row(note.midi) - juce::roundToInt((note.shift + note.detail.cents * 0.01f) * rowHeight());
            const auto y = std::clamp(position, row(owner.high), row(owner.low));
            return {x(note.first), y, std::max(1, x(note.last) - x(note.first)), rowHeight()};
        }

        NotePitchView& owner;
        EditablePitchNote initial{};
        int edge = 0;
        bool dragged = false;
    };

public:
    explicit NotePitchView(Clip clip)
        : SoundToolView("Edit note pitch", "Edit one note at a time from a vocal or another monophonic recording.",
                        TrackBadge::waveform, "Detected notes"), reference(std::move(clip)), plot(*this)
    {
        plot.setComponentID("note-pitch-grid");
        panelContent.addAndMakeVisible(plot);
        cancel.setComponentID("note-pitch-cancel");
        done.setComponentID("note-pitch-apply");
        panelContent.addAndMakeVisible(detectionProgress);
        detectionProgress.setPercentageDisplay(false);
        configureSlider(shift, -24, 24, 1, 0);
        configureSlider(cents, -99, 99, 1, 0);
        for (auto* field : {&strength, &drift, &vibrato}) configureSlider(*field, 0, 100, 1, 0);
        configureSlider(first, 0, reference.duration(), 0.001, 0);
        configureSlider(last, 0, reference.duration(), 0.001, reference.duration());
        addRow(shiftLabel, shift, "Semitones");
        addRow(centsLabel, cents, "Cents");
        addRow(strengthLabel, strength, "Correction strength (%)");
        addRow(driftLabel, drift, "Drift reduction (%)");
        addRow(vibratoLabel, vibrato, "Vibrato reduction (%)");
        addRow(firstLabel, first, "Note start (s)");
        addRow(lastLabel, last, "Note end (s)");
        shift.setComponentID("note-pitch-semitones");
        cents.setComponentID("note-pitch-cents");
        strength.setComponentID("note-pitch-strength");
        drift.setComponentID("note-pitch-drift");
        vibrato.setComponentID("note-pitch-vibrato");
        first.setComponentID("note-pitch-start");
        last.setComponentID("note-pitch-end");
        transitions.setComponentID("note-pitch-transitions");
        setUiCaption(transitions, "Preserve transitions");
        setUiTooltip(transitions, "Blend more of the original attack and release within this note's boundaries.");
        panelContent.addAndMakeVisible(transitions);
        original.setComponentID("note-pitch-original");
        edited.setComponentID("note-pitch-preview");
        shift.onValueChange = [this] {
            if (active < notes.size()) notes[active].shift = static_cast<float>(shift.getValue());
            expandPitchRange();
            refresh();
        };
        const auto detailSlider = [this](juce::Slider& field, float NotePitchDetail::* member, float scale) {
            field.onValueChange = [this, &field, member, scale] {
                if (active < notes.size()) notes[active].detail.*member = static_cast<float>(field.getValue()) * scale;
                expandPitchRange();
                refresh();
            };
        };
        detailSlider(cents, &NotePitchDetail::cents, 1);
        detailSlider(strength, &NotePitchDetail::strength, 0.01f);
        detailSlider(drift, &NotePitchDetail::drift, 0.01f);
        detailSlider(vibrato, &NotePitchDetail::vibrato, 0.01f);
        transitions.onClick = [this] {
            if (active < notes.size()) notes[active].detail.preserveTransitions = transitions.getToggleState();
            refresh();
        };
        first.onValueChange = [this] { changeEdge(true, first.getValue()); refresh(); };
        last.onValueChange = [this] { changeEdge(false, last.getValue()); refresh(); };
        for (auto* button : {&original, &edited, &stop})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        original.onClick = [this] { if (audition) audition({}); };
        edited.onClick = [this] { if (audition) audition(changes()); };
        stop.onClick = [this] { if (stopPreview) stopPreview(); };
        apply = [this] { return submit && submit(changes()); };
        layout = [this](juce::Rectangle<int> area) {
            using GridLayout = SettingsPanel;
            constexpr auto rowsHeight = 8 * (GridLayout::rowHeight + GridLayout::padding);
            plot.setBounds(area.removeFromTop(area.getHeight() - rowsHeight));
            detectionProgress.setBounds(plot.getBounds().withSizeKeepingCentre(180, 12));
            area.removeFromTop(GridLayout::padding);
            placeRow(area, shiftLabel, shift);
            placeRow(area, centsLabel, cents);
            placeRow(area, strengthLabel, strength);
            placeRow(area, driftLabel, drift);
            placeRow(area, vibratoLabel, vibrato);
            placeRow(area, firstLabel, first);
            placeRow(area, lastLabel, last);
            auto row = GridLayout::nextRow(area);
            for (auto* button : {&original, &edited, &stop})
            {
                button->setBounds(row.removeFromLeft(145));
                row.removeFromLeft(GridLayout::padding);
            }
            transitions.setBounds(row.removeFromRight(174));
        };
        setPreferredContentSize(760, 498, 442);
        refresh();
        setStatus("Detecting notes...");
    }

    ~NotePitchView() override
    {
        cancelled->store(true, std::memory_order_relaxed);
        if (stopPreview) stopPreview();
    }

    void setDetectionError(const juce::String& error)
    {
        detectionProgress.setVisible(false);
        setStatus(error);
    }

    void setNotes(std::vector<EditablePitchNote> detected)
    {
        detectionProgress.setVisible(false);
        notes = std::move(detected);
        if (!notes.empty())
        {
            const auto [bottom, top] = std::minmax_element(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.midi < b.midi; });
            low = std::max(0, bottom->midi - 9);
            high = std::min(127, top->midi + 9);
        }
        setStatus({});
        refresh();
    }

    std::function<bool(std::vector<ClipProcessStep>)> submit;
    std::function<void(std::vector<ClipProcessStep>)> audition;
    std::function<void()> stopPreview;
    const std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);

private:
    void expandPitchRange()
    {
        if (active >= notes.size()) return;
        const auto& note = notes[active];
        const auto pitch = std::clamp(note.midi + juce::roundToInt(note.shift + note.detail.cents * 0.01f), 0, 127);
        if (pitch < low) low = std::max(0, pitch - 2);
        if (pitch > high) high = std::min(127, pitch + 2);
        plot.repaint();
    }

    void changeEdge(bool left, double time)
    {
        if (active >= notes.size()) return;
        auto& note = notes[active];
        const auto minimum = std::min(0.045, note.last - note.first);
        const auto lower = left ? (active == 0 ? 0.0 : notes[active - 1].last) : note.first + minimum;
        const auto upper = left ? note.last - minimum : (active + 1 == notes.size() ? reference.duration() : notes[active + 1].first);
        if (lower <= upper) (left ? note.first : note.last) = std::clamp(time, lower, upper);
    }

    std::vector<ClipProcessStep> changes() const
    {
        std::vector<ClipProcessStep> result;
        for (const auto& note : notes)
            if (note.changesPitch())
                result.push_back({ClipProcessKind::notePitch, true, reference.in + note.first,
                                  std::min(reference.out, reference.in + note.last), note.shift, {}, note.detail});
        return result;
    }

    void refresh()
    {
        const auto ready = active < notes.size();
        transitions.setEnabled(ready);
        if (ready)
        {
            const auto& note = notes[active];
            shift.setValue(note.shift, juce::dontSendNotification);
            cents.setValue(note.detail.cents, juce::dontSendNotification);
            strength.setValue(note.detail.strength * 100.0, juce::dontSendNotification);
            drift.setValue(note.detail.drift * 100.0, juce::dontSendNotification);
            vibrato.setValue(note.detail.vibrato * 100.0, juce::dontSendNotification);
            first.setValue(note.first, juce::dontSendNotification);
            last.setValue(note.last, juce::dontSendNotification);
            transitions.setToggleState(note.detail.preserveTransitions, juce::dontSendNotification);
        }
        for (auto* slider : {&shift, &cents, &strength, &drift, &vibrato, &first, &last}) slider->setEnabled(ready);
        const auto changed = std::any_of(notes.begin(), notes.end(), [](const auto& note) { return note.changesPitch(); });
        done.setEnabled(changed);
        edited.setEnabled(changed);
        plot.repaint();
    }

    Clip reference;
    std::vector<EditablePitchNote> notes;
    size_t active = 0;
    int low = 48, high = 72;
    Grid plot;
    double detectionProgressValue = -1;
    juce::ProgressBar detectionProgress{detectionProgressValue};
    juce::Label shiftLabel, centsLabel, strengthLabel, driftLabel, vibratoLabel, firstLabel, lastLabel;
    juce::Slider shift, cents, strength, drift, vibrato, first, last;
    juce::ToggleButton transitions{"Preserve transitions"};
    juce::TextButton original{"Listen to original"}, edited{"Listen with edits"}, stop{"Stop preview"};
};
}
