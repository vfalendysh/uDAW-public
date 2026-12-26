#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/TimingIcons.h"
#include "../../Shared/Ui/FactoryPresetMenu.h"

namespace studio
{
class TempoCurveShaper : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.tempo-curve-shaper";
    static constexpr int nodes = 32;
    static constexpr std::array laneNames {"Volume", "Filter", "Pan"};
    static constexpr size_t parameters = 4, soundSize = parameters + nodes * laneNames.size();
    using Curve = std::array<std::array<float, nodes>, laneNames.size()>;
    static juce::PluginDescription description() { return describe(id, "Tempo Curve Shaper", 332); }

    TempoCurveShaper()
    {
        cycle = options("cycle", "Cycle length", {"Half beat", "One beat", "Two beats", "Four beats", "Eight beats", "Sixteen beats"}, 3);
        mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
        offset = amount("offset", "Phase offset", 0, 100, 1, 0, "%");
        tempo = amount("tempo", "Stopped tempo", 25, 300, 1, 120, "BPM");
        for (int lane = 0; lane < static_cast<int>(laneNames.size()); ++lane) clearCurve(lane, false);
        for (int i = 0; i < nodes; ++i)
        {
            const auto rise = static_cast<float>(i % 8) / 7.0f;
            curves[0][i].store(0.24f + 0.76f * rise * rise, std::memory_order_relaxed);
        }
    }

    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
    const juce::String getName() const override { return tr("Tempo Curve Shaper"); }
    double getTailLengthSeconds() const override { return 0.02; }
    void prepareToPlay(double frequency, int) override { rate = frequency; reset(); }
    void reset() override { phase = 0; low = {}; current.store(0, std::memory_order_relaxed); }

    float point(int lane, int index) const { return curves[lane][index].load(std::memory_order_relaxed); }
    float playPosition() const { return current.load(std::memory_order_relaxed); }
    void setPoint(int lane, int index, float value)
    {
        curves[lane][index].store(std::clamp(value, 0.0f, 1.0f), std::memory_order_relaxed);
    }
    void clearCurve(int lane, bool notify = true)
    {
        for (int i = 0; i < nodes; ++i) setPoint(lane, i, lane == 2 ? 0.5f : 1.0f);
        if (notify) notifyCurveChange();
    }
    void notifyCurveChange() { updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true)); }

    void getStateInformation(juce::MemoryBlock& block) override
    {
        juce::MemoryOutputStream stream(block, false);
        stream.writeInt(1);
        writeParameters(stream);
        for (int lane = 0; lane < static_cast<int>(laneNames.size()); ++lane)
            for (int i = 0; i < nodes; ++i) stream.writeFloat(point(lane, i));
    }

    void setStateInformation(const void* data, int size) override
    {
        const auto curveBytes = static_cast<int>(laneNames.size() * nodes * sizeof(float));
        if (size != 4 + parameterBytes() + curveBytes) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1 || !stream.setPosition(4 + parameterBytes())) return;
        std::array<std::array<float, nodes>, laneNames.size()> found {};
        for (auto& lane : found)
            for (auto& point : lane)
            {
                point = stream.readFloat();
                if (!std::isfinite(point) || point < 0 || point > 1) return;
            }
        stream.setPosition(4);
        readParameters(stream);
        for (int lane = 0; lane < static_cast<int>(laneNames.size()); ++lane)
            for (int i = 0; i < nodes; ++i) setPoint(lane, i, found[lane][i]);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        constexpr std::array durations {0.5, 1.0, 2.0, 4.0, 8.0, 16.0};
        const auto sound = audition.playback(*this);
        const auto beats = durations[static_cast<size_t>(sound.get(cycle))];
        auto bpm = static_cast<double>(sound.get(tempo));
        if (const auto* playhead = getPlayHead())
            if (const auto position = playhead->getPosition(); position && position->getIsPlaying())
            {
                if (const auto value = position->getBpm(); value && std::isfinite(*value)) bpm = std::clamp(*value, 20.0, 400.0);
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) phase = *ppq / beats;
            }
        phase -= std::floor(phase);
        const auto step = bpm / (60 * rate * beats);
        const auto shift = sound.get(offset) * 0.01;
        const auto blend = sound.get(mix) * 0.01f;
        Curve shape;
        for (size_t lane = 0; lane < shape.size(); ++lane)
            for (int i = 0; i < nodes; ++i)
            {
                const auto preview = sound.values ? sound.values[parameters + lane * nodes + i]
                                                  : std::numeric_limits<float>::quiet_NaN();
                shape[lane][i] = std::isfinite(preview) ? preview : point(static_cast<int>(lane), i);
            }
        const auto eval = [&](size_t lane, int index, float part) {
            return std::lerp(shape[lane][index], shape[lane][(index + 1) % nodes], part);
        };
        const std::array outputs {audio.getWritePointer(0), audio.getWritePointer(1)};
        double at = 0;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            at = phase + shift;
            at -= std::floor(at);
            const auto node = at * nodes;
            const auto index = static_cast<int>(node);
            const auto fraction = static_cast<float>(node - index);
            const auto volume = eval(0, index, fraction);
            const auto filter = eval(1, index, fraction);
            const auto pan = 2 * eval(2, index, fraction) - 1;
            const auto hz = std::min(rate * 0.45, 35.0 * std::exp2(9.0 * filter));
            const auto coefficient = static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * hz / rate));
            for (size_t side = 0; side < outputs.size(); ++side)
            {
                auto& sample = outputs[side][frame];
                low[side] += coefficient * (sample - low[side]);
                const auto filtered = filter >= 1 ? sample :
                    std::lerp(low[side], sample, std::clamp((filter - 0.97f) / 0.03f, 0.0f, 1.0f));
                const auto balance = 1 - std::max(0.0f, side == 0 ? pan : -pan);
                sample = std::lerp(sample, volume * balance * filtered, blend);
            }
            phase += step;
            if (phase >= 1) phase -= 1;
        }
        current.store(static_cast<float>(at), std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override;

private:
    friend class CurveShaperView;
    EffectPresetAudition<soundSize> audition;
    std::array<std::array<std::atomic<float>, nodes>, laneNames.size()> curves {};
    std::atomic<float> current {0};
    juce::AudioParameterChoice* cycle;
    juce::AudioParameterFloat *mix, *offset, *tempo;
    std::array<float, 2> low {};
    double rate = 48000, phase = 0;
};

class CurveShaperView final : public juce::AudioProcessorEditor
{
    using Controls = instrumentPanel::SpaceControls;
    using Curve = TempoCurveShaper::Curve;
    using Sound = std::array<float, TempoCurveShaper::parameters>;
    class Plot final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
    {
    public:
        explicit Plot(CurveShaperView& owner) : view(owner)
        {
            setTitle(tr("Tempo curve"));
            setTooltip(tr("Drag to draw a repeating curve. Reset lane restores the neutral curve."));
            startTimerHz(30);
        }

        void paint(juce::Graphics& g) override
        {
            reverbLab::screen(g, getLocalBounds().toFloat());
            g.setColour(reverbLab::mint.withAlpha(.24f));
            const auto area = graph();
            for (int i = 0; i <= 8; ++i)
            {
                const auto x = area.getX() + area.getWidth() * i / 8;
                g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
            }
            for (int i = 0; i <= 4; ++i)
            {
                const auto y = area.getY() + area.getHeight() * i / 4;
                g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
            }
            constexpr auto steps = TempoCurveShaper::nodes;
            juce::Path path;
            path.startNewSubPath(area.getX(), vertical(area, view.curvePoint(lane, 0)));
            for (int i = 1; i <= steps; ++i)
                path.lineTo(area.getX() + area.getWidth() * i / steps, vertical(area, view.curvePoint(lane, i % steps)));
            g.setColour(reverbLab::mint);
            g.strokePath(path, juce::PathStrokeType(2.0f));
            const auto playhead = area.getX() + area.getWidth() * view.processor.playPosition();
            g.setColour(reverbLab::amber);
            g.drawLine(playhead, area.getY(), playhead, area.getBottom(), 1);
        }

        void mouseDown(const juce::MouseEvent& event) override { previous = -1; drawAt(event.position); }
        void mouseDrag(const juce::MouseEvent& event) override { drawAt(event.position); }
        void mouseUp(const juce::MouseEvent&) override { previous = -1; }
        int lane = 0;

    private:
        juce::Rectangle<float> graph() const { return getLocalBounds().toFloat().reduced(24.f).withTrimmedTop(21.f); }
        static float vertical(juce::Rectangle<float> area, float level) { return area.getBottom() - area.getHeight() * level; }
        void drawAt(juce::Point<float> position)
        {
            constexpr auto steps = TempoCurveShaper::nodes;
            const auto area = graph();
            const auto current = std::clamp(juce::roundToInt((position.x - area.getX()) * steps / area.getWidth()), 0, steps - 1);
            const auto value = std::clamp((area.getBottom() - position.y) / area.getHeight(), 0.0f, 1.0f);
            if (previous < 0 || previous == current) view.setCurvePoint(lane, current, value);
            else
            {
                const auto prior = view.curvePoint(lane, previous);
                for (int i = std::min(previous, current); i <= std::max(previous, current); ++i)
                    view.setCurvePoint(lane, i, std::lerp(prior, value, static_cast<float>(i - previous) / static_cast<float>(current - previous)));
            }
            previous = current;
            view.preview();
            repaint();
        }
        void timerCallback() override { if (isShowing()) repaint(); }
        CurveShaperView& view;
        int previous = -1;
    };

public:
    explicit CurveShaperView(TempoCurveShaper& effect)
        : AudioProcessorEditor(effect), processor(effect), draft(effect), plot(*this),
          timing(*effect.cycle, drawTiming)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(plot);
        page.addAndMakeVisible(presetName);
        page.addAndMakeVisible(timing);
        timing.bind(draft.parameter(*processor.cycle));
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            auto& button = lanes[i];
            setUiTitle(button, TempoCurveShaper::laneNames[i]);
            setUiTooltip(button, TempoCurveShaper::laneNames[i]);
            button.setComponentID("tempo-curve-lane-" + juce::String(i));
            button.setToggleable(true);
            button.icon = drawLane;
            button.choice = static_cast<int>(i);
            button.onClick = [this, i] { selectLane(i); };
            page.addAndMakeVisible(button);
        }
        selectLane(0);
        setUiTitle(clear, "Reset lane");
        setUiTooltip(clear, "Reset lane");
        clear.icon = [](juce::Graphics& g, int) {
            juce::Path path;
            path.addCentredArc(0, 0, 7.f, 7.f, 0, -.8f, 4.8f, true);
            g.strokePath(path, juce::PathStrokeType(1.5f));
            g.drawLine(-7.5f, -7.f, -7.5f, -1.f, 1.5f);
            g.drawLine(-7.5f, -1.f, -2.f, -1.f, 1.5f);
        };
        clear.onClick = [this] {
            for (int i = 0; i < TempoCurveShaper::nodes; ++i)
                setCurvePoint(plot.lane, i, plot.lane == 2 ? 0.5f : 1.f);
            preview();
            plot.repaint();
        };
        page.addAndMakeVisible(clear);
        instrumentPanel::styleSelectorCaption(laneCaption, "Lane");
        instrumentPanel::styleSelectorCaption(resetCaption, "Reset lane");
        page.addAndMakeVisible(laneCaption);
        page.addAndMakeVisible(resetCaption);
        const std::array sources {processor.mix, processor.offset, processor.tempo};
        for (size_t i = 0; i < sources.size(); ++i)
        {
            auto& parameter = *sources[i];
            instrumentPanel::styleHardwareDial(dials[i], labels[i], look, parameter);
            page.addAndMakeVisible(labels[i]);
            page.addAndMakeVisible(dials[i]);
            links[i] = std::make_unique<juce::SliderParameterAttachment>(draft.parameter(parameter), dials[i], nullptr);
        }
        page.layout = [this](juce::Rectangle<int> area) {
            const auto rack = Controls::reserve(area);
            plot.setBounds(area);
            presetName.placeOnScreen(area.toFloat());
            auto row = Controls::selectorRow(rack);
            auto laneGroup = row.removeFromLeft(reverbLab::selectorRowWidth(static_cast<int>(lanes.size())));
            laneCaption.setBounds(laneGroup.withTrimmedTop(reverbLab::selectorSize));
            auto keys = laneGroup.removeFromTop(reverbLab::selectorSize);
            for (auto& lane : lanes)
            {
                lane.setBounds(keys.removeFromLeft(reverbLab::selectorSize));
                keys.removeFromLeft(Controls::padding);
            }
            row.removeFromLeft(Controls::groupGap);
            auto reset = row.removeFromLeft(reverbLab::selectorSize);
            clear.setBounds(reset.removeFromTop(reverbLab::selectorSize));
            resetCaption.setBounds(reset.expanded(Controls::padding, 0));
            row.removeFromLeft(Controls::groupGap);
            timing.setBounds(row.removeFromLeft(timing.preferredWidth()));
            Controls::placeDials(rack, dials, labels);
        };

        draft.onPreview = [this](const Sound&) { preview(); };
        auto [browser, names] = makeEffectPresetBrowser(processor.audition.browserState,
            "Tempo Curve Shaper presets", stockPresets, TempoCurveShaper::laneNames);
        presetName.names = std::move(names);
        const auto current = [this] { return currentPreset(); };
        presetName.current = current;
        presetName.refresh();
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            loadPreset(stockPresets[patch.preset]);
            presetName.refresh();
            return juce::String{};
        };
        setSize(Controls::width, Controls::height - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        presets = std::make_unique<PluginPresetPanel>(*this, page, processor.audition.panelOpen, std::move(browser),
            "curve-shaper-preset-toggle", "curve-shaper-preset-browser");
        presets->current = current;
        presets->usePresetFooter("curve-shaper-preset", [this] { finish(false); }, [this] { finish(true); });
    }

    ~CurveShaperView() override
    {
        finish(false);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void resized() override { if (presets) presets->layoutFooter(); }
    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    static void drawTiming(juce::Graphics& g, int choice)
    {
        instrumentPanel::drawBeatCycleIcon(g, 1 << choice);
    }

    static void drawLane(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            for (int i = 0; i < 3; ++i)
                g.fillRoundedRectangle(-8.f + i * 6.f, 4.f - i * 5.f, 4.f, 4.f + i * 5.f, 1.f);
        }
        else if (choice == 1)
        {
            g.drawLine(-9.f, 4.f, -3.f, -4.f, 1.5f);
            g.drawLine(-3.f, -4.f, 2.f, -4.f, 1.5f);
            g.drawLine(2.f, -4.f, 9.f, 4.f, 1.5f);
        }
        else
        {
            g.drawArrow(juce::Line<float>(0.f, 0.f, -10.f, 0.f), 1.5f, 4.f, 4.f);
            g.drawArrow(juce::Line<float>(0.f, 0.f, 10.f, 0.f), 1.5f, 4.f, 4.f);
        }
    }

    enum class Shape { rise, fall, sine, triangle, gate };
    struct Preset
    {
        const char* name;
        size_t group;
        int cycle;
        float depth;
        int repeats;
        float mix, offset;
        Shape shape;
    };
    static constexpr std::array stockPresets {
        Preset{"Quarter Note Lift", 0, 3, .76f, 4, 100, 0, Shape::rise},
        Preset{"Soft Pump", 0, 3, .49f, 4, 84, 0, Shape::sine},
        Preset{"Sixteenth Chop", 0, 2, .96f, 8, 100, 0, Shape::gate},
        Preset{"Slow Volume Tide", 0, 4, .68f, 1, 100, 25, Shape::sine},
        Preset{"Filter Swell", 1, 3, .86f, 1, 100, 0, Shape::rise},
        Preset{"Falling Filter", 1, 2, .82f, 2, 100, 0, Shape::fall},
        Preset{"Filter Flutter", 1, 3, .58f, 8, 78, 0, Shape::triangle},
        Preset{"Wide Auto Pan", 2, 3, .96f, 1, 100, 25, Shape::sine},
        Preset{"Pan Pendulum", 2, 2, .90f, 2, 82, 0, Shape::triangle},
        Preset{"Alternating Sides", 2, 1, .80f, 1, 88, 50, Shape::gate}
    };

    static float shapeAt(Shape shape, float phase)
    {
        switch (shape)
        {
            case Shape::rise: return phase * phase;
            case Shape::fall: return 1 - phase;
            case Shape::sine: return 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase);
            case Shape::triangle: return 1 - std::abs(2 * phase - 1);
            case Shape::gate: return phase < 0.5f ? 1.f : 0.f;
        }
        return 1.f;
    }

    static Curve factoryCurve(const Preset& preset)
    {
        Curve values {};
        for (size_t lane = 0; lane < values.size(); ++lane)
        {
            if (lane != preset.group)
            {
                values[lane].fill(lane == 2 ? 0.5f : 1.f);
                continue;
            }
            const auto size = static_cast<int>(values[lane].size());
            const float base = lane == 2 ? (1 - preset.depth) * 0.5f : 1 - preset.depth;
            for (int node = 0; node < size; ++node)
            {
                const auto phase = static_cast<float>((node * preset.repeats) % size) / size;
                values[lane][node] = base + preset.depth * shapeAt(preset.shape, phase);
            }
        }
        return values;
    }

    void loadPreset(const Preset& preset)
    {
        pending = factoryCurve(preset);
        editedPoints.set();
        applyFactoryValue(draft.parameter(*processor.cycle), static_cast<float>(preset.cycle));
        applyFactoryValue(draft.parameter(*processor.mix), preset.mix);
        applyFactoryValue(draft.parameter(*processor.offset), preset.offset);
        preview();
        selectLane(preset.group);
    }

    std::optional<size_t> currentPreset()
    {
        const auto values = draft.values();
        const auto cycle = static_cast<int>(processor.cycle->convertFrom0to1(values[0]));
        const auto mix = processor.mix->convertFrom0to1(values[1]);
        const auto offset = processor.offset->convertFrom0to1(values[2]);
        for (size_t i = 0; i < stockPresets.size(); ++i)
        {
            const auto& preset = stockPresets[i];
            if (preset.cycle != cycle || preset.mix != mix || preset.offset != offset) continue;
            auto matching = true;
            const auto expected = factoryCurve(preset);
            for (size_t lane = 0; lane < expected.size(); ++lane)
                for (size_t node = 0; node < expected[lane].size(); ++node)
                    matching &= std::abs(expected[lane][node] - curvePoint(static_cast<int>(lane), static_cast<int>(node))) < 0.00001f;
            if (matching) return i;
        }
        return {};
    }

    void selectLane(size_t lane)
    {
        plot.lane = static_cast<int>(lane);
        for (size_t i = 0; i < lanes.size(); ++i)
            lanes[i].setToggleState(i == lane, juce::dontSendNotification);
        plot.repaint();
    }

    float curvePoint(int lane, int node) const
    {
        const auto index = static_cast<size_t>(lane * TempoCurveShaper::nodes + node);
        return editedPoints[index] ? pending[lane][node] : processor.point(lane, node);
    }

    void setCurvePoint(int lane, int node, float value)
    {
        pending[lane][node] = value;
        editedPoints.set(static_cast<size_t>(lane * TempoCurveShaper::nodes + node));
    }

    void preview()
    {
        auto copy = draft.denormalizedEdits<std::array<float, TempoCurveShaper::soundSize>>();
        for (size_t lane = 0; lane < pending.size(); ++lane)
            for (size_t node = 0; node < pending[lane].size(); ++node)
            {
                const auto index = lane * TempoCurveShaper::nodes + node;
                copy[TempoCurveShaper::parameters + index] = editedPoints[index] ? pending[lane][node]
                                                                                : std::numeric_limits<float>::quiet_NaN();
            }
        processor.audition.preview(copy);
    }

    void finish(bool keep)
    {
        draft.finish(keep);
        if (keep && editedPoints.any())
        {
            for (size_t lane = 0; lane < pending.size(); ++lane)
                for (size_t node = 0; node < pending[lane].size(); ++node)
                    if (editedPoints[lane * TempoCurveShaper::nodes + node])
                        processor.setPoint(static_cast<int>(lane), static_cast<int>(node), pending[lane][node]);
            processor.notifyCurveChange();
        }
        editedPoints.reset();
        processor.audition.stop();
    }

    TempoCurveShaper& processor;
    PluginParameterDraft<Sound> draft;
    Curve pending {};
    std::bitset<TempoCurveShaper::nodes * TempoCurveShaper::laneNames.size()> editedPoints;
    SettingsPage page {"Tempo Curve Shaper", "Draw repeating volume, filter, and pan curves that follow the project beat.",
                       TrackBadge::effects, 0};
    Plot plot;
    instrumentPanel::PresetName presetName {"curve-shaper-current-preset"};
    std::array<instrumentPanel::SwitchButton, TempoCurveShaper::laneNames.size()> lanes;
    instrumentPanel::SwitchButton clear;
    juce::Label laneCaption, resetCaption;
    instrumentPanel::Selector timing;
    reverbLab::HardwareLook look;
    std::array<ValueHintSlider, 3> dials;
    std::array<juce::Label, 3> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 3> links;
    std::unique_ptr<PluginPresetPanel> presets;
    juce::TooltipWindow tooltips {this, 600};
};

inline juce::AudioProcessorEditor* TempoCurveShaper::createEditor() { return new CurveShaperView(*this); }
}
