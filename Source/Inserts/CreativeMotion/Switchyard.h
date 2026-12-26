#pragma once

#include "StereoHistory.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/TimingIcons.h"
#include <numbers>
#include <optional>

namespace studio
{
class Switchyard : public ParameterEffect
{
    static constexpr size_t steps = 8, controls = steps + 5;
    using Sound = std::array<float, controls>;
    using Draft = PluginParameterDraft<Sound>;
    enum class Action { pass, gate, repeat, reverse };

public:
    Switchyard()
    {
        constexpr std::array init {0, 1, 0, 2, 0, 1, 3, 2};
        for (size_t i = 0; i < steps; ++i)
        {
            const auto number = juce::String(i + 1);
            pattern[i] = options(("step-" + number).toRawUTF8(), trf("Step {0}", {number}).toRawUTF8(),
                                  {"Pass", "Gate", "Repeat", "Reverse"}, init[i]);
        }
        timing = options("timing", "Step length", {"Sixteenth note", "Eighth note", "Dotted eighth", "Quarter note"}, 1);
        depth = amount("depth", "Depth", 0, 100, 1, 71, "%");
        slew = amount("slew", "Crossfade", 2, 40, 1, 9, "ms");
        tone = amount("tone", "Tone", 500, 18000, 1, 12800, "Hz", .55f);
        mix = amount("mix", "Mix", 0, 100, 1, 73, "%");
    }

    const juce::String getName() const override { return "Switchyard"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.switchyard", "Switchyard", 397);
    }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    double getTailLengthSeconds() const override { return 5.0; }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        history.prepare(rate, 5.0);
        blend.reset(rate, .015);
        reset();
    }

    void reset() override
    {
        history.clear();
        beat = 0;
        expectedPpq.reset();
        previous = -1;
        stepHead = 0;
        heldFrames = 0;
        filtered = {};
        gateGain = 1;
        blend.setCurrentAndTargetValue(mix->get() * .01f);
        activeStep.store(-1, std::memory_order_relaxed);
        stepProgress.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (audio.getNumChannels() < 2 || !history.prepared() || audio.getNumSamples() == 0) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        constexpr std::array lengths {.25, .50, .75, 1.0};
        const auto beats = lengths[static_cast<size_t>(values.get(timing))];
        const auto cycle = steps * beats;
        auto bpm = 120.0;
        std::optional<double> absoluteBeat;
        if (const auto* playhead = getPlayHead())
            if (const auto position = playhead->getPosition(); position && position->getIsPlaying())
            {
                if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo))
                    bpm = std::clamp(*tempo, 25.0, 400.0);
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq))
                    absoluteBeat = *ppq;
            }

        const auto advance = bpm / (60.0 * rate);
        if (absoluteBeat)
        {
            if (expectedPpq && std::abs(*absoluteBeat - *expectedPpq) > .06)
            {
                history.discard();
                previous = -1;
                filtered = {};
                gateGain = 1.f;
            }
            beat = *absoluteBeat;
            expectedPpq = *absoluteBeat + advance * audio.getNumSamples();
        }
        else expectedPpq.reset();

        // Keep the clock bounded and wrap negative pre-roll positions.
        beat = std::fmod(beat, cycle);
        if (beat < 0) beat += cycle;
        const auto slice = std::max(4, juce::roundToInt(beats / advance));
        const auto fadeSamples = values.get(slew) * .001f * static_cast<float>(rate);
        const auto fadePart = std::min(.25f, fadeSamples / slice);
        const auto change = values.get(depth) * .01f;
        const auto cutoff = std::min(static_cast<double>(values.get(tone)), rate * .44);
        const auto pole = static_cast<float>(-std::expm1(-2.0 * std::numbers::pi * cutoff / rate));
        blend.setTargetValue(values.get(mix) * .01f);

        std::array<Action, steps> actions;
        for (size_t i = 0; i < actions.size(); ++i) actions[i] = static_cast<Action>(values.get(pattern[i]));
        const std::array channels {audio.getWritePointer(0), audio.getWritePointer(1)};
        float part = 0;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto position = beat / beats;
            const auto index = std::min(static_cast<int>(steps - 1), static_cast<int>(position));
            part = static_cast<float>(position - index);
            const auto action = actions[static_cast<size_t>(index)];
            if (index != previous)
            {
                previous = index;
                stepHead = history.head();
                heldFrames = std::min(slice, history.ready());
            }

            const std::array input {channels[0][frame], channels[1][frame]};
            auto heard = input;
            auto crossfade = taper(std::min(part, 1.f - part) / fadePart);
            if (action == Action::repeat && heldFrames >= 4)
            {
                const auto half = part * 2.f - std::floor(part * 2.f);
                const auto offset = static_cast<double>(half) * (heldFrames / 2 - 1);
                heard = history.read(history.wrap(stepHead - heldFrames + offset));
                crossfade *= taper(std::min(half, 1.f - half) / (2.f * fadePart));
                if (part >= .5f)
                    for (auto& sample : heard) sample *= .89f;
            }
            if (action == Action::reverse && heldFrames >= 4)
                heard = history.read(history.wrap(stepHead - 1 - static_cast<double>(part) * (heldFrames - 1)));

            const auto amount = blend.getNextValue();
            const auto target = action == Action::gate && part > .42f ? 1.f - change : 1.f;
            gateGain += (target - gateGain) / std::max(1.f, fadeSamples);
            for (size_t ch = 0; ch < input.size(); ++ch)
            {
                filtered[ch] += pole * (heard[ch] - filtered[ch]);
                const auto result = action == Action::gate ? input[ch] * gateGain : filtered[ch];
                const auto wet = action == Action::pass ? 0.f : crossfade * amount * (action == Action::gate ? 1.f : change);
                channels[ch][frame] = std::lerp(input[ch], result, wet);
            }
            history.push(input[0], input[1]);
            beat += advance;
            if (beat >= cycle) beat -= cycle;
        }
        activeStep.store(previous, std::memory_order_relaxed);
        stepProgress.store(part, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto draft = std::make_shared<Draft>(*this);
        auto display = std::make_unique<Pattern>(*this, draft);
        auto* editor = new EffectEditor(*this, "Switchyard",
            "Route eight repeating steps through gates, repeats, and reverse slices.",
            nullptr, {}, std::move(display), 150, 640, [](const auto& parameter) {
                return !parameter.paramID.startsWith("step-");
            });
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*timing, drawTiming);
        return addEffectPresets(editor, *this, "Switchyard presets", factory, groups, audition, draft);
    }

private:
    static float taper(float position)
    {
        const auto x = std::clamp(position, 0.f, 1.f);
        return x * x * (3.f - 2.f * x);
    }

    static constexpr std::array groups {"Chops", "Repeats", "Reversals"};
    static constexpr std::array factory {
        FactoryEffectPreset<controls>{"Crossed Rails", 0, {0, 1, 0, 2, 0, 1, 3, 2, 1, 71, 9, 12800, 73}},
        FactoryEffectPreset<controls>{"Quarter Cuts", 0, {0, 1, 0, 1, 0, 1, 0, 1, 3, 100, 6, 16500, 93}},
        FactoryEffectPreset<controls>{"Offset Gates", 0, {1, 0, 1, 1, 0, 0, 0, 1, 0, 82, 7, 11000, 73}},
        FactoryEffectPreset<controls>{"Station Echo", 1, {0, 0, 2, 0, 0, 2, 0, 2, 2, 76, 11, 6600, 83}},
        FactoryEffectPreset<controls>{"Skip Track", 1, {2, 2, 0, 2, 0, 2, 1, 0, 0, 82, 5, 9200, 86}},
        FactoryEffectPreset<controls>{"Distant Carousel", 1, {0, 2, 2, 0, 2, 0, 2, 0, 3, 75, 16, 4700, 71}},
        FactoryEffectPreset<controls>{"Reverse Junction", 2, {0, 0, 3, 0, 0, 3, 1, 3, 1, 86, 12, 14500, 82}},
        FactoryEffectPreset<controls>{"Cinematic Backspin", 2, {3, 3, 0, 3, 0, 3, 0, 1, 3, 95, 28, 8400, 85}},
        FactoryEffectPreset<controls>{"Odd Transfer", 2, {3, 2, 0, 3, 1, 1, 2, 0, 2, 79, 14, 7300, 77}},
        FactoryEffectPreset<controls>{"Midnight Yard", 2, {0, 3, 2, 1, 2, 0, 3, 2, 2, 92, 18, 12300, 76}}
    };

    static void drawTiming(juce::Graphics& g, int value)
    {
        constexpr std::array flags {2, 1, 1, 0};
        instrumentPanel::drawNoteIcon(g, flags[static_cast<size_t>(value)], value == 2);
    }

    class Pattern final : public juce::Component, private juce::Timer
    {
    public:
        Pattern(Switchyard& owner, std::shared_ptr<Draft> parameters)
            : effect(owner), draft(std::move(parameters))
        {
            setTitle(tr("Slice pattern"));
            for (size_t i = 0; i < keys.size(); ++i)
            {
                auto& key = keys[i];
                auto& parameter = *effect.pattern[i];
                key.setWantsKeyboardFocus(true);
                key.setComponentID("switchyard-step-" + juce::String(i));
                key.step = static_cast<int>(i);
                key.effect = &effect;
                key.attachment = std::make_unique<juce::ParameterAttachment>(draft->parameter(parameter), [&key, &parameter](float next) {
                    key.action = juce::roundToInt(next);
                    const auto& label = parameter.choices[key.action];
                    key.setButtonText(label);
                    key.setTitle(trf("Step {0}", {juce::String(key.step + 1)}) + " · " + label);
                    key.setTooltip(key.getTitle());
                    key.repaint();
                });
                key.attachment->sendInitialUpdate();
                key.onClick = [&key] { key.attachment->setValueAsCompleteGesture(static_cast<float>((key.action + 1) % 4)); };
                addAndMakeVisible(key);
            }
            startTimerHz(30);
        }

        void resized() override
        {
            auto row = getLocalBounds().reduced(reverbLab::screenGlassInset + SettingsPanel::padding)
                                       .withTrimmedTop(34).withTrimmedBottom(16);
            int remaining = static_cast<int>(keys.size());
            for (auto& key : keys)
                key.setBounds(SettingsPanel::nextColumn(row, remaining--));
        }

        void paint(juce::Graphics& g) override { reverbLab::screen(g, getLocalBounds().toFloat()); }

    private:
        struct Key final : juce::TextButton
        {
            void paintButton(juce::Graphics& g, bool hovered, bool down) override
            {
                const auto box = getLocalBounds().toFloat().reduced(.5f);
                const auto playing = effect->activeStep.load(std::memory_order_relaxed) == step;
                const auto colour = playing ? reverbLab::amber : reverbLab::mint;
                g.setColour(juce::Colour(0xff152d25).brighter(hovered || down ? .16f : 0.f));
                g.fillRoundedRectangle(box, 4.f);
                g.setColour(colour.withAlpha(playing ? .95f : .5f));
                g.drawRoundedRectangle(box, 4.f, 1.f);
                const auto label = getLocalBounds().reduced(3, 9);
                g.setFont(juce::FontOptions(16.f, juce::Font::bold));
                g.drawFittedText(juce::String(step + 1), label.withHeight(25), juce::Justification::centred, 1);
                g.setFont(juce::FontOptions(13.f, juce::Font::bold));
                g.drawFittedText(getButtonText(), label.withTrimmedTop(27), juce::Justification::centred, 1);
                if (playing)
                {
                    const auto progress = effect->stepProgress.load(std::memory_order_relaxed);
                    g.fillRect(box.withTrimmedLeft(4).withWidth((box.getWidth() - 8) * progress)
                                  .withTop(box.getBottom() - 8).withHeight(2.f));
                }
            }

            std::unique_ptr<juce::ParameterAttachment> attachment;
            Switchyard* effect = nullptr;
            int step = 0, action = 0;
        };

        void timerCallback() override
        {
            if (!isShowing()) return;
            for (auto& key : keys) key.repaint();
        }

        Switchyard& effect;
        std::shared_ptr<Draft> draft;
        std::array<Key, steps> keys;
    };

    std::array<juce::AudioParameterChoice*, steps> pattern {};
    juce::AudioParameterChoice* timing;
    juce::AudioParameterFloat *depth, *slew, *tone, *mix;
    EffectPresetAudition<controls> audition;
    creative::StereoHistory history;
    juce::SmoothedValue<float> blend;
    std::atomic<int> activeStep {-1};
    std::atomic<float> stepProgress {0.f};
    double rate = 48000, beat = 0;
    std::optional<double> expectedPpq;
    std::array<float, 2> filtered {};
    float gateGain = 1.f;
    int previous = -1, stepHead = 0, heldFrames = 0;
};
}
