#pragma once

#include "TransportControls.h"
#include "TunerDisplay.h"
#include "TimelineControls.h"
#include "../Shared/Ui/AudioToolView.h"

namespace studio
{
class TunerView final : public juce::Component
{
    using Action = TransportButton::Action;
    static constexpr int displayHeight = 244;

public:
    TunerView()
    {
        tuning.onClick = tuningMenu.onClick = [this] { chooseTuning(); };
        flat.onClick = flatMenu.onClick = [this] { chooseFlat(); };
        reference.onClick = referenceMenu.onClick = [this] { chooseReference(); };
        for (auto* control : {&tuning, &tuningMenu, &flat, &flatMenu, &reference, &referenceMenu})
            addAndMakeVisible(*control);
        AudioToolStyle::styleStatus(source);
        setUiTitle(source, "Input");
        addAndMakeVisible(source);
        for (size_t i = 0; i < selectors.size(); ++i)
        {
            selectors[i] = std::make_unique<TunerStyleButton>(i);
            selectors[i]->onClick = [this, i] {
                setStyle(static_cast<int>(i));
                if (onStyleChanged) onStyleChanged(static_cast<int>(i));
            };
            addAndMakeVisible(*selectors[i]);
        }
        history.fill(std::numeric_limits<float>::quiet_NaN());
        setStyle(0);
        refreshOptions();
        setSize(AudioToolStyle::contentWidth, displayHeight + TransportLayout::buttonHeight +
                                              AudioToolStyle::readoutHeight + 4 * AudioToolStyle::gutter);
    }

    void setStyle(int index)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(selectors.size()))) return;
        style = static_cast<TunerStyle>(index);
        for (size_t i = 0; i < selectors.size(); ++i)
            selectors[i]->setToggleState(i == static_cast<size_t>(index), juce::dontSendNotification);
        repaint();
    }

    std::function<void(int)> onStyleChanged;

    void update(const juce::String& name, const PitchTuner::Snapshot& input)
    {
        if (name != source.getText())
        {
            history.fill(std::numeric_limits<float>::quiet_NaN());
            motionCents.reset();
            strobePhase = 0;
        }
        source.setText(name, juce::dontSendNotification);
        source.setTooltip(name);
        pitch = PitchTuner::detect(input);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto deviation = centsFromTarget();
        std::move(history.begin()+1, history.end(), history.begin());
        history.back() = deviation ? static_cast<float>(*deviation) : std::numeric_limits<float>::quiet_NaN();
        if (deviation)
        {
            const auto elapsed = std::clamp((now - lastUpdate) * 0.001, 0.0, 0.15);
            if (!motionCents || std::abs(*motionCents - *deviation) > 50)
                motionCents = deviation;
            else
                motionCents = std::lerp(*motionCents, *deviation, -std::expm1(-elapsed / 0.075));
            strobePhase += static_cast<float>(std::clamp(*deviation / 18.0, -3.0, 3.0) * elapsed);
            strobePhase -= std::floor(strobePhase);
        }
        else
        {
            motionCents.reset();
            strobePhase = 0;
        }
        lastUpdate = now;
        harmonics = pitch ? PitchTuner::harmonics(input, *pitch) : PitchTuner::Harmonics {};
        repaint();
    }

    void resized() override
    {
        using namespace TransportLayout;
        constexpr int tuningWidth = 82, flatWidth = 78;
        auto area = getLocalBounds().reduced(AudioToolStyle::gutter);
        auto row = area.removeFromBottom(buttonHeight).withSizeKeepingCentre(
            3 * buttonWidth + tuningWidth + flatWidth + regularCountIn + 2 * groupGap, buttonHeight);
        tuning.setBounds(row.removeFromLeft(buttonWidth));
        tuningMenu.setBounds(row.removeFromLeft(tuningWidth));
        row.removeFromLeft(groupGap);
        flat.setBounds(row.removeFromLeft(buttonWidth));
        flatMenu.setBounds(row.removeFromLeft(flatWidth));
        row.removeFromLeft(groupGap);
        reference.setBounds(row.removeFromLeft(buttonWidth));
        referenceMenu.setBounds(row);
        area.removeFromBottom(AudioToolStyle::gutter);
        pitchReadout = area.removeFromTop(AudioToolStyle::readoutHeight);
        area.removeFromTop(AudioToolStyle::gutter);
        display = area;
        auto bar = display.reduced(AudioToolStyle::gutter).removeFromTop(24);
        for (size_t i = 0; i < selectors.size(); ++i)
        {
            const int remaining = static_cast<int>(selectors.size()-i);
            selectors[i]->setBounds(bar.removeFromLeft((bar.getWidth() - (remaining-1)*4)/remaining));
            bar.removeFromLeft(4);
        }
        source.setBounds(display.reduced(AudioToolStyle::gutter).removeFromBottom(AudioToolStyle::statusHeight));
    }

    void setTransportWidth(int width) { buttonWidth = std::max(20, width); resized(); }

    void paint(juce::Graphics& g) override
    {
        AudioToolStyle::paintBackground(g, getHeight());
        AudioToolStyle::paintDisplay(g, display);
        const auto area = display.reduced(AudioToolStyle::displayPadding, AudioToolStyle::gutter);
        g.setFont(AudioToolStyle::readoutFont());
        g.setColour(secondary);
        auto readout = tr("Play one note");
        const auto cents = centsFromTarget();
        if (cents)
        {
            const auto midi = 69 + 12 * std::log2(*pitch / referenceHz);
            const auto target = targetNote(midi);
            g.setColour(std::abs(*cents) < 3 ? accent : text);
            const auto note = juce::MidiMessage::getMidiNoteName(target, true, true, 4);
            readout = note + "   " + (*cents > 0 ? "+" : "") + juce::String(*cents, 1) + tr(" cents") +
                      "   ·   " + juce::String(*pitch, 1) + " Hz";
        }
        g.drawFittedText(readout, pitchReadout, juce::Justification::centred, 1, 0.8f);
        auto plot = area.withTop(selectors.front()->getBottom() + AudioToolStyle::gutter)
                        .withBottom(source.getY()).toFloat();
        if (style == TunerStyle::harmonics) drawTuningPlot(g, plot, cents);
        else
        {
            const auto hasMechanicalMovement = style == TunerStyle::needle || style == TunerStyle::bubble ||
                                               style == TunerStyle::balance || style == TunerStyle::dial;
            paintTunerStyle(g, plot.reduced(6, 3), style, hasMechanicalMovement ? motionCents : cents, strobePhase, history);
        }
    }

private:
    std::optional<double> centsFromTarget() const
    {
        if (!pitch) return {};
        const double midi = 69 + 12 * std::log2(*pitch / referenceHz);
        return (midi - targetNote(midi)) * 100;
    }

    void showChoices(UiMenu& menu, TransportButton& anchor, int TunerView::* selection, int offset)
    {
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(anchor),
            [safe = juce::Component::SafePointer<TunerView>(this), selection, offset](int choice) {
                if (!safe || choice == 0) return;
                safe.getComponent()->*selection = choice - offset;
                safe->refreshOptions();
            });
    }

    void chooseTuning()
    {
        UiMenu menu;
        for (size_t i = 0; i < tuningNames.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, tuningNames[i], true, static_cast<int>(i) == tuningMode);
        showChoices(menu, tuningMenu, &TunerView::tuningMode, 1);
    }

    void chooseFlat()
    {
        UiMenu menu;
        menu.addItem(1, "Standard", true, transpose == 0);
        for (int semitones = 1; semitones <= 3; ++semitones)
            menu.addItem(semitones + 1, "-" + juce::String(semitones) + tr(" semitone(s)"), true, semitones == transpose);
        showChoices(menu, flatMenu, &TunerView::transpose, 1);
    }

    void chooseReference()
    {
        UiMenu menu;
        for (int hz = 435; hz <= 445; ++hz)
            menu.addItem(hz, juce::String(hz) + " Hz", true, hz == referenceHz);
        showChoices(menu, referenceMenu, &TunerView::referenceHz, 0);
    }

    void refreshOptions()
    {
        tuningMenu.setButtonText(tr(tuningNames[static_cast<size_t>(tuningMode)]));
        flatMenu.setButtonText(transpose == 0 ? tr("Standard") : "-" + juce::String(transpose) + " st");
        flat.setEnabled(tuningMode > 0);
        flatMenu.setEnabled(tuningMode > 0);
        referenceMenu.setButtonText(juce::String(referenceHz) + " Hz");
        motionCents = centsFromTarget();
        repaint();
    }

    int targetNote(double midi) const
    {
        if (tuningMode == 0)
            return juce::roundToInt(midi);
        const auto& strings = tuningNotes[static_cast<size_t>(tuningMode - 1)];
        const auto best = std::min_element(strings.begin(), strings.end(), [&](int first, int second) {
            return std::abs(midi - (first - transpose)) < std::abs(midi - (second - transpose));
        });
        return *best - transpose;
    }

    // The tuner glass stays dark even when the surrounding panel is light.
    static juce::Colour fundamentalInk() { return isLightScheme() ? tunerDisplay::phosphor : accent; }
    static juce::Colour harmonicInk() { return isLightScheme() ? juce::Colour(0xffced7d9) : secondary; }

    void drawTuningPlot(juce::Graphics& g, juce::Rectangle<float> bounds, std::optional<double> cents) const
    {
        tunerDisplay::glass(g, bounds, tunerDisplay::phosphor, 6.f);
        auto area = bounds.reduced(12.f, 7.f);
        auto legend = area.removeFromTop(16);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.setColour(fundamentalInk());
        g.drawText(tr("Fundamental"), legend.removeFromLeft(150), juce::Justification::centredLeft);
        g.setColour(harmonicInk());
        g.drawText(tr("Harmonics"), legend, juce::Justification::centredRight);

        const auto labels = area.removeFromBottom(15);
        const auto graph = area.reduced(0, 3);
        const auto middle = graph.getCentreY();
        const auto axisX = [&graph](double offset) {
            return graph.getCentreX() + static_cast<float>(std::clamp(offset, -50.0, 50.0) * graph.getWidth() / 100);
        };
        for (int horizontal = -2; horizontal <= 2; ++horizontal)
        {
            const auto y = middle + horizontal * graph.getHeight() * .25f;
            g.setColour(tunerDisplay::phosphor.withAlpha(horizontal == 0 ? .33f : .13f));
            g.drawLine(graph.getX(), y, graph.getRight(), y, .7f);
        }
        for (int tick = -50; tick <= 50; tick += 10)
        {
            const auto x = axisX(tick);
            const auto length = graph.getHeight() * .5f;
            g.setColour(tunerDisplay::phosphor.withAlpha(tick == 0 ? .36f : .16f));
            g.drawLine(x, middle - length, x, middle + length, .7f);
        }
        g.setColour(harmonicInk());
        g.drawText("-50", labels, juce::Justification::centredLeft);
        g.drawText("0", labels, juce::Justification::centred);
        g.drawText("+50", labels, juce::Justification::centredRight);

        if (!cents)
            return;
        const auto marker = axisX(*cents);
        const auto markerInk = std::abs(*cents) < 3 ? fundamentalInk().brighter(0.22f)
                                                    : (isLightScheme() ? juce::Colours::white : text);
        drawHarmonicWaves(g, graph, marker, markerInk);
        g.setColour(markerInk);
        g.fillEllipse(marker - 4.5f, middle - 4.5f, 9, 9);
    }

    void drawHarmonicWaves(juce::Graphics& g, juce::Rectangle<float> graph, float marker, juce::Colour ink) const
    {
        float peak = 0.005f;
        for (const auto& harmonic : harmonics)
            peak = std::max(peak, harmonic.amplitude());
        const auto scale = graph.getHeight() * 0.42f / peak;
        const auto referencePhase = std::atan2(harmonics[0].sine, harmonics[0].cosine);
        const auto middle = graph.getCentreY();
        const auto crest = middle - scale * harmonics[0].amplitude();
        g.setColour(ink.withAlpha(0.54f));
        g.drawLine(marker, crest, marker, middle, 1);

        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(graph.getSmallestIntegerContainer());
        constexpr int points = 256;
        // Keep a single fundamental crest in view as the tuning marker crosses the scale.
        const auto slope = 1.9 * std::numbers::pi / std::max(1.0f, graph.getWidth());
        for (int harmonic = static_cast<int>(harmonics.size()) - 1; harmonic >= 0; --harmonic)
        {
            const auto& wave = harmonics[static_cast<size_t>(harmonic)];
            if (harmonic > 0 && wave.amplitude() < peak * 0.012f)
                continue;
            juce::Path trace;
            for (int i = 0; i <= points; ++i)
            {
                const auto x = graph.getX() + graph.getWidth() * i / points;
                const auto phase = (referencePhase + (x - marker) * slope) * (harmonic + 1);
                const auto y = middle - scale * static_cast<float>(wave.cosine * std::cos(phase) + wave.sine * std::sin(phase));
                if (i == 0) trace.startNewSubPath(x, y);
                else trace.lineTo(x, y);
            }
            if (harmonic == 0)
            {
                g.setColour(fundamentalInk().withAlpha(0.18f));
                g.strokePath(trace, juce::PathStrokeType(5));
            }
            g.setColour(harmonic == 0 ? fundamentalInk() : harmonicInk().withAlpha(0.66f));
            g.strokePath(trace, juce::PathStrokeType(harmonic == 0 ? 1.9f : 1.1f));
        }
    }

    static constexpr std::array tuningNames {"Chromatic", "Guitar", "Bass", "Open A", "Open D", "Open E", "Open G", "DADGAD"};
    inline static const std::array<std::vector<int>, 7> tuningNotes {{
        {35, 40, 45, 50, 55, 59, 64}, {23, 28, 33, 38, 43}, {40, 45, 52, 57, 61, 64},
        {38, 45, 50, 54, 57, 62}, {40, 47, 52, 56, 59, 64}, {38, 43, 50, 55, 59, 62},
        {38, 45, 50, 55, 57, 62}
    }};
    TransportButton tuning {Action::tuner, "Tuning", "Choose the instrument tuning.", true};
    TransportButton tuningMenu {Action::options, "Tuning", "Choose the instrument tuning.", true};
    TransportButton flat {Action::flatTuning, "Flat tuning", "Choose how far to tune down.", true};
    TransportButton flatMenu {Action::options, "Flat tuning", "Choose how far to tune down.", true};
    TransportButton reference {Action::referencePitch, "A4 reference", "Choose the A4 reference pitch.", true};
    TransportButton referenceMenu {Action::options, "A4 reference", "Choose the A4 reference pitch.", true};
    juce::TooltipWindow tooltips {this, 550};
    juce::Label source;
    TunerStyle style = TunerStyle::harmonics;
    std::array<std::unique_ptr<TunerStyleButton>, tunerStyles.size()> selectors;
    std::array<float, 72> history {};
    double lastUpdate = 0;
    float strobePhase = 0;
    juce::Rectangle<int> display, pitchReadout;
    int tuningMode = 0, transpose = 0, referenceHz = 440, buttonWidth = TransportLayout::regularButton;
    std::optional<double> pitch, motionCents;
    PitchTuner::Harmonics harmonics {};
};
}
