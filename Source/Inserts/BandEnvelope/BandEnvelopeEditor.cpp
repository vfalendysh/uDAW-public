#include "BandEnvelope.h"

namespace studio
{
class BandEnvelope::Panel final : public juce::Component, private juce::Timer
{
public:
    Panel(BandEnvelope& owner, std::shared_ptr<Draft> parameters) : effect(owner), draft(std::move(parameters))
    {
        setComponentID("band-envelope-panel");
        for (int i = 0; i < count; ++i)
        {
            const auto& band = effect.bands[i];
            auto& column = columns[i];
            const std::array fields {band.sensitivity, band.threshold, band.time, band.recovery, band.output,
                                     i + 1 < count ? effect.splits[i] : nullptr};
            for (size_t j = 0; j < fields.size(); ++j)
            {
                if (!fields[j]) continue;
                auto& slider = column.sliders[j];
                SettingsPanel::styleParameterSlider(slider, look, fields[j]->getName(64));
                slider.setComponentID(fields[j]->paramID);
                slider.setScrollWheelEnabled(false);
                addAndMakeVisible(slider);
                column.links[j] = std::make_unique<juce::SliderParameterAttachment>(
                    draft->parameter(*fields[j]), slider, nullptr);
            }

            auto& button = column.solo;
            styleButton(button);
            button.setWantsKeyboardFocus(true);
            button.icon = [](juce::Graphics& g, int) {
                juce::Path phones;
                phones.addCentredArc(0, 0, 9, 9, 0, -1.8f, 1.8f, true);
                g.strokePath(phones, juce::PathStrokeType(2.f));
                for (float x : {-10.f, 5.f})
                    g.fillRoundedRectangle(x, 0.f, 5.f, 8.f, 1.5f);
            };
            button.setTitle(band.solo->getName(64));
            button.setTooltip(button.getTitle());
            button.setComponentID(band.solo->paramID);
            button.setClickingTogglesState(true);
            button.setColour(juce::TextButton::buttonOnColourId, reverbLab::amber);
            button.setColour(juce::TextButton::textColourOnId, reverbLab::glass);
            addAndMakeVisible(button);
            column.listen = std::make_unique<juce::ButtonParameterAttachment>(
                draft->parameter(*band.solo), button, nullptr);
        }
        startTimerHz(20);
    }

    ~Panel() override
    {
        for (auto& column : columns)
            for (auto& slider : column.sliders) slider.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(reverbLab::screenGlassInset + SettingsPanel::padding, 16);
        if (area.isEmpty()) return;
        captions = area.removeFromLeft(118);
        for (int i = 0; i < count; ++i)
        {
            auto& column = columns[i];
            auto strip = SettingsPanel::nextColumn(area, count - i);
            column.heading = strip.removeFromTop(reverbLab::selectorSize);
            column.solo.setBounds(column.heading.removeFromRight(reverbLab::selectorSize));
            column.heading.removeFromRight(6);
            strip.removeFromTop(5);
            column.meter = strip.removeFromTop(6).toFloat();
            strip.removeFromTop(6);
            const int pitch = strip.getHeight() / 6;
            for (size_t row = 0; row < column.sliders.size(); ++row)
            {
                auto cell = strip.removeFromTop(pitch);
                cell = cell.withSizeKeepingCentre(cell.getWidth(), SettingsPanel::rowHeight);
                column.sliders[row].setBounds(cell);
                if (i == 0) labels[row] = cell.withX(captions.getX()).withWidth(captions.getWidth() - 6);
            }
        }
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawFittedText(tr("Level (dB)"), captions.withHeight(24), juce::Justification::centredLeft, 1);
        constexpr std::array names {"Sensitivity (%)", "Threshold (dB)", "Attack time (ms)", "Recovery (ms)",
                                    "Output (dB)", "Upper edge (Hz)"};
        for (size_t j = 0; j < labels.size(); ++j)
            g.drawFittedText(tr(names[j]), labels[j], juce::Justification::centredLeft, 1);
        constexpr std::array titles {"Low", "Low mid", "High mid", "High"};
        for (int i = 0; i < count; ++i)
        {
            const auto& column = columns[i];
            const float peak = effect.bands[i].meter.load(std::memory_order_relaxed);
            const float db = juce::Decibels::gainToDecibels(peak, -60.f);
            auto heading = column.heading;
            g.setColour(reverbLab::amber);
            g.drawText(db <= -60 ? juce::String("--") : juce::String(db, 1), heading.removeFromRight(44),
                       juce::Justification::centredRight);
            g.setColour(reverbLab::mint);
            g.drawFittedText(juce::String(i + 1) + "  " + tr(titles[i]), heading, juce::Justification::centredLeft, 1);
            g.setColour(reverbLab::mint.withAlpha(.16f));
            g.fillRoundedRectangle(column.meter, 2.f);
            g.setColour(db > -3 ? reverbLab::amber : reverbLab::mint);
            g.fillRoundedRectangle(column.meter.withWidth(column.meter.getWidth() * std::clamp(1 + db / 60, 0.f, 1.f)), 2.f);
        }
        g.setColour(reverbLab::mint.withAlpha(.75f));
        g.drawText(tr("Open top"), columns.back().sliders.back().getBounds(), juce::Justification::centred);
    }

private:
    void timerCallback() override { if (isShowing()) repaint(); }
    struct Column
    {
        juce::Rectangle<int> heading;
        juce::Rectangle<float> meter;
        std::array<ValueHintSlider, 6> sliders;
        instrumentPanel::SwitchButton solo;
        std::array<std::unique_ptr<juce::SliderParameterAttachment>, 6> links;
        std::unique_ptr<juce::ButtonParameterAttachment> listen;
    };

    BandEnvelope& effect;
    std::shared_ptr<Draft> draft;
    FaderLook look {FaderLook::RotaryScale::valueArc};
    std::array<Column, count> columns;
    juce::Rectangle<int> captions;
    std::array<juce::Rectangle<int>, 6> labels;
};

juce::AudioProcessorEditor* BandEnvelope::createEditor()
{
    struct Shape
    {
        float attack = 0, sustain = 0, sensitivity = 50, threshold = -48, time = 24, recovery = 110, output = 0;
    };
    constexpr auto preset = [](const char* name, size_t group, Shape low, Shape lowMid, Shape highMid, Shape high,
                               std::array<float, 3> edges = {180, 1200, 4500}) {
        FactoryEffectPreset<controls> result {name, group, {}};
        size_t knobs = 0, fields = 8;
        for (const auto& band : {low, lowMid, highMid, high})
        {
            result.values[knobs++] = band.attack;
            result.values[knobs++] = band.sustain;
            for (const float value : {band.sensitivity, band.threshold, band.time, band.recovery, band.output, 0.f})
                result.values[fields++] = value;
        }
        for (const float edge : edges) result.values[fields++] = edge;
        return result;
    };
    static constexpr std::array groups {"Balanced", "Attack", "Sustain"};
    static constexpr std::array factory {
        preset("Flat Response", 0, {}, {}, {}, {}),
        preset("Bus Definition", 0, {2, -1}, {0, -2}, {2, 0}, {-1, 1}),
        preset("Open Room", 0, {1, 1}, {-2, -1}, {0, 1}, {-2, 3}),
        preset("Kick Front", 1, {8, -2, 75, -42, 35, 160}, {}, {2, 0}, {}, {145, 950, 3800}),
        preset("Pick Detail", 1, {}, {}, {6, -1, 60, -38, 12, 80}, {3, 0}),
        preset("Soft Hats", 1, {}, {}, {-1, 0}, {-8, 1, 70, -52, 16, 85}),
        preset("Drum Snap", 1, {4, -2}, {2, -3}, {5, -2}, {3, -1}),
        preset("Short Room", 2, {0, -3}, {1, -6}, {0, -5}, {0, -3}),
        preset("Bass Hold", 2, {-1, 5, 45, -45, 32, 220, -1}, {0, 1}, {}, {}),
        preset("Long Strings", 2, {}, {-1, 2}, {-3, 4}, {-1, 2}, {220, 1050, 5800})
    };
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Band Envelope",
        "Shape each band's onset and sustain. Solo any combination to hear the processed bands together.",
        nullptr, {}, std::make_unique<Panel>(*this, draft), 245, 976,
        [](const auto& parameter) { return parameter.getParameterIndex() < count * 2; });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow, EffectEditor::SelectorCaptions::hidden,
                                  instrumentPanel::SpaceControls::groupGap, 5);
    return addEffectPresets(editor, *this, "Band Envelope presets", factory, groups, audition, draft);
}
}
