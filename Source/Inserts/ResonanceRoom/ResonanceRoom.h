#pragma once

#include "../../Shared/Dsp/SpatialEffect.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio
{
class ResonanceRoom : public SpatialEffect
{
public:
    ResonanceRoom()
    {
        root = options("root", "Root note", {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"});
        voicing = options("voicing", "Chord voicing", {"Major", "Minor", "Sus2", "Sus4", "Open fifths", "Major seventh"});
        octave = options("octave", "Octave", {"2", "3", "4", "5"}, 1);
        decay = amount("decay", "Decay", 0.15f, 6, 0.01f, 2.8f, "s");
        colour = amount("colour", "Overtones", 0, 100, 1, 32, "%");
        mix = amount("mix", "Mix", 0, 100, 1, 45, "%");
        for (size_t i = 0; i < points.size(); ++i)
        {
            auto& point = points[i];
            const auto n = juce::String(static_cast<int>(i) + 1);
            constexpr std::array defaults {-74.0f, -32.0f, 32.0f, 74.0f};
            point.pan = amount("pan-" + n, trf("Resonator {0} pan", {n}), -100, 100, 1, defaults[i], "%");
            point.level = amount("level-" + n, trf("Resonator {0} level", {n}), 0, 100, 1, 78 - static_cast<float>(i) * 9, "%");
            point.detune = amount("detune-" + n, trf("Resonator {0} detune", {n}), -35, 35, 0.25f, 0, "¢");
        }
        octaveExtension = options("octave-extension", "Octave extension", {"Use octave", "1", "6"});
    }

    const juce::String getName() const override { return "Resonance Room"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.resonance-room", "Resonance Room", 352);
    }
    double getTailLengthSeconds() const override { return 6.25; }
    juce::AudioProcessorEditor* createEditor() override;

    void setStateInformation(const void* data, int size) override
    {
        if (!data || size <= 0) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        const auto bytes = stream.getNumBytesRemaining();
        if (bytes == parameterBytes())
        {
            readParameters(stream);
            return;
        }
        // The original octave parameter keeps its range. Old states omit the appended extension.
        if (bytes != parameterBytes() - static_cast<int64_t>(sizeof(float))) return;
        for (auto* control : getParameters())
        {
            const auto value = control == octaveExtension ? control->getDefaultValue() : stream.readFloat();
            if (std::isfinite(value)) control->setValueNotifyingHost(std::clamp(value, 0.f, 1.f));
        }
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        reset();
    }

    void reset() override
    {
        for (auto& point : points)
        {
            for (auto& mode : point.modes) { mode.real = 0; mode.imaginary = 0; }
            point.activity.store(0, std::memory_order_relaxed);
        }
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        StereoBlock stereo(audio, getTotalNumInputChannels() > 1);
        if (!stereo.left || rate <= 1000) return;
        const auto values = audition.playback(*this);
        const auto t60 = values.get(decay);
        const auto wet = values.get(mix) * 0.01f;
        const auto bright = values.get(colour) * 0.01f;
        std::array<float, 4> peaks {}, levels;
        for (size_t i = 0; i < points.size(); ++i)
        {
            auto& point = points[i];
            levels[i] = values.get(point.level) * 0.005f;
            const auto pan = values.get(point.pan) * 0.01f;
            point.gains = {std::sqrt(0.5f * (1 - pan)), std::sqrt(0.5f * (1 + pan))};
            const auto fundamental = 440.0 * std::exp2((midiNote(i, values) - 69 + values.get(point.detune) * 0.01) / 12.0);
            constexpr std::array partials {1.0, 2.0, 3.0};
            for (size_t k = 0; k < point.modes.size(); ++k)
            {
                auto& mode = point.modes[k];
                const auto hz = std::min(fundamental * partials[k], rate * 0.44);
                const auto angle = juce::MathConstants<double>::twoPi * hz / rate;
                // Upper modes lose energy faster than the fundamental.
                const auto radius = std::pow(0.001, partials[k] / (rate * t60));
                mode.rotation = {static_cast<float>(radius * std::cos(angle)), static_cast<float>(radius * std::sin(angle))};
                mode.inputGain = static_cast<float>((1.0 - radius) * (k == 0 ? 3.1 : bright * 2.2 / partials[k]));
            }
        }
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto input = stereo.input(i);
            std::array<float, 2> resonated {};
            for (size_t n = 0; n < points.size(); ++n)
            {
                auto& point = points[n];
                const auto source = 0.78f * input[n % 2] + 0.22f * input[1 - n % 2];
                float signal = 0;
                for (auto& mode : point.modes)
                {
                    const auto real = mode.rotation[0] * mode.real - mode.rotation[1] * mode.imaginary + mode.inputGain * source;
                    mode.imaginary = mode.rotation[1] * mode.real + mode.rotation[0] * mode.imaginary;
                    mode.real = real;
                    signal += real;
                }
                signal *= levels[n];
                peaks[n] = std::max(peaks[n], std::abs(signal));
                for (size_t side = 0; side < resonated.size(); ++side) resonated[side] += point.gains[side] * signal;
            }
            stereo.output(i, std::lerp(input[0], std::clamp(resonated[0], -1.5f, 1.5f), wet),
                          std::lerp(input[1], std::clamp(resonated[1], -1.5f, 1.5f), wet));
        }
        for (size_t n = 0; n < points.size(); ++n) points[n].activity.store(peaks[n], std::memory_order_relaxed);
    }

private:
    static constexpr std::array factoryGroups {"Close chords", "Wide chords"};
    static constexpr std::array factory {
        FactoryEffectPreset<19>{"Open Resonators", 0, {0, 0, 1, 2.8f, 32, 45, -74, 78, 0, -32, 69, 0, 32, 60, 0, 74, 51, 0}},
        FactoryEffectPreset<19>{"Minor Cluster", 0, {2, 1, 1, 1.2f, 45, 40, -38, 82, 0, -14, 70, -8, 18, 64, 5, 37, 54, 0}},
        FactoryEffectPreset<19>{"Muted Fifths", 0, {7, 4, 0, 0.75f, 16, 37, -74, 78, 0, -32, 69, 0, 32, 60, 0, 74, 51, 0}},
        FactoryEffectPreset<19>{"Suspended Air", 1, {5, 3, 2, 4.6f, 59, 53, -90, 75, -4, -40, 65, 5, 42, 69, -5, 86, 62, 6}},
        FactoryEffectPreset<19>{"Seventh Chamber", 1, {0, 5, 1, 3.4f, 44, 49, -74, 78, 0, -32, 69, 0, 32, 60, 0, 74, 51, 0}},
        FactoryEffectPreset<19>{"Low Foundation", 0, {0, 4, 0, 2.2f, 18, 38, -28, 83, 0, -10, 68, 0, 10, 44, 0, 28, 34, 0, 1}},
        FactoryEffectPreset<19>{"Close Minor", 0, {5, 1, 0, 2.65f, 23, 46, -38, 75, -3, -17, 62, 4, 16, 56, 1, 39, 43, -5}},
        FactoryEffectPreset<19>{"Soft Second", 0, {9, 2, 1, 1.9f, 25, 43, -36, 72, 0, -12, 62, -4, 12, 58, 4, 36, 49, 0}},
        FactoryEffectPreset<19>{"Wooden Chord", 0, {7, 0, 1, 0.55f, 19, 52, -42, 67, 0, -16, 65, 1, 15, 56, -1, 42, 48, 0}},
        FactoryEffectPreset<19>{"Bell Quartet", 0, {2, 0, 3, 2.2f, 72, 42, -33, 74, -7, -12, 65, 4, 12, 53, -3, 33, 47, 7}},
        FactoryEffectPreset<19>{"Restrained Fourth", 0, {4, 3, 2, 0.86f, 42, 32, -40, 77, -2, -14, 62, 2, 14, 52, 0, 40, 46, -3}},
        FactoryEffectPreset<19>{"Muted Seventh", 0, {8, 5, 1, 0.43f, 14, 45, -34, 70, 0, -12, 66, 0, 12, 55, 0, 34, 46, 0}},
        FactoryEffectPreset<19>{"Pipe Choir", 0, {1, 4, 2, 3.25f, 47, 44, -47, 65, -8, -19, 62, 6, 18, 56, -2, 47, 48, 4}},
        FactoryEffectPreset<19>{"Deep Open Fifths", 1, {2, 4, 0, 5.4f, 37, 46, -94, 88, -5, -50, 69, 4, 48, 53, -4, 94, 39, 7, 1}},
        FactoryEffectPreset<19>{"Floating Second", 1, {11, 2, 2, 3.8f, 62, 55, -92, 75, -11, -39, 66, 6, 37, 60, -4, 92, 54, 9}},
        FactoryEffectPreset<19>{"Wide Minor Bloom", 1, {0, 1, 0, 4.15f, 34, 56, -97, 85, -6, -46, 70, 4, 43, 58, -5, 97, 50, 6}},
        FactoryEffectPreset<19>{"Shimmering Seventh", 1, {6, 5, 3, 4.1f, 79, 43, -94, 76, -10, -41, 64, 8, 39, 56, -7, 94, 49, 10}},
        FactoryEffectPreset<19>{"High Glass Bells", 1, {5, 0, 3, 2.45f, 78, 36, -86, 66, -6, -34, 59, 5, 33, 51, -2, 86, 45, 6, 2}},
        FactoryEffectPreset<19>{"Slow Fourth", 1, {10, 3, 0, 5.8f, 48, 50, -96, 80, -5, -48, 71, 4, 45, 60, -3, 96, 53, 6}},
        FactoryEffectPreset<19>{"Air Chime", 1, {9, 2, 3, 1.5f, 84, 31, -81, 64, -3, -27, 58, 4, 26, 52, -4, 81, 45, 3, 2}}
    };
    using Draft = PluginParameterDraft<std::array<float, 19>>;
    EffectPresetAudition<19> audition;
    class RoomView;
    class OctaveSelector;
    struct Mode
    {
        std::array<float, 2> rotation {};
        float real = 0, imaginary = 0, inputGain = 0;
    };
    struct Resonator
    {
        juce::AudioParameterFloat *pan = nullptr, *level = nullptr, *detune = nullptr;
        std::array<Mode, 3> modes;
        std::array<float, 2> gains {};
        std::atomic<float> activity {0};
    };
    static constexpr std::array chords {std::array{0, 4, 7, 12}, std::array{0, 3, 7, 12},
        std::array{0, 2, 7, 12}, std::array{0, 5, 7, 12}, std::array{0, 7, 12, 19}, std::array{0, 4, 7, 11}};

    int midiNote(size_t i, EffectControlValues values) const
    {
        return 12 * (octaveNumber(values.get(octave), values.get(octaveExtension)) + 1)
             + values.get(root) + chords[static_cast<size_t>(values.get(voicing))][i];
    }

    static int octaveNumber(int index, int extension)
    {
        return extension == 1 ? 1 : extension == 2 ? 6 : index + 2;
    }

    juce::AudioParameterChoice *root, *voicing, *octave, *octaveExtension;
    juce::AudioParameterFloat *decay, *colour, *mix;
    std::array<Resonator, 4> points;
    double rate = 48000;
};

class ResonanceRoom::RoomView final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
    using Point = juce::Point<float>;
public:
    RoomView(ResonanceRoom& room, Draft& edits) : effect(room), draft(edits)
    {
        setComponentID("resonance-room-view");
        setTitle(tr("Resonance Room"));
        setTooltip(tr("Drag to set pan and resonance level. Shift-drag to detune."));
        setWantsKeyboardFocus(true);
        startTimerHz(30);
    }

    ~RoomView() override { endDrag(); }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown()) return;
        endDrag();
        float nearest = 25;
        for (size_t i = 0; i < effect.points.size(); ++i)
        {
            const auto distance = event.position.getDistanceFrom(position(i));
            if (distance < nearest) { nearest = distance; selected = i; }
        }
        if (nearest >= 25) return;
        grabKeyboardFocus();
        auto& point = effect.points[selected];
        down = event.position;
        initial = position(selected);
        initialDetune = read(*point.detune);
        tune = event.mods.isShiftDown();
        first = attach(tune ? *point.detune : *point.pan);
        first->beginGesture();
        if (!tune)
        {
            second = attach(*point.level);
            second->beginGesture();
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!first) return;
        const auto delta = event.position - down;
        const auto field = stage();
        if (tune) first->setValueAsPartOfGesture(std::clamp(initialDetune - delta.y * 0.4f, -35.0f, 35.0f));
        else
        {
            first->setValueAsPartOfGesture(std::clamp(200 * (initial.x + delta.x - field.getCentreX()) / field.getWidth(), -100.0f, 100.0f));
            second->setValueAsPartOfGesture(std::clamp(100 * (field.getBottom() - initial.y - delta.y) / field.getHeight(), 0.0f, 100.0f));
        }
    }

    void mouseUp(const juce::MouseEvent&) override { endDrag(); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        if (code >= '1' && code <= '4') { selected = static_cast<size_t>(code - '1'); repaint(); return true; }
        auto& point = effect.points[selected];
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
        {
            setControl(draft.parameter(*point.pan), std::clamp(read(*point.pan) + (code == juce::KeyPress::leftKey ? -5 : 5), -100.0f, 100.0f));
            return true;
        }
        if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
        const auto delta = code == juce::KeyPress::upKey ? 4 : -4;
        if (key.getModifiers().isShiftDown()) setControl(draft.parameter(*point.detune), std::clamp(read(*point.detune) + delta, -35.0f, 35.0f));
        else setControl(draft.parameter(*point.level), std::clamp(read(*point.level) + delta, 0.0f, 100.0f));
        return true;
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1);
        const auto field = stage();
        const auto source = Point(field.getCentreX(), field.getBottom() + 8);
        reverbLab::screen(g, getLocalBounds().toFloat());
        g.reduceClipRegion(bounds.reduced(8).toNearestInt());
        const auto preview = effect.audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto octave = octaveNumber(values.get(effect.octave), values.get(effect.octaveExtension));
        const auto chord = effect.voicing->choices[values.get(effect.voicing)];
        auto caption = getLocalBounds().reduced(reverbLab::screenGlassInset + SettingsPanel::padding).removeFromTop(18);
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.drawFittedText(chord + "  /  " + tr("Octave") + " " + juce::String(octave),
                         caption.removeFromRight(caption.getWidth() / 2), juce::Justification::centredRight, 1);
        for (int i = 0; i < 6; ++i)
        {
            const auto width = (static_cast<float>(i) + 1) * field.getWidth() / 6;
            g.setColour(juce::Colour(0xff566d80).withAlpha(0.28f));
            g.drawEllipse(juce::Rectangle<float>(width, width * 0.52f).withCentre(source), 0.8f);
        }
        g.setColour(juce::Colour(0xffe1ecef));
        g.fillEllipse(juce::Rectangle<float>(9, 9).withCentre(source));
        constexpr std::array<juce::uint32, 4> colours {0xff79e1d9, 0xff8abdff, 0xffcf9eff, 0xffffbe80};
        for (size_t i = 0; i < effect.points.size(); ++i)
        {
            const auto& point = effect.points[i];
            const auto centre = position(i);
            glow[i] = std::max(glow[i] * 0.87f, std::clamp(point.activity.load(std::memory_order_relaxed) * 23, 0.0f, 1.0f));
            const auto accentColour = juce::Colour(colours[i]);
            const auto circle = juce::Rectangle<float>(48, 48).withCentre(centre);
            g.setColour(accentColour.withAlpha(0.28f));
            g.drawLine({source, centre}, 1.25f);
            const auto bloom = circle.expanded(11 + 13 * glow[i]);
            g.setGradientFill({accentColour.withAlpha(0.13f + 0.38f * glow[i]), centre,
                               accentColour.withAlpha(0.0f), bloom.getTopLeft(), true});
            g.fillEllipse(bloom);
            g.setColour(juce::Colour(0xff20272d));
            g.fillEllipse(circle);
            g.setColour(accentColour);
            g.drawEllipse(circle, i == selected ? 2.4f : 1.1f);
            g.setFont(juce::FontOptions(14, juce::Font::bold));
            g.drawText(juce::MidiMessage::getMidiNoteName(effect.midiNote(i, values), true, true, 4),
                       circle, juce::Justification::centred, false);
            const auto detune = read(*point.detune);
            if (std::abs(detune) > 0.1f)
            {
                g.setFont(juce::FontOptions(10));
                const auto label = (detune > 0 ? "+" : "") + juce::String(detune, 1) + " ¢";
                g.drawText(label, circle.withY(circle.getBottom()).withHeight(14), juce::Justification::centred, false);
            }
        }
    }

private:
    juce::Rectangle<float> stage() const { return getLocalBounds().toFloat().reduced(43, 38); }
    Point position(size_t i) const
    {
        const auto field = stage();
        const auto& point = effect.points[i];
        return {field.getCentreX() + field.getWidth() * read(*point.pan) * 0.005f,
                field.getBottom() - field.getHeight() * read(*point.level) * 0.01f};
    }
    float read(juce::RangedAudioParameter& host) const
    {
        auto& local = draft.parameter(host);
        return local.convertFrom0to1(local.getValue());
    }
    std::unique_ptr<juce::ParameterAttachment> attach(juce::RangedAudioParameter& control)
    {
        return std::make_unique<juce::ParameterAttachment>(draft.parameter(control), [](float) {});
    }
    void endDrag()
    {
        if (first) first->endGesture();
        if (second) second->endGesture();
        first.reset();
        second.reset();
    }
    void timerCallback() override { repaint(); }
    ResonanceRoom& effect;
    Draft& draft;
    std::unique_ptr<juce::ParameterAttachment> first, second;
    std::array<float, 4> glow {};
    Point down, initial;
    size_t selected = 0;
    float initialDetune = 0;
    bool tune = false;
};

class ResonanceRoom::OctaveSelector final : public juce::Component
{
public:
    OctaveSelector(ResonanceRoom& effect, Draft& draft)
        : octave(draft.parameter(*effect.octave)), extension(draft.parameter(*effect.octaveExtension)),
          octaveAttachment(octave, [this](float) { updateSelection(); }),
          extensionAttachment(extension, [this](float) { updateSelection(); }),
          selectionAttachment(choice, [this](float value) { select(juce::roundToInt(value)); })
    {
        addAndMakeVisible(buttons);
        buttons.bind(choice);
        updateSelection();
    }

    int preferredWidth() const { return buttons.preferredWidth(); }
    void resized() override { buttons.setBounds(getLocalBounds()); }

private:
    void updateSelection()
    {
        if (syncing) return;
        const juce::ScopedValueSetter guard(syncing, true);
        const auto base = juce::roundToInt(octave.convertFrom0to1(octave.getValue()));
        const auto extra = juce::roundToInt(extension.convertFrom0to1(extension.getValue()));
        choice = octaveNumber(base, extra) - 1;
    }

    void select(int index)
    {
        if (syncing) return;
        const juce::ScopedValueSetter guard(syncing, true);
        if (index > 0 && index < 5)
        {
            octaveAttachment.setValueAsCompleteGesture(static_cast<float>(index - 1));
            extensionAttachment.setValueAsCompleteGesture(0.f);
        }
        else
            extensionAttachment.setValueAsCompleteGesture(index == 0 ? 1.f : 2.f);
    }

    juce::RangedAudioParameter& octave;
    juce::RangedAudioParameter& extension;
    bool syncing = false;
    juce::AudioParameterChoice choice {juce::ParameterID{"octave", 1}, tr("Octave"), {"1", "2", "3", "4", "5", "6"}, 2};
    instrumentPanel::Selector buttons {choice, [](juce::Graphics& g, int index) {
        g.drawLine(-10.f, 7.f, 10.f, 7.f, 1.2f);
        for (int key = 0; key < 6; ++key)
        {
            const auto x = -8.75f + 3.5f * key;
            const auto height = 4.f + 2.7f * key;
            if (index == key) g.fillRoundedRectangle(x - 1.3f, 7.f - height, 2.6f, height, .7f);
            else g.fillEllipse(x - .85f, 7.f - height, 1.7f, 1.7f);
        }
    }};
    juce::ParameterAttachment octaveAttachment, extensionAttachment, selectionAttachment;
};

inline juce::AudioProcessorEditor* ResonanceRoom::createEditor()
{
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Resonance Room", "Tune four resonators to a chord and place them across the stereo field.",
                            nullptr, {}, std::make_unique<RoomView>(*this, *draft), 300, 700,
                            [this](const auto& control) { return control.getParameterIndex() <= mix->getParameterIndex(); });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceDial(*root);
    editor->setChoiceIcon(*voicing, [](juce::Graphics& g, int index) {
        const auto& shape = chords[static_cast<size_t>(index)];
        for (size_t note = 0; note < shape.size(); ++note)
        {
            const auto x = -10.f + 6.f * static_cast<float>(note);
            const auto y = 8.f - .92f * shape[note];
            g.fillEllipse(x, y - 1.5f, 4.f, 3.f);
            g.drawLine(x + 3.7f, y, x + 3.7f, y - 4.f, 1.f);
        }
    });
    auto octaveSelector = std::make_unique<OctaveSelector>(*this, *draft);
    const auto selectorWidth = octaveSelector->preferredWidth();
    editor->setCustomChoiceSelector(*octave, std::move(octaveSelector), selectorWidth);
    return addEffectPresets(editor, *this, "Resonance Room presets", factory, factoryGroups, audition, draft);
}
}
