#pragma once

#include "../Shared/Ui/SettingsPanel.h"
#include "TimelineControls.h"

namespace studio
{
class ClipOverridesView final : public juce::Component
{
    static constexpr std::array shapeNames {"Linear", "Smooth", "Slow start", "Fast start"};
    static_assert(shapeNames.size() == static_cast<size_t>(FadeShape::count));
    static constexpr int padding = SettingsPanel::padding, rowHeight = 20, rowGap = 5, iconSize = 18;
    static constexpr int labelWidth = 89, valueWidth = 52;
    static constexpr int iconRowWidth = static_cast<int>(shapeNames.size()) * (iconSize + channelButtonGap) - channelButtonGap;
    static constexpr float silentDb = Clip::minimumGainDb - 0.25f;

    class FadeButton final : public juce::Button
    {
    public:
        FadeButton(FadeShape curve, bool outgoing, const char* name)
            : juce::Button(name), shape(curve), fadeOut(outgoing)
        {
            setTitle(tr(outgoing ? "Fade-out shape" : "Fade-in shape") + " / " + tr(name));
            setUiTooltip(*this, name);
            setToggleable(true);
            setMouseClickGrabsKeyboardFocus(false);
        }

    private:
        void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
        {
            TrackIcon::drawClipFade(g, getLocalBounds(), shape, fadeOut, getToggleState(), isEnabled(), hovered, pressed);
            if (hasKeyboardFocus(false))
            {
                g.setColour(accent);
                g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 4.0f, 1.5f);
            }
        }

        FadeShape shape;
        bool fadeOut;
    };

public:
    explicit ClipOverridesView(Clip clip) : current(std::move(clip))
    {
        setUiTitle(*this, "Clip overrides");
        constexpr std::array labels {"Gain (dB)", "Fade in", "Fade out", "Polarity"};
        for (size_t row = 0; row < labels.size(); ++row)
        {
            SettingsPanel::styleLabel(rowLabels[row], labels[row]);
            rowLabels[row].setFont(juce::FontOptions(13.0f));
            addAndMakeVisible(rowLabels[row]);
        }

        gain.setLookAndFeel(&faderLook);
        gain.setSliderStyle(juce::Slider::LinearHorizontal);
        gain.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        gain.setRange(silentDb, Clip::maximumGainDb, 0.25);
        gain.setSkewFactorFromMidPoint(0.0);
        gain.setDoubleClickReturnValue(true, 0.0);
        gain.setSliderSnapsToMousePosition(false);
        gain.setScrollWheelEnabled(false);
        gain.textFromValueFunction = [](double db) { return gainText(static_cast<float>(db)); };
        gain.setValue(sliderDb(current.gain), juce::dontSendNotification);
        setUiTitle(gain, labels[0]);
        gain.onDragStart = [this] { draggingGain = true; gainDragEdited = false; };
        gain.onDragEnd = [this] { draggingGain = false; };
        gain.onValueChange = [this] {
            auto next = current;
            next.gain = juce::Decibels::decibelsToGain(static_cast<float>(gain.getValue()), silentDb);
            if (next.gain != current.gain && edit(next, !draggingGain || !gainDragEdited))
                gainDragEdited = draggingGain;
        };
        addAndMakeVisible(gain);

        gainHint.setInterceptsMouseClicks(false, false);
        gainHint.setJustificationType(juce::Justification::centredRight);
        gainHint.setFont(juce::FontOptions(11.0f));
        gainHint.setBorderSize({});
        addAndMakeVisible(gainHint);

        for (size_t row = 0; row < shapes.size(); ++row)
            for (size_t index = 0; index < shapeNames.size(); ++index)
            {
                const auto shape = static_cast<FadeShape>(index);
                auto button = std::make_unique<FadeButton>(shape, row == 1, shapeNames[index]);
                button->onClick = [this, row, shape] {
                    auto next = current;
                    (row == 0 ? next.fadeInShape : next.fadeOutShape) = shape;
                    edit(next, true);
                };
                addAndMakeVisible(*button);
                shapes[row][index] = std::move(button);
            }

        polarity.onClick = [this] {
            auto next = current;
            next.invertedPolarity = !next.invertedPolarity;
            edit(next, true);
        };
        addAndMakeVisible(polarity);
        setUiCaption(transpose, "Transpose...");
        styleButton(transpose);
        transpose.onClick = [this] {
            if (auto* popup = findParentComponentOfClass<juce::CallOutBox>())
            {
                popup->exitModalState(0);
                popup->setVisible(false);
            }
            if (onTranspose) juce::MessageManager::callAsync(onTranspose);
        };
        addAndMakeVisible(transpose);
        refreshValues();
        setSize(4 * padding + labelWidth + iconRowWidth + valueWidth, 2 * padding + 5 * rowHeight + 4 * rowGap);
    }

    ~ClipOverridesView() override { gain.setLookAndFeel(nullptr); }

    std::function<bool(const Clip&, bool undoable)> onEdit;
    std::function<void()> onTranspose;

    void resized() override
    {
        auto area = getLocalBounds().reduced(padding);
        for (size_t row = 0; row < rowLabels.size(); ++row)
        {
            auto controls = area.removeFromTop(rowHeight);
            rowLabels[row].setBounds(controls.removeFromLeft(labelWidth));
            controls.removeFromLeft(padding);
            if (row == 0)
            {
                const auto rail = controls.removeFromLeft(iconRowWidth);
                gainHint.setBounds(controls.withTrimmedLeft(padding));
                gain.setBounds(rail.expanded(faderInset, 0));
                gain.setMouseDragSensitivity(rail.getWidth());
            }
            else if (row == 3)
                polarity.setBounds(takeIcon(controls));
            else
                for (auto& button : shapes[row - 1])
                    button->setBounds(takeIcon(controls));
            area.removeFromTop(rowGap);
        }
        transpose.setBounds(area.removeFromTop(rowHeight).withTrimmedLeft(labelWidth + padding).withWidth(iconRowWidth + 24));
    }

private:
    static juce::Rectangle<int> takeIcon(juce::Rectangle<int>& row)
    {
        const auto bounds = row.removeFromLeft(iconSize).withSizeKeepingCentre(iconSize, iconSize);
        row.removeFromLeft(channelButtonGap);
        return bounds;
    }

    static float sliderDb(float amplitude)
    {
        return juce::Decibels::gainToDecibels(amplitude, silentDb);
    }

    static juce::String gainText(float db)
    {
        if (db <= silentDb) return "-inf dB";
        if (std::abs(db) < 0.005f) return "0 dB";
        return (db > 0 ? "+" : "") + juce::String(db, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " dB";
    }

    bool edit(const Clip& next, bool undoable)
    {
        if (next == current)
            return false;
        if (onEdit && onEdit(next, undoable))
        {
            current = next;
            refreshValues();
            return true;
        }
        gain.setValue(sliderDb(current.gain), juce::dontSendNotification);
        if (auto* popup = findParentComponentOfClass<juce::CallOutBox>())
            popup->dismiss();
        return false;
    }

    void refreshValues()
    {
        gainHint.setColour(juce::Label::textColourId, current.gain == 1.0f ? text : accent);
        gainHint.setText(gainText(sliderDb(current.gain)), juce::dontSendNotification);
        polarity.setToggleState(current.invertedPolarity, juce::dontSendNotification);
        for (size_t index = 0; index < shapeNames.size(); ++index)
        {
            const auto shape = static_cast<FadeShape>(index);
            shapes[0][index]->setToggleState(current.fadeInShape == shape, juce::dontSendNotification);
            shapes[1][index]->setToggleState(current.fadeOutShape == shape, juce::dontSendNotification);
        }
    }

    Clip current;
    FaderLook faderLook;
    ValueHintSlider gain;
    juce::Label gainHint;
    std::array<juce::Label, 4> rowLabels;
    std::array<std::array<std::unique_ptr<FadeButton>, shapeNames.size()>, 2> shapes;
    TrackIcon polarity {TrackIcon::Kind::polarity, "Invert polarity", "Reverse the polarity of both audio channels."};
    juce::TextButton transpose;
    bool draggingGain = false, gainDragEdited = false;
};
}
