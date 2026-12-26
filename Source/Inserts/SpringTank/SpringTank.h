#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class SpringTank : public SpatialEffect
{
public:
    SpringTank()
    {
        drive = amount("drive", "Drive", 0, 24, 0.1f, 5, "dB");
        decay = amount("decay", "Decay", 0.25f, 4.5f, 0.01f, 2.1f, "s");
        tone = amount("tone", "Tone", 0, 100, 1, 58, "%");
        mix = amount("mix", "Mix", 0, 100, 1, 38, "%");
        pickup = amount("pickup", "Pickup position", 20, 98, 0.25f, 78, "%");
        for (size_t i = 0; i < springs.size(); ++i)
        {
            const auto n = juce::String(static_cast<int>(i) + 1);
            springs[i].muted = parameter<juce::AudioParameterBool>("damp-" + n, trf("Damp spring {0}", {n}), false);
        }
    }

    const juce::String getName() const override { return "Spring Tank"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override { info = describe("udaw.spring-tank", "Spring Tank", 350); }
    double getTailLengthSeconds() const override { return 5.0; }
    juce::AudioProcessorEditor* createEditor() override;

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        for (size_t i = 0; i < springs.size(); ++i)
            springs[i].history.resize(static_cast<size_t>(std::ceil(rate * lengths[i])) + 2);
        reset();
    }

    void reset() override
    {
        readPosition.reset(rate, 0.055);
        readPosition.setCurrentAndTargetValue(pickup->get() * 0.01f);
        for (auto& spring : springs)
        {
            std::fill(spring.history.begin(), spring.history.end(), 0.0f);
            spring.write = 0;
            spring.dispersion.fill(0);
            spring.low = spring.pickupLow = 0;
            spring.wet.reset(rate, 0.025);
            spring.wet.setCurrentAndTargetValue(spring.muted->get() ? 0.0f : 1.0f);
            spring.activity.store(0, std::memory_order_relaxed);
        }
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        StereoBlock stereo(audio, getTotalNumInputChannels() > 1);
        if (!stereo.left || springs.front().history.empty()) return;
        const auto values = audition.playback(*this);
        const auto boost = juce::Decibels::decibelsToGain(values.get(drive));
        const auto wet = values.get(mix) * 0.01f;
        const auto lowpass = pole(rate, std::lerp(1100.0f, 9400.0f, values.get(tone) * 0.01f));
        readPosition.setTargetValue(values.get(pickup) * 0.01f);
        std::array<float, 3> feedback, peaks {};
        for (size_t i = 0; i < springs.size(); ++i)
        {
            feedback[i] = std::pow(0.001f, lengths[i] / values.get(decay));
            springs[i].wet.setTargetValue(values.get(springs[i].muted) ? 0.0f : 1.0f);
        }
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto input = stereo.input(i);
            const auto point = readPosition.getNextValue();
            std::array<float, 2> reflected {};
            for (size_t n = 0; n < springs.size(); ++n)
            {
                auto& spring = springs[n];
                const auto length = static_cast<float>(rate * lengths[n]);
                const auto active = spring.wet.getNextValue();
                auto wave = readDelay(spring.history, spring.write, length);
                for (size_t stage = 0; stage < spring.dispersion.size(); ++stage)
                {
                    const auto coefficient = 0.44f + 0.08f * static_cast<float>(stage + n);
                    const auto altered = spring.dispersion[stage] + coefficient * wave;
                    spring.dispersion[stage] = wave - coefficient * altered;
                    wave = altered;
                }
                spring.low += lowpass * (wave - spring.low);
                const auto hit = std::tanh(boost * input[n % 2]) * 0.56f;
                spring.pickupLow += lowpass * (readDelay(spring.history, spring.write, point * length) - spring.pickupLow);
                const auto captured = spring.pickupLow * active;
                spring.history[spring.write] = hit * active + spring.low * feedback[n] * std::lerp(0.22f, 1.0f, active);
                if (++spring.write == spring.history.size()) spring.write = 0;
                peaks[n] = std::max(peaks[n], std::abs(captured));
                pan(reflected, captured * 0.42f, -0.72f + 0.72f * static_cast<float>(n));
            }
            stereo.output(i, std::lerp(input[0], reflected[0], wet), std::lerp(input[1], reflected[1], wet));
        }
        for (size_t i = 0; i < springs.size(); ++i)
            springs[i].activity.store(peaks[i], std::memory_order_relaxed);
    }

private:
    static constexpr std::array factoryGroups {"Short springs", "Long springs"};
    static constexpr std::array factory {
        FactoryEffectPreset<8>{"Workbench Tank", 0, {5, 2.1f, 58, 38, 78, 0, 0, 0}},
        FactoryEffectPreset<8>{"Muted Coil", 0, {2, 0.6f, 35, 27, 40, 0, 1, 1}},
        FactoryEffectPreset<8>{"Bright Slap", 0, {7, 0.85f, 82, 34, 56, 0, 0, 1}},
        FactoryEffectPreset<8>{"Hanging Springs", 1, {3, 3.8f, 48, 44, 90, 0, 0, 0}},
        FactoryEffectPreset<8>{"Hot Pickup", 1, {14, 2.9f, 74, 39, 64, 1, 0, 0}},
        FactoryEffectPreset<8>{"Bare Spring", 0, {1, .47f, 72, 34, 52, 1, 0, 1}},
        FactoryEffectPreset<8>{"Off-Center Tank", 0, {9, 1.35f, 61, 49, 28, 0, 1, 0}},
        FactoryEffectPreset<8>{"Warm Metal Tail", 1, {4, 3.4f, 29, 51, 82, 0, 0, 1}},
        FactoryEffectPreset<8>{"Loose Triple Coil", 1, {5.5f, 4.2f, 64, 55, 96, 0, 0, 0}},
        FactoryEffectPreset<8>{"Scraped Pickup", 0, {19, .92f, 93, 31, 39, 1, 1, 0}}
    };
    using Draft = PluginParameterDraft<std::array<float, 8>>;
    EffectPresetAudition<8> audition;
    class Tank;
    struct Spring
    {
        juce::AudioParameterBool* muted = nullptr;
        juce::SmoothedValue<float> wet;
        std::vector<float> history;
        std::array<float, 4> dispersion {};
        std::atomic<float> activity {0};
        size_t write = 0;
        float low = 0, pickupLow = 0;
    };
    static constexpr std::array lengths {0.033f, 0.043f, 0.057f};
    std::array<Spring, 3> springs;
    juce::AudioParameterFloat *drive, *decay, *tone, *mix, *pickup;
    juce::SmoothedValue<float> readPosition;
    double rate = 48000;
};

class SpringTank::Tank final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    Tank(SpringTank& tank, Draft& edits) : effect(tank), draft(edits), pickup(draft.parameter(*effect.pickup), [this](float) { repaint(); })
    {
        setComponentID("spring-tank-view");
        setTitle(tr("Spring Tank"));
        setTooltip(tr("Drag the pickup along the springs. Click a spring to damp it."));
        setWantsKeyboardFocus(true);
        startTimerHz(30);
    }

    ~Tank() override { if (dragging) pickup.endGesture(); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown()) return;
        grabKeyboardFocus();
        const auto inside = bed();
        if (event.y < inside.getY() + 22 || std::abs(event.position.x - pickupX()) < 13)
        {
            dragging = true;
            pickup.beginGesture();
            mouseDrag(event);
        }
        else if (inside.contains(event.position))
        {
            const auto which = std::clamp(static_cast<int>((event.position.y - inside.getY()) * 3 / inside.getHeight()), 0, 2);
            toggle(static_cast<size_t>(which));
        }
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging)
        {
            const auto inside = bed();
            pickup.setValueAsPartOfGesture(std::clamp((event.position.x - inside.getX()) * 100.0f / inside.getWidth(), 20.0f, 98.0f));
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (std::exchange(dragging, false)) pickup.endGesture();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code >= '1' && code <= '3') { toggle(static_cast<size_t>(code - '1')); return true; }
        if (code != juce::KeyPress::leftKey && code != juce::KeyPress::rightKey) return false;
        pickup.setValueAsCompleteGesture(std::clamp(pickupValue() + (code == juce::KeyPress::leftKey ? -2 : 2), 20.0f, 98.0f));
        return true;
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1);
        reverbLab::screen(g, getLocalBounds().toFloat());
        const auto inside = bed();
        for (size_t spring = 0; spring < effect.springs.size(); ++spring)
        {
            const auto& lane = effect.springs[spring];
            const auto y = inside.getY() + inside.getHeight() * (static_cast<float>(spring) + 0.5f) / 3.0f;
            glow[spring] = std::max(glow[spring] * 0.86f, std::min(1.0f, lane.activity.load(std::memory_order_relaxed) * 3));
            juce::Path coil;
            for (int k = 0; k <= 360; ++k)
            {
                const auto t = static_cast<float>(k) / 360.0f;
                const auto vibration = glow[spring] * 11 * std::sin(phase - t * 19) * std::sin(juce::MathConstants<float>::pi * t);
                const auto px = inside.getX() + t * inside.getWidth();
                const auto py = y + 8 * std::sin(t * 268) + vibration;
                if (k == 0) coil.startNewSubPath(px, py);
                else coil.lineTo(px, py);
            }
            const auto colour = draft.parameter(*lane.muted).getValue() > .5f ? juce::Colour(0xff666b72) : juce::Colour(0xffcab18b);
            g.setColour(juce::Colour(0xff0b0c0f));
            g.strokePath(coil, juce::PathStrokeType(4));
            g.setColour(colour.interpolatedWith(juce::Colour(0xffffdaa0), glow[spring]));
            g.strokePath(coil, juce::PathStrokeType(1.8f));
            g.setColour(colour);
            g.drawEllipse(juce::Rectangle<float>(12, 12).withCentre({inside.getX(), y}), 2);
            g.drawEllipse(juce::Rectangle<float>(12, 12).withCentre({inside.getRight(), y}), 2);
        }
        const auto x = pickupX();
        g.setColour(juce::Colour(0xff63d7bc).withAlpha(0.72f));
        g.drawVerticalLine(juce::roundToInt(x), inside.getY(), inside.getBottom());
        const auto handle = juce::Rectangle<float>(82, 22).withCentre({x, inside.getY() + 5}).constrainedWithin(bounds.reduced(6));
        g.setColour(juce::Colour(0xff223b38));
        g.fillRoundedRectangle(handle, 4);
        g.setColour(juce::Colour(0xff80ebd0));
        g.drawRoundedRectangle(handle, 4, 1);
        g.setFont(juce::FontOptions(12));
        g.drawFittedText(tr("Pickup"), handle.toNearestInt(), juce::Justification::centred, 1);
    }

private:
    juce::Rectangle<float> bed() const { return getLocalBounds().toFloat().reduced(40, 25); }
    float pickupValue() const
    {
        auto& parameter = draft.parameter(*effect.pickup);
        return parameter.convertFrom0to1(parameter.getValue());
    }
    float pickupX() const { return bed().getX() + bed().getWidth() * pickupValue() * 0.01f; }
    void toggle(size_t index) { auto& damp = draft.parameter(*effect.springs[index].muted); setControl(damp, damp.getValue() > .5f ? 0.f : 1.f); repaint(); }
    void timerCallback() override { phase = std::remainder(phase + 0.68f, juce::MathConstants<float>::twoPi); repaint(); }
    SpringTank& effect;
    Draft& draft;
    juce::ParameterAttachment pickup;
    std::array<float, 3> glow {};
    float phase = 0;
    bool dragging = false;
};

inline juce::AudioProcessorEditor* SpringTank::createEditor()
{
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Spring Tank", "Move the pickup and damp individual springs as they ring.",
                            nullptr, {}, std::make_unique<Tank>(*this, *draft), 280, 690,
                            [this](const auto& control) { return control.getParameterIndex() <= pickup->getParameterIndex(); });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
    return addEffectPresets(editor, *this, "Spring Tank presets", factory, factoryGroups, audition, draft);
}
}
