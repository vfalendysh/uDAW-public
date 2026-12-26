#pragma once

#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PluginValueButton.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <numeric>

namespace studio
{
// Board-wide controls shared by the stock editor and the VST3.
template <typename Board>
class PedalboardPerformancePanel final : public juce::Component
{
    using Grid = SettingsPanel;

public:
    static constexpr int height = Grid::heightForRows(1);
    int ivoryHeightForWidth(int width) const { return ivoryGroups(width).back().getBottom() + rowInset; }
    std::function<void(int)> onVisiblePedalsChanged;

    PedalboardPerformancePanel(Board& board, std::function<void(const std::function<void()>&)> edit, bool ivoryStyle = false)
        : pedalboard(board), editBoard(std::move(edit)), ivory(ivoryStyle), tempo(*board.tempo, tempoField),
          expression(*board.expressionControl, expressionSlider)
    {
        setComponentID("pedal-performance");
        auto& controls = ivory ? static_cast<juce::Component&>(*this) : static_cast<juce::Component&>(frame);
        if (!ivory) addAndMakeVisible(frame);
        for (auto [label, name] : {std::pair{&sceneLabel, "Scene"}, std::pair{&tempoLabel, "Tempo"},
                                   std::pair{&expressionLabel, "Expression"}, std::pair{&driveLabel, "Drive quality"}})
        {
            Grid::styleLabel(*label, name);
            controls.addAndMakeVisible(*label);
        }
        for (int i = 0; i < Board::sceneCount; ++i)
        {
            auto& button = scenes[static_cast<size_t>(i)];
            const auto number = juce::String(i + 1);
            styleButton(button);
            button.setButtonText(number);
            button.setTitle(trf("Scene {0}", {number}));
            button.setTooltip(tr("Switch scenes. Each scene remembers its own pedal switches and knob settings."));
            button.setComponentID("pedal-scene-" + number);
            button.setColour(juce::TextButton::buttonOnColourId, accent.withAlpha(0.55f));
            button.setWantsKeyboardFocus(true);
            button.onClick = [this, i] { editBoard([&] { pedalboard.selectScene(i); }); refresh(); };
            controls.addAndMakeVisible(button);
        }
        if (!ivory)
        {
            sourceMenu.bind(*board.tempoSource, board.tempoSource->choices, tr("Tempo source"));
            sourceMenu.setValueHint(tr("Choose the tempo for pedals with Tempo sync turned on."));
        }
        Grid::styleParameterSlider(tempoField, look, "Tap tempo");
        tempoField.setSliderStyle(juce::Slider::LinearBar);
        // The shared fader thumb would cover the number.
        tempoField.setLookAndFeel(nullptr);
        tempoField.setColour(juce::Slider::trackColourId, accent.withAlpha(0.28f));
        tempoField.setColour(juce::Slider::backgroundColourId, background);
        tempoField.setTextValueSuffix(" BPM");
        tempoField.setComponentID("pedal-tempo");
        styleButton(tap);
        setUiCaption(tap, "Tap");
        setUiTitle(tap, "Tap tempo");
        setUiTooltip(tap, "Click in time to set the tempo. A footswitch can send MIDI CC 80.");
        tap.setComponentID("pedal-tap");
        tap.setWantsKeyboardFocus(true);
        tap.setTriggeredOnMouseDown(true);
        tap.onClick = [this] { editBoard([&] { pedalboard.tapTempo(); }); refresh(); };
        Grid::styleParameterSlider(expressionSlider, look, "Expression");
        if (ivory) instrumentPanel::styleHardwareDial(expressionSlider, expressionLabel, ivoryDialLook, *pedalboard.expressionControl);
        expressionSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        expressionSlider.setComponentID("pedal-expression");
        const auto expressionHint = tr("Moves every knob assigned to the expression pedal. MIDI CC 11 moves it too.");
        expressionSlider.setTooltip(ivory ? tr("Expression") + "  ·  " + expressionHint : expressionHint);
        quality.setValueTitle(tr("Drive quality"));
        quality.setComponentID("pedal-drive-quality");
        quality.addItem(tr("Original"), 1);
        quality.addItem(tr("High (4x)"), 2);
        quality.setValueHint(tr("High (4x) reduces harsh digital overtones. Original keeps the sound of older boards."));
        quality.onChange = [this] { editBoard([&] { pedalboard.setFineDrives(quality.getSelectedId() == 2); }); };
        setUiCaption(trails, "Echo trails");
        setUiTitle(trails, "Echo trails");
        setUiTooltip(trails, "Let delay and reverb ring out when a pedal switches off.");
        trails.setColour(juce::ToggleButton::textColourId, text);
        trails.setColour(juce::ToggleButton::tickColourId, accent);
        trails.onClick = [this] { editBoard([&] { pedalboard.setTrails(trails.getToggleState()); }); };
        controls.addAndMakeVisible(tap);
        controls.addAndMakeVisible(expressionSlider);
        if (ivory) initialiseIvoryControls();
        else for (auto* control : std::initializer_list<juce::Component*>{&sourceMenu, &tempoField, &quality, &trails})
            frame.addAndMakeVisible(control);
        refresh();
    }

    ~PedalboardPerformancePanel() override
    {
        tempoField.setLookAndFeel(nullptr);
        expressionSlider.setLookAndFeel(nullptr);
        visiblePedals.setLookAndFeel(nullptr);
    }

    void refresh()
    {
        const auto active = pedalboard.scene();
        if (ivory) sceneLabel.setText(trf("Scene {0}", {juce::String(active + 1)}), juce::dontSendNotification);
        for (size_t i = 0; i < scenes.size(); ++i)
            scenes[i].setToggleState(static_cast<int>(i) == active, juce::dontSendNotification);
        quality.setSelectedId(pedalboard.fineDrives() ? 2 : 1, juce::dontSendNotification);
        trails.setToggleState(pedalboard.hasTrails(), juce::dontSendNotification);
        if (!ivory) return;
        refreshIvoryBpm();
        updateIvoryToggle(tempoToggle, tr("Tempo source"), pedalboard.tempoSource->choices[pedalboard.tempoSource->getIndex()],
                          pedalboard.tempoSource->getIndex() == 1);
        updateIvoryToggle(driveToggle, tr("Drive quality"), tr(pedalboard.fineDrives() ? "High (4x)" : "Original"), pedalboard.fineDrives());
        updateIvoryToggle(trailsToggle, tr("Echo trails"), tr(pedalboard.hasTrails() ? "On" : "Off"), pedalboard.hasTrails());
    }

    void resized() override
    {
        if (ivory) { layoutIvory(); return; }
        frame.setBounds(getLocalBounds());
        auto row = frame.contentBounds().removeFromTop(Grid::rowHeight);
        const auto place = [&row](juce::Component& control, int width, int gap = Grid::padding, int controlHeight = Grid::rowHeight) {
            control.setBounds(row.removeFromLeft(width).withSizeKeepingCentre(width, controlHeight));
            row.removeFromLeft(gap);
        };
        const auto labelWidth = [](const juce::Label& label) {
            return juce::GlyphArrangement::getStringWidthInt(label.getFont(), label.getText()) + 10;
        };
        place(sceneLabel, labelWidth(sceneLabel));
        for (auto& scene : scenes) place(scene, 28, channelButtonGap);
        row.removeFromLeft(2 * Grid::padding - channelButtonGap);
        place(tempoLabel, labelWidth(tempoLabel));
        place(sourceMenu, 130);
        place(tempoField, 84);
        place(tap, 56, 2 * Grid::padding);
        place(expressionLabel, labelWidth(expressionLabel));
        trails.setBounds(row.removeFromRight(130));
        row.removeFromRight(Grid::padding);
        quality.setBounds(row.removeFromRight(116));
        row.removeFromRight(Grid::padding);
        driveLabel.setBounds(row.removeFromRight(labelWidth(driveLabel)));
        row.removeFromRight(2 * Grid::padding);
        const auto width = std::min(260, row.getWidth());
        expressionSlider.setBounds(row.removeFromLeft(width).withSizeKeepingCentre(width, Grid::rowHeight));
    }

private:
    static constexpr int rowInset = 3, captionHeight = 18;
    static constexpr int selectorSize = reverbLab::selectorSize;
    static constexpr int groupHeight = selectorSize + captionHeight;
    static constexpr int tempoFieldWidth = 90, visibleWidth = 92;

    class IvoryTempoReadout final : public juce::Component
    {
    public:
        IvoryTempoReadout()
        {
            setComponentID("pedal-tempo");
            setUiTitle(value, "Tempo in BPM");
            setUiTooltip(value, "Enter tempo in BPM");
            value.setComponentID("ivory-tempo-value");
            value.setEditable(true, true, false);
            value.setJustificationType(juce::Justification::centredLeft);
            value.setBorderSize({});
            value.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.f, juce::Font::bold));
            value.setColour(juce::Label::textColourId, reverbLab::mint);
            value.setColour(juce::Label::textWhenEditingColourId, reverbLab::mint);
            value.setColour(juce::Label::backgroundWhenEditingColourId, reverbLab::glass);
            value.onEditorShow = [this] { value.getCurrentTextEditor()->setInputRestrictions(5, "0123456789."); };
            value.onTextChange = [this] {
                const auto input = value.getText().trim();
                if (input.containsOnly("0123456789.") && input.containsAnyOf("0123456789") &&
                    input.indexOfChar('.') == input.lastIndexOfChar('.'))
                    onChange(input.getFloatValue());
                setTempo(bpm);
            };
            setupArrow(up, true);
            setupArrow(down, false);
            addAndMakeVisible(value);
        }

        std::function<void(float)> onChange;

        void setTempo(float tempo)
        {
            bpm = tempo;
            const auto decimals = std::abs(bpm - juce::roundToInt(bpm)) < 0.05f ? 0 : 1;
            const auto caption = juce::String(bpm, decimals);
            if (!value.isBeingEdited() && value.getText() != caption)
                value.setText(caption, juce::dontSendNotification);
            up.setEnabled(bpm < 300);
            down.setEnabled(bpm > 30);
        }

        void resized() override
        {
            auto arrows = getLocalBounds().removeFromRight(19);
            up.setBounds(arrows.removeFromTop(arrows.getHeight() / 2).withTrimmedBottom(1));
            down.setBounds(arrows);
            value.setBounds(screenBounds().reduced(8, 0).withTrimmedTop(12).withTrimmedBottom(2));
        }

        void paint(juce::Graphics& g) override
        {
            const auto display = screenBounds().toFloat().reduced(0.5f);
            g.setColour(reverbLab::glass);
            g.fillRoundedRectangle(display, 5);
            g.setColour(juce::Colour(0xff797666));
            g.drawRoundedRectangle(display, 5, 1);
            g.setColour(reverbLab::mint.withAlpha(0.8f));
            g.setFont(juce::FontOptions(9.f, juce::Font::bold));
            g.drawText(tr("BPM"), screenBounds().reduced(8, 0).withTrimmedTop(4).withHeight(9), juce::Justification::centredLeft);
        }

    private:
        juce::Rectangle<int> screenBounds() const { return getLocalBounds().withTrimmedRight(21); }

        void setupArrow(instrumentPanel::SwitchButton& button, bool increase)
        {
            button.setComponentID(increase ? "ivory-tempo-up" : "ivory-tempo-down");
            setUiTitle(button, increase ? "Increase tempo" : "Decrease tempo");
            setUiTooltip(button, increase ? "Increase tempo by 1 BPM" : "Decrease tempo by 1 BPM");
            button.setRepeatSpeed(450, 140, 85);
            button.choice = increase ? -1 : 1;
            button.icon = [](juce::Graphics& g, int direction) {
                juce::Path triangle;
                const auto offset = static_cast<float>(direction) * 2.5f;
                triangle.addTriangle(-3.5f, -offset, 3.5f, -offset, 0, offset);
                g.fillPath(triangle);
            };
            button.onClick = [this, increase] { onChange(bpm + (increase ? 1.f : -1.f)); };
            addAndMakeVisible(button);
        }

        float bpm = 120;
        juce::Label value;
        instrumentPanel::SwitchButton up, down;
    };

    std::array<juce::Rectangle<int>, 6> ivoryGroups(int width) const
    {
        const auto captionWidth = [](const juce::Label& label) {
            return juce::GlyphArrangement::getStringWidthInt(label.getFont(), label.getText()) + 8;
        };
        const auto available = std::max(0, width - 2 * Grid::padding);
        const std::array widths {reverbLab::selectorRowWidth(Board::sceneCount),
                           2 * selectorSize + tempoFieldWidth + 2 * Grid::padding,
                           selectorSize, selectorSize, selectorSize,
                           std::max(visibleWidth, captionWidth(visibleLabel))};
        // Scene selection and the performance controls form two banks.
        // Keep positions fixed as the number of visible pedal slots changes.
        constexpr auto groupGap = instrumentPanel::SpaceControls::groupGap;
        const bool wrap = std::accumulate(widths.begin(), widths.end(), 0) + groupGap + 4 * Grid::padding > available;
        std::array<juce::Rectangle<int>, 6> groups;
        int x = Grid::padding, y = rowInset;
        for (size_t i = 0; i < groups.size(); ++i)
        {
            const auto groupWidth = std::min(widths[i], available);
            if ((wrap && i == 2) || (x + groupWidth > width - Grid::padding && x > Grid::padding))
            {
                x = Grid::padding;
                y += groupHeight + Grid::padding;
            }
            groups[i] = {x, y, groupWidth, groupHeight};
            x += groupWidth + (i == 0 ? groupGap : Grid::padding);
        }
        for (size_t first = 0; first < groups.size();)
        {
            auto end = first + 1;
            while (end < groups.size() && groups[end].getY() == groups[first].getY()) ++end;
            const auto right = groups[end - 1].getRight();
            const auto shift = (width - right - groups[first].getX()) / 2;
            for (; first < end; ++first) groups[first].translate(shift, 0);
        }
        return groups;
    }

    void layoutIvory()
    {
        auto [scene, tempoGroup, expressionGroup, drive, tails, count] = ivoryGroups(getWidth());
        sceneLabel.setBounds(scene.removeFromBottom(captionHeight));
        tempoLabel.setBounds(tempoGroup.removeFromBottom(captionHeight));
        expressionLabel.setBounds(expressionGroup.removeFromBottom(captionHeight).expanded(Grid::padding / 2, 0));
        driveLabel.setBounds(drive.removeFromBottom(captionHeight).expanded(Grid::padding / 2, 0));
        trailsLabel.setBounds(tails.removeFromBottom(captionHeight).expanded(Grid::padding / 2, 0));
        visibleLabel.setBounds(count.removeFromBottom(captionHeight));

        for (auto& button : scenes)
        {
            button.setBounds(scene.removeFromLeft(selectorSize));
            scene.removeFromLeft(Grid::padding);
        }
        tempoToggle.setBounds(tempoGroup.removeFromLeft(selectorSize));
        tempoGroup.removeFromLeft(Grid::padding);
        ivoryReadout.setBounds(tempoGroup.removeFromLeft(tempoFieldWidth));
        tempoGroup.removeFromLeft(Grid::padding);
        tap.setBounds(tempoGroup.removeFromLeft(selectorSize));
        expressionSlider.setBounds(expressionGroup.withSizeKeepingCentre(selectorSize, selectorSize));
        driveToggle.setBounds(drive.withSizeKeepingCentre(selectorSize, selectorSize));
        trailsToggle.setBounds(tails.withSizeKeepingCentre(selectorSize, selectorSize));
        const auto switchHeight = selectorSize - 4;
        visiblePedals.setBounds(count.withSizeKeepingCentre(visibleWidth, switchHeight));
    }

    static void updateIvoryToggle(instrumentPanel::SwitchButton& button, const juce::String& name,
                                  const juce::String& value, bool enabled)
    {
        const auto label = name + "  ·  " + value;
        button.setTitle(label);
        button.setTooltip(label);
        button.choice = enabled ? 1 : 0;
        button.setToggleState(enabled, juce::dontSendNotification);
    }

    void refreshIvoryBpm()
    {
        const auto hostTempo = pedalboard.projectTempo();
        const auto bpm = pedalboard.tempoSource->getIndex() == 0 && hostTempo > 0
            ? static_cast<float>(hostTempo) : pedalboard.tempo->get();
        ivoryReadout.setTempo(bpm);
    }

    void initialiseIvoryControls()
    {
        const auto ink = reverbLab::ink;
        for (auto* label : {&sceneLabel, &tempoLabel, &expressionLabel, &driveLabel, &trailsLabel, &visibleLabel})
        {
            label->setColour(juce::Label::textColourId, reverbLab::ink);
            label->setFont(juce::FontOptions(13.f, juce::Font::bold));
            label->setJustificationType(juce::Justification::centred);
            label->setBorderSize({});
        }
        setUiCaption(expressionLabel, "Expr");
        setUiTooltip(expressionLabel, "Expression");
        setUiCaption(driveLabel, "Quality");
        setUiTooltip(driveLabel, "Drive quality");
        setUiCaption(trailsLabel, "Echo");
        setUiTooltip(trailsLabel, "Echo trails");
        setUiCaption(visibleLabel, "Visible pedals");
        addAndMakeVisible(trailsLabel);
        addAndMakeVisible(visibleLabel);
        for (size_t i = 0; i < scenes.size(); ++i)
        {
            auto& scene = scenes[i];
            scene.setToggleable(true);
            scene.choice = static_cast<int>(i);
            scene.icon = [](juce::Graphics& g, int selected) {
                for (int position = 0; position < Board::sceneCount; ++position)
                {
                    const juce::Rectangle<float> cell(-10.f + 5.5f * (position % 4), -6.f + 6.f * (position / 4), 3.5f, 3.5f);
                    if (position == selected) g.fillRoundedRectangle(cell, .6f);
                    else g.drawRoundedRectangle(cell, .6f, .85f);
                }
            };
        }
        tap.icon = [](juce::Graphics& g, int) {
            g.drawLine(-8.f, 6.f, 8.f, 6.f, 1.4f);
            g.drawArrow(juce::Line<float>(0.f, -8.f, 0.f, 2.f), 1.6f, 6.f, 4.f);
            g.drawLine(-7.f, -2.f, -4.f, 1.f, 1.25f);
            g.drawLine(7.f, -2.f, 4.f, 1.f, 1.25f);
        };
        addAndMakeVisible(ivoryReadout);
        ivoryBpm = std::make_unique<juce::ParameterAttachment>(*pedalboard.tempo, [this](float) { refreshIvoryBpm(); });
        ivoryReadout.onChange = [this](float bpm) { editBoard([&] {
            ivoryBpm->setValueAsCompleteGesture(juce::jlimit(30.f, 300.f, bpm));
            ivoryTempo->setValueAsCompleteGesture(1.f);
        }); };
        ivoryBpm->sendInitialUpdate();

        for (auto* toggle : {&tempoToggle, &driveToggle, &trailsToggle})
        {
            toggle->setToggleable(true);
            toggle->setWantsKeyboardFocus(true);
            addAndMakeVisible(*toggle);
        }
        tempoToggle.setComponentID("ivory-tempo-source");
        driveToggle.setComponentID("ivory-drive-quality");
        trailsToggle.setComponentID("ivory-echo-trails");
        tempoToggle.icon = [](juce::Graphics& g, int tapMode) {
            if (tapMode)
            {
                juce::Path metronome;
                metronome.startNewSubPath(-7, 6);
                metronome.lineTo(-3, -7);
                metronome.lineTo(4, -7);
                metronome.lineTo(7, 6);
                metronome.closeSubPath();
                g.strokePath(metronome, juce::PathStrokeType(1.35f));
                g.drawLine(0, 3, 7, -6, 1.5f);
                return;
            }
            g.drawEllipse(-7, -7, 14, 14, 1.35f);
            g.drawLine(0, -4, 0, 0, 1.5f);
            g.drawLine(0, 0, 3, 2, 1.5f);
        };
        driveToggle.icon = [](juce::Graphics& g, int high) {
            const int samples = high ? 4 : 1;
            g.drawLine(-9.f, 6.f, 9.f, 6.f, 1.2f);
            for (int sample = 0; sample < samples; ++sample)
            {
                const auto x = (sample - (samples - 1) * .5f) * 5.f;
                g.drawLine(x, 6.f, x, -4.f, 1.2f);
                g.fillEllipse(x - 1.6f, -6.6f, 3.2f, 3.2f);
            }
        };
        trailsToggle.icon = [](juce::Graphics& g, int) {
            for (int i = 0; i < 3; ++i)
            {
                const auto x = -6.f + i * 6.f, halfHeight = 7.f - i * 2.f;
                g.drawLine(x, -halfHeight, x, halfHeight, 2.1f);
            }
        };
        ivoryTempo = std::make_unique<juce::ParameterAttachment>(*pedalboard.tempoSource, [this](float index) {
            const auto selected = juce::roundToInt(index);
            updateIvoryToggle(tempoToggle, tr("Tempo source"), pedalboard.tempoSource->choices[selected], selected == 1);
            refreshIvoryBpm();
        });
        ivoryTempo->sendInitialUpdate();
        tempoToggle.onClick = [this] { editBoard([&] {
            ivoryTempo->setValueAsCompleteGesture(static_cast<float>(1 - pedalboard.tempoSource->getIndex()));
        }); };
        driveToggle.onClick = [this] { editBoard([&] { pedalboard.setFineDrives(!pedalboard.fineDrives()); }); refresh(); };
        trailsToggle.onClick = [this] { editBoard([&] { pedalboard.setTrails(!pedalboard.hasTrails()); }); refresh(); };

        visibleLook.names = {"6", "8", "10", "12"};
        visibleLook.useWideStops = true;
        visibleLook.captionInk = ink;
        visibleLook.selectedInk = juce::Colour(0xff815020);
        visibleLook.captionSize = 10.f;
        visiblePedals.setComponentID("ivory-visible-pedals");
        setUiTitle(visiblePedals, "Visible pedals");
        setUiTooltip(visiblePedals, "Choose how many pedal slots are visible at once.");
        visiblePedals.setLookAndFeel(&visibleLook);
        visiblePedals.setSliderStyle(juce::Slider::LinearHorizontal);
        visiblePedals.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        visiblePedals.setScrollWheelEnabled(false);
        visiblePedals.setChangeNotificationOnlyOnRelease(true);
        visiblePedals.setRange(0, 3, 1);
        visiblePedals.textFromValueFunction = [](double value) { return juce::String(6 + 2 * juce::roundToInt(value)); };
        visiblePedals.setValue(3, juce::dontSendNotification);
        visiblePedals.onValueChange = [this] {
            if (onVisiblePedalsChanged) onVisiblePedalsChanged(6 + 2 * juce::roundToInt(visiblePedals.getValue()));
        };
        addAndMakeVisible(visiblePedals);
    }

    Board& pedalboard;
    std::function<void(const std::function<void()>&)> editBoard;
    const bool ivory;
    FaderLook look;
    reverbLab::HardwareLook ivoryDialLook;
    SettingsPanel frame {"Performance"};
    juce::Label sceneLabel, tempoLabel, expressionLabel, driveLabel, trailsLabel, visibleLabel;
    std::array<instrumentPanel::SwitchButton, Board::sceneCount> scenes;
    PluginValueButton sourceMenu;
    ValueHintSlider tempoField, expressionSlider;
    instrumentPanel::SwitchButton tap;
    PluginValueButton quality;
    juce::ToggleButton trails;
    instrumentPanel::SwitchButton tempoToggle, driveToggle, trailsToggle;
    PedalSliderSwitchLook visibleLook;
    juce::Slider visiblePedals;
    IvoryTempoReadout ivoryReadout;
    std::unique_ptr<juce::ParameterAttachment> ivoryTempo, ivoryBpm;
    juce::SliderParameterAttachment tempo, expression;
};
}
