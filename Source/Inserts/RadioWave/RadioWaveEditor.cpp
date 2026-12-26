#include "RadioWavePresets.h"
#include "../../Shared/Ui/InstrumentPanel.h"

namespace studio
{
namespace
{
using Radio = RadioWave;
using Draft = PluginParameterDraft<Radio::Sound>;

class FrequencyScale final : public juce::Component, private juce::Timer
{
public:
    FrequencyScale(Radio& effect, Draft& values) : radio(effect), draft(values)
    {
        setComponentID("radio-wave-scale");
        setTitle(tr("Radio tuning scale"));
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        addAndMakeVisible(preset);
        startTimerHz(30);
    }

    void resized() override { preset.placeOnScreen(getLocalBounds().toFloat()); }
    void mouseDown(const juce::MouseEvent& event) override { tune(event.position.x); }
    void mouseDrag(const juce::MouseEvent& event) override { tune(event.position.x); }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        if (getWidth() < 100 || getHeight() < 100) return;
        const int mode = juce::roundToInt(value(Radio::band));
        const float base = value(Radio::tuning);
        const bool moving = activeTicks > 0 && mode == live.band && (value(Radio::sweep) > 0 || value(Radio::drift) > 0);
        const float position = moving ? live.tuning : base;
        const auto& stations = Radio::stations(mode);
        const auto& nearest = *std::min_element(stations.begin(), stations.end(), [position](auto a, auto b) {
            return std::abs(a.tuning - position) < std::abs(b.tuning - position);
        });
        const auto strength = moving ? live.strength : Radio::stationStrength(mode, position, value(Radio::bandwidth) * .01f);
        auto row = getLocalBounds().reduced(18).removeFromTop(22);
        const auto modeName = radio.control(Radio::band).getText(radio.control(Radio::band).convertTo0to1(static_cast<float>(mode)), 20);
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(18.f, juce::Font::bold));
        g.drawText(modeName + "   " + Radio::frequencyText(mode, position), row.removeFromRight(row.getWidth() / 2),
                   juce::Justification::centredRight);
        const auto mint = reverbLab::mint;
        const int axis = getHeight() - 52;
        // Show the receiver response at each station above the calibrated scale.
        juce::Path envelope;
        const float width = value(Radio::bandwidth) * .01f;
        const float baseline = static_cast<float>(axis - 46);
        envelope.startNewSubPath(inset, baseline);
        for (int x = static_cast<int>(inset); x <= getWidth() - inset; x += 2)
        {
            const float frequency = 100.f * (x - inset) / (getWidth() - 2 * inset);
            envelope.lineTo(static_cast<float>(x), baseline - 28.f * Radio::stationStrength(mode, frequency, width));
        }
        g.setColour(mint.withAlpha(.6f));
        g.strokePath(envelope, juce::PathStrokeType(1.2f));
        envelope.closeSubPath();
        g.setColour(mint.withAlpha(.09f));
        g.fillPath(envelope);
        g.setColour(reverbLab::amber);
        g.fillEllipse(xAt(position) - 3.f, baseline - 28.f * strength - 3.f, 6.f, 6.f);
        g.setColour(mint.withAlpha(.5f));
        g.drawHorizontalLine(axis, inset, getWidth() - inset);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        for (int i = 0; i <= 100; ++i)
        {
            const int x = juce::roundToInt(xAt(static_cast<float>(i)));
            const bool major = i % 10 == 0;
            g.setColour(mint.withAlpha(major ? .95f : .55f));
            g.drawVerticalLine(x, axis - (major ? 22.f : i % 5 == 0 ? 15.f : 8.f), static_cast<float>(axis));
            if (major)
            {
                const auto hz = Radio::frequencyText(mode, static_cast<float>(i)).upToFirstOccurrenceOf(" ", false, false);
                const auto centre = juce::jlimit(38, std::max(38, getWidth() - 38), x);
                g.drawText(hz, centre - 24, axis - 41, 48, 16, juce::Justification::centred);
            }
        }
        for (const auto& station : stations)
        {
            const float x = xAt(station.tuning);
            g.setColour(&station == &nearest && strength > .1f ? reverbLab::amber : mint.withAlpha(.6f));
            g.fillEllipse(x - 2.5f, axis + 4.f, 5.f, 5.f);
        }
        const auto needle = xAt(position);
        g.setColour(reverbLab::amber.withAlpha(.16f));
        g.fillRect(needle - 4.f, axis - 24.f, 8.f, 27.f);
        g.setColour(reverbLab::amber);
        g.fillRect(needle - 1.f, axis - 24.f, 2.f, 27.f);
        g.setColour(mint);
        g.drawText(strength > .08f ? tr(nearest.name) : tr("Between stations"), 23, axis + 14, 235, 18,
                   juce::Justification::centredLeft);
        for (int i = 0; i < 24; ++i)
        {
            g.setColour(mint.withAlpha(i < strength * 24.f ? .95f : .14f));
            g.fillRoundedRectangle(getWidth() - inset - (24 - i) * 7.f, axis + 19.f, 5.f, 8.f, 1.f);
        }
    }

    instrumentPanel::PresetName preset {"radio-wave-preset-name"};

private:
    static constexpr float inset = 24.f;
    float xAt(float position) const { return inset + (getWidth() - 2 * inset) * position * .01f; }
    float value(Radio::Control id) const
    {
        auto& p = draft.parameter(radio.control(id));
        return p.convertFrom0to1(p.getValue());
    }
    void tune(float x)
    {
        auto& p = draft.parameter(radio.control(Radio::tuning));
        p.setValueNotifyingHost(std::clamp((x - inset) / std::max(1.f, getWidth() - 2 * inset), 0.f, 1.f));
        activeTicks = 0;
        repaint();
    }
    void timerCallback() override
    {
        const auto state = radio.receiver();
        if (state.tuning != live.tuning || state.band != live.band)
        {
            live = state;
            activeTicks = 5;
            repaint();
        }
        else if (activeTicks > 0 && --activeTicks == 0) repaint();
    }
    Radio& radio;
    Draft& draft;
    Radio::ReceiverState live {};
    int activeTicks = 0;
};
}

class RadioWave::Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor(Radio& owner)
        : AudioProcessorEditor(owner), radio(owner), player(owner.presetAudition()), draft(owner), screen(owner, draft)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(screen);
        for (std::size_t i = 0; i < controlCount; ++i)
        {
            auto& control = radio.control(i);
            auto& knob = knobs[i];
            instrumentPanel::styleHardwareDial(knob, captions[i], hardware, control);
            knob.setComponentID(control.paramID + "-dial");
            knob.setScrollWheelEnabled(false);
            knob.setPopupDisplayEnabled(true, false, nullptr);
            knob.setTooltip(control.getName(64));
            page.addAndMakeVisible(knob);
            page.addAndMakeVisible(captions[i]);
            bindings[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(control), knob);
            knob.onValueChange = [this] { screen.repaint(); };
        }
        knobs[tuning].textFromValueFunction = [this](double position) {
            return frequencyText(juce::roundToInt(knobs[band].getValue()), static_cast<float>(position));
        };
        page.layout = [this](juce::Rectangle<int> area) {
            auto rack = area.removeFromBottom(instrumentPanel::compactKnobHeight);
            area.removeFromBottom(SettingsPanel::padding);
            auto main = area.removeFromRight(144);
            area.removeFromRight(SettingsPanel::padding);
            screen.setBounds(area);
            captions[tuning].setBounds(main.removeFromBottom(18));
            knobs[tuning].setBounds(main.withSizeKeepingCentre(124, 124));
            constexpr std::array order {band, bandwidth, drive, noise, interference, drift, sweep, sweepRate, mix, output};
            const int width = rack.getWidth() / static_cast<int>(order.size());
            for (auto id : order)
                instrumentPanel::placeCompactKnob(rack.removeFromLeft(width), knobs[id], captions[id]);
        };
        draft.onPreview = [this](const auto&) { player.preview(draft.denormalizedEdits()); };
        auto [browser, names] = makeEffectPresetBrowser(player.browserState, "Radio Wave presets",
                                                        radioWave::factory, radioWave::groups);
        instrumentPanel::configureSynthPresetName(screen.preset, radioWave::factory,
            [this](std::size_t index) { return radio.normalized(radioWave::factory[index].values); },
            [this] { return draft.values(); });
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            draft.select(radio.normalized(radioWave::factory[patch.preset].values));
            screen.preset.refresh();
            return juce::String{};
        };
        setSize(872, 336);
        presets = std::make_unique<PluginPresetPanel>(*this, page, player.panelOpen, std::move(browser),
                                                     "effect-factory-presets", "effect-presets-browser");
        presets->current = screen.preset.current;
        presets->usePresetFooter("effect-presets", [this] { finish(false); }, [this] { finish(true); });
    }

    ~Editor() override
    {
        player.stop();
        for (auto& knob : knobs) knob.setLookAndFeel(nullptr);
    }

    void resized() override { if (presets) presets->layoutFooter(); }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    void finish(bool keep)
    {
        draft.finish(keep);
        player.stop();
        screen.preset.refresh();
        screen.repaint();
    }

    Radio& radio;
    Audition& player;
    Draft draft;
    SettingsPage page {"Radio Wave", "AM, FM and shortwave receiver", TrackBadge::effects, 0};
    FrequencyScale screen;
    reverbLab::HardwareLook hardware;
    std::array<ValueHintSlider, controlCount> knobs;
    std::array<juce::Label, controlCount> captions;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, controlCount> bindings;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tips {this, 550};
};

juce::AudioProcessorEditor* RadioWave::createEditor() { return new Editor(*this); }
}
