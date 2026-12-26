#pragma once

#include "ChordTrack.h"
#include "MuseIdeas.h"

namespace studio
{
class ChordLane final : public juce::Component, public juce::DragAndDropTarget
{
public:
    static constexpr int height = 50;
    std::function<void(double, bool)> choose;
    std::function<void(MuseSketch, double)> receiveMuse;

    bool isInterestedInDragSource(const SourceDetails& source) override
    {
        return receiveMuse && !museDraggedSketch(source.description).empty();
    }

    void itemDropped(const SourceDetails& source) override
    {
        if (receiveMuse) receiveMuse(museDraggedSketch(source.description), beatAt(source.localPosition.x));
    }

    void update(const Arrangement& project, double pixelsPerSecond, int scrollX)
    {
        chords = project.chords;
        timing.update(project.timing());
        scale = pixelsPerSecond;
        offset = scrollX;
        repaint();
    }

    void scroll(int scrollX) { offset = scrollX; repaint(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(panel.darker(0.14f));
        g.setColour(grid);
        g.drawHorizontalLine(0, 0, static_cast<float>(getWidth()));
        g.drawHorizontalLine(getHeight() - 1, 0, static_cast<float>(getWidth()));
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const auto& chord = chords[i];
            const auto first = xAt(chord.beat);
            const auto last = i + 1 < chords.size() ? xAt(chords[i + 1].beat) : getWidth();
            const juce::Rectangle<int> bounds(first + 1, 2, std::max(1, last - first - 2), getHeight() - 5);
            if (bounds.getRight() < 0 || bounds.getX() >= getWidth())
                continue;
            g.setColour(chord.quality == ChordEvent::noChord ? grid : accent.interpolatedWith(panel, 0.54f));
            g.fillRoundedRectangle(bounds.toFloat(), 4);
            g.setColour(text);
            g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText(chord.label(), bounds.withTrimmedLeft(7), juce::Justification::centredLeft);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && choose)
            choose(beatAt(event.x), true);
    }

    void mouseDoubleClick(const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && choose)
            choose(beatAt(event.x), false);
    }

private:
    int xAt(double beat) const { return juce::roundToInt(timing.map().timeAtQuarter(beat) * scale) - offset; }
    double beatAt(int x) const { return timing.map().quarterAtTime((x + offset + 0.5) / scale); }
    double scale = 100;
    TempoDisplay timing;
    int offset = 0;
    std::vector<ChordEvent> chords;
};

class ChordForm final : public juce::Component
{
public:
    explicit ChordForm(ChordEvent initial, MusicalKey key = {}) : chord(initial)
    {
        for (size_t i = 0; i < ChordEvent::roots.size(); ++i)
            root.addItem(ChordEvent::roots[i], static_cast<int>(i) + 1);
        for (size_t i = 0; i < ChordEvent::qualities.size(); ++i)
            quality.addItem(tr(ChordEvent::qualities[i]), static_cast<int>(i) + 1);
        setUiTitle(root, "Chord root");
        setUiTitle(quality, "Chord quality");
        root.setSelectedId(chord.root + 1, juce::dontSendNotification);
        quality.setSelectedId(chord.quality + 1, juce::dontSendNotification);
        quality.onChange = [this] { root.setEnabled(quality.getSelectedId() != ChordEvent::noChord + 1); };
        root.setEnabled(chord.quality != ChordEvent::noChord);
        if (key.root >= 0)
        {
            constexpr std::array<std::array<int, 3>, 4> triads {{{4, 7, 0}, {3, 7, 1}, {3, 6, 7}, {4, 8, 8}}};
            for (const auto interval : MusicalKey::intervals[static_cast<size_t>(key.scale)])
            {
                const auto note = (key.root + interval) % 12;
                for (const auto& shape : triads)
                    if (key.contains(note + shape[0]) && key.contains(note + shape[1]))
                    {
                        suggestions.push_back({chord.beat, note, shape[2]});
                        suggested.addItem(suggestions.back().label(), static_cast<int>(suggestions.size()));
                    }
            }
            suggested.setTextWhenNothingSelected(tr("Chords in key") + " (" +
                ChordEvent::roots[static_cast<size_t>(key.root)] + " " + tr(MusicalKey::names[static_cast<size_t>(key.scale)]) + ")");
            setUiTitle(suggested, "Chords in key");
            suggested.onChange = [this] {
                const auto index = suggested.getSelectedId() - 1;
                if (!juce::isPositiveAndBelow(index, static_cast<int>(suggestions.size()))) return;
                const auto& choice = suggestions[static_cast<size_t>(index)];
                root.setSelectedId(choice.root + 1, juce::dontSendNotification);
                quality.setSelectedId(choice.quality + 1, juce::dontSendNotification);
                root.setEnabled(true);
            };
            addAndMakeVisible(suggested);
        }
        for (auto* box : {&root, &quality})
        {
            box->setColour(juce::ComboBox::backgroundColourId, background);
            box->setColour(juce::ComboBox::textColourId, text);
            addAndMakeVisible(*box);
        }
        for (auto* button : {&apply, &cancel})
        {
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        apply.onClick = [this] {
            chord.root = root.getSelectedId() - 1;
            chord.quality = quality.getSelectedId() - 1;
            if (chord.valid() && onApply) onApply(chord);
            close();
        };
        cancel.onClick = [this] { close(); };
        setSize(327, suggested.isVisible() && !suggestions.empty() ? 137 : 102);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        auto row = area.removeFromTop(31);
        root.setBounds(row.removeFromLeft(82).reduced(0, 3));
        row.removeFromLeft(6);
        quality.setBounds(row.reduced(0, 3));
        if (!suggestions.empty())
            suggested.setBounds(area.removeFromTop(35).reduced(0, 5));
        auto buttons = area.removeFromBottom(29);
        apply.setBounds(buttons.removeFromRight(72).reduced(2));
        cancel.setBounds(buttons.removeFromRight(72).reduced(2));
    }

    std::function<void(ChordEvent)> onApply;

private:
    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    ChordEvent chord;
    juce::ComboBox root, quality, suggested;
    std::vector<ChordEvent> suggestions;
    juce::TextButton apply {"Apply"}, cancel {"Cancel"};
};
}
