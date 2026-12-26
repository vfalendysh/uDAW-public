#include "BandDrive.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Four bands", "Five bands", "Six bands"};
constexpr std::array<FactoryEffectPreset<20>, 10> factory {{
    {"Split lantern",   2, {2, 4, 8,10, 6, 4, 3, 75,-2, 1,2,1,3,2,1, 210, 900,3400,6400,10000}},
    {"Parallel grit",   0, {0, 0,10,18, 4, 0, 0, 55,-2, 0,1,3,2,0,0, 160, 710,2850,6400,10000}},
    {"Round bass",      0, {0,14, 4, 0, 0, 0, 0, 80,-2, 1,2,0,0,0,0, 135, 580,3100,6400,10000}},
    {"Folded reed",     0, {0, 1,18,14, 1, 0, 0, 42,-3, 0,4,1,0,0,0, 190, 990,3700,6400,10000}},
    {"Copper contour",  1, {1, 6, 2,12, 4, 0, 0, 65,-2, 2,1,1,3,0,0, 140, 690,2310,5580,10000}},
    {"Chalk edge",      1, {1, 0, 0, 6,16, 4, 0, 50,-2, 0,0,2,3,1,0, 250, 850,2610,6750,10000}},
    {"Heavy centre",    1, {1, 0,16,19, 5, 0, 0, 72,-4, 0,1,4,2,0,0, 115, 620,2550,6150,10000}},
    {"Fine grain",      2, {2, 2, 3, 6,10, 7, 2, 48,-1, 1,2,1,3,2,1, 175, 760,3100,6100,11700}},
    {"Open ceiling",    2, {2, 9,12, 7, 4, 0, 0, 80,-3, 1,3,2,1,0,0, 150, 530,2040,4720, 8900}},
    {"Clean split",     2, {2, 0, 0, 0, 0, 0, 0,100, 0, 0,0,0,0,0,0, 210, 900,3400,6400,10000}},
}};

void drawBandCount(juce::Graphics& g, int choice)
{
    const auto count = choice + 4;
    const auto pitch = 20.f / count;
    for (int i = 0; i < count; ++i)
    {
        const auto height = 7.f + 3.f * ((i * 3 + 1) % 4);
        g.fillRoundedRectangle(-10.f + pitch * i, 8.f - height, pitch - 1.25f, height, .6f);
    }
}

void drawCircuit(juce::Graphics& g, int choice)
{
    juce::Path response;
    for (int i = 0; i <= 48; ++i)
    {
        const auto x = (i - 24) / 24.f;
        float y = x;
        switch (choice)
        {
            case DriveEngine::round: y = std::tanh(2.4f * x); break;
            case DriveEngine::soft: y = 3.f * x / (1.f + 3.f * std::abs(x)); break;
            case DriveEngine::clip: y = std::clamp(3.f * x, -1.f, 1.f); break;
            case DriveEngine::fold: y = std::sin(4.7f * x); break;
            default: break;
        }
        if (i == 0) response.startNewSubPath(x * 10, -y * 8);
        else response.lineTo(x * 10, -y * 8);
    }
    g.strokePath(response, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

class BandDrive::Panel final : public juce::Component, private juce::Timer
{
public:
    Panel(BandDrive& owner, std::shared_ptr<Draft> parameters) : effect(owner), draft(std::move(parameters))
    {
        for (int i = 0; i < 6; ++i)
        {
            auto& menu = circuits[i];
            const auto& type = *effect.circuit[i];
            menu = std::make_unique<instrumentPanel::IconChoiceMenu>(type, draft->parameter(type), drawCircuit);
            menu->setComponentID(type.paramID);
            addAndMakeVisible(*menu);
            if (i == 5) break;
            auto& slider = cutoffs[i];
            const auto& cutoff = *effect.splits[i];
            SettingsPanel::styleParameterSlider(slider, look, cutoff.getName(64));
            slider.setComponentID(cutoff.paramID);
            slider.setScrollWheelEnabled(false);
            addAndMakeVisible(slider);
            frequencies[i] = std::make_unique<juce::SliderParameterAttachment>(draft->parameter(cutoff), slider, nullptr);
        }
        bands = std::make_unique<juce::ParameterAttachment>(draft->parameter(*effect.count), [this](float value) {
            active = juce::roundToInt(value) + 4;
            for (int i = 0; i < 6; ++i) circuits[i]->setVisible(i < active);
            for (int i = 0; i < 5; ++i) cutoffs[i].setVisible(i < active - 1);
            resized();
            repaint();
        });
        bands->sendInitialUpdate();
        startTimerHz(20);
    }

    ~Panel() override { for (auto& slider : cutoffs) slider.setLookAndFeel(nullptr); }

    void resized() override
    {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        auto row = getLocalBounds().reduced(reverbLab::screenGlassInset + SettingsPanel::padding);
        row.removeFromTop(34);
        for (int i = 0; i < active; ++i)
        {
            auto area = SettingsPanel::nextColumn(row, active - i);
            columns[i] = area;
            if (i < active - 1) cutoffs[i].setBounds(area.removeFromBottom(SettingsPanel::rowHeight));
            else area.removeFromBottom(SettingsPanel::rowHeight);
            area.removeFromBottom(36);
            constexpr auto size = reverbLab::selectorSize;
            auto circuit = area.removeFromBottom(size).withSizeKeepingCentre(size + SettingsPanel::padding + 58, size);
            circuits[i]->setBounds(circuit.removeFromLeft(size));
            circuit.removeFromLeft(SettingsPanel::padding);
            readouts[i] = circuit;
        }
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawText(tr("Band output (dB)"), getLocalBounds().reduced(22, 16).withHeight(18),
                   juce::Justification::centredRight);
        for (int i = 0; i < active; ++i)
        {
            auto area = columns[i];
            const auto peak = juce::Decibels::gainToDecibels(effect.engine.peak(i), -60.f);
            g.setColour(reverbLab::mint);
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            auto caption = area.removeFromTop(22);
            g.drawText(tr("Band") + " " + juce::String(i + 1), caption, juce::Justification::centredLeft);
            g.setColour(reverbLab::amber);
            g.drawText(peak <= -60 ? juce::String("--") : juce::String(peak, 1), caption,
                       juce::Justification::centredRight);
            const auto meter = area.withTrimmedTop(8).withHeight(12).toFloat();
            g.setColour(reverbLab::mint.withAlpha(.13f));
            g.fillRoundedRectangle(meter, 3);
            g.setColour(peak < -3 ? reverbLab::mint : reverbLab::amber);
            g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * std::clamp(1.f + peak / 60, 0.f, 1.f)), 3);
            g.setColour(reverbLab::mint);
            g.setFont(juce::FontOptions(12.f));
            const auto& type = *effect.circuit[i];
            const auto& control = draft->parameter(type);
            const auto selected = juce::roundToInt(control.convertFrom0to1(control.getValue()));
            g.drawFittedText(type.choices[selected], readouts[i], juce::Justification::centredLeft, 1);
            g.drawText(i == active - 1 ? tr("Open top") : tr("Upper edge (Hz)"),
                       area.removeFromBottom(54).withHeight(24), juce::Justification::centred);
        }
    }

private:
    void timerCallback() override { if (isShowing()) repaint(); }
    BandDrive& effect;
    std::shared_ptr<Draft> draft;
    FaderLook look {FaderLook::RotaryScale::valueArc};
    std::array<std::unique_ptr<instrumentPanel::IconChoiceMenu>, 6> circuits;
    std::array<ValueHintSlider, 5> cutoffs;
    std::array<juce::Rectangle<int>, 6> columns, readouts;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 5> frequencies;
    std::unique_ptr<juce::ParameterAttachment> bands;
    int active = 6;
};

juce::AudioProcessorEditor* BandDrive::createEditor()
{
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Band Drive", "Choose a circuit and drive for each frequency band.",
                                    nullptr, {}, std::make_unique<Panel>(*this, draft), 244, 984,
                                    [this](const auto& control) { return control.getParameterIndex() <= output->getParameterIndex(); });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen,
                                  EffectEditor::SelectorCaptions::visible, instrumentPanel::SpaceControls::groupGap, 5);
    editor->setChoiceIcon(*count, drawBandCount);
    return addEffectPresets(editor, *this, "Band Drive presets", factory, groups, audition, draft);
}
}
