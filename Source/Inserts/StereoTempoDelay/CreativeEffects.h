#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#if defined(UDAW_STUDIO_INSERT_STEREO_DELAY) || defined(UDAW_ENABLE_TESTS)
 #include "../../Shared/Ui/DetectorTimingPanel.h"
#endif
#include "../../Shared/Ui/NoteIcon.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <complex>
#include "../../Shared/Dsp/DynamicsDSP.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class CreativeEffect : public ParameterEffect
{
public:
    enum class Kind { equalizer, delay, deEsser, modulation, saturation };
    static constexpr std::array ids {"udaw.parametric-eq", "udaw.tempo-delay", "udaw.de-esser",
                                     "udaw.modulation-rack", "udaw.saturation"};
    static constexpr std::array names {"Parametric EQ", "Stereo Tempo Delay", "De-Esser", "Modulation Rack", "Tape and Tube Saturation"};
    static constexpr float minDelayMs = 10, maxDelayMs = 2000, delaySkew = 0.55f, maxFeedbackPercent = 90;
    static constexpr std::array delayDivisions {0.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25};

    static double delaySpacing(size_t division, double timeMs, double bpm)
    {
        return division == 0 ? timeMs * 0.001 : delayDivisions[division] * 60 / std::clamp(bpm, 30.0, 300.0);
    }

    static double delayDecay(double spacing, double feedback)
    {
        return spacing * (feedback > 0 ? 1 + std::log(0.001) / std::log(feedback) : 1.0);
    }

    static juce::PluginDescription description(size_t index)
    {
        return describe(ids[index], names[index], 200 + static_cast<int>(index));
    }

    explicit CreativeEffect(Kind effect) : kind(effect)
    {
        switch (kind)
        {
            case Kind::equalizer: configureEq(); break;
            case Kind::delay:
                mode = options("division", "Delay sync", {"Free", "Quarter note", "Dotted quarter", "Quarter triplet",
                    "Eighth note", "Dotted eighth", "Eighth triplet", "Sixteenth note"});
                time = amount("time", "Delay Time", minDelayMs, maxDelayMs, 1, 375, "ms", delaySkew);
                feedback = amount("feedback", "Feedback", 0, maxFeedbackPercent, 1, 30, "%");
                cutoff = amount("cutoff", "Repeat tone", 500, 19000, 1, 8000, "Hz", 0.55f);
                duck = amount("duck", "Ducking", 0, 100, 1, 0, "%");
                routing = options("routing", "Delay routing", {"Stereo", "Ping-pong"});
                mix = amount("mix", "Mix", 0, 100, 1, 25, "%");
                duckAttack = amount("duckAttack", "Duck attack", .1f, 200, .1f, attackMs, "ms", .4f);
                duckRelease = amount("duckRelease", "Duck release", 1, 2000, 1, releaseMs, "ms", .45f);
                break;
            case Kind::deEsser:
                cutoff = amount("focus", "Sibilance frequency", 2500, 12500, 1, 6500, "Hz", 0.65f);
                bandwidth = amount("q", "Bandwidth (Q)", 0.5f, 5.0f, 0.05f, 1.4f, "");
                threshold = amount("threshold", "Threshold", -60, 0, 0.1f, -25, "dB");
                depth = amount("reduction", "Maximum reduction", 0, 24, 0.1f, 9, "dB");
                release = amount("release", "Release", 10, 300, 1, 75, "ms", 0.65f);
                break;
            case Kind::modulation:
                mode = options("mode", "Mode", {"Chorus", "Tremolo", "Vibrato", "Rotary speaker"});
                time = amount("rate", "Rate", 0.05f, 12, 0.01f, 0.8f, "Hz", 0.5f);
                depth = amount("depth", "Depth", 0, 100, 1, 45, "%");
                width = amount("width", "Stereo width", 0, 100, 1, 70, "%");
                mix = amount("mix", "Mix", 0, 100, 1, 40, "%");
                break;
            case Kind::saturation:
                mode = options("mode", "Mode", {"Tape", "Tube"});
                depth = amount("drive", "Drive", 0, 30, 0.1f, 6, "dB");
                cutoff = amount("tone", "Tone", 1000, 20000, 1, 11500, "Hz", 0.55f);
                output = amount("output", "Output trim", -24, 12, 0.1f, 0, "dB");
                mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
                break;
        }
    }

    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(index()); }
    const juce::String getName() const override { return tr(names[index()]); }
    bool isTempoDelay() const { return kind == Kind::delay; }

    void getStateInformation(juce::MemoryBlock& result) override
    {
        if (!isTempoDelay()) return ParameterEffect::getStateInformation(result);
        // Keep factory patches compatible with earlier delay versions. The
        // extended payload is needed only when a timing setting changed.
        const auto attack = duckAttack->get(), recovery = duckRelease->get();
        const bool extended = attack != attackMs || recovery != releaseMs;
        juce::MemoryOutputStream out(result, false);
        out.writeInt(extended ? 2 : 1);
        for (int i = 0; i < quickCount; ++i) out.writeFloat(getParameters()[i]->getValue());
        if (extended)
        {
            out.writeFloat(duckAttack->convertTo0to1(attack));
            out.writeFloat(duckRelease->convertTo0to1(recovery));
        }
    }

    void setStateInformation(const void* data, int bytes) override
    {
        if (!isTempoDelay()) return ParameterEffect::setStateInformation(data, bytes);
        if (!data || bytes < 4) return;
        juce::MemoryInputStream in(data, static_cast<size_t>(bytes), false);
        const auto version = in.readInt();
        const auto count = version == 1 ? quickCount : delayCount;
        if ((version != 1 && version != 2) || in.getNumBytesRemaining() != static_cast<int64_t>(count * sizeof(float))) return;
        std::array<float, delayCount> normalized {};
        normalized[quickCount] = duckAttack->convertTo0to1(attackMs);
        normalized[quickCount + 1] = duckRelease->convertTo0to1(releaseMs);
        for (int i = 0; i < count; ++i)
        {
            const auto value = in.readFloat();
            if (!std::isfinite(value)) return;
            normalized[static_cast<size_t>(i)] = std::clamp(value, 0.f, 1.f);
        }
        audition.stop();
        for (int i = 0; i < delayCount; ++i)
            getParameters()[i]->setValueNotifyingHost(normalized[static_cast<size_t>(i)]);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        if (kind == Kind::delay || kind == Kind::modulation)
            line.prepare(static_cast<size_t>(std::ceil(rate * (kind == Kind::delay ? 3.01 : 0.051))) + 2);
        reset();
    }

    void reset() override
    {
        line.reset();
        filters = {};
        colour = previous = dc = {};
        phase = delayFrames = 0;
        envelope = gain = 0;
        previousMode = -1;
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        switch (kind)
        {
            case Kind::equalizer: equalize(audio); break;
            case Kind::delay: echo(audio); break;
            case Kind::deEsser: deEss(audio); break;
            case Kind::modulation: modulate(audio); break;
            case Kind::saturation: saturate(audio); break;
        }
    }

    double getTailLengthSeconds() const override { return tailAtTempo(lastBpm.load(std::memory_order_relaxed)); }
    double tailAtTempo(double tempo, double limit = 30.0) const
    {
        if (kind == Kind::modulation) return mix->get() > 0 && mode->getIndex() != 1 ? 0.05 : 0;
        if (kind != Kind::delay || mix->get() == 0) return 0;
        return std::min(limit, delayDecay(echoSeconds(tempo), feedback->get() / 100.0));
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        constexpr std::array details {"Sweep and shape five bands with separate low and high cuts.",
            "Create synced, stereo, or ping-pong repeats.", "Reduce harsh sibilance in a frequency band.",
            "Choose chorus, tremolo, vibrato, or rotary speaker.", "Shape harmonics with tape or tube drive."};
        if (!isTempoDelay())
            return new EffectEditor(*this, names[index()], details[index()], nullptr, {}, makeGraph());
        auto draft = std::make_shared<DelayDraft>(*this);
        auto graph = makeGraph();
        [[maybe_unused]] auto& quick = *graph;
        auto* editor = new EffectEditor(*this, names[index()], details[index()], "Tap tempo",
                                        [this, draft] { tapTempo(*draft); }, std::move(graph), 112, 525,
                                        [](const auto& control) { return control.getParameterIndex() < quickCount; });
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*mode, drawDivision);
        editor->setChoiceIcon(*routing, drawRouting);
        editor->setActionIcon(drawTap);
        addEffectPresets(editor, *this, "Stereo Tempo Delay presets", factory, factoryGroups, audition, draft);
       #if defined(UDAW_STUDIO_INSERT_STEREO_DELAY) || defined(UDAW_ENABLE_TESTS)
        auto timing = std::make_shared<DetectorTimingPanel>(draft->parameter(*duckAttack),
                                                           draft->parameter(*duckRelease), tr("Ducking"), draft);
        DetectorTimingPanel::install(*editor, quick, std::move(timing));
       #endif
        return editor;
    }

private:
    static void drawDivision(juce::Graphics& g, int division)
    {
        if (division == 0)
        {
            juce::Path wave;
            wave.startNewSubPath(-11, 1);
            wave.cubicTo(-4, -14, 3, 13, 11, -2);
            g.strokePath(wave, juce::PathStrokeType(1.8f));
            return;
        }
        const bool dotted = division == 2 || division == 5;
        const bool triplet = division == 3 || division == 6;
        const int flags = division == 7 ? 2 : division >= 4 ? 1 : 0;
        instrumentPanel::drawNoteIcon(g, flags, dotted, triplet);
    }

    static void drawRouting(juce::Graphics& g, int route)
    {
        for (const float y : {-5.f, 5.f})
        {
            const float direction = route == 1 && y > 0 ? -1.f : 1.f;
            g.drawArrow({-10 * direction, y, 10 * direction, y}, 1.6f, 6, 5);
        }
    }

    static void drawTap(juce::Graphics& g, int)
    {
        juce::Path metronome;
        metronome.startNewSubPath(-8, 9);
        metronome.lineTo(-3, -10);
        metronome.lineTo(0, -10);
        metronome.lineTo(5, 9);
        metronome.closeSubPath();
        g.strokePath(metronome, juce::PathStrokeType(1.4f));
        g.drawLine(-2, 6, 9, -9, 1.6f);
        g.fillEllipse(4, -6, 4, 4);
    }

    static constexpr std::array factoryGroups {"Free time", "Beat sync"};
    static constexpr int quickCount = 7, delayCount = quickCount + 2;
    static constexpr float attackMs = 4, releaseMs = 110;
    static constexpr std::array factory {
        FactoryEffectPreset<delayCount>{"Desk Slap", 0, {0, 95, 19, 5700, 10, 0, 21, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Long Return", 0, {0, 485, 46, 3900, 25, 0, 32, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Dotted Crossfeed", 1, {5, 375, 42, 4800, 12, 1, 32, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Quarter Bounce", 1, {1, 375, 34, 6500, 16, 1, 28, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Near Double", 0, {0, 37, 7, 11800, 0, 0, 19, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Dark Pocket", 0, {0, 208, 29, 2450, 18, 1, 32, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Long Ducking Echo", 0, {0, 670, 47, 5300, 72, 0, 39, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Dotted Eighth Trail", 1, {5, 375, 41, 7100, 28, 1, 35, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Triplet Answer", 1, {6, 375, 27, 9300, 19, 0, 28, attackMs, releaseMs}},
        FactoryEffectPreset<delayCount>{"Sixteenth Flutter", 1, {7, 375, 36, 11000, 5, 1, 31, attackMs, releaseMs}}
    };
    using DelayDraft = PluginParameterDraft<std::array<float, delayCount>>;
    EffectPresetAudition<delayCount> audition;
    std::unique_ptr<PluginGraph> makeGraph()
    {
        constexpr std::array captions {"Frequency response", "Echo spacing and decay", "Sibilance band",
                                       "Modulation cycle", "Saturation curve"};
        return std::make_unique<PluginGraph>(captions[index()], [this](const PluginGraph::Plot& plot) {
            constexpr double previewRate = 48000;
            switch (kind)
            {
                case Kind::equalizer:
                {
                    const std::array identity {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
                    std::array<std::array<double, 6>, 7> stages;
                    stages[0] = lowCut->get() > 0 ? Coefficients::makeHighPass(previewRate, lowCut->get()) : identity;
                    stages[1] = highCut->get() < 22000 ? Coefficients::makeLowPass(previewRate, highCut->get()) : identity;
                    for (size_t i = 0; i < bands.size(); ++i)
                        stages[i + 2] = eqBandCoefficients(i, previewRate);
                    plot.curve([&](float x) {
                        const auto z = std::polar(1.0, -juce::MathConstants<double>::twoPi * PluginGraph::Plot::frequency(x) / previewRate);
                        double magnitude = 1;
                        for (const auto& [b0, b1, b2, a0, a1, a2] : stages)
                            magnitude *= std::abs((b0 + b1 * z + b2 * z * z) / (a0 + a1 * z + a2 * z * z));
                        return 0.5f + static_cast<float>(std::log10(std::max(1.0e-8, magnitude)) * 20 / 48);
                    });
                    break;
                }
                case Kind::delay:
                {
                    const auto preview = audition.displayValues();
                    const EffectControlValues values {preview ? preview->data() : nullptr};
                    const auto spacing = echoSeconds(lastBpm.load(std::memory_order_relaxed), values);
                    plot.bar(0, 1 - values.get(mix) * 0.01f, secondary);
                    for (int tap = 1; tap <= 12 && tap * spacing < 3; ++tap)
                        plot.bar(static_cast<float>(tap * spacing / 3), values.get(mix) * 0.01f * std::pow(values.get(feedback) * 0.01f, static_cast<float>(tap - 1)),
                                 values.get(routing) == 1 && tap % 2 == 0 ? juce::Colour(0xffe99852) : accent);
                    break;
                }
                case Kind::deEsser:
                {
                    const auto focus = cutoff->get();
                    const auto q = bandwidth->get();
                    const auto maximum = depth->get() / 24;
                    plot.curve([&](float x) {
                        const auto ratio = PluginGraph::Plot::frequency(x) / focus;
                        const auto distance = q * (ratio - 1 / ratio);
                        return 0.88f - 0.78f * maximum / (1 + distance * distance);
                    });
                    plot.marker(PluginGraph::Plot::frequencyPosition(focus), 0.88f - 0.78f * maximum);
                    break;
                }
                case Kind::modulation:
                {
                    const auto spread = width->get() * juce::MathConstants<float>::pi / 100;
                    const auto amount = depth->get() * mix->get() * 0.000045f;
                    for (const auto right : {false, true})
                        plot.curve([&](float x) {
                            return 0.5f + amount * std::sin(juce::MathConstants<float>::twoPi * time->get() * x + (right ? spread : 0));
                        }, right ? juce::Colour(0xffe99852) : accent);
                    break;
                }
                case Kind::saturation:
                {
                    const auto gain = juce::Decibels::decibelsToGain(depth->get());
                    const auto wet = mix->get() * 0.01f;
                    plot.curve([](float x) { return x; }, secondary);
                    plot.curve([&](float x) {
                        const auto input = 2 * x - 1;
                        return 0.5f + 0.5f * std::lerp(input, saturationShape(input * gain, mode->getIndex() == 1) / std::sqrt(gain), wet);
                    });
                    break;
                }
            }
        });
    }

    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Coefficients = juce::dsp::IIR::ArrayCoefficients<double>;

    struct Biquad
    {
        float sample(float in, size_t side)
        {
            auto& [a, b] = memory[side];
            const auto out = coefficients[0] * in + a;
            a = coefficients[1] * in - coefficients[4] * out + b;
            b = coefficients[2] * in - coefficients[5] * out;
            return static_cast<float>(out);
        }

        void set(std::array<double, 6> next)
        {
            const auto scale = next[3];
            for (auto& value : next) value /= scale;
            coefficients = next;
        }

        std::array<double, 6> coefficients {1, 0, 0, 1, 0, 0};
        std::array<std::array<double, 2>, 2> memory {};
    };

    struct DelayLine
    {
        void prepare(size_t count) { for (auto& side : samples) side.resize(count); }
        void reset() { cursor = ready = 0; }
        float tap(size_t side, double delay) const
        {
            delay = std::clamp(delay, 1.0, static_cast<double>(samples[side].size() - 2));
            const auto length = samples[side].size();
            const auto whole = static_cast<size_t>(delay);
            if (ready < whole) return 0;
            const auto index = (cursor + length - whole) % length;
            return std::lerp(samples[side][index], ready > whole ? samples[side][(index + length - 1) % length] : 0.0f,
                             static_cast<float>(delay - whole));
        }
        void push(float left, float right)
        {
            samples[0][cursor] = left;
            samples[1][cursor] = right;
            if (++cursor == samples[0].size()) cursor = 0;
            ready = std::min(ready + 1, samples[0].size());
        }
        std::array<std::vector<float>, 2> samples;
        size_t cursor = 0, ready = 0;
    };

    size_t index() const { return static_cast<size_t>(kind); }
    double frequency(float value) const { return std::clamp<double>(value, 10, rate * 0.46); }
    float lowPass(double hz) const
    {
        return static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi * frequency(static_cast<float>(hz)) / rate));
    }

    void configureEq()
    {
        lowCut = amount("low-cut", "Low cut", 0, 1200, 1, 0, "Hz", 0.5f);
        highCut = amount("high-cut", "High cut", 2500, 22000, 1, 22000, "Hz", 0.6f);
        constexpr std::array initial {120, 250, 1000, 4000, 9000};
        constexpr std::array frequencyNames {"Low shelf frequency", "Low-mid frequency", "Mid frequency",
                                             "High-mid frequency", "High shelf frequency"};
        constexpr std::array gainNames {"Low shelf gain", "Low-mid gain", "Mid gain", "High-mid gain", "High shelf gain"};
        constexpr std::array qNames {"Low-mid Q", "Mid Q", "High-mid Q"};
        for (size_t band = 0; band < bands.size(); ++band)
        {
            const auto prefix = "band-" + juce::String(band);
            bands[band].frequency = amount(prefix + "-frequency", frequencyNames[band], 20, 20000, 1,
                                           static_cast<float>(initial[band]), "Hz", 0.35f);
            bands[band].gain = amount(prefix + "-gain", gainNames[band], -18, 18, 0.1f, 0, "dB");
            if (band > 0 && band < bands.size() - 1)
                bands[band].q = amount(prefix + "-q", qNames[band - 1], 0.25f, 12, 0.05f, 1, "", 0.5f);
        }
    }

    void equalize(juce::AudioBuffer<float>& audio)
    {
        const auto apply = [&](Biquad& filter, const auto& coefficients) {
            filter.set(coefficients);
            for (size_t side = 0; side < 2; ++side)
            {
                auto* samples = audio.getWritePointer(static_cast<int>(side));
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    samples[i] = filter.sample(samples[i], side);
            }
        };
        if (lowCut->get() > 0) apply(filters[0], Coefficients::makeHighPass(rate, frequency(lowCut->get())));
        else filters[0] = {};
        if (highCut->get() < 22000) apply(filters[1], Coefficients::makeLowPass(rate, frequency(highCut->get())));
        else filters[1] = {};
        for (size_t i = 0; i < bands.size(); ++i)
        {
            const auto& band = bands[i];
            const auto db = band.gain->get();
            if (db == 0)
            {
                filters[i + 2] = {};
                continue;
            }
            apply(filters[i + 2], eqBandCoefficients(i, rate));
        }
    }

    std::array<double, 6> eqBandCoefficients(size_t i, double sampleRate) const
    {
        const auto& band = bands[i];
        const auto hz = std::clamp<double>(band.frequency->get(), 10, sampleRate * 0.46);
        const auto scale = juce::Decibels::decibelsToGain(static_cast<double>(band.gain->get()));
        if (i == 0) return Coefficients::makeLowShelf(sampleRate, hz, 0.707, scale);
        if (i + 1 == bands.size()) return Coefficients::makeHighShelf(sampleRate, hz, 0.707, scale);
        return Coefficients::makePeakFilter(sampleRate, hz, static_cast<double>(band.q->get()), scale);
    }

    void deEss(juce::AudioBuffer<float>& audio)
    {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        auto& filter = filters[0];
        filter.set(Coefficients::makeBandPass(rate, frequency(cutoff->get()), static_cast<double>(bandwidth->get())));
        const auto limit = juce::Decibels::decibelsToGain(threshold->get());
        const auto minimum = juce::Decibels::decibelsToGain(-depth->get());
        const auto a = DynamicsProcessorState::coefficient(1.5f, rate);
        const auto r = DynamicsProcessorState::coefficient(release->get(), rate);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto l = filter.sample(left[i], 0);
            const auto rightBand = filter.sample(right[i], 1);
            const auto peak = std::max(std::abs(l), std::abs(rightBand));
            envelope = peak + (peak > envelope ? a : r) * (envelope - peak);
            const auto wanted = envelope > limit ? std::max(minimum, std::sqrt(limit / envelope)) : 1.0f;
            const auto target = wanted - 1;
            gain = target + (target < gain ? a : r) * (gain - target);
            left[i] += gain * l;
            right[i] += gain * rightBand;
        }
    }

    double echoSeconds(double bpm, EffectControlValues values = {}) const
    {
        return delaySpacing(static_cast<size_t>(values.get(mode)), values.get(time), bpm);
    }

    void tapTempo(DelayDraft& draft)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto interval = now - lastTap;
        lastTap = now;
        if (interval < 10 || interval > 2000) return;
        tapInterval = tapInterval > 0 && std::abs(tapInterval - interval) < 0.25 * interval
            ? 0.65 * tapInterval + 0.35 * interval : interval;
        const auto set = [](juce::RangedAudioParameter& value, float actual) {
            value.beginChangeGesture();
            value.setValueNotifyingHost(value.convertTo0to1(actual));
            value.endChangeGesture();
        };
        set(draft.parameter(*mode), 0);
        set(draft.parameter(*time), static_cast<float>(tapInterval));
    }

    void echo(juce::AudioBuffer<float>& audio)
    {
        const auto host = getPlayHead();
        const auto position = host ? host->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const auto bpm = position ? position->getBpm().orFallback(120.0) : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const auto values = audition.playback(*this);
        const auto desired = echoSeconds(bpm, values) * rate;
        if (delayFrames == 0) delayFrames = desired;
        const auto glide = 1 - DynamicsProcessorState::coefficient(35, rate);
        const auto colourSpeed = lowPass(values.get(cutoff));
        const auto level = values.get(mix) * 0.01f;
        const auto regen = values.get(feedback) * 0.01f;
        const auto ducking = values.get(duck) * 0.12f;
        const auto attack = DynamicsProcessorState::coefficient(values.get(duckAttack), rate);
        const auto release = DynamicsProcessorState::coefficient(values.get(duckRelease), rate);
        const auto ping = values.get(routing) == 1;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            delayFrames += glide * (desired - delayFrames);
            const auto l = left[i], r = right[i];
            for (size_t side = 0; side < 2; ++side)
                colour[side] += colourSpeed * (line.tap(side, delayFrames) - colour[side]);
            const auto peak = std::max(std::abs(l), std::abs(r));
            envelope = peak + (peak > envelope ? attack : release) * (envelope - peak);
            if (ping) line.push((l + r) * 0.5f + regen * colour[1], regen * colour[0]);
            else line.push(l + regen * colour[0], r + regen * colour[1]);
            const auto wet = level / (1 + ducking * envelope);
            left[i] = (1 - level) * l + wet * colour[0];
            right[i] = (1 - level) * r + wet * colour[1];
        }
    }

    void modulate(juce::AudioBuffer<float>& audio)
    {
        const auto effect = mode->getIndex();
        if (previousMode != effect)
        {
            line.reset();
            colour = {};
            previousMode = effect;
        }
        const auto spread = width->get() * juce::MathConstants<double>::pi / 100;
        const auto depthValue = depth->get() * 0.01f;
        const auto wet = mix->get() * 0.01f;
        const auto step = juce::MathConstants<double>::twoPi * time->get() / rate;
        const auto crossover = lowPass(780);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const std::array dry {left[i], right[i]};
            std::array<float, 2> result;
            for (size_t side = 0; side < 2; ++side)
            {
                const auto wave = static_cast<float>(std::sin(phase + side * spread));
                if (effect == 1)
                    result[side] = dry[side] * (1 - depthValue * (0.5f - 0.5f * wave));
                else
                {
                    const auto seconds = effect == 0 ? 0.017 + 0.007 * depthValue * wave
                        : effect == 2 ? 0.006 + 0.0045 * depthValue * wave : 0.005 + 0.0025 * depthValue * wave;
                    result[side] = line.tap(side, seconds * rate);
                    if (effect == 3)
                    {
                        colour[side] += crossover * (result[side] - colour[side]);
                        const auto rotor = 1.0f - 0.55f * depthValue * (1 - wave);
                        const auto drum = 1.0f - 0.2f * depthValue * (1 + wave);
                        result[side] = colour[side] * drum + (result[side] - colour[side]) * rotor;
                    }
                }
            }
            line.push(dry[0], dry[1]);
            left[i] = std::lerp(dry[0], result[0], wet);
            right[i] = std::lerp(dry[1], result[1], wet);
            phase += step;
            if (phase >= juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
    }

    static float saturationShape(float value, bool tube)
    {
        return tube ? std::tanh(value + 0.18f) - std::tanh(0.18f) : value / std::sqrt(1 + value * value);
    }

    void saturate(juce::AudioBuffer<float>& audio)
    {
        const auto tube = mode->getIndex() == 1;
        const auto drive = juce::Decibels::decibelsToGain(depth->get());
        const auto trim = juce::Decibels::decibelsToGain(output->get());
        const auto wet = mix->get() * 0.01f;
        const auto smooth = lowPass(cutoff->get());
        const auto dcSpeed = lowPass(12);
        const auto normalization = 1 / std::sqrt(drive);
        const auto clip = [&](float in) { return saturationShape(drive * in, tube); };
        for (size_t side = 0; side < 2; ++side)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(side));
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto dry = samples[i];
                const auto shaped = 0.5f * (clip((previous[side] + dry) * 0.5f) + clip(dry)) * normalization;
                previous[side] = dry;
                dc[side] += dcSpeed * (shaped - dc[side]);
                colour[side] += smooth * (shaped - dc[side] - colour[side]);
                samples[i] = trim * std::lerp(dry, colour[side], wet);
            }
        }
    }

    struct EqBand { Float *frequency = nullptr, *gain = nullptr, *q = nullptr; };
    const Kind kind;
    Float *time = nullptr, *mix = nullptr, *feedback = nullptr, *cutoff = nullptr, *duck = nullptr;
    Float *duckAttack = nullptr, *duckRelease = nullptr;
    Float *bandwidth = nullptr, *threshold = nullptr, *depth = nullptr, *release = nullptr;
    Float *width = nullptr, *output = nullptr, *lowCut = nullptr, *highCut = nullptr;
    Choice *mode = nullptr, *routing = nullptr;
    std::array<EqBand, 5> bands;
    std::array<Biquad, 7> filters;
    DelayLine line;
    std::array<float, 2> colour {}, previous {}, dc {};
    double rate = 48000, phase = 0, delayFrames = 0;
    double lastTap = 0, tapInterval = 0;
    std::atomic<double> lastBpm {120};
    float envelope = 0, gain = 0;
    int previousMode = -1;
};
}
