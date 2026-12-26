#pragma once

#include "MuseIdeasView.h"

namespace studio
{
class MuseProgressions final : public juce::Component
{
public:
    static constexpr int cardHeight = 78, cardWidth = 241, cardGap = leftPanelPadding;
    struct Progression
    {
        const char* name;
        std::array<size_t, 4> degrees;
    };
    static constexpr std::array<Progression, 8> recipes {{
        {"Cadence", {0, 3, 4, 0}},
        {"Four-chord loop", {0, 4, 5, 3}},
        {"Turnaround", {1, 4, 0, 0}},
        {"Circle of fifths", {5, 1, 4, 0}},
        {"Stepwise descent", {0, 6, 5, 4}},
        {"Stepwise ascent", {0, 1, 2, 3}},
        {"Plagal loop", {0, 3, 0, 3}},
        {"Lift and return", {5, 3, 0, 4}}
    }};
    static constexpr int contentWidth = static_cast<int>(recipes.size()) * (cardWidth + cardGap) - cardGap;

    MuseProgressions()
    {
        for (size_t group = 0; group < headings.size(); ++group)
        {
            auto& heading = headings[group];
            heading.setBorderSize({});
            heading.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            heading.setColour(juce::Label::textColourId, secondary);
            setUiCaption(heading, recipes[group].name);
            addAndMakeVisible(heading);
            auto& button = auditions[group];
            button.setWantsKeyboardFocus(true);
            setUiTitle(button, "Audition progression");
            setUiTooltip(button, "Hear this progression against the source phrase.");
            button.onClick = [this, group] { if (audition) audition(recipes[group].degrees); };
            addAndMakeVisible(button);
        }
        for (size_t i = 0; i < chips.size(); ++i)
        {
            auto& chip = chips[i];
            chip.setComponentID("muse-progression-" + juce::String(i));
            chip.preview = [this, i](bool on) {
                if (on) preview(static_cast<int>(i));
                else if (active == static_cast<int>(i)) preview(-1);
            };
            chip.dragContents = [this, i] { return MuseSketch{museStep(chords[degreeAt(i)])}; };
            chip.onClick = [this, i] {
                if (chooseChord) chooseChord(degreeAt(i));
            };
            addAndMakeVisible(chip);
        }
    }

    std::function<void(int)> previewChord;
    std::function<void(size_t)> chooseChord;
    std::function<void(const std::array<size_t, 4>&)> audition;

    void setChords(const std::array<GuitarChord, 7>& next, juce::Colour highlight)
    {
        chords = next;
        clearPreview();
        for (size_t i = 0; i < chips.size(); ++i)
        {
            const auto& chord = chords[degreeAt(i)];
            auto& chip = chips[i];
            chip.setButtonText(chord.label);
            chip.setColour(juce::TextButton::buttonOnColourId, highlight);
            chip.setTitle(chord.label);
            juce::StringArray tones;
            for (int interval = 0; interval < 12; ++interval)
            {
                const auto pitch = (chord.root + interval) % 12;
                if ((chord.tones & (1u << pitch)) == 0) continue;
                const auto found = std::find_if(chords.begin(), chords.end(), [pitch](const auto& candidate) { return candidate.root == pitch; });
                if (found != chords.end()) tones.add(found->noteName);
            }
            chip.setTooltip(chord.label + "  " + tones.joinIntoString("  "));
        }
    }

    void clearPreview() { preview(-1); }

    void resized() override
    {
        auto area = getLocalBounds();
        for (size_t group = 0; group < cards.size(); ++group)
        {
            cards[group] = area.removeFromLeft(cardWidth);
            area.removeFromLeft(cardGap);
            auto body = cards[group].reduced(1 + leftPanelPadding);
            auto heading = body.removeFromTop(channelButtonSize);
            auditions[group].setBounds(heading.removeFromRight(channelButtonSize));
            heading.removeFromRight(leftPanelPadding);
            headings[group].setBounds(heading);
            body.removeFromTop(leftPanelPadding);
            const auto step = (body.getWidth() - 3 * chordGap) / 4;
            for (size_t row = 0; row < 4; ++row)
            {
                chips[group * 4 + row].setBounds(body.removeFromLeft(step));
                body.removeFromLeft(chordGap);
            }
        }
    }

    void paint(juce::Graphics& g) override
    {
        for (size_t group = 0; group < cards.size(); ++group)
        {
            const auto box = cards[group].toFloat().reduced(0.5f);
            g.setColour(background.interpolatedWith(panel, 0.35f));
            g.fillRoundedRectangle(box, 5);
            g.setColour(grid);
            g.drawRoundedRectangle(box, 5, 1);
        }
    }

private:
    class ChordChip final : public MuseDragButton
    {
    public:
        ChordChip()
        {
            styleButton(*this);
            setToggleable(true);
            setWantsKeyboardFocus(true);
        }

        void paintButton(juce::Graphics& g, bool hovered, bool down) override
        {
            const auto previewing = getToggleState();
            const auto face = findColour(previewing ? buttonOnColourId : buttonColourId);
            getLookAndFeel().drawButtonBackground(g, *this, face, hovered, down);
            g.setColour(previewing ? face.contrasting() : studio::text);
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            g.drawFittedText(getButtonText(), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1, 0.72f);
        }

        void mouseEnter(const juce::MouseEvent& event) override
        {
            juce::TextButton::mouseEnter(event);
            if (preview) preview(true);
        }

        void mouseExit(const juce::MouseEvent& event) override
        {
            juce::TextButton::mouseExit(event);
            if (preview) preview(false);
        }

        void focusGained(FocusChangeType type) override
        {
            juce::TextButton::focusGained(type);
            if (preview) preview(true);
        }

        void focusLost(FocusChangeType type) override
        {
            juce::TextButton::focusLost(type);
            if (preview) preview(false);
        }

        std::function<void(bool)> preview;
    };

    static constexpr int chordGap = channelButtonGap;
    static size_t degreeAt(size_t chip) { return recipes[chip / 4].degrees[chip % 4]; }

    void preview(int chip)
    {
        if (active == chip) return;
        if (active >= 0) chips[static_cast<size_t>(active)].setToggleState(false, juce::dontSendNotification);
        active = chip;
        if (active >= 0) chips[static_cast<size_t>(active)].setToggleState(true, juce::dontSendNotification);
        if (previewChord) previewChord(active >= 0 ? static_cast<int>(degreeAt(static_cast<size_t>(active))) : -1);
    }

    std::array<juce::Label, recipes.size()> headings;
    struct PlayButton final : juce::Button
    {
        PlayButton() : juce::Button("Audition progression") {}
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            TrackIcon::draw(g, getLocalBounds(), TrackIcon::Kind::takeAudition, false, isEnabled(), over, down);
            if (hasKeyboardFocus(false))
            {
                g.setColour(accent);
                g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1), 4, 1);
            }
        }
    };
    std::array<PlayButton, recipes.size()> auditions;
    std::array<juce::Rectangle<int>, recipes.size()> cards;
    std::array<ChordChip, 4 * recipes.size()> chips;
    std::array<GuitarChord, 7> chords;
    int active = -1;
};
}
