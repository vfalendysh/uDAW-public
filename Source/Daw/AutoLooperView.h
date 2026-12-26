#pragma once

#include "TransportControls.h"
#include "TimelineControls.h"
#include "../Shared/Ui/AudioToolView.h"
#include "AppPreferences.h"

namespace studio
{
class AutoLooperView final : public juce::Component
{
    using Phase = Session::AutoLooperPhase;
    using Action = TransportButton::Action;
    static constexpr int dialSize = 224, displayHeight = 356, inputLabelWidth = 298;
    static constexpr int dialTitleHeight = 20, dialStatusHeight = 20, dialTextGap = 7;
    static constexpr int gainFaderHeight = 22, meterHeight = 5, meterGap = 5;
    static juce::Colour ringColour() { return grid.interpolatedWith(secondary, 0.24f); }
    static juce::Colour countInColour() { return isLightScheme() ? accent : juce::Colour(0xffffb769); }

public:
    AutoLooperView()
    {
        tempo.onTempoChanged = [this](double value) { changeTempo(value); };
        tempoMenu.setButtonText("BPM");
        tempoMenu.onClick = [this] { chooseTempo(); };
        click.setClickingTogglesState(true);
        click.onClick = [this] {
            if (onClick) onClick(click.getToggleState());
            transportChanged();
        };
        meterMenu.onClick = [this] { chooseMeter(); };
        countIn.setClickingTogglesState(true);
        countIn.onClick = [this] { refreshOptions(); transportChanged(); };
        countMenu.onClick = [this] { chooseCountIn(); };
        performanceCountIn.setClickingTogglesState(true);
        performanceCountIn.onClick = [this] { updateControls(); performanceCountChanged(); };
        performanceCountMenu.onClick = [this] { choosePerformanceCountIn(); };
        length.onClick = lengthMenu.onClick = [this] { chooseLength(); };
        passes.onClick = passesMenu.onClick = [this] { choosePasses(); };
        settings.onClick = [this] { if (onSettings) onSettings(); };
        for (auto* control : std::array<juce::Component*, 13>{&tempo, &tempoMenu, &click, &meterMenu, &countIn, &countMenu,
            &length, &lengthMenu, &passes, &passesMenu, &performanceCountIn, &performanceCountMenu, &settings})
            addAndMakeVisible(*control);
        AudioToolStyle::styleStatus(inputLabel);
        setUiTitle(inputLabel, "Input");
        addAndMakeVisible(inputLabel);

        AudioToolStyle::styleStatus(status);
        addAndMakeVisible(status);
        for (auto* button : buttons) addAndMakeVisible(*button);
        for (int bus = 0; bus < 2; ++bus)
        {
            auto& slider = gains[bus];
            slider.setLookAndFeel(&gainLook);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            slider.setRange(0, 200, 1);
            slider.setSkewFactorFromMidPoint(100);
            slider.setTextValueSuffix("%");
            slider.setPopupDisplayEnabled(true, true, nullptr);
            slider.setDoubleClickReturnValue(true, 100);
            slider.setValue(100, juce::dontSendNotification);
            setUiTitle(slider, bus == 0 ? "Loop output level" : "Performance output level");
            setUiTooltip(slider, bus == 0 ? "Loop output level" : "Performance output level");
            slider.onValueChange = [this, bus] { if (onGain) onGain(bus, static_cast<float>(gains[bus].getValue() / 100)); };
            addAndMakeVisible(slider);
        }
        stop.onClick = [this] { if (onStop) onStop(); };
        play.onClick = [this] { if (onPlay) onPlay(); };
        clear.onClick = [this] { confirmClear(); };
        add.onClick = [this] { if (onAdd) onAdd(add); };
        save.onClick = [this] { if (onSave) onSave(leadIn(), loopPasses); };
        open.onClick = [this] { if (onOpen) onOpen(open); };
        record.onClick = [this] {
            tempo.commitTempoEdit();
            if (!inputReady) return;
            if (display.hasLoop && onOverdub) onOverdub();
            else if (onStart) onStart(loopBars, loopPasses, leadIn());
        };
        setSize(timingWidth() + 2 * AudioToolStyle::gutter,
                displayHeight + 2 * primaryBadgeSize + AudioToolStyle::statusHeight + 5 * AudioToolStyle::gutter);
        countIn.setToggleState(true, juce::dontSendNotification);
        refreshOptions();
        updateControls();
        showMessage("Choose an input in Looper Settings.");
    }

    ~AutoLooperView() override
    {
        for (auto& slider : gains) slider.setLookAndFeel(nullptr);
    }

    void setMetronomeEnabled(bool enabled) { click.setToggleState(enabled, juce::dontSendNotification); }

    void setPerformanceCountIn(bool enabled, int bars)
    {
        performanceCountIn.setToggleState(enabled, juce::dontSendNotification);
        performanceCountBars = juce::jlimit(1, 4, bars);
        refreshOptions();
        updateControls();
    }

    void setOutputLevels(const std::array<float, 2>& levels)
    {
        for (int bus = 0; bus < 2; ++bus)
            gains[bus].setValue(levels[bus] * 100, juce::dontSendNotification);
    }

    void setInput(const juce::String& label, bool assigned, bool available)
    {
        inputLabel.setText(label, juce::dontSendNotification);
        inputLabel.setTooltip(label);
        inputAssigned = assigned;
        if (std::exchange(inputReady, available) != available && phase == Phase::idle && !hasTakes())
            showMessage(available ? "Choose a loop length and press Record." : "Choose an input in Looper Settings.");
        updateControls();
    }

    void setTiming(double value, TimeSignature signature, bool metronome, int bars, int lead, int passCount)
    {
        setTransport({value, signature, clickSettings, false, metronome, lead > 0, std::max(1, lead), bars, passCount});
    }

    void setTransport(const AppPreferences::LooperTransport& preset)
    {
        setTempo(preset.tempo);
        meter = preset.meter;
        clickSettings = preset.click;
        click.setToggleState(preset.metronome, juce::dontSendNotification);
        loopBars = preset.loopBars;
        countInBars = preset.countInBars;
        countIn.setToggleState(preset.countInEnabled, juce::dontSendNotification);
        loopPasses = preset.passes;
        refreshOptions();
    }

    AppPreferences::LooperTransport transportSettings(bool useProjectTempo) const
    {
        return {bpm, meter, clickSettings, useProjectTempo, click.getToggleState(), countIn.getToggleState(),
                countInBars, loopBars, loopPasses};
    }

    int loopCountInBars() const { return countInBars; }

    void setTempo(double value)
    {
        bpm = value;
        tempo.setTempo(bpm);
    }

    void setMetronomeOptions(ClickSettings profile, bool secondPair)
    {
        clickSettings = profile;
        hasSecondPair = secondPair;
    }

    void setTransportWidths(int button, int meterOptions, int zoomButton)
    {
        buttonWidth = std::max(20, button);
        dropdownWidth = std::max(40, meterOptions);
        settingsWidth = std::max(1, zoomButton);
        const auto width = timingWidth() + 2 * AudioToolStyle::gutter;
        if (getWidth() == width) resized();
        else setSize(width, getHeight());
    }

    void update(Session::AutoLooperProgress state, bool busy)
    {
        const auto phaseChanged = phase != state.phase;
        const auto pendingChanged = display.overdubPending != state.overdubPending;
        const auto availabilityChanged = display.hasLoop != state.hasLoop || display.hasPerformance != state.hasPerformance;
        if (!phaseChanged && !availabilityChanged && recordingBusy == busy && phase == Phase::idle)
            return;
        const auto busyChanged = recordingBusy != busy;
        if (phaseChanged) busTrails = {};
        phase = state.phase;
        recordingBusy = busy;
        if (phase != Phase::finishing)
        {
            display = state;
            for (size_t i = 0; i < busTrails.size(); ++i)
                busTrails[i].advance({meterFraction(display.busPeaks[i]), 0.0f}, meterAppearance.effect,
                                     juce::Time::getMillisecondCounterHiRes());
            if (display.recordedBars > 0 && loopBars != display.recordedBars)
            {
                loopBars = display.recordedBars;
                refreshOptions();
            }
        }
        if (phaseChanged || busyChanged || availabilityChanged || pendingChanged)
            updateControls();
        if (phaseChanged || pendingChanged)
        {
            switch (phase)
            {
                case Phase::idle:
                    if (hasTakes()) showMessage("Play, overdub, or save these takes.");
                    break;
                case Phase::countIn: showMessage({}); break;
                case Phase::performanceCountIn: showMessage("The loop is playing. Performance recording starts after the count-in."); break;
                case Phase::recordingLoop:
                    showMessage(display.overdubbing ? "Recording an overdub. Performance resumes on the next loop."
                               : performanceCountIn.getToggleState() ? "Performance starts after the count-in."
                               : display.passes > 1 ? "Performance starts after the last layer."
                                                   : "Performance starts when the loop fills.");
                    break;
                case Phase::recordingPerformance:
                    showMessage(display.overdubPending ? "Overdub starts on the next loop."
                                                       : "Play over the loop. Stop to keep the takes in the looper.");
                    break;
                case Phase::finishing: showMessage("Finishing the recording..."); break;
                case Phase::auditioning: showMessage("Playing Auto Looper takes."); break;
            }
        }
        repaint(stage);
    }

    void showMessage(const juce::String& source, const juce::String& detail = {})
    {
        statusSource = source;
        statusDetail = detail;
        refreshStatusMessage();
    }

    void setCleanupBusy(bool busy)
    {
        cleanupBusy = busy;
        updateControls();
    }

    void refreshStatusMessage()
    {
        auto message = tr(statusSource);
        if (statusDetail.isNotEmpty()) message += "   /   " + statusDetail;
        status.setText(message, juce::dontSendNotification);
    }

    void paint(juce::Graphics& g) override
    {
        AudioToolStyle::paintBackground(g, getHeight());
        AudioToolStyle::paintDisplay(g, stage);

        const auto diameter = dialDiameter();
        const auto loop = dialCentre(0);
        const auto performance = dialCentre(1);
        const auto fraction = juce::jlimit(0.0f, 1.0f, static_cast<float>(display.fraction));
        const auto bars = loopBars;
        const auto recordingLoop = display.phase == Phase::recordingLoop;
        const auto recordingPerformance = display.phase == Phase::recordingPerformance;
        const auto countingIn = display.phase == Phase::countIn;
        const auto countingInPerformance = display.phase == Phase::performanceCountIn;
        const auto seconds = juce::String(display.elapsed, 1) + " s";
        auto loopValue = TransportMenu::bars(bars);
        const auto auditioning = phase == Phase::auditioning;
        const auto playingLoop = (auditioning && display.hasLoop) || recordingPerformance || countingInPerformance;
        if (countingIn)
            loopValue = juce::String(display.countInBeat);
        else if (recordingLoop)
            loopValue = seconds;
        else if (playingLoop)
            loopValue = juce::String(std::min(bars, static_cast<int>(fraction * bars) + 1)) + " / " + juce::String(bars);

        const auto handoff = (display.pass - 1 + fraction) / static_cast<float>(display.passes);
        drawHandoff(g, loop, performance, diameter,
                    recordingPerformance || display.playingPerformance ? 1.0f : recordingLoop ? handoff : 0.0f);
        const auto loopName = display.overdubbing ? tr("Overdub") + " " + juce::String(display.pass - 1)
            : !recordingLoop || playingLoop ? tr("Loop") : display.pass == 1 ? tr("Base loop")
            : tr("Overdub") + " " + juce::String(display.pass - 1) + " / " + juce::String(display.passes - 1);
        drawDial(g, loop, diameter, loopName, loopValue,
                 tr(playingLoop ? "Playing" : countingIn ? "Count-in" : recordingLoop ? "Recording" : display.hasLoop ? "Captured" : "Ready"),
                 playingLoop ? accent : countInColour(), std::min(bars, 16), fraction,
                 playingLoop || recordingLoop || countingIn, playingLoop);
        const auto performanceValue = countingInPerformance ? juce::String(display.countInBeat)
            : recordingPerformance || display.playingPerformance ? seconds : juce::String::charToString(0x2014);
        drawDial(g, performance, diameter, tr("Performance"), performanceValue,
                 tr(countingInPerformance ? "Count-in" : recordingPerformance ? "Recording" : display.playingPerformance ? "Playing"
                     : display.hasPerformance ? "Captured" : "Waiting"),
                 countingInPerformance ? countInColour() : display.playingPerformance ? accent : red, 16,
                 countingInPerformance ? static_cast<float>(display.performanceCountInFraction) : fraction,
                 countingInPerformance || recordingPerformance || display.playingPerformance,
                 display.playingPerformance || recordingPerformance);
        for (int bus = 0; bus < 2; ++bus)
        {
            const auto rail = gains[bus].getBounds().reduced(faderInset, 0);
            const auto peak = phase == Phase::finishing ? 0.0f : display.busPeaks[bus];
            paintLevelGauge(g, {rail.getX(), rail.getBottom() + meterGap, rail.getWidth(), meterHeight},
                            {{peak, 0}, false}, LevelGaugeStyle::horizontal, 1.0f, {}, busTrails[bus].positions);
        }
    }

    void resized() override
    {
        using namespace TransportLayout;
        constexpr int gap = AudioToolStyle::gutter;
        auto bounds = getLocalBounds().reduced(gap);
        auto timing = bounds.removeFromTop(primaryBadgeSize);
        tempo.setBounds(timing.removeFromLeft(TransportClock::tempoWidth));
        tempoMenu.setBounds(timing.removeFromLeft(dropdownWidth));
        timing.removeFromLeft(groupGap);
        for (const auto& [icon, dropdown] : std::array{std::pair{&click, &meterMenu}, std::pair{&length, &lengthMenu},
                std::pair{&passes, &passesMenu}, std::pair{&countIn, &countMenu}, std::pair{&performanceCountIn, &performanceCountMenu}})
        {
            icon->setBounds(timing.removeFromLeft(dropdownWidth));
            dropdown->setBounds(timing.removeFromLeft(dropdownWidth));
            timing.removeFromLeft(groupGap);
        }
        settings.setBounds(timing);
        bounds.removeFromTop(gap);
        const auto buttonCount = static_cast<int>(buttons.size());
        auto buttonRow = bounds.removeFromBottom(primaryBadgeSize).withSizeKeepingCentre(
            buttonCount * buttonWidth + (buttonCount - 1) * buttonGap, primaryBadgeSize);
        for (auto* button : buttons)
        {
            button->setBounds(buttonRow.removeFromLeft(buttonWidth));
            buttonRow.removeFromLeft(buttonGap);
        }
        bounds.removeFromBottom(gap);
        status.setBounds(bounds.removeFromBottom(AudioToolStyle::statusHeight));
        bounds.removeFromBottom(gap);
        stage = bounds;
        const auto inputRow = stage.reduced(gap).removeFromBottom(AudioToolStyle::statusHeight);
        inputLabel.setBounds(inputRow.withSizeKeepingCentre(inputLabelWidth, AudioToolStyle::statusHeight));
        for (int bus = 0; bus < 2; ++bus)
            gains[bus].setBounds(juce::Rectangle<int>(96, gainFaderHeight).withCentre(
                dialCentre(bus).roundToInt().translated(0, captionOffset(dialDiameter()) + dialStatusHeight / 2 + dialTextGap + gainFaderHeight / 2)));
    }

    std::function<void(int, int, int)> onStart;
    std::function<void()> onStop, onPlay, onClear, onSettings, onOverdub;
    std::function<void(int, float)> onGain;
    std::function<void(int, int)> onSave;
    std::function<void(juce::Component&)> onAdd, onOpen;
    std::function<void(double)> onTempo;
    std::function<void()> onProjectTempo;
    std::function<void(TimeSignature)> onMeter;
    std::function<void(bool)> onClick;
    std::function<void(bool, int)> onPerformanceCountIn;
    std::function<void(ClickSettings)> onClickSettings;
    std::function<void()> onTransportChange;

private:
    void confirmClear()
    {
        if (clearConfirmationPending || !clear.isEnabled() || !onClear) return;

        clearConfirmationPending = true;
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,
            tr("Clear the current loop?"), tr("This clears the loop and all takes currently held in Auto Looper."),
            tr("Clear"), tr("Cancel"), this, juce::ModalCallbackFunction::create(
                [safe = juce::Component::SafePointer<AutoLooperView>(this)](int result) {
                    if (!safe) return;
                    safe->clearConfirmationPending = false;
                    if (result == 1 && safe->clear.isEnabled() && safe->onClear) safe->onClear();
                }));
    }

    void transportChanged() { if (onTransportChange) onTransportChange(); }

    void performanceCountChanged()
    {
        if (onPerformanceCountIn) onPerformanceCountIn(performanceCountIn.getToggleState(), performanceCountBars);
    }

    static int readoutLift(float diameter) { return juce::roundToInt(diameter / 8.0f); }

    static int captionOffset(float diameter)
    {
        return -readoutLift(diameter) + AudioToolStyle::readoutHeight / 2 + dialTextGap + dialStatusHeight / 2;
    }

    float dialDiameter() const
    {
        return std::min(static_cast<float>(dialSize), 0.5f * (stage.getWidth() - 3 * AudioToolStyle::displayPadding));
    }

    juce::Point<float> dialCentre(int bus) const
    {
        const auto diameter = dialDiameter();
        const auto spacing = (stage.getWidth() - 2 * diameter) / 3;
        return {stage.getX() + spacing + diameter / 2 + bus * (diameter + spacing),
                static_cast<float>(stage.getCentreY())};
    }

    int timingWidth() const
    {
        return TransportClock::tempoWidth + 11 * dropdownWidth + settingsWidth +
               6 * TransportLayout::groupGap;
    }

    void showOptions(UiMenu menu, juce::Component& anchor, std::function<void(AutoLooperView&, int)> selected)
    {
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(anchor),
            [safe = juce::Component::SafePointer<AutoLooperView>(this), selected = std::move(selected)](int choice) {
                if (safe && choice > 0 && !safe->recordingBusy && !safe->cleanupBusy) selected(*safe, choice);
            });
    }

    bool hasTakes() const { return display.hasLoop || display.hasPerformance; }
    int leadIn() const { return countIn.getToggleState() ? countInBars : 0; }

    void changeTempo(double value)
    {
        if (recordingBusy || hasTakes()) return;
        setTempo(value);
        if (onTempo) onTempo(value);
        transportChanged();
    }

    void chooseTempo()
    {
        UiMenu menu;
        menu.addItem(1, "Use project tempo");
        menu.addSeparator();
        for (const auto value : {60, 80, 100, 120, 140, 160, 180})
            menu.addItem(value, juce::String(value) + " BPM", true, bpm == value);
        showOptions(menu, tempoMenu, [](AutoLooperView& view, int choice) {
            if (view.hasTakes()) return;
            if (choice == 1)
            {
                if (view.onProjectTempo) view.onProjectTempo();
                view.transportChanged();
            }
            else view.changeTempo(choice);
        });
    }

    void chooseMeter()
    {
        showOptions(TransportMenu::metronome(meter, clickSettings, hasSecondPair, !hasTakes()), meterMenu,
            [](AutoLooperView& view, int choice) {
                if (TransportMenu::applyClickOption(choice, view.clickSettings))
                {
                    if (view.onClickSettings) view.onClickSettings(view.clickSettings);
                    view.transportChanged();
                }
                else if (!view.hasTakes())
                {
                    view.meter = TransportMenu::signature(choice);
                    if (view.onMeter) view.onMeter(view.meter);
                    view.refreshOptions();
                    view.transportChanged();
                }
            });
    }

    void chooseCountIn()
    {
        UiMenu menu;
        for (int bars = 1; bars <= 4; ++bars)
            menu.addItem(bars, TransportMenu::bars(bars), true, bars == countInBars);
        showOptions(menu, countMenu, [](AutoLooperView& view, int choice) {
            view.countInBars = choice;
            view.refreshOptions();
            view.transportChanged();
        });
    }

    void choosePerformanceCountIn()
    {
        UiMenu menu;
        for (int bars = 1; bars <= 4; ++bars)
            menu.addItem(bars, TransportMenu::bars(bars), true, bars == performanceCountBars);
        showOptions(menu, performanceCountMenu, [](AutoLooperView& view, int choice) {
            view.performanceCountBars = choice;
            view.refreshOptions();
            view.performanceCountChanged();
        });
    }

    void chooseLength()
    {
        UiMenu menu;
        for (int start = 1; start <= 64; start += 16)
        {
            UiMenu group;
            const auto last = start + 15;
            for (int bars = start; bars <= last; ++bars)
                group.addItem(bars, TransportMenu::bars(bars), true, bars == loopBars);
            menu.addSubMenu(trf(L"{0}\u2013{1} bars", {juce::String(start), juce::String(last)}), group,
                            true, nullptr, loopBars >= start && loopBars <= last);
        }
        showOptions(menu, lengthMenu, [](AutoLooperView& view, int choice) {
            if (view.hasTakes()) return;
            view.loopBars = choice;
            view.refreshOptions();
            view.transportChanged();
        });
    }

    void choosePasses()
    {
        UiMenu menu;
        for (int pass = 1; pass <= Session::maxAutoLoopPasses; ++pass)
            menu.addItem(pass, layerCountText(pass), true, pass == loopPasses);
        showOptions(menu, passesMenu, [](AutoLooperView& view, int choice) {
            view.loopPasses = choice;
            view.refreshOptions();
            view.transportChanged();
        });
    }

    static juce::String layerCountText(int layers)
    {
        return juce::String(layers) + " " + tr(layers == 1 ? "layer" : "layers");
    }

    void refreshOptions()
    {
        meterMenu.setButtonText(meter.text());
        countMenu.setButtonText(TransportMenu::shortBars(countInBars));
        countMenu.setTooltip(trf("Loop count-in: {0}", {TransportMenu::bars(countInBars)}));
        lengthMenu.setButtonText(TransportMenu::shortBars(loopBars));
        lengthMenu.setTooltip(trf("Loop length: {0}", {TransportMenu::bars(loopBars)}));
        passesMenu.setButtonText(juce::String(loopPasses) + "lr");
        passesMenu.setTooltip(trf("Overdub layers: {0}, including the base loop.", {layerCountText(loopPasses)}));
        performanceCountMenu.setButtonText(TransportMenu::shortBars(performanceCountBars));
        performanceCountMenu.setTooltip(trf("Performance count-in: {0}", {TransportMenu::bars(performanceCountBars)}));
        repaint(stage);
    }

    void updateControls()
    {
        const auto locked = recordingBusy || cleanupBusy;
        const auto auditioning = phase == Phase::auditioning;
        const auto capturing = phase != Phase::idle && !auditioning;
        const auto recording = phase == Phase::recordingLoop || phase == Phase::recordingPerformance;
        inputLabel.setColour(juce::Label::textColourId, inputStatusColour(inputAssigned, recording || !inputReady));
        stop.setEnabled((capturing && phase != Phase::finishing) || auditioning);
        play.setEnabled(!locked && hasTakes() && !auditioning);
        record.setOverdub(display.hasLoop || (phase == Phase::recordingLoop && display.pass > 1));
        record.setEnabled(inputReady && !cleanupBusy && (!recordingBusy ||
            (phase == Phase::recordingPerformance && display.hasLoop && !display.overdubPending)));
        record.setToggleState(display.overdubPending || display.overdubbing ||
                              (capturing && !display.hasLoop && phase != Phase::finishing), juce::dontSendNotification);
        clear.setEnabled(!locked && hasTakes());
        add.setEnabled(!locked && hasTakes());
        save.setEnabled(!locked && hasTakes());
        for (auto* field : std::array<juce::Component*, 9>{&passes, &passesMenu, &countIn, &countMenu, &performanceCountIn,
                &performanceCountMenu, &settings, &open, &meterMenu})
            field->setEnabled(!locked);
        const auto fixed = recordingBusy || hasTakes();
        length.setEnabled(!fixed);
        lengthMenu.setEnabled(!fixed);
        tempo.setTempoEnabled(!fixed);
        tempoMenu.setEnabled(!fixed);
    }

    static void arc(juce::Graphics& g, juce::Point<float> centre, float radius, float start, float stop,
                    juce::Colour colour, float width)
    {
        juce::Path path;
        path.addCentredArc(centre.x, centre.y, radius, radius, 0, start, stop, true);
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void drawHandoff(juce::Graphics& g, juce::Point<float> from, juce::Point<float> to, float diameter, float position)
    {
        constexpr int dots = 3;
        auto x = from.x + diameter / 2.0f + 5.0f;
        const auto step = (to.x - diameter / 2.0f - 8.0f - x) / dots;
        for (int i = 0; i < dots; ++i, x += step)
        {
            const auto on = position * dots >= static_cast<float>(i + 1);
            g.setColour(on ? accent : ringColour());
            const auto size = on ? 4.5f : 3.0f;
            g.fillEllipse(x - size / 2.0f, from.y - size / 2.0f, size, size);
        }
        g.setColour(position >= 1.0f ? accent : secondary);
        juce::Path arrow;
        arrow.addTriangle(x - 3.0f, from.y - 5.0f, x + 5.0f, from.y, x - 3.0f, from.y + 5.0f);
        g.fillPath(arrow);
    }

    static void drawDialFace(juce::Graphics& g, juce::Rectangle<float> faceBounds, juce::Colour light, bool active)
    {
        const auto centre = faceBounds.getCentre();
        const auto radius = faceBounds.getWidth() * 0.5f;
        const auto rim = grid.interpolatedWith(light, active ? 0.36f : 0.12f);
        juce::ColourGradient fill(panel.brighter(0.07f), centre.x - 0.25f * radius, faceBounds.getY(),
                                  background, centre.x + 0.2f * radius, faceBounds.getBottom(), false);
        fill.addColour(0.72, panel.interpolatedWith(background, 0.65f));
        g.setGradientFill(fill);
        g.fillEllipse(faceBounds);
        g.setColour(rim);
        g.drawEllipse(faceBounds.reduced(2.0f), 1.0f);
        arc(g, centre, radius - 4.0f, -0.98f, 0.76f, light.withAlpha(active ? 0.22f : 0.10f), 1.25f);
        arc(g, centre, radius - 3.0f, 2.25f, 3.98f, grid.withAlpha(0.55f), 1.5f);
    }

    static void drawDial(juce::Graphics& g, juce::Point<float> centre, float diameter, const juce::String& name,
                         const juce::String& value, const juce::String& caption, juce::Colour light, int segments,
                         float fraction, bool active, bool repeating)
    {
        const auto radius = diameter / 2.0f - 9.0f;
        const auto outer = juce::Rectangle<float>(diameter, diameter).withCentre(centre);
        if (active)
        {
            g.setColour(light.withAlpha(0.10f));
            g.fillEllipse(outer.expanded(3.5f));
        }
        g.setGradientFill(juce::ColourGradient(panel.brighter(0.10f), centre.x, outer.getY(),
                                              panel.interpolatedWith(grid, 0.18f), centre.x, outer.getBottom(), false));
        g.fillEllipse(outer);
        g.setColour(grid);
        g.drawEllipse(outer, 1.0f);
        const auto inner = outer.reduced(19.0f);
        drawDialFace(g, inner, light, active);
        g.setColour(grid);
        g.drawEllipse(inner, 1.0f);

        const auto step = juce::MathConstants<float>::twoPi / static_cast<float>(segments);
        constexpr auto gap = 0.095f;
        const auto progressAngle = fraction * juce::MathConstants<float>::twoPi;
        const auto ringPoint = [centre, radius](float angle) {
            return centre + juce::Point<float>(std::sin(angle) * radius, -std::cos(angle) * radius);
        };
        for (int i = 0; i < segments; ++i)
        {
            const auto tick = i * step;
            const auto start = tick + gap;
            const auto end = (i + 1) * step - gap;
            arc(g, centre, radius, start, end, repeating ? light.withAlpha(0.45f) : ringColour(), 5.0f);
            const auto progress = std::min(end, progressAngle);
            if (active && progress > start)
                arc(g, centre, radius, start, progress, light, 5.0f);
            const auto size = i == 0 ? 4.5f : 3.5f;
            g.setColour(active && progressAngle >= tick ? light : secondary);
            g.fillEllipse(juce::Rectangle<float>(size, size).withCentre(ringPoint(tick)));
        }

        if (repeating)
        {
            g.setColour(isLightScheme() ? light.darker(0.22f) : light.brighter(0.5f));
            g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(ringPoint(progressAngle)));
        }
        drawReadout(g, centre, diameter, name, value, caption, light, active);
    }

    static void drawReadout(juce::Graphics& g, juce::Point<float> centre, float diameter,
                            const juce::String& name, const juce::String& value,
                            const juce::String& caption, juce::Colour light, bool active)
    {
        const auto middle = centre.roundToInt();
        const auto width = juce::roundToInt(diameter * 0.68f);
        const auto drawLine = [&](const juce::String& label, int offset, int height, juce::FontOptions font, juce::Colour ink) {
            g.setColour(ink);
            g.setFont(font);
            const auto bounds = juce::Rectangle<int>(width, height).withCentre(middle.translated(0, offset));
            g.drawFittedText(label, bounds, juce::Justification::centred, 1, 0.7f);
        };
        const auto ink = active ? text : secondary;
        const auto lift = readoutLift(diameter);
        drawLine(name, -lift - AudioToolStyle::readoutHeight / 2 - dialTextGap - dialTitleHeight / 2,
                 dialTitleHeight, juce::FontOptions(14.0f, juce::Font::bold), ink);
        drawLine(value, -lift, AudioToolStyle::readoutHeight, AudioToolStyle::readoutFont(), ink);
        drawLine(caption, captionOffset(diameter), dialStatusHeight, juce::FontOptions(15.0f, juce::Font::bold),
                 active ? light : secondary);
    }

    juce::Label inputLabel, status;
    juce::String statusSource, statusDetail;
    TransportClock tempo {true};
    TransportButton settings {Action::settings, "Looper Settings", "Edit the looper input and effects."};
    TransportButton tempoMenu {Action::options, "Tempo", "Choose a tempo or use the project tempo.", true};
    TransportButton click {Action::metronome, "Metronome", "Toggle the looper metronome.", true};
    TransportButton meterMenu {Action::options, "Metronome options", "Choose time signature, click sound, and click level", true};
    TransportButton countIn {Action::countIn, "Count-in", "Toggle the count-in before the loop.", true};
    TransportButton countMenu {Action::options, "Loop count-in duration", "Choose how many bars to count before recording the loop.", true};
    TransportButton performanceCountIn {Action::countIn, "Performance count-in", "Toggle the count-in before performance recording. Switch off to start right after the loop layers.", true};
    TransportButton performanceCountMenu {Action::options, "Performance count-in duration", "Choose how many bars to count before recording the performance.", true};
    TransportButton length {Action::autoLooper, "Loop length", "Choose the loop length in bars.", true};
    TransportButton lengthMenu {Action::options, "Loop length", "Choose the loop length in bars.", true};
    TransportButton passes {Action::loopPasses, "Overdub layers", "Choose the total number of layers including the base loop.", true};
    TransportButton passesMenu {Action::options, "Overdub layer count", "Choose 1 layer for only the base loop, or 2 to 5 layers to record overdubs before the performance.", true};
    TransportButton stop {Action::stop, "Stop", "Stop recording or playback."};
    TransportButton play {Action::play, "Play", "Play the captured looper takes."};
    TransportButton record {Action::record, "Record", "Start the count-in and record the loop."};
    TransportButton clear {Action::clear, "Clear", "Clear the captured looper takes."};
    TransportButton add {Action::addToTracks, "Add to tracks", "Add captured takes to the project."};
    TransportButton save {Action::save, "Save loop", "Save these takes to the Loops folder."};
    TransportButton open {Action::open, "Open loop", "Open a saved Auto Looper take."};
    std::array<TransportButton*, 7> buttons {&stop, &play, &record, &clear, &save, &open, &add};
    FaderLook gainLook;
    std::array<ValueHintSlider, 2> gains;
    juce::TooltipWindow tooltips {this, 550};
    juce::Rectangle<int> stage;
    Session::AutoLooperProgress display;
    std::array<MeterTrail, 2> busTrails;
    Phase phase = Phase::idle;
    double bpm = 120.0;
    TimeSignature meter;
    ClickSettings clickSettings;
    int loopBars = 4, loopPasses = 1, countInBars = 1, performanceCountBars = 1;
    int buttonWidth = TransportLayout::regularButton, dropdownWidth = TransportLayout::regularMeter;
    int settingsWidth = trackBadgeSize;
    bool inputAssigned = false, inputReady = false, recordingBusy = false, hasSecondPair = false, cleanupBusy = false;
    bool clearConfirmationPending = false;
};

}
