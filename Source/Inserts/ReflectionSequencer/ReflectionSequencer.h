#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/NoteIcon.h"

namespace studio
{
class ReflectionSequencer : public SpatialEffect
{
public:
    ReflectionSequencer()
    {
        division = options("division", "Time division", {"Eighth note", "Sixteenth note", "Thirty-second note"}, 1);
        feedback = amount("feedback", "Feedback", 0, 55, 1, 23, "%");
        mix = amount("mix", "Reflection mix", 0, 100, 1, 38, "%");
        direct = amount("dry", "Direct signal", 0, 100, 1, 100, "%");
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto n = juce::String(static_cast<int>(i) + 1);
            auto& node = nodes[i];
            node.enabled = parameter<juce::AudioParameterBool>("enabled-" + n, trf("Reflection {0} enabled", {n}), i < 4);
            node.step = amount("step-" + n, trf("Reflection {0} step", {n}), 1, 16, 1, static_cast<float>(2 * (i + 1)), "");
            node.pan = amount("pan-" + n, trf("Reflection {0} pan", {n}), -100, 100, 1, i % 2 == 0 ? -47.0f : 58.0f, "%");
            node.brightness = amount("bright-" + n, trf("Reflection {0} brightness", {n}), 0, 100, 1, 65 - static_cast<float>(i) * 6, "%");
        }
    }

    const juce::String getName() const override { return "Reflection Sequencer"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.reflection-sequencer", "Reflection Sequencer", 351);
    }
    // A VST3 host may query before supplying a transport position.
    double getTailLengthSeconds() const override { return tailAtTempo(30); }
    double tailAtTempo(double tempo) const
    {
        if (mix->get() == 0) return 0;
        float latest = 0, weights = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].enabled->get())
            {
                latest = std::max(latest, nodes[i].step->get());
                weights += reflectionGain(i);
            }
        if (latest == 0) return 0;
        const auto loopGain = feedback->get() * 0.0065 * weights;
        const auto repeats = loopGain > 0 ? std::ceil(std::log(0.001) / std::log(loopGain)) : 0.0;
        return (1 + repeats) * latest * 60 / (std::clamp(tempo, 30.0, 400.0) * subdivisions[division->getIndex()]) + 0.05;
    }
    juce::AudioProcessorEditor* createEditor() override;

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        for (auto& side : history) side.resize(static_cast<size_t>(std::ceil(16 * rate)) + 3);
        slew = pole(rate, 8);
        reset();
    }

    void reset() override
    {
        cursor = 0;
        for (auto& side : history) std::fill(side.begin(), side.end(), 0.0f);
        for (auto& node : nodes)
        {
            node.delay = 0;
            node.filtered = 0;
            node.gain = node.enabled->get() ? 1.0f : 0.0f;
            node.activity.store(0.0f, std::memory_order_relaxed);
        }
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        StereoBlock stereo(audio, getTotalNumInputChannels() > 1);
        if (!stereo.left || history.front().empty()) return;
        const auto controls = audition.playback(*this);
        const auto framesPerStep = rate * 60.0 / (bpm() * subdivisions[controls.get(division)]);
        const auto wet = controls.get(mix) * 0.01f;
        const auto dry = controls.get(direct) * 0.01f;
        const auto regenerate = controls.get(feedback) * 0.01f;
        struct Target { float delay, pole, gain, left, right; };
        std::array<Target, 8> targets;
        std::array<float, 8> peaks {};
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            auto& node = nodes[i];
            const auto position = controls.get(node.pan) * 0.01f;
            const auto centre = std::pow(controls.get(node.brightness) * 0.01f, 1.6f);
            targets[i] = {static_cast<float>(controls.get(node.step) * framesPerStep), pole(rate, std::lerp(380.0f, 14500.0f, centre)),
                controls.get(node.enabled) ? 1.0f : 0.0f, std::sqrt(0.5f * (1 - position)), std::sqrt(0.5f * (1 + position))};
            if (node.delay == 0) node.delay = targets[i].delay;
        }
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto input = stereo.input(frame);
            std::array<float, 2> echoes {};
            float summed = 0;
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                auto& node = nodes[i];
                const auto& target = targets[i];
                node.gain += slew * (target.gain - node.gain);
                node.delay += slew * (target.delay - node.delay);
                if (target.gain == 0 && node.gain < 0.0001f) { node.filtered = 0; continue; }
                const auto side = i % 2;
                const auto sample = 0.78f * readDelay(history[side], cursor, node.delay) +
                                    0.22f * readDelay(history[1 - side], cursor, node.delay);
                node.filtered += target.pole * (sample - node.filtered);
                const auto echo = node.filtered * node.gain * reflectionGain(i);
                echoes[0] += target.left * echo;
                echoes[1] += target.right * echo;
                summed += echo;
                peaks[i] = std::max(peaks[i], std::abs(echo));
            }
            for (size_t side = 0; side < input.size(); ++side)
                history[side][cursor] = input[side] + regenerate * summed * 0.65f;
            if (++cursor == history.front().size()) cursor = 0;
            stereo.output(frame, dry * input[0] + wet * echoes[0], dry * input[1] + wet * echoes[1]);
        }
        for (size_t i = 0; i < nodes.size(); ++i) nodes[i].activity.store(peaks[i], std::memory_order_relaxed);
    }

private:
    // Division, feedback, wet and dry, then eight enabled/step/pan/brightness tuples.
    static constexpr std::array groups {"Short patterns", "Stereo rhythms", "Wide and wet"};
    static constexpr std::array factory {
        FactoryEffectPreset<36>{"Short Stereo Steps", 0,
            {2, 13, 29, 100,
             1, 1, -42, 78,  1, 2, 47, 66,  1, 4, -33, 47,  1, 6, 32, 39,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Three Across", 0,
            {1, 11, 36, 100,
             1, 3, -70, 74,  1, 6, 69, 59,  1, 9, 0, 44,  0, 8, 0, 50,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Offbeat Answer", 0,
            {1, 16, 37, 100,
             1, 3, -32, 70,  1, 5, 62, 56,  1, 7, -49, 48,  1, 11, 31, 39,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Alternating Lanes", 1,
            {1, 24, 46, 100,
             1, 2, -91, 81,  1, 4, 92, 74,  1, 6, -75, 63,  1, 8, 74, 55,
             1, 10, -55, 45,  1, 12, 53, 41,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Woven Sixteenths", 1,
            {1, 32, 43, 97,
             1, 1, -48, 83,  1, 4, 53, 73,  1, 6, -63, 65,  1, 9, 66, 56,
             1, 11, -39, 45,  1, 14, 37, 39,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Quick Dust Trail", 1,
            {2, 15, 42, 100,
             1, 1, -61, 78,  1, 3, 69, 64,  1, 4, -42, 51,  1, 7, 43, 46,
             1, 11, -29, 38,  1, 15, 19, 28,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Wide Bar Bloom", 2,
            {0, 36, 56, 90,
             1, 2, -76, 66,  1, 4, 64, 57,  1, 6, -50, 47,  1, 8, 48, 37,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Wet Pattern Return", 2,
            {1, 27, 86, 0,
             1, 2, -68, 83,  1, 5, 67, 67,  1, 7, -40, 55,  1, 10, 38, 47,
             1, 13, -24, 37,  1, 16, 22, 31,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Tight Triplet Cluster", 0,
            {2, 10, 44, 100,
             1, 2, -70, 82,  1, 5, 20, 65,  1, 8, 64, 48,  0, 8, 0, 50,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}},
        FactoryEffectPreset<36>{"Sparse Wide Steps", 2,
            {0, 28, 52, 93,
             1, 3, -94, 70,  1, 7, 94, 58,  1, 12, -52, 44,  1, 16, 58, 33,
             0, 10, 0, 50,  0, 12, 0, 50,  0, 14, 0, 50,  0, 16, 0, 50}}
    };
    using Draft = PluginParameterDraft<decltype(factory[0].values)>;
    EffectPresetAudition<std::tuple_size_v<decltype(factory[0].values)>> audition;
    static constexpr std::array subdivisions {2.0, 4.0, 8.0};
    static float reflectionGain(size_t index) { return 0.24f - 0.013f * static_cast<float>(index); }
    class PathView;
    struct Node
    {
        juce::AudioParameterBool* enabled = nullptr;
        juce::AudioParameterFloat *step = nullptr, *pan = nullptr, *brightness = nullptr;
        std::atomic<float> activity {0};
        float delay = 0, filtered = 0, gain = 0;
    };

    double bpm() const
    {
        if (const auto* playhead = getPlayHead())
            if (const auto position = playhead->getPosition())
                if (const auto tempo = position->getBpm(); tempo && std::isfinite(*tempo))
                    return std::clamp(*tempo, 30.0, 400.0);
        return 120;
    }

    juce::AudioParameterChoice* division;
    juce::AudioParameterFloat *feedback, *mix, *direct;
    std::array<Node, 8> nodes;
    std::array<std::vector<float>, 2> history;
    size_t cursor = 0;
    double rate = 48000;
    float slew = 0;
};

class ReflectionSequencer::PathView final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
    using Point = juce::Point<float>;
public:
    PathView(ReflectionSequencer& sequencer, Draft& values) : effect(sequencer), draft(values)
    {
        setComponentID("reflection-sequencer-path");
        setTitle(tr("Reflection Sequencer"));
        setTooltip(tr("Drag points to set timing and pan. Shift-drag to set brightness. Right-click a point to toggle it."));
        setWantsKeyboardFocus(true);
        startTimerHz(30);
    }

    ~PathView() override { endDrag(); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        endDrag();
        float nearest = 20;
        for (size_t i = 0; i < effect.nodes.size(); ++i)
        {
            const auto distance = event.position.getDistanceFrom(position(i));
            if (distance < nearest) { nearest = distance; selected = i; }
        }
        auto& node = effect.nodes[selected];
        if (event.mods.isPopupMenu())
        {
            if (nearest < 20) toggle(node);
            return;
        }
        if (!event.mods.isLeftButtonDown()) return;
        grabKeyboardFocus();
        down = event.position;
        startingBrightness = readValue(*node.brightness);
        brightnessDrag = event.mods.isShiftDown();
        first = attachment(brightnessDrag ? *node.brightness : *node.step);
        first->beginGesture();
        if (!brightnessDrag)
        {
            second = attachment(*node.pan);
            second->beginGesture();
            if (!readValue(*node.enabled)) toggle(node);
            if (nearest >= 20) mouseDrag(event);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!first) return;
        if (brightnessDrag)
            first->setValueAsPartOfGesture(std::clamp(startingBrightness + down.y - event.position.y, 0.0f, 100.0f));
        else
        {
            const auto area = gridArea();
            first->setValueAsPartOfGesture(std::clamp(1.0f + 15.0f * (event.position.x - area.getX()) / area.getWidth(), 1.0f, 16.0f));
            second->setValueAsPartOfGesture(std::clamp(200.0f * (event.position.y - area.getCentreY()) / area.getHeight(), -100.0f, 100.0f));
        }
    }

    void mouseUp(const juce::MouseEvent&) override { endDrag(); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code >= '1' && code <= '8') { selected = static_cast<size_t>(code - '1'); repaint(); return true; }
        auto& node = effect.nodes[selected];
        if (code == juce::KeyPress::spaceKey) { toggle(node); return true; }
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            setDraftControl(*node.step, std::clamp(readValue(*node.step) + (code == juce::KeyPress::leftKey ? -1 : 1), 1.0f, 16.0f));
            return true;
        }
        if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
        const auto delta = code == juce::KeyPress::upKey ? -5.0f : 5.0f;
        if (key.getModifiers().isShiftDown()) setDraftControl(*node.brightness, std::clamp(readValue(*node.brightness) - delta, 0.0f, 100.0f));
        else setDraftControl(*node.pan, std::clamp(readValue(*node.pan) + delta, -100.0f, 100.0f));
        return true;
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, getLocalBounds().toFloat());
        const auto area = gridArea();
        g.setFont(juce::FontOptions(11));
        for (int i = 0; i < 16; ++i)
        {
            const auto x = area.getX() + area.getWidth() * static_cast<float>(i) / 15;
            g.setColour(juce::Colour(i % 4 == 0 ? 0xff5e6c88 : 0xff33425e));
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
            g.setColour(reverbLab::mint);
            g.drawText(juce::String(i + 1), juce::Rectangle<float>(20, 16).withCentre({x, area.getBottom() + 16}),
                       juce::Justification::centred, false);
        }
        g.setColour(juce::Colour(0xff4c5d7a));
        for (const auto y : {area.getY(), area.getCentreY(), area.getBottom()})
            g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
        g.setColour(reverbLab::mint);
        g.drawText("L", juce::Rectangle<float>(20, 16).withCentre({13, area.getY()}), juce::Justification::centred, false);
        g.drawText("R", juce::Rectangle<float>(20, 16).withCentre({13, area.getBottom()}), juce::Justification::centred, false);
        juce::Path path;
        path.startNewSubPath({area.getX() - 20, area.getCentreY()});
        std::array<size_t, 8> order {0, 1, 2, 3, 4, 5, 6, 7};
        std::array<float, 8> steps;
        for (size_t i = 0; i < steps.size(); ++i) steps[i] = readValue(*effect.nodes[i].step);
        std::stable_sort(order.begin(), order.end(), [&steps](size_t a, size_t b) { return steps[a] < steps[b]; });
        for (const auto index : order)
            if (readValue(*effect.nodes[index].enabled)) path.lineTo(position(index));
        g.setColour(juce::Colour(0xff76c7ee).withAlpha(0.58f));
        g.strokePath(path, juce::PathStrokeType(1.8f));
        for (size_t i = 0; i < effect.nodes.size(); ++i)
        {
            const auto& node = effect.nodes[i];
            const auto centre = position(i);
            const auto lit = readValue(*node.enabled);
            const auto level = node.activity.load(std::memory_order_relaxed);
            glow[i] = std::max(glow[i] * 0.83f, std::min(1.0f, level * 12.0f));
            const auto tint = juce::Colour(0xff5cb7eb).interpolatedWith(juce::Colour(0xfffed694), readValue(*node.brightness) * 0.01f);
            const auto dot = juce::Rectangle<float>(24, 24).withCentre(centre);
            g.setColour(tint.withAlpha(glow[i] * 0.34f));
            g.fillEllipse(dot.expanded(8 + glow[i] * 8));
            g.setColour(lit ? juce::Colour(0xff1c3044) : juce::Colour(0xff171e2c));
            g.fillEllipse(dot);
            g.setColour(lit || i == selected ? tint : juce::Colour(0xff657087));
            g.drawEllipse(dot, i == selected ? 2.5f : 1.1f);
            g.drawText(juce::String(static_cast<int>(i) + 1), dot, juce::Justification::centred, false);
        }
    }

private:
    juce::Rectangle<float> gridArea() const { return getLocalBounds().toFloat().reduced(36, 34); }
    Point position(size_t i) const
    {
        const auto area = gridArea();
        const auto& node = effect.nodes[i];
        return {area.getX() + area.getWidth() * (readValue(*node.step) - 1) / 15.0f,
                area.getCentreY() + area.getHeight() * readValue(*node.pan) * 0.005f};
    }
    float readValue(const juce::RangedAudioParameter& host) const
    {
        auto& local = draft.parameter(host);
        return local.convertFrom0to1(local.getValue());
    }
    void setDraftControl(juce::RangedAudioParameter& host, float value)
    {
        setControl(draft.parameter(host), value);
    }
    std::unique_ptr<juce::ParameterAttachment> attachment(juce::RangedAudioParameter& parameter)
    {
        return std::make_unique<juce::ParameterAttachment>(draft.parameter(parameter), [](float) {});
    }
    void toggle(Node& node) { setDraftControl(*node.enabled, readValue(*node.enabled) ? 0.0f : 1.0f); repaint(); }
    void endDrag()
    {
        if (first) first->endGesture();
        if (second) second->endGesture();
        first.reset();
        second.reset();
    }
    void timerCallback() override { repaint(); }
    ReflectionSequencer& effect;
    Draft& draft;
    std::unique_ptr<juce::ParameterAttachment> first, second;
    std::array<float, 8> glow {};
    Point down;
    size_t selected = 0;
    float startingBrightness = 0;
    bool brightnessDrag = false;
};

inline juce::AudioProcessorEditor* ReflectionSequencer::createEditor()
{
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Reflection Sequencer", "Arrange beat-synced reflections by timing, pan, and brightness.",
                                    nullptr, {}, std::make_unique<PathView>(*this, *draft), 290, 740,
                                    [this](const auto& control) { return control.getParameterIndex() <= direct->getParameterIndex(); });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceIcon(*division, [](juce::Graphics& g, int choice) {
        instrumentPanel::drawNoteIcon(g, choice + 1);
    });
    return addEffectPresets(editor, *this, "Reflection Sequencer presets", factory, groups, audition, draft);
}
}
