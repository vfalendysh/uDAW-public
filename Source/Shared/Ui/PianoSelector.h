#pragma once

#include "ReverbLab.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio::instrumentPanel
{
class PianoSelector final : public juce::Component
{
public:
    static constexpr int noteCount = 12;
    static constexpr int preferredWidth = 147;
    static constexpr int preferredHeight = 126 + reverbLab::selectorCaptionHeight;

    PianoSelector(const juce::AudioParameterChoice& source, juce::RangedAudioParameter& parameter)
        : attachment(parameter, [this](float value) {
            const auto selected = juce::roundToInt(value);
            for (int note = 0; note < noteCount; ++note)
                keys[note].setToggleState(note == selected, juce::dontSendNotification);
        }, nullptr)
    {
        setTitle(source.getName(128));
        setComponentID(source.paramID + "-piano");
        for (int note = 0; note < noteCount; ++note)
        {
            auto& key = keys[note];
            const auto name = source.choices[note];
            key.black = juce::MidiMessage::isMidiNoteBlack(note);
            key.setButtonText(name);
            key.setTitle(getTitle() + " / " + name);
            key.setTooltip(key.getTitle());
            key.setComponentID(source.paramID + "-key-" + juce::String(note));
            key.setToggleable(true);
            key.setWantsKeyboardFocus(true);
            key.setExplicitFocusOrder(note + 1);
            key.onClick = [this, note] { attachment.setValueAsCompleteGesture(static_cast<float>(note)); };
            addAndMakeVisible(key);
        }
        for (auto& key : keys)
            if (key.black) key.toFront(false);
        attachment.sendInitialUpdate();
    }

    void resized() override
    {
        constexpr int whiteKeyCount = 7;
        constexpr float blackWidthRatio = 0.55f;
        constexpr float blackLengthRatio = 0.62f;
        const auto whiteWidth = static_cast<float>(getWidth()) / whiteKeyCount;
        const auto whiteLength = getHeight() - reverbLab::selectorCaptionHeight;
        const auto blackWidth = juce::roundToInt(whiteWidth * blackWidthRatio);
        const auto blackLength = juce::roundToInt(whiteLength * blackLengthRatio);
        // Black keys sit slightly off the white key seams in each group of two and three.
        constexpr std::array<float, noteCount> positions {
            0.f, 0.94f, 1.f, 2.06f, 2.f, 3.f, 3.89f, 4.f, 5.f, 5.f, 6.11f, 6.f
        };
        for (int note = 0; note < noteCount; ++note)
        {
            auto& key = keys[note];
            const auto position = positions[note];
            if (key.black)
                key.setBounds(juce::roundToInt(position * whiteWidth - blackWidth * 0.5f), 0, blackWidth, blackLength);
            else
            {
                const auto left = juce::roundToInt(position * whiteWidth);
                const auto right = juce::roundToInt((position + 1.f) * whiteWidth);
                key.setBounds(left, 0, right - left, whiteLength);
            }
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.setColour(reverbLab::ink);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawFittedText(getTitle(), getLocalBounds().removeFromBottom(reverbLab::selectorCaptionHeight),
                         juce::Justification::centred, 1);
    }

private:
    struct Key final : juce::Button
    {
        Key() : juce::Button(juce::String{}) {}

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            const auto face = getLocalBounds().toFloat().reduced(0.5f);
            const auto selected = getToggleState() || down;
            const auto top = juce::Colour(selected ? 0xffffd891 : black ? 0xff45413a : 0xfff7f3e8);
            const auto bottom = juce::Colour(selected ? 0xffc4863e : black ? 0xff171613 : 0xffd2c8b5);
            g.setGradientFill({top.brighter(over ? 0.12f : 0.f), face.getTopLeft(),
                               bottom, face.getBottomLeft(), false});
            g.fillRoundedRectangle(face, 1.5f);
            g.setColour(hasKeyboardFocus(false) ? reverbLab::amber : juce::Colour(0xff3c372f));
            g.drawRoundedRectangle(face, 1.5f, 1.f);
            g.setColour(black && !selected ? juce::Colour(0xfff6ede0) : reverbLab::ink);
            g.setFont(juce::FontOptions(black ? 9.f : 12.f, juce::Font::bold));
            g.drawFittedText(getButtonText(), getLocalBounds().reduced(1, 0).withTrimmedBottom(3).removeFromBottom(14),
                             juce::Justification::centred, 1);
        }

        bool black = false;
    };

    std::array<Key, noteCount> keys;
    juce::ParameterAttachment attachment;
};
}
