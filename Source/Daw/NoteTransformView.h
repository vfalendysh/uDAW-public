#pragma once

#include "MidiGroove.h"
#include "MidiNoteEdits.h"
#include "SoundToolViews.h"
#include "../Shared/UserWorkspace.h"

namespace studio
{
class NoteTransformView final : public SoundToolView
{
    class Diagram final : public juce::Component
    {
    public:
        Diagram(const MidiPattern& before, const MidiPattern& after) : original(before), changed(after) {}

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat();
            g.setColour(panel);
            g.fillRoundedRectangle(bounds, 6);
            const auto area = bounds.reduced(SettingsPanel::padding);
            auto low = 127, high = 0;
            for (const auto* pattern : {&original, &changed})
                for (const auto& note : pattern->notes)
                {
                    low = std::min(low, note.key);
                    high = std::max(high, note.key);
                }
            if (low > high) return;
            const auto row = area.getHeight() / std::max(12, high - low + 1);
            const auto width = area.getWidth() / static_cast<float>(original.beats);
            g.setColour(grid);
            const auto spacing = std::max(1.0, std::ceil(original.beats / 24));
            for (auto beat = 0.0; beat < original.beats; beat += spacing)
                g.drawVerticalLine(juce::roundToInt(area.getX() + beat * width), area.getY(), area.getBottom());
            const auto paint = [&](const MidiPattern& pattern, bool before) {
                for (const auto& note : pattern.notes)
                {
                    const auto x = area.getX() + note.beat * width;
                    const auto y = area.getCentreY() + (0.5f * (high + low) - note.key) * row - row * 0.5f;
                    const juce::Rectangle<float> box(static_cast<float>(x), y, std::max(2.0f, static_cast<float>(note.length * width)), row);
                    g.setColour(before ? secondary.withAlpha(0.8f) : accent.withAlpha(0.36f + note.velocity / 220.0f));
                    if (before) g.drawRoundedRectangle(box, 2, 1);
                    else g.fillRoundedRectangle(box.reduced(0.6f), 2);
                }
            };
            paint(changed, false);
            paint(original, true);
        }

    private:
        const MidiPattern& original;
        const MidiPattern& changed;
    };
    using Grid = SettingsPanel;
    enum Operation { quantize, transpose, length, velocity, strum, humanize, legato, useGroove, timingRamp };
    static constexpr std::array spreadBeats {1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1.0};

public:
    NoteTransformView(MidiPattern pattern, std::set<int> selection, double grid)
        : SoundToolView("Transform notes", "Preview changes to the selected notes or the entire pattern.",
                        TrackBadge::piano, "Note transformation"), original(std::move(pattern)), result(original),
          selected(std::move(selection)), step(grid), diagram(original, result)
    {
        constexpr std::array names {"Quantize note starts", "Transpose", "Scale note lengths", "Scale velocities", "Strum chords",
                                    "Humanize notes", "Make legato", "Apply saved groove", "Timing Ramp"};
        Grid::styleChoice(operation, "Operation");
        configureChoice(operation, names, quantize);
        addRow(operationLabel, operation, "Operation");
        addRow(amountLabel, amount, "Strength (%)");
        const auto addChoice = [this](juce::Label& label, juce::ComboBox& field, const char* title,
                                      const auto& names, int selectedIndex, const char* id) {
            Grid::styleChoice(field, title);
            configureChoice(field, names, selectedIndex);
            addRow(label, field, title);
            field.setComponentID(id);
            field.onChange = [this] { updateResult(); };
        };
        addChoice(directionLabel, direction, "Strum direction", std::array {"Low to high", "High to low"},
                  0, "note-strum-direction");
        addChoice(spreadLabel, spread, "Maximum spread", std::array {"1/128", "1/64", "1/32", "1/16", "1/8", "1/4"},
                  2, "note-strum-spread");
        addChoice(endsLabel, ends, "Note ends", std::array {"Move with starts", "Keep fixed"},
                  0, "note-strum-ends");
        addChoice(rampDirectionLabel, rampDirection, "Ramp direction", std::array {"Speed up", "Slow down"},
                  0, "note-ramp-direction");
        addRow(curveLabel, curve, "Curve (%)");
        configureSlider(curve, -100, 100, 1, 0);
        curve.onValueChange = [this] { updateResult(); };
        setUiTooltip(curve, "Negative values put the notes closer together at the end. Positive values bring the first notes closer together.");
        setUiTooltip(spread, "Maximum time from the first to the last note of a chord.");
        operation.setComponentID("note-transform-operation");
        amount.setComponentID("note-transform-amount");
        curve.setComponentID("note-strum-curve");
        diagram.setComponentID("note-transform-diagram");
        overlays.setComponentID("note-transform-legend");
        preview.setComponentID("note-transform-preview");
        cancel.setComponentID("note-transform-cancel");
        done.setComponentID("note-transform-apply");
        setUiCaption(overlays, "Original note outlines and transformed notes");
        overlays.setColour(juce::Label::textColourId, secondary);
        panelContent.addAndMakeVisible(overlays);
        panelContent.addAndMakeVisible(diagram);
        for (auto* button : {&saveGroove, &loadGroove, &preview})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        setUiTooltip(saveGroove, "Save the original note timing as a reusable groove.");
        setUiTooltip(loadGroove, "Load a reusable groove and preview it on these notes.");
        saveGroove.onClick = [this] { chooseGroove(true); };
        loadGroove.onClick = [this] { chooseGroove(false); };
        preview.onClick = [this] {
            if (!audition) return;
            if (selected.empty()) { audition(result); return; }
            auto excerpt = result;
            excerpt.notes.clear();
            for (const auto index : selected)
                if (juce::isPositiveAndBelow(index, result.notes.size()))
                    excerpt.notes.push_back(result.notes[static_cast<size_t>(index)]);
            if (excerpt.notes.empty()) return;
            const auto start = std::min_element(excerpt.notes.begin(), excerpt.notes.end(),
                [](const auto& a, const auto& b) { return a.beat < b.beat; })->beat;
            for (auto& note : excerpt.notes) note.beat -= start;
            excerpt.controls.clear();
            excerpt.beats -= start;
            audition(excerpt);
        };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, operationLabel, operation);
            if (direction.isVisible())
            {
                placeRow(area, directionLabel, direction);
                placeRow(area, spreadLabel, spread);
                placeRow(area, curveLabel, curve);
                placeRow(area, endsLabel, ends);
            }
            if (rampDirection.isVisible())
                placeRow(area, rampDirectionLabel, rampDirection);
            if (amount.isVisible())
                placeRow(area, amountLabel, amount);
            overlays.setBounds(Grid::nextRow(area));
            const auto buttonsHeight = Grid::rowHeight + Grid::padding;
            diagram.setBounds(area.removeFromTop(area.getHeight() - buttonsHeight));
            area.removeFromTop(Grid::padding);
            auto buttons = Grid::nextRow(area);
            saveGroove.setBounds(buttons.removeFromLeft(122));
            buttons.removeFromLeft(Grid::padding);
            loadGroove.setBounds(buttons.removeFromLeft(122));
            preview.setBounds(buttons.removeFromRight(90));
        };
        apply = [this] { return result == original || (result.valid() && submit && submit(result)); };
        operation.onChange = [this] { selectOperation(); };
        amount.onValueChange = [this] { updateResult(); };
        const auto height = 7 * (Grid::rowHeight + Grid::padding) + diagramHeight;
        setPreferredContentSize(662, height, height);
        selectOperation();
    }

    ~NoteTransformView() override { if (stopAudition) stopAudition(); }
    std::function<bool(MidiPattern)> submit;
    std::function<int(int, double)> constrainPitch;
    std::function<void(const MidiPattern&)> audition;
    std::function<void()> stopAudition;

private:
    void selectOperation()
    {
        const auto mode = operation.getSelectedId() - 1;
        const auto set = [&](const char* label, double low, double high, double value) {
            setUiCaption(amountLabel, label);
            setUiTitle(amount, label);
            configureSlider(amount, low, high, 1, value);
        };
        switch (mode)
        {
            case transpose: set("Semitones", -24, 24, 0); break;
            case length: case velocity: set("Scale (%)", 10, 200, 100); break;
            case timingRamp: set("Strength (%)", 0, 100, 50); break;
            case strum: break;
            case humanize: set("Humanize amount (%)", 0, 100, 50); break;
            default: set("Strength (%)", 0, 100, 75); break;
        }
        for (juce::Component* component : std::initializer_list<juce::Component*>{
                 &directionLabel, &direction, &spreadLabel, &spread, &curveLabel, &curve, &endsLabel, &ends})
            component->setVisible(mode == strum);
        rampDirection.setVisible(mode == timingRamp);
        rampDirectionLabel.setVisible(mode == timingRamp);
        amount.setVisible(mode != strum);
        amountLabel.setVisible(mode != strum);
        amount.setEnabled(mode != legato);
        // The panel keeps its size when the number of visible controls changes.
        layout(panelContent.getLocalBounds());
        updateResult();
    }

    void updateResult()
    {
        result = original;
        const auto value = amount.getValue();
        juce::Random random{0x1354};
        switch (operation.getSelectedId() - 1)
        {
            case quantize: quantizeMidiNotes(result, selected, step, value * 0.01, MidiQuantize::starts); break;
            case transpose: case length:
                for (size_t i = 0; i < result.notes.size(); ++i)
                {
                    if (!selected.empty() && !selected.contains(static_cast<int>(i))) continue;
                    auto& note = result.notes[i];
                    if (operation.getSelectedId() == transpose + 1)
                    {
                        const auto pitch = std::clamp(note.key + static_cast<int>(value), 0, 127);
                        if (pitch != note.key) note.key = constrainPitch ? constrainPitch(pitch, note.beat) : pitch;
                    }
                    else
                        note.length = std::clamp(note.length * value * 0.01, MidiPattern::minimumLength,
                                                 std::max(MidiPattern::minimumLength, result.beats - note.beat));
                }
                break;
            case velocity: adjustMidiVelocity(result, selected, value * 0.01, 0); break;
            case strum:
                strumMidiNotes(result, selected, {
                    direction.getSelectedId() == 1 ? MidiStrum::Direction::lowToHigh : MidiStrum::Direction::highToLow,
                    spreadBeats[static_cast<size_t>(spread.getSelectedItemIndex())], curve.getValue() * 0.01,
                    ends.getSelectedId() == 1 ? MidiStrum::Ends::move : MidiStrum::Ends::fixed});
                break;
            case timingRamp:
                rampMidiNotes(result, selected, (rampDirection.getSelectedId() == 1 ? -value : value) * 0.01);
                break;
            case humanize: humanizeMidiNotes(result, selected, step * value / 800, juce::roundToInt(value / 5), random); break;
            case legato: legatoMidiNotes(result, selected); break;
            case useGroove: if (groove) groove->apply(result, selected, value * 0.01); break;
            default: break;
        }
        diagram.repaint();
        setStatus(operation.getSelectedId() == useGroove + 1 && !groove ? "Load a groove to apply it." :
            result == original ? juce::String("No note changes.") : juce::String{});
        done.setEnabled(result != original && result.valid());
    }

    void chooseGroove(bool writing)
    {
        if (chooser) return;
        using Browser = juce::FileBrowserComponent;
        auto initial = userWorkspace::folder(userWorkspace::groovePresets);
        if (writing) initial = initial.getChildFile("Pattern.udaw-groove");
        chooser = std::make_unique<juce::FileChooser>(tr(writing ? "Save groove template" : "Load groove template"), initial, "*.udaw-groove");
        chooser->launchAsync((writing ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode) | Browser::canSelectFiles,
            [safe = juce::Component::SafePointer<NoteTransformView>(this), writing](const juce::FileChooser& dialog) {
                const auto file = dialog.getResult();
                juce::MessageManager::callAsync([safe, writing, file] {
                    auto* view = safe.getComponent();
                    if (!view) return;
                    view->chooser.reset();
                    if (file == juce::File{}) return;
                    if (writing)
                    {
                        const auto captured = MidiGroove::capture(view->original, view->selected, view->step);
                        const auto stored = captured && file.hasFileExtension(".udaw-groove") && captured->save(file);
                        view->setStatus(stored ? "Groove template saved." : "Could not save the groove template.");
                    }
                    else if (const auto loaded = MidiGroove::load(file))
                    {
                        view->groove = loaded;
                        view->operation.setSelectedId(useGroove + 1, juce::dontSendNotification);
                        view->selectOperation();
                    }
                    else view->setStatus("Could not load the groove template.");
                });
            });
    }

    static constexpr int diagramHeight = 180;
    MidiPattern original, result;
    std::set<int> selected;
    double step = 0.25;
    Diagram diagram;
    juce::ComboBox operation, direction, spread, ends, rampDirection;
    juce::Label amountLabel, operationLabel, directionLabel, spreadLabel, endsLabel, rampDirectionLabel, curveLabel, overlays;
    juce::Slider amount, curve;
    juce::TextButton saveGroove {tr("Save groove...")}, loadGroove {tr("Load groove...")}, preview {tr("Preview")};
    std::unique_ptr<juce::FileChooser> chooser;
    std::optional<MidiGroove> groove;
};
}
