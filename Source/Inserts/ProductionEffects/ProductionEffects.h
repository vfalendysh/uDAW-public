#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/PluginGraph.h"
#include "../../Shared/Dsp/SignalEnvelope.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class ProductionEffect : public ParameterEffect
{
public:
    enum class Kind { clip, bands, drive, retro, transient, tubeEq, strip };
    static constexpr std::array ids {"udaw.studio-clipper", "udaw.multiband-drive", "udaw.console-drive",
        "udaw.retro-texture", "udaw.transient-designer", "udaw.tube-shelf-eq", "udaw.studio-channel-strip"};
    static constexpr std::array names {"Studio Clipper", "Multiband Drive", "Console Drive",
        "Retro Texture", "Transient Designer", "Tube Shelf EQ", "Studio Channel Strip"};
    static constexpr std::array summaries {
        "Control peaks with oversampled hard or soft clipping.",
        "Drive low, mid, and high frequencies independently.",
        "Color the signal with three original saturation curves and a dry blend.",
        "Add drift, bandwidth limits, noise, and digital texture.",
        "Shape the attack and sustain of drums, bass, or guitar.",
        "Shape lows and highs with broad, overlapping boost and cut curves.",
        "Trim, filter, equalize, and compress in one insert."
    };

    explicit ProductionEffect(Kind type) : kind(type)
    {
        switch (kind)
        {
            case Kind::clip:
                gain(0, "drive", "Drive", -12, 30, 4);
                gain(1, "ceiling", "Ceiling", -18, 0, -1);
                percent(2, "softness", "Softness", 35);
                gain(3, "output", "Output trim", -24, 12, -1);
                break;
            case Kind::bands:
                gain(0, "low-drive", "Low drive", 0, 30, 5);
                gain(1, "mid-drive", "Mid drive", 0, 30, 10);
                gain(2, "high-drive", "High drive", 0, 30, 3);
                controls[3] = amount("low-split", "Low crossover", 50, 700, 1, 180, "Hz", 0.55f);
                controls[4] = amount("high-split", "High crossover", 1000, 9500, 1, 3200, "Hz", 0.6f);
                percent(5, "mix", "Mix", 65);
                break;
            case Kind::drive:
                mode = options("mode", "Circuit", {"Transformer", "Tube", "Diode"});
                gain(0, "drive", "Drive", 0, 36, 11);
                controls[1] = amount("tone", "Tone", 1200, 20000, 1, 11500, "Hz", 0.5f);
                percent(2, "mix", "Mix", 75);
                gain(3, "output", "Output trim", -24, 12, 0);
                break;
            case Kind::retro:
                percent(0, "drift", "Pitch drift", 30);
                percent(1, "flutter", "Flutter", 18);
                controls[2] = amount("bits", "Bit depth", 5, 20, 1, 12, "bit");
                controls[3] = amount("tone", "Bandwidth", 600, 20000, 1, 6400, "Hz", 0.5f);
                gain(4, "noise", "Noise level", -90, -24, -57);
                percent(5, "mix", "Mix", 55);
                break;
            case Kind::transient:
                gain(0, "attack", "Attack shape", -18, 18, 6);
                gain(1, "sustain", "Sustain shape", -18, 18, -3);
                controls[2] = amount("release", "Release", 25, 400, 1, 108, "ms", 0.5f);
                percent(3, "mix", "Mix", 100);
                gain(4, "output", "Output trim", -24, 12, 0);
                break;
            case Kind::tubeEq:
                controls[0] = amount("bass-frequency", "Bass frequency", 25, 170, 1, 62, "Hz", 0.6f);
                gain(1, "bass-boost", "Bass boost", 0, 14, 3.5f);
                gain(2, "bass-cut", "Bass cut", 0, 14, 2);
                controls[3] = amount("air-frequency", "Air frequency", 2300, 16000, 1, 8500, "Hz", 0.6f);
                gain(4, "air-boost", "Air boost", 0, 14, 2.8f);
                gain(5, "air-cut", "Air cut", 0, 14, 0);
                gain(6, "output", "Output trim", -18, 12, -0.5f);
                break;
            case Kind::strip:
                gain(0, "input", "Input trim", -24, 24, 0);
                controls[1] = amount("low-cut", "Low cut", 20, 350, 1, 70, "Hz", 0.6f);
                gain(2, "low-shelf", "Low shelf", -12, 12, 2);
                gain(3, "high-shelf", "High shelf", -12, 12, 1.5f);
                gain(4, "threshold", "Threshold", -60, 0, -20);
                controls[5] = amount("ratio", "Ratio", 1, 12, 0.1f, 3, ":1", 0.55f);
                controls[6] = amount("release", "Release", 35, 400, 1, 120, "ms", 0.5f);
                gain(7, "output", "Output trim", -24, 18, 1);
                break;
        }
    }

    static juce::PluginDescription description(size_t index) { return describe(ids[index], names[index], 324 + static_cast<int>(index)); }
    void fillInPluginDescription(juce::PluginDescription& value) const override { value = description(index()); }
    const juce::String getName() const override { return tr(names[index()]); }
    double getTailLengthSeconds() const override { return kind == Kind::retro ? 0.025 : 0.01; }

    void prepareToPlay(double sampleRate, int frames) override
    {
        rate = sampleRate;
        signal.prepare(rate);
        capacity = std::max(1, frames);
        if (kind == Kind::clip)
        {
            oversampling.initProcessing(static_cast<size_t>(capacity));
            setLatencySamples(juce::roundToInt(oversampling.getLatencyInSamples()));
        }
        if (kind == Kind::retro)
            for (auto& line : drift) line.resize(static_cast<size_t>(std::ceil(rate * 0.024)) + 3);
        reset();
    }

    void reset() override
    {
        state = {};
        phase = 0;
        write = primed = 0;
        fast = slow = detector = 0;
        random = 0x297135a5u;
        signal.reset();
        for (auto& meter : meters) meter.store(0, std::memory_order_relaxed);
        for (auto& line : drift) std::fill(line.begin(), line.end(), 0.0f);
        if (kind == Kind::clip) oversampling.reset();
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        switch (kind)
        {
            case Kind::clip: limiterShape(audio); break;
            case Kind::bands: saturateBands(audio, sixControls.playback(*this)); break;
            case Kind::drive: saturate(audio); break;
            case Kind::retro: texture(audio, sixControls.playback(*this)); break;
            case Kind::transient: shapeTransients(audio, fiveControls.playback(*this)); break;
            case Kind::tubeEq: shelves(audio); break;
            case Kind::strip: channelStrip(audio); break;
        }
        if (!isNonRealtime()) signal.capture(audio);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        constexpr std::array titles {"Clipping curve", "Low, mid, and high level", "Saturation curve", "Drift and flutter",
            "Attack and sustain meters", "Shelf response", "Level and compression"};
        auto visual = std::make_unique<PluginGraph>(titles[index()],
            [this, lastPosition = uint32_t{0}, lastMovement = 0.0](const PluginGraph::Plot& panel) mutable {
            auto response = panel.area;
            const auto waveform = response.removeFromBottom(response.getHeight() * 0.42f).reduced(2.f, 1.f);
            const PluginGraph::Plot plot {panel.graphics, response.withTrimmedBottom(8.f)};
            if (kind == Kind::clip)
                plot.curve([this](float x) {
                    return clip(x * db(value(0)), db(value(1)), value(2) * 0.01f) * db(value(3));
                });
            else if (kind == Kind::drive)
                plot.curve([this](float x) { return shape(x * db(value(0)), mode->getIndex()); });
            else if (kind == Kind::retro)
            {
                const auto preview = sixControls.displayValues();
                const EffectControlValues values {preview ? preview->data() : nullptr};
                plot.curve([&](float x) {
                    return 0.5f + (value(0, values) * std::sin(6.28f * x) + value(1, values) * std::sin(44.0f * x)) * 0.0025f;
                });
            }
            else if (kind == Kind::tubeEq)
                plot.curve([this](float x) {
                    const auto hz = PluginGraph::Plot::frequency(x);
                    const auto low = [](float frequency, float edge) { return 1.0f / (1.0f + frequency / edge); };
                    return 0.5f + (value(1) * low(hz, value(0)) - value(2) * low(hz, value(0) * 1.7f) +
                        value(4) * (1 - low(hz, value(3))) - value(5) * (1 - low(hz, value(3) * 0.72f))) / 34.0f;
                });
            else
                for (size_t i = 0; i < meters.size(); ++i)
                    plot.bar(0.22f + 0.28f * static_cast<float>(i),
                             std::sqrt(std::clamp(meters[i].load(std::memory_order_relaxed), 0.0f, 1.0f)),
                             i == 1 ? juce::Colour(0xffffbb75) : accent, 16);
            SignalEnvelope::Samples history;
            const auto position = signal.read(history);
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (position != lastPosition)
            {
                lastPosition = position;
                lastMovement = now;
            }
            const auto visibility = static_cast<float>(std::clamp(1.0 - (now - lastMovement) / 380.0, 0.0, 1.0));
            drawSignal(panel.graphics, waveform, history, visibility);
        });
        auto* editor = new EffectEditor(*this, names[index()], summaries[index()], nullptr, {}, std::move(visual));
        if (kind == Kind::bands)
        {
            editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
            return addEffectPresets(editor, *this, "Multiband Drive presets", bandsBank, bandsBankGroups, sixControls);
        }
        if (kind == Kind::retro)
        {
            editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
            return addEffectPresets(editor, *this, "Retro Texture presets", textureBank, textureBankGroups, sixControls);
        }
        if (kind == Kind::transient)
        {
            editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
            return addEffectPresets(editor, *this, "Transient Designer presets", transientBank, transientBankGroups, fiveControls);
        }
        return editor;
    }

private:
    static void drawSignal(juce::Graphics& g, juce::Rectangle<float> bounds,
                           const SignalEnvelope::Samples& samples, float visibility)
    {
        g.setColour(reverbLab::glass);
        g.fillRoundedRectangle(bounds, 4.f);
        g.setColour(reverbLab::mint.withAlpha(.20f));
        g.drawRoundedRectangle(bounds.reduced(.5f), 4.f, 1.f);
        bounds.reduce(4.f, 4.f);
        const auto centre = bounds.getCentreY();
        g.drawLine(bounds.getX(), centre, bounds.getRight(), centre, .7f);
        if (visibility == 0.f || bounds.isEmpty()) return;

        juce::Path trace;
        const auto point = [&bounds, centre](size_t index, float amplitude) {
            const auto x = bounds.getX() + bounds.getWidth() * static_cast<float>(index) / (SignalEnvelope::width - 1);
            const auto height = std::copysign(std::sqrt(std::abs(amplitude)), amplitude);
            return juce::Point<float>(x, centre - height * bounds.getHeight() * .5f);
        };
        trace.startNewSubPath(point(0, samples.front().getEnd()));
        for (size_t i = 1; i < samples.size(); ++i) trace.lineTo(point(i, samples[i].getEnd()));
        for (size_t i = samples.size(); i > 0; --i) trace.lineTo(point(i - 1, samples[i - 1].getStart()));
        trace.closeSubPath();
        juce::ColourGradient glow(reverbLab::mint.withAlpha(.10f * visibility), bounds.getX(), centre,
                                  reverbLab::mint.withAlpha(.52f * visibility), bounds.getRight(), centre, false);
        glow.addColour(.94, reverbLab::amber.withAlpha(.94f * visibility));
        g.setGradientFill(glow);
        g.fillPath(trace);
        g.strokePath(trace, juce::PathStrokeType(1.05f));
    }

    static constexpr std::array bandsBankGroups {"Bus colour", "Focused drive"};
    static constexpr std::array bandsBank {
        FactoryEffectPreset<6>{"Warm Crossover", 0, {5, 10, 3, 180, 3200, 65}},
        FactoryEffectPreset<6>{"Parallel Edge", 0, {7, 12, 7, 220, 4400, 48}},
        FactoryEffectPreset<6>{"Mid Push", 1, {2, 17, 3, 240, 2600, 69}},
        FactoryEffectPreset<6>{"Weight Below", 1, {13, 4, 1, 125, 3800, 57}},
        FactoryEffectPreset<6>{"Warm Bus Coat", 0, {4, 6, 3, 180, 5200, 42}},
        FactoryEffectPreset<6>{"Dry Sleeve Blend", 0, {12, 13, 6, 170, 4500, 24}},
        FactoryEffectPreset<6>{"Light Three-Way", 0, {3, 4, 4, 225, 4050, 48}},
        FactoryEffectPreset<6>{"High Band Bite", 1, {1, 5, 18, 205, 4100, 55}},
        FactoryEffectPreset<6>{"Fiber and Edge", 1, {5, 20, 13, 305, 5400, 44}},
        FactoryEffectPreset<6>{"Soft Low Band", 1, {9, 1, 0, 105, 3800, 63}}
    };
    static constexpr std::array textureBankGroups {"Tape motion", "Digital texture"};
    static constexpr std::array textureBank {
        FactoryEffectPreset<6>{"Soft Drift", 0, {32, 10, 17, 7200, -65, 49}},
        FactoryEffectPreset<6>{"Worn Capstan", 0, {60, 32, 15, 5300, -56, 66}},
        FactoryEffectPreset<6>{"Narrow Convertor", 1, {3, 4, 8, 6100, -76, 64}},
        FactoryEffectPreset<6>{"Dusty Circuit", 1, {10, 8, 10, 4300, -55, 52}},
        FactoryEffectPreset<6>{"Fresh Splice", 0, {7, 5, 20, 16000, -85, 40}},
        FactoryEffectPreset<6>{"Slow Reel", 0, {45, 6, 18, 10500, -78, 52}},
        FactoryEffectPreset<6>{"Loose Tension", 0, {75, 16, 18, 8200, -70, 64}},
        FactoryEffectPreset<6>{"Flutter Edge", 0, {12, 72, 17, 11200, -76, 58}},
        FactoryEffectPreset<6>{"Warm Transfer", 0, {18, 13, 20, 6800, -72, 74}},
        FactoryEffectPreset<6>{"Dark Reel", 0, {34, 19, 16, 3300, -64, 72}},
        FactoryEffectPreset<6>{"Hiss Between Notes", 0, {15, 9, 20, 9800, -42, 67}},
        FactoryEffectPreset<6>{"Unsteady Playback", 0, {95, 72, 15, 4900, -52, 72}},
        FactoryEffectPreset<6>{"Faded Layers", 0, {55, 42, 14, 3100, -55, 41}},
        FactoryEffectPreset<6>{"Bright Duplication", 0, {27, 38, 19, 14300, -68, 46}},
        FactoryEffectPreset<6>{"Parallel Crunch", 1, {0, 0, 6, 15500, -88, 28}},
        FactoryEffectPreset<6>{"Clean Quantiser", 1, {0, 0, 11, 20000, -90, 100}},
        FactoryEffectPreset<6>{"Coarse Playback", 1, {2, 2, 5, 12500, -82, 71}},
        FactoryEffectPreset<6>{"Soft Steps", 1, {0, 9, 13, 10200, -74, 57}},
        FactoryEffectPreset<6>{"Narrow Channel", 1, {0, 0, 18, 2300, -83, 94}},
        FactoryEffectPreset<6>{"Pocket Speaker", 1, {4, 12, 9, 1600, -60, 87}},
        FactoryEffectPreset<6>{"Faint Static", 1, {0, 0, 16, 16500, -46, 36}},
        FactoryEffectPreset<6>{"Low Rate Grit", 1, {1, 3, 7, 3500, -74, 78}},
        FactoryEffectPreset<6>{"Broken Transfer", 1, {28, 50, 7, 5900, -45, 64}},
        FactoryEffectPreset<6>{"Thin Signal", 1, {8, 21, 6, 930, -58, 76}}
    };
    static constexpr std::array transientBankGroups {"Attack", "Sustain"};
    static constexpr std::array transientBank {
        FactoryEffectPreset<5>{"Stick Detail", 0, {7, -4, 85, 85, -1}},
        FactoryEffectPreset<5>{"Soft Front", 0, {-8, 2, 120, 75, 0}},
        FactoryEffectPreset<5>{"Room Length", 1, {-2, 7, 220, 70, -2}},
        FactoryEffectPreset<5>{"Tight Tail", 1, {3, -10, 62, 85, 0}},
        FactoryEffectPreset<5>{"Snare Snap", 0, {12, -3, 68, 86, -2}},
        FactoryEffectPreset<5>{"Pick Definition", 0, {5, -2, 45, 73, -0.5f}},
        FactoryEffectPreset<5>{"Rounded Piano", 0, {-6, 3, 154, 78, 0}},
        FactoryEffectPreset<5>{"Brush Softener", 0, {-11, 4, 94, 65, 1}},
        FactoryEffectPreset<5>{"Pluck Emphasis", 0, {9, -5, 76, 80, -1.5f}},
        FactoryEffectPreset<5>{"Kick Beater", 0, {10, -1, 102, 88, -2}},
        FactoryEffectPreset<5>{"Clean Percussion", 0, {6, -6, 48, 90, -1}},
        FactoryEffectPreset<5>{"Gentle Bus Punch", 0, {4, -1, 105, 55, 0}},
        FactoryEffectPreset<5>{"Long Cymbal Tail", 1, {-3, 9, 300, 79, -2.5f}},
        FactoryEffectPreset<5>{"Short Room", 1, {1, -13, 128, 84, 0}},
        FactoryEffectPreset<5>{"Held Strings", 1, {-4, 7, 340, 72, -2}},
        FactoryEffectPreset<5>{"Bass Decay Tamer", 1, {2, -8, 185, 82, -0.5f}},
        FactoryEffectPreset<5>{"Drum Room Lift", 1, {-2, 11, 248, 64, -3}},
        FactoryEffectPreset<5>{"Muted Percussion", 1, {-2, -16, 43, 90, 0}},
        FactoryEffectPreset<5>{"Bass Note Bloom", 1, {-5, 9, 275, 75, -1.5f}},
        FactoryEffectPreset<5>{"Parallel Sustain", 1, {0, 14, 380, 40, -2}}
    };
    EffectPresetAudition<6> sixControls;
    EffectPresetAudition<5> fiveControls;
    size_t index() const { return static_cast<size_t>(kind); }
    float value(size_t i, EffectControlValues values = {}) const { return values.get(controls[i]); }
    void gain(size_t i, const char* id, const char* name, float low, float high, float initial)
    {
        controls[i] = amount(id, name, low, high, 0.1f, initial, "dB");
    }
    void percent(size_t i, const char* id, const char* name, float initial)
    {
        controls[i] = amount(id, name, 0, 100, 1, initial, "%");
    }
    static float db(float decibels) { return juce::Decibels::decibelsToGain(decibels); }
    float pole(float hz) const { return static_cast<float>(-std::expm1(-6.283185307179586 * std::min<double>(hz, rate * 0.45) / rate)); }
    float response(float milliseconds) const { return static_cast<float>(-std::expm1(-1000.0 / (milliseconds * rate))); }
    static float follow(float& prior, float next, float weight)
    {
        prior += weight * (next - prior);
        return prior;
    }
    static float clip(float sample, float ceiling, float softness)
    {
        const auto magnitude = std::abs(sample);
        const auto knee = ceiling * (1 - softness * 0.66f);
        if (magnitude <= knee) return sample;
        const auto span = ceiling - knee;
        const auto result = span < 1e-6f ? ceiling : knee + span * std::tanh((magnitude - knee) / span);
        return std::copysign(result, sample);
    }
    static float shape(float sample, int voicing)
    {
        if (voicing == 1)
            return 0.84f * (std::tanh(sample + 0.18f) - std::tanh(0.18f));
        if (voicing == 2)
            return std::clamp(sample * 0.86f, -0.62f, 0.62f);
        return sample / std::sqrt(1 + sample * sample);
    }
    void limiterShape(juce::AudioBuffer<float>& audio)
    {
        const auto input = db(value(0)), ceiling = db(value(1)), hardness = value(2) * 0.01f, output = db(value(3));
        juce::dsp::AudioBlock<float> block(audio);
        for (int offset = 0; offset < audio.getNumSamples(); offset += capacity)
        {
            auto slice = block.getSubBlock(static_cast<size_t>(offset),
                static_cast<size_t>(std::min(capacity, audio.getNumSamples() - offset)));
            auto samples = oversampling.processSamplesUp(slice);
            for (size_t channel = 0; channel < samples.getNumChannels(); ++channel)
            {
                auto* data = samples.getChannelPointer(channel);
                for (size_t i = 0; i < samples.getNumSamples(); ++i)
                    data[i] = output * clip(data[i] * input, ceiling, hardness);
            }
            oversampling.processSamplesDown(slice);
        }
    }
    void saturateBands(juce::AudioBuffer<float>& audio, EffectControlValues values)
    {
        const auto low = pole(value(3, values)), high = pole(value(4, values)), mix = value(5, values) * 0.01f;
        const std::array drive {db(value(0, values)), db(value(1, values)), db(value(2, values))};
        const std::array trim {1.0f / std::sqrt(drive[0]), 1.0f / std::sqrt(drive[1]), 1.0f / std::sqrt(drive[2])};
        std::array<float, 3> peaks {};
        for (int channel = 0; channel < 2; ++channel)
        {
            auto* samples = audio.getWritePointer(channel);
            auto& filter = state[channel];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto dry = samples[i];
                const auto bottom = follow(filter[0], dry, low);
                const auto middle = follow(filter[1], dry, high);
                const std::array bands {bottom, middle - bottom, dry - middle};
                float wet = 0;
                for (size_t band = 0; band < bands.size(); ++band)
                {
                    const auto colored = shape(bands[band] * drive[band], 0) * trim[band];
                    peaks[band] = std::max(peaks[band], std::abs(colored));
                    wet += colored;
                }
                samples[i] = std::lerp(dry, wet, mix);
            }
        }
        showLevels(peaks);
    }
    void saturate(juce::AudioBuffer<float>& audio)
    {
        const auto drive = db(value(0)), tone = pole(value(1)), mix = value(2) * 0.01f, output = db(value(3));
        const auto voicing = mode->getIndex();
        const auto trim = 1.0f / std::sqrt(drive);
        const auto dc = pole(14);
        for (int channel = 0; channel < 2; ++channel)
        {
            auto* samples = audio.getWritePointer(channel);
            auto& filter = state[channel];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto wet = follow(filter[0], shape(samples[i] * drive, voicing) * trim, tone);
                samples[i] = output * std::lerp(samples[i], wet - follow(filter[1], wet, dc), mix);
            }
        }
    }
    void texture(juce::AudioBuffer<float>& audio, EffectControlValues values)
    {
        const auto wow = value(0, values) * 0.000065, flutter = value(1, values) * 0.000016;
        const auto steps = std::exp2(value(2, values) - 1);
        const auto cutoff = pole(value(3, values)), noise = db(value(4, values)), mix = value(5, values) * 0.01f;
        const auto length = static_cast<int>(drift[0].size());
        if (length == 0) return;
        constexpr double tau = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto delay = (0.010 + wow * std::sin(tau * phase) + flutter * std::sin(19 * tau * phase)) * rate;
            const auto position = write + length - delay;
            const auto floor = static_cast<int>(position);
            const auto frac = static_cast<float>(position - floor);
            for (int channel = 0; channel < 2; ++channel)
            {
                auto& sample = audio.getWritePointer(channel)[i];
                auto& buffer = drift[channel];
                buffer[write] = sample;
                const auto shifted = primed > delay ? std::lerp(buffer[floor % length], buffer[(floor + 1) % length], frac) : sample;
                random ^= random << 13;
                random ^= random >> 17;
                random ^= random << 5;
                const auto dust = (static_cast<float>(random >> 8) / 8388608.0f - 1) * noise;
                const auto wet = follow(state[channel][0], std::round(shifted * steps) / steps + dust, cutoff);
                sample = std::lerp(sample, wet, mix);
            }
            if (++write == length) write = 0;
            primed = std::min(primed + 1, length);
            phase += 0.47 / rate;
            if (phase >= 1) phase -= 1;
        }
    }
    void shapeTransients(juce::AudioBuffer<float>& audio, EffectControlValues values)
    {
        const auto attack = value(0, values), sustain = value(1, values), mix = value(3, values) * 0.01f, trim = db(value(4, values));
        const auto quickAttack = response(1.2f), bodyAttack = response(24), release = response(value(2, values));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        std::array<float, 3> peaks {};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            const auto transient = follow(fast, peak, peak > fast ? quickAttack : release);
            const auto body = follow(slow, peak, peak > slow ? bodyAttack : release);
            const auto onset = std::clamp((transient - body) / (transient + 0.001f), 0.0f, 1.0f);
            const auto gain = std::lerp(1.0f, db(attack * onset + sustain * (1 - onset) * std::min(1.0f, body * 8)), mix) * trim;
            left[i] *= gain;
            right[i] *= gain;
            peaks[0] = std::max(peaks[0], peak);
            peaks[1] = std::max(peaks[1], onset);
            peaks[2] = std::max(peaks[2], body);
        }
        showLevels(peaks);
    }
    void shelves(juce::AudioBuffer<float>& audio)
    {
        const auto lowBoost = pole(value(0)), lowCut = pole(value(0) * 1.7f);
        const auto airBoost = pole(value(3)), airCut = pole(value(3) * 0.72f);
        const auto bass = db(value(1)) - 1, bassSub = db(-value(2)) - 1;
        const auto air = db(value(4)) - 1, airSub = db(-value(5)) - 1, trim = db(value(6));
        for (int channel = 0; channel < 2; ++channel)
        {
            auto* data = audio.getWritePointer(channel);
            auto& memory = state[channel];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto sample = data[i];
                data[i] = trim * (sample + bass * follow(memory[0], sample, lowBoost) + bassSub * follow(memory[1], sample, lowCut) +
                    air * (sample - follow(memory[2], sample, airBoost)) + airSub * (sample - follow(memory[3], sample, airCut)));
            }
        }
    }
    void channelStrip(juce::AudioBuffer<float>& audio)
    {
        const auto input = db(value(0)), highPass = pole(value(1)), bass = pole(170), air = pole(6800);
        const auto lowGain = db(value(2)) - 1, highGain = db(value(3)) - 1, makeup = db(value(7));
        const auto threshold = db(value(4)), slope = 1.0f / value(5) - 1;
        const auto attack = response(10), release = response(value(6));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        std::array<float, 3> peaks {};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const std::array samples {left + i, right + i};
            for (size_t side = 0; side < samples.size(); ++side)
            {
                auto& sample = *samples[side];
                auto& filter = state[side];
                const auto adjusted = sample * input;
                const auto filtered = adjusted - follow(filter[0], adjusted, highPass);
                sample = filtered + lowGain * follow(filter[1], filtered, bass) +
                    highGain * (filtered - follow(filter[2], filtered, air));
            }
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            follow(detector, peak, peak > detector ? attack : release);
            const auto compression = std::pow(std::max(1.0f, detector / threshold), slope);
            left[i] *= compression * makeup;
            right[i] *= compression * makeup;
            peaks[0] = std::max(peaks[0], peak);
            peaks[1] = std::max(peaks[1], 1 - compression);
            peaks[2] = std::max(peaks[2], std::max(std::abs(left[i]), std::abs(right[i])));
        }
        showLevels(peaks);
    }
    void showLevels(const std::array<float, 3>& values)
    {
        for (size_t i = 0; i < values.size(); ++i)
            meters[i].store(std::max(values[i], meters[i].load(std::memory_order_relaxed) * 0.96f), std::memory_order_relaxed);
    }

    Kind kind;
    std::array<juce::AudioParameterFloat*, 8> controls {};
    juce::AudioParameterChoice* mode = nullptr;
    juce::dsp::Oversampling<float> oversampling {2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true};
    std::array<std::array<float, 4>, 2> state {};
    std::array<std::vector<float>, 2> drift;
    std::array<std::atomic<float>, 3> meters {};
    SignalEnvelope signal;
    double rate = 48000, phase = 0;
    int capacity = 1, write = 0, primed = 0;
    float fast = 0, slow = 0, detector = 0;
    uint32_t random = 0x297135a5u;
};
}
