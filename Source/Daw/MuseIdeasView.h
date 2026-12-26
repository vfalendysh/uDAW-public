#pragma once

#include "MuseIdeas.h"

namespace studio
{
class MuseDragButton : public juce::TextButton
{
public:
    std::function<MuseSketch()> dragContents;

    void mouseDrag(const juce::MouseEvent& event) override
    {
        juce::TextButton::mouseDrag(event);
        if (event.getDistanceFromDragStart() < 5 || !dragContents) return;
        auto* drag = juce::DragAndDropContainer::findParentDragContainerFor(this);
        if (!drag || drag->isDragAndDropActive()) return;
        const auto items = dragContents();
        if (!items.empty()) drag->startDragging(museDragPayload(items), this);
    }
};

class MuseIdeasView final : public juce::Component, public juce::DragAndDropTarget
{
public:
    static constexpr int height = 100, minimumWidth = 710;
    std::function<void()> scopeChanged, styleChanged, preferencesChanged, loadIdea, addSelected, stopPreview;
    std::function<void(int)> audition;
    std::function<void(bool)> commit;

    MuseIdeasView()
    {
        setComponentID("muse-ideas");
        initialiseChoice(scope, "muse-scope", "Phrase range", "Choose the part of the source track to explore.", museScopes);
        initialiseChoice(mood, "muse-mood", "Harmony direction", "Choose a way to harmonize the phrase.", museMoods);
        initialiseChoice(midiStyle, "muse-midi-style", "MIDI style", "Choose held or arpeggiated chords.",
                         std::array{"Held chords", "Arpeggio"});
        initialiseChoice(duration, "muse-chord-duration", "Chord duration", "Set the length of the selected chord in quarter-note beats.",
                         std::array{"1/2 beat", "1 beat", "2 beats", "3 beats", "4 beats", "6 beats", "8 beats", "16 beats"});
        scope.onChange = [this] { if (scopeChanged) scopeChanged(); };
        mood.onChange = [this] { if (styleChanged) styleChanged(); };
        midiStyle.onChange = [this] { if (preferencesChanged) preferencesChanged(); };
        duration.onChange = [this] {
            if (selected >= 0 && duration.getSelectedId() > 0)
            {
                sketch[static_cast<size_t>(selected)].beats = lengths[static_cast<size_t>(duration.getSelectedId() - 1)];
                changed();
            }
        };
        initialise(playIdea, "Play idea", "Loop the source phrase with this harmony.");
        initialise(useIdea, "Use idea", "Copy this harmony into the sketch.");
        initialise(playChord, "Play chord", "Hear the selected chord against the source phrase.");
        initialise(playSketch, "Play sketch", "Hear the sketch against the source phrase.");
        initialise(stop, "Stop", "Stop the Muse preview.");
        initialise(add, "+ Chord", "Add the selected chord to the sketch.");
        initialise(earlier, "<", "Move the selected chord earlier.");
        initialise(later, ">", "Move the selected chord later.");
        initialise(remove, "X", "Remove the selected chord from the sketch.");
        initialise(chordLane, "Chord lane", "Click to place the sketch at the playhead, or drag it onto the Chord Track.");
        initialise(midi, "Add MIDI", "Create an editable MIDI clip on a new track.");
        initialise(follow, "Follow chords", "Highlight the chord at the playhead on the piano and fretboard.");
        follow.setToggleable(true);
        follow.setClickingTogglesState(true);
        follow.onClick = [this] { if (preferencesChanged) preferencesChanged(); };
        playIdea.setComponentID("muse-play-idea");
        useIdea.setComponentID("muse-use-idea");
        playChord.setComponentID("muse-play-chord");
        playSketch.setComponentID("muse-play-sketch");
        chordLane.setComponentID("muse-add-chord-lane");
        midi.setComponentID("muse-add-midi");
        follow.setComponentID("muse-follow-chords");
        playIdea.onClick = [this] { if (audition) audition(0); };
        playChord.onClick = [this] { if (audition) audition(1); };
        playSketch.onClick = [this] { if (audition) audition(2); };
        stop.onClick = [this] { if (stopPreview) stopPreview(); };
        useIdea.onClick = [this] { if (loadIdea) loadIdea(); };
        add.onClick = [this] { if (addSelected) addSelected(); };
        earlier.onClick = [this] { reorder(-1); };
        later.onClick = [this] { reorder(1); };
        remove.onClick = [this] {
            if (selected < 0) return;
            sketch.erase(sketch.begin() + selected);
            selected = std::min(selected, static_cast<int>(sketch.size()) - 1);
            changed();
        };
        chordLane.onClick = [this] { if (commit) commit(false); };
        chordLane.dragContents = [this] { return sketch; };
        midi.onClick = [this] { if (commit) commit(true); };

        for (auto* label : {&fit, &ideaText, &empty})
        {
            label->setColour(juce::Label::textColourId, secondary);
            label->setBorderSize({});
            label->setFont(juce::FontOptions(12.0f));
        }
        setUiCaption(empty, "Drag chords here, or add the selected chord.");
        for (auto* label : {&fit, &ideaText}) addAndMakeVisible(*label);
        fit.setComponentID("muse-chord-fit");
        ideaText.setComponentID("muse-idea-summary");

        addAndMakeVisible(stepsView);
        stepsView.setViewedComponent(&steps, false);
        stepsView.setScrollBarsShown(false, true);
        stepsView.setScrollBarThickness(7);
        steps.addChildComponent(empty);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            auto& button = buttons[i];
            styleButton(button);
            button.setToggleable(true);
            button.setWantsKeyboardFocus(true);
            button.onClick = [this, i] { selected = static_cast<int>(i); refresh(); };
            button.dragContents = [this, i] { return i < sketch.size() ? MuseSketch{sketch[i]} : MuseSketch{}; };
            steps.addChildComponent(button);
        }
        refresh();
    }

    void restore(MuseSketch value, int scopeIndex, int moodIndex, bool followChords, bool useArpeggio)
    {
        sketch = std::move(value);
        selected = -1;
        scope.setSelectedId(std::clamp(scopeIndex, 0, static_cast<int>(museScopes.size()) - 1) + 1, juce::dontSendNotification);
        mood.setSelectedId(std::clamp(moodIndex, 0, static_cast<int>(museMoods.size()) - 1) + 1, juce::dontSendNotification);
        midiStyle.setSelectedId(useArpeggio ? 2 : 1, juce::dontSendNotification);
        follow.setToggleState(followChords, juce::dontSendNotification);
        refresh();
    }

    void setIdea(const MuseSketch& idea)
    {
        juce::StringArray names;
        for (const auto& step : idea) names.add(museChordName(step));
        ideaText.setText(names.joinIntoString("  >  "), juce::dontSendNotification);
        playIdea.setEnabled(!idea.empty());
        useIdea.setEnabled(!idea.empty() && idea.size() <= museMaxSteps);
    }

    void setFit(juce::String message) { fit.setText(std::move(message), juce::dontSendNotification); }

    void setHasSelectedChord(bool active)
    {
        hasChord = active;
        add.setEnabled(hasChord && sketch.size() < museMaxSteps);
        playChord.setEnabled(hasChord);
    }

    void replace(MuseSketch value)
    {
        if (value.empty() || value.size() > museMaxSteps) return;
        sketch = std::move(value);
        selected = 0;
        changed();
    }

    void append(const MuseSketch& value)
    {
        if (value.empty() || sketch.size() + value.size() > museMaxSteps) return;
        selected = static_cast<int>(sketch.size());
        sketch.insert(sketch.end(), value.begin(), value.end());
        changed();
        stepsView.setViewPosition(selected * 72, 0);
    }

    const MuseSketch& draft() const { return sketch; }
    int scopeIndex() const { return std::max(0, scope.getSelectedId() - 1); }
    int moodIndex() const { return std::max(0, mood.getSelectedId() - 1); }
    bool followsChords() const { return follow.getToggleState(); }
    bool arpeggiates() const { return midiStyle.getSelectedId() == 2; }
    bool isInterestedInDragSource(const SourceDetails& source) override { return !museDraggedSketch(source.description).empty(); }
    void itemDropped(const SourceDetails& source) override { append(museDraggedSketch(source.description)); }

    void paint(juce::Graphics& g) override
    {
        g.setColour(background.interpolatedWith(panel, 0.40f));
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 5);
        g.setColour(grid);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 5, 1);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(6, 4);
        auto first = area.removeFromTop(23);
        place(first, scope, 126);
        place(first, mood, 115);
        place(first, playIdea, 64);
        place(first, useIdea, 63);
        place(first, playChord, 72);
        place(first, stop, 46);
        place(first, follow, 99);
        area.removeFromTop(3);
        auto second = area.removeFromTop(23);
        place(second, add, 65);
        place(second, earlier, 20);
        place(second, later, 20);
        place(second, remove, 20);
        place(second, duration, 78);
        place(second, chordLane, 84);
        place(second, midiStyle, 98);
        place(second, midi, 71);
        place(second, playSketch, 81);
        area.removeFromTop(3);
        stepsView.setBounds(area.removeFromTop(27));
        auto detail = area.removeFromTop(15);
        ideaText.setBounds(detail.removeFromRight(detail.getWidth() / 2));
        fit.setBounds(detail);
        layoutSteps();
    }

private:
    static constexpr std::array lengths {0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 16.0};

    void initialise(juce::TextButton& button, const char* caption, const char* hint)
    {
        styleButton(button);
        setUiCaption(button, caption);
        setUiTooltip(button, hint);
        setUiTitle(button, hint);
        button.setWantsKeyboardFocus(true);
        addAndMakeVisible(button);
    }

    template <size_t count>
    void initialiseChoice(juce::ComboBox& box, const char* id, const char* title, const char* tooltip,
                          const std::array<const char*, count>& items)
    {
        SettingsPanel::styleChoice(box, {});
        box.setComponentID(id);
        setUiTitle(box, title);
        setUiTooltip(box, tooltip);
        for (size_t i = 0; i < items.size(); ++i) box.addItem(tr(items[i]), static_cast<int>(i) + 1);
        box.setSelectedId(1, juce::dontSendNotification);
        addAndMakeVisible(box);
    }

    static void place(juce::Rectangle<int>& row, juce::Component& item, int width)
    {
        item.setBounds(row.removeFromLeft(width));
        row.removeFromLeft(4);
    }

    void reorder(int offset)
    {
        const auto next = selected + offset;
        if (selected < 0 || !juce::isPositiveAndBelow(next, static_cast<int>(sketch.size()))) return;
        std::swap(sketch[static_cast<size_t>(selected)], sketch[static_cast<size_t>(next)]);
        selected = next;
        changed();
    }

    void changed()
    {
        refresh();
        if (preferencesChanged) preferencesChanged();
    }

    void refresh()
    {
        const auto hasSelection = selected >= 0;
        earlier.setEnabled(selected > 0);
        later.setEnabled(hasSelection && selected + 1 < static_cast<int>(sketch.size()));
        remove.setEnabled(hasSelection);
        duration.setEnabled(hasSelection);
        const auto* value = hasSelection ? &sketch[static_cast<size_t>(selected)] : nullptr;
        const auto match = value ? std::find(lengths.begin(), lengths.end(), value->beats) : lengths.end();
        duration.setTextWhenNothingSelected(value ? juce::String(value->beats, 2) : tr("Beats"));
        duration.setSelectedId(match == lengths.end() ? 0 : static_cast<int>(match - lengths.begin()) + 1, juce::dontSendNotification);
        add.setEnabled(hasChord && sketch.size() < museMaxSteps);
        chordLane.setEnabled(!sketch.empty());
        midi.setEnabled(!sketch.empty());
        playSketch.setEnabled(!sketch.empty());
        empty.setVisible(sketch.empty());
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            auto& button = buttons[i];
            button.setVisible(i < sketch.size());
            if (i >= sketch.size()) continue;
            const auto& step = sketch[i];
            button.setButtonText(museChordName(step) + "  " + juce::String(step.beats));
            button.setTooltip(trf("{0} for {1} beats", {museChordName(step), juce::String(step.beats)}));
            button.setToggleState(static_cast<int>(i) == selected, juce::dontSendNotification);
        }
        layoutSteps();
    }

    void layoutSteps()
    {
        constexpr int width = 72;
        const auto needWidth = static_cast<int>(sketch.size()) * width;
        const auto scroll = needWidth > stepsView.getWidth() ? stepsView.getScrollBarThickness() : 0;
        steps.setSize(std::max(needWidth, stepsView.getWidth()), std::max(0, stepsView.getHeight() - scroll));
        auto row = steps.getLocalBounds();
        empty.setBounds(row);
        for (size_t i = 0; i < sketch.size(); ++i) buttons[i].setBounds(row.removeFromLeft(width).withTrimmedRight(4));
    }

    juce::ComboBox scope, mood, midiStyle, duration;
    juce::TextButton playIdea, useIdea, playChord, playSketch, stop, add, earlier, later, remove, midi, follow;
    MuseDragButton chordLane;
    juce::Label fit, ideaText, empty;
    juce::Component steps;
    std::array<MuseDragButton, museMaxSteps> buttons;
    juce::Viewport stepsView;
    MuseSketch sketch;
    int selected = -1;
    bool hasChord = false;
};
}
