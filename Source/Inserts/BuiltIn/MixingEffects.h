#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginGraph.h"
#include "../../Shared/Dsp/DynamicsDSP.h"
#include <juce_dsp/juce_dsp.h>
#include <numbers>

namespace studio
{
class MixingEffect final : public ParameterEffect
{
public:
    enum class Kind { dynamicEq, tempoDucker, vintageSpace, volumePattern, masterFinish, studioRoom, spectralTamer, mixEnhancer };
    static constexpr std::array ids {"udaw.dynamic-eq", "udaw.tempo-ducker", "udaw.vintage-space", "udaw.volume-pattern",
                                     "udaw.master-finish", "udaw.studio-room", "udaw.spectral-tamer", "udaw.mix-enhancer"};
    static constexpr std::array names {"Dynamic EQ", "Tempo Ducker", "Vintage Space", "Volume Pattern",
                                       "Master Finish", "Studio Room", "Spectral Tamer", "Mix Enhancer"};

    static juce::PluginDescription description(size_t index)
    {
        return describe(ids[index], names[index], 300 + static_cast<int>(index));
    }

    explicit MixingEffect(Kind type) : kind(type)
    {
        switch (kind)
        {
            case Kind::dynamicEq:
                configureDynamicEq();
                break;
            case Kind::tempoDucker:
            case Kind::volumePattern:
                mode = options("division", "Cycle length", {"Half beat", "One beat", "Two beats", "Four beats"}, 1);
                mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
                offset = amount("offset", "Phase offset", 0, 100, 1, 0, "%");
                if (kind == Kind::tempoDucker)
                {
                    shape = options("shape", "Recovery curve", {"Smooth", "Quick", "Late", "Straight"});
                    time = amount("time", "Recovery", 5, 100, 1, 65, "%");
                    depth = amount("depth", "Depth", 0, 100, 1, 85, "%");
                }
                else
                {
                    time = amount("smooth", "Smoothing", 2, 110, 1, 12, "ms");
                    for (size_t step = 0; step < steps.size(); ++step)
                    {
                        const auto number = juce::String(static_cast<int>(step + 1));
                        steps[step] = amount("step-" + number, trf("Step {0} level", {number}), 0, 100, 1, step % 2 == 0 ? 100.0f : 55.0f, "%");
                    }
                }
                break;
            case Kind::vintageSpace:
            case Kind::studioRoom:
                configureSpace();
                break;
            case Kind::masterFinish:
                drive = amount("drive", "Input gain", -12, 21, 0.1f, 3, "dB");
                depth = amount("compression", "Bus compression", 0, 100, 1, 20, "%");
                tone = amount("tilt", "Tonal tilt", -9, 9, 0.1f, 0, "dB");
                ceiling = amount("ceiling", "Output ceiling", -12, 0, 0.1f, -1, "dB");
                time = amount("release", "Release", 15, 500, 1, 70, "ms", 0.55f);
                break;
            case Kind::spectralTamer:
                low = amount("low", "Focus low", 30, 12000, 1, 900, "Hz", 0.45f);
                high = amount("high", "Focus high", 80, 20000, 1, 8500, "Hz", 0.45f);
                threshold = amount("threshold", "Threshold", -65, 0, 0.1f, -30, "dB");
                depth = amount("reduction", "Maximum reduction", 0, 25, 0.1f, 10, "dB");
                time = amount("release", "Release", 10, 240, 1, 80, "ms");
                mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
                break;
            case Kind::mixEnhancer:
                shape = options("character", "Character", {"Warm", "Clear", "Punchy", "Even"});
                mix = amount("mix", "Amount", 0, 100, 1, 30, "%");
                drive = amount("trim", "Output trim", -12, 6, 0.1f, 0, "dB");
                break;
        }
    }

    void fillInPluginDescription(juce::PluginDescription& value) const override { value = description(index()); }
    const juce::String getName() const override { return tr(names[index()]); }
    juce::AudioProcessorEditor* createEditor() override
    {
        constexpr std::array descriptions {"Shape peaks or dips in three frequency bands.",
            "Duck against the project beat with a timed recovery curve.", "Shape a modulated hall, chamber, or plate.",
            "Draw a repeating volume rhythm with eight smoothed steps.",
            "Apply tonal balance, linked compression, and a look-ahead sample-peak ceiling.",
            "Control early reflections and the decay of a stereo room.",
            "Tame loud frequency bins within a chosen part of the spectrum.",
            "Blend a stereo three-band compressor with the dry signal."};
        return new EffectEditor(*this, names[index()], descriptions[index()], nullptr, {}, makeGraph());
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        if (kind == Kind::masterFinish)
        {
            const auto frames = std::max(1, juce::roundToInt(rate * 0.003));
            limiter.resize(static_cast<size_t>(frames + 1));
            peaks.resize(limiter.size());
            setLatencySamples(frames);
        }
        if (kind == Kind::vintageSpace || kind == Kind::studioRoom)
        {
            predelay.prepare(rate * 0.29);
            for (auto& tap : space) tap.prepare(rate * 0.21);
        }
        if (kind == Kind::spectralTamer)
        {
            spectrum = std::make_unique<Spectrum>();
            setLatencySamples(Spectrum::size);
        }
        reset();
    }

    void reset() override
    {
        filterMemory = {};
        bandEnvelope = {};
        gain = 1;
        quarter = phase = 0;
        limitPosition = limitReady = 0;
        nextPeak = peakCount = 0;
        limitTime = 0;
        predelay.reset();
        for (auto& tap : space) tap.reset();
        reflections = {};
        if (spectrum) spectrum->reset();
    }

    double getTailLengthSeconds() const override
    {
        if (kind == Kind::vintageSpace || kind == Kind::studioRoom)
            return mix->get() == 0 ? 0 : time->get() + offset->get() * 0.001 + 0.15;
        return 0;
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        switch (kind)
        {
            case Kind::dynamicEq: equalize(audio); break;
            case Kind::tempoDucker: case Kind::volumePattern: shapeVolume(audio); break;
            case Kind::vintageSpace: case Kind::studioRoom: reverberate(audio); break;
            case Kind::masterFinish: finish(audio); break;
            case Kind::spectralTamer: tameSpectrum(audio); break;
            case Kind::mixEnhancer: enhance(audio); break;
        }
    }

private:
    std::unique_ptr<PluginGraph> makeGraph()
    {
        constexpr std::array captions {"Dynamic EQ range", "Ducking envelope", "Decay preview", "Step pattern",
                                       "Input and output levels", "Early reflections and decay", "Spectrum focus", "Three-band character"};
        return std::make_unique<PluginGraph>(captions[index()], [this](const auto& plot) {
            switch (kind)
            {
                case Kind::dynamicEq:
                    plot.curve([&](float x) {
                        float response = 0;
                        for (size_t i = 0; i < bandFrequencies.size(); ++i)
                        {
                            const auto ratio = PluginGraph::Plot::frequency(x) / bandFrequencies[i]->get();
                            const auto distance = 1.25f * (ratio - 1 / ratio);
                            response += bandDepths[i]->get() / (1 + distance * distance);
                        }
                        return 0.5f + response / 48;
                    });
                    break;
                case Kind::tempoDucker:
                case Kind::volumePattern:
                    plot.curve([&](float x) {
                        const auto position = x + percent(offset);
                        const auto phase = position - std::floor(position);
                        const auto value = kind == Kind::tempoDucker ? duckGain(phase, percent(time), percent(depth), shape->getIndex())
                            : percent(steps[std::min(steps.size() - 1, static_cast<size_t>(phase * steps.size()))]);
                        return std::lerp(1.0f, value, percent(mix));
                    });
                    break;
                case Kind::vintageSpace:
                case Kind::studioRoom:
                {
                    const auto wet = percent(mix);
                    const auto delay = offset->get() / 2000;
                    plot.bar(0, 1 - wet, secondary);
                    if (kind == Kind::studioRoom)
                    {
                        plot.bar(delay + 0.025f, wet * percent(depth) * 0.60f);
                        plot.bar(delay + 0.065f, wet * percent(depth) * 0.32f);
                    }
                    plot.curve([&](float x) { return x < delay ? 0.0f : wet * std::exp(-12 * (x - delay) / time->get()); });
                    break;
                }
                case Kind::masterFinish:
                    plot.curve([](float x) { return x; }, secondary);
                    plot.curve([&](float x) {
                        auto input = x * 72 - 60 + drive->get();
                        input -= std::max(0.0f, input + 16) * percent(depth) * 0.75f;
                        return (std::min(input, ceiling->get()) + 60) / 72;
                    });
                    break;
                case Kind::spectralTamer:
                {
                    const auto lo = PluginGraph::Plot::frequencyPosition(low->get());
                    const auto hi = PluginGraph::Plot::frequencyPosition(high->get());
                    const auto from = std::min(lo, hi), to = std::max(lo, hi);
                    plot.band(from, to);
                    plot.curve([&](float x) { return x < from || x > to ? 0.9f : 0.9f - 0.8f * depth->get() / 25 * percent(mix); });
                    break;
                }
                case Kind::mixEnhancer:
                {
                    const auto& colour = characters[static_cast<size_t>(shape->getIndex())];
                    const std::array accents {juce::Colour(0xffd59758), juce::Colour(0xff4bc8ab), juce::Colour(0xff6dace4)};
                    for (size_t i = 0; i < colour.size(); ++i)
                        plot.bar(0.18f + 0.32f * static_cast<float>(i), std::lerp(1.0f, colour[i], percent(mix)) / 1.8f, accents[i], 32);
                    break;
                }
            }
        });
    }

    static float duckGain(float phase, float restore, float amount, int curvature)
    {
        auto recover = std::min(1.0f, phase / restore);
        if (curvature == 0) recover *= recover * (3 - 2 * recover);
        if (curvature == 1) recover = 1 - (1 - recover) * (1 - recover);
        if (curvature == 2) recover *= recover;
        return 1 - amount * (1 - recover);
    }

    static constexpr std::array characters {std::array{1.4f, 1.05f, 0.90f}, std::array{0.95f, 1.12f, 1.50f},
                                            std::array{1.36f, 1.32f, 1.11f}, std::array{1.18f, 1.18f, 1.18f}};
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Stereo = std::array<float, 2>;
    static constexpr auto circle = 2.0 * std::numbers::pi;

    struct Delay
    {
        void prepare(double size) { samples.resize(static_cast<size_t>(std::ceil(size)) + 2); }
        void reset() { cursor = ready = 0; }
        Stereo tap(double delay) const
        {
            const auto whole = static_cast<size_t>(delay);
            if (whole >= ready || samples.empty()) return {};
            const auto size = samples.size();
            const auto index = (cursor + size - 1 - whole) % size;
            const auto& first = samples[index];
            const auto other = whole + 1 < ready ? samples[(index + size - 1) % size] : Stereo{};
            const auto weight = static_cast<float>(delay - whole);
            return {std::lerp(first[0], other[0], weight), std::lerp(first[1], other[1], weight)};
        }
        void push(Stereo signal)
        {
            samples[cursor] = signal;
            if (++cursor == samples.size()) cursor = 0;
            ready = std::min(ready + 1, samples.size());
        }
        std::vector<Stereo> samples;
        size_t cursor = 0, ready = 0;
    };

    struct Spectrum
    {
        static constexpr int size = 1024, hop = size / 4;
        static constexpr size_t bins = size / 2 + 1;
        juce::dsp::FFT transform {10};
        std::array<std::array<float, size>, 2> input {}, output {};
        std::array<std::array<float, size * 2>, 2> buffers {};
        std::array<float, bins> reductions {};
        std::array<float, size> window;
        int cursor = 0, next = hop;

        Spectrum()
        {
            for (size_t i = 0; i < window.size(); ++i)
                window[i] = static_cast<float>(std::sqrt(0.25 * (1.0 - std::cos(circle * i / size))));
        }
        void reset()
        {
            input = output = {};
            reductions.fill(1);
            cursor = 0;
            next = hop;
        }
    };

    size_t index() const { return static_cast<size_t>(kind); }
    float pole(float hz) const
    {
        return static_cast<float>(1.0 - std::exp(-circle * std::clamp<double>(hz, 12, rate * 0.45) / rate));
    }
    static float db(float decibels) { return juce::Decibels::decibelsToGain(decibels); }
    static float percent(const Float* value) { return value->get() * 0.01f; }

    void configureDynamicEq()
    {
        mode = options("placement", "Band routing", {"Stereo", "Mid", "Side", "Left", "Right"});
        threshold = amount("threshold", "Threshold", -60, 0, 0.1f, -24, "dB");
        time = amount("release", "Release", 10, 500, 1, 85, "ms", 0.55f);
        constexpr std::array frequencies {"Low-mid frequency", "Mid frequency", "High-mid frequency"};
        constexpr std::array initial {220.0f, 1300.0f, 5500.0f};
        constexpr std::array reductions {"Low-mid dynamic gain", "Mid dynamic gain", "High-mid dynamic gain"};
        for (size_t band = 0; band < bandFrequencies.size(); ++band)
        {
            const auto number = juce::String(static_cast<int>(band));
            bandFrequencies[band] = amount("band-" + number, frequencies[band], 45, 16000, 1, initial[band], "Hz", 0.48f);
            bandDepths[band] = amount("depth-" + number, reductions[band], -20, 16, 0.1f, band == 1 ? -6.0f : 0.0f, "dB");
        }
    }

    void equalize(juce::AudioBuffer<float>& audio)
    {
        const auto route = mode->getIndex();
        if (route != previousRoute)
        {
            previousRoute = route;
            filterMemory = {};
            bandEnvelope = {};
        }
        const auto limit = db(threshold->get());
        const auto attack = DynamicsProcessorState::coefficient(3, rate);
        const auto release = DynamicsProcessorState::coefficient(time->get(), rate);
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (size_t band = 0; band < bandFrequencies.size(); ++band)
        {
            const auto maximum = db(bandDepths[band]->get()) - 1;
            if (maximum == 0) continue;
            const auto tuning = static_cast<float>(std::tan(std::numbers::pi *
                std::min<double>(bandFrequencies[band]->get(), rate * 0.45) / rate));
            constexpr auto resonance = 0.8f;
            const auto a = 1.0f / (1.0f + tuning * (tuning + resonance));
            auto& history = filterMemory[band];
            auto& env = bandEnvelope[band];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto middle = (l[i] + r[i]) * 0.5f, side = (l[i] - r[i]) * 0.5f;
                const Stereo x {route == 1 ? middle : route == 2 ? side : l[i], route == 0 ? r[i] : route == 4 ? r[i] : 0};
                Stereo focus {};
                for (size_t channel = 0; channel < focus.size(); ++channel)
                {
                    if ((channel == 0 && route == 4) || (channel == 1 && route >= 1 && route <= 3)) continue;
                    auto& [first, second] = history[channel];
                    const auto v = a * (first + tuning * (x[channel] - second));
                    const auto integral = second + tuning * v;
                    first = 2 * v - first;
                    second = 2 * integral - second;
                    focus[channel] = resonance * v;
                }
                const auto detector = std::max(std::abs(focus[0]), std::abs(focus[1]));
                const auto coefficient = detector > env ? attack : release;
                env = detector + coefficient * (env - detector);
                const auto reduction = maximum * std::clamp((env - limit) / std::max(env, 1.0e-8f), 0.0f, 1.0f);
                l[i] += focus[0] * reduction;
                r[i] += (route == 1 ? focus[0] : route == 2 ? -focus[0] : focus[1]) * reduction;
            }
        }
    }

    void shapeVolume(juce::AudioBuffer<float>& audio)
    {
        constexpr std::array periods {0.5, 1.0, 2.0, 4.0};
        const auto period = periods[static_cast<size_t>(mode->getIndex())];
        const auto blend = percent(mix), shift = percent(offset);
        const auto* head = getPlayHead();
        const auto position = head ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        const auto bpm = position ? position->getBpm().orFallback(120.0) : 120.0;
        if (position) quarter = position->getPpqPosition().orFallback(quarter);
        const auto step = bpm / (60 * rate);
        const auto ducker = kind == Kind::tempoDucker;
        const auto smoothing = DynamicsProcessorState::coefficient(ducker ? 2.0f : time->get(), rate);
        const auto restore = ducker ? percent(time) : 1.0f;
        const auto amount = ducker ? percent(depth) : 1.0f;
        const auto curvature = ducker ? shape->getIndex() : 0;
        std::array<float, 8> levels {};
        if (!ducker)
            for (size_t i = 0; i < levels.size(); ++i) levels[i] = percent(steps[i]);
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto units = (quarter + step * i) / period + shift;
            const auto location = static_cast<float>(units - std::floor(units));
            const auto value = ducker ? duckGain(location, restore, amount, curvature)
                : levels[std::min(levels.size() - 1, static_cast<size_t>(location * levels.size()))];
            const auto target = std::lerp(1.0f, value, blend);
            gain = target + smoothing * (gain - target);
            l[i] *= gain;
            r[i] *= gain;
        }
        quarter += step * audio.getNumSamples();
    }

    void configureSpace()
    {
        const auto vintage = kind == Kind::vintageSpace;
        shape = vintage ? options("shape", "Space", {"Hall", "Chamber", "Plate"})
                        : options("shape", "Space", {"Close room", "Live room", "Large room"});
        time = amount("decay", "Decay", 0.15f, vintage ? 12.0f : 4.0f, 0.01f, vintage ? 2.7f : 0.95f, "s", 0.4f);
        offset = amount("predelay", "Pre-delay", 0, 180, 1, vintage ? 20.0f : 8.0f, "ms");
        depth = amount("detail", vintage ? "Modulation" : "Early reflections", 0, 100, 1, vintage ? 30.0f : 55.0f, "%");
        tone = amount("damp", "Damping", 650, 16000, 1, vintage ? 5300.0f : 8800.0f, "Hz", 0.5f);
        width = amount("width", "Stereo width", 0, 100, 1, 100, "%");
        mix = amount("mix", "Mix", 0, 100, 1, vintage ? 26.0f : 18.0f, "%");
    }

    void reverberate(juce::AudioBuffer<float>& audio)
    {
        const auto vintage = kind == Kind::vintageSpace;
        constexpr std::array delaySeconds {0.0331, 0.0397, 0.0467, 0.0563, 0.0607, 0.0697, 0.0787, 0.0911};
        constexpr Stereo leftRightSigns[] {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {-1, -1}};
        constexpr std::array vintageSizes {1.32, 0.88, 0.67}, roomSizes {0.42, 0.64, 0.93};
        const auto size = (vintage ? vintageSizes : roomSizes)[static_cast<size_t>(shape->getIndex())];
        const auto cutoff = pole(tone->get());
        const auto blend = percent(mix), stereo = percent(width), detail = percent(depth);
        const auto inputDelay = rate * offset->get() * 0.001;
        std::array<float, spaceCount> feedback {};
        for (size_t tap = 0; tap < spaceCount; ++tap)
            feedback[tap] = static_cast<float>(std::pow(0.001, delaySeconds[tap] * size / time->get()));
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const Stereo dry {l[i], r[i]};
            predelay.push(dry);
            const auto source = predelay.tap(inputDelay);
            Stereo sum {}, wet {};
            phase += (vintage ? 0.38 : 0.22) / rate;
            if (phase >= 1) phase -= 1;
            const auto motion = (vintage ? 2.0 * detail : 0.18) * std::sin(circle * phase);
            for (size_t tap = 0; tap < spaceCount; ++tap)
            {
                const auto length = rate * (size * delaySeconds[tap] + (tap % 2 ? motion : -motion) * 0.001);
                const auto signal = space[tap].tap(length);
                auto& damp = reflections[tap];
                for (size_t channel = 0; channel < 2; ++channel)
                {
                    damp[channel] += cutoff * (signal[channel] - damp[channel]);
                    sum[channel] += damp[channel];
                    wet[channel] += signal[channel] * 0.22f * leftRightSigns[tap][channel];
                }
            }
            for (size_t tap = 0; tap < spaceCount; ++tap)
            {
                const auto& damp = reflections[tap];
                const auto sign = tap % 4 < 2 ? 0.37f : -0.37f;
                const auto alternate = tap % 2 != 0;
                space[tap].push({sign * source[alternate ? 1 : 0] + feedback[tap] * (damp[0] - 0.25f * sum[0]),
                                  sign * source[alternate ? 0 : 1] + feedback[tap] * (damp[1] - 0.25f * sum[1])});
            }
            if (!vintage)
            {
                const auto first = predelay.tap(inputDelay + rate * (0.004 + size * 0.009));
                const auto second = predelay.tap(inputDelay + rate * (0.009 + size * 0.022));
                wet[0] += detail * (0.46f * first[0] + 0.22f * second[1]);
                wet[1] += detail * (0.46f * first[1] + 0.22f * second[0]);
            }
            const auto mono = (wet[0] + wet[1]) * 0.5f;
            l[i] = std::lerp(dry[0], std::lerp(mono, wet[0], stereo), blend);
            r[i] = std::lerp(dry[1], std::lerp(mono, wet[1], stereo), blend);
        }
    }

    void finish(juce::AudioBuffer<float>& audio)
    {
        const auto input = db(drive->get()), lowGain = db(-tone->get()), highGain = db(tone->get());
        const auto strength = percent(depth), limit = db(ceiling->get()), cutoff = pole(750);
        const auto release = DynamicsProcessorState::coefficient(time->get(), rate);
        const auto attack = DynamicsProcessorState::coefficient(7, rate);
        auto& envelope = bandEnvelope[0];
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const Stereo dry {l[i], r[i]};
            Stereo driven;
            for (size_t channel = 0; channel < 2; ++channel)
            {
                auto& memory = filterMemory[0][channel][0];
                memory += cutoff * (dry[channel] - memory);
                driven[channel] = input * (lowGain * memory + highGain * (dry[channel] - memory));
            }
            const auto peak = std::max(std::abs(driven[0]), std::abs(driven[1]));
            const auto coefficient = peak > envelope ? attack : release;
            envelope = peak + coefficient * (envelope - peak);
            const auto compression = std::lerp(1.0f, std::sqrt(std::min(1.0f, 0.34f / std::max(envelope, 1.0e-8f))), strength);
            limiter[limitPosition] = {driven[0] * compression, driven[1] * compression};
            if (++limitPosition == limiter.size()) limitPosition = 0;
            const auto delayed = limitReady < limiter.size() - 1 ? Stereo{} : limiter[limitPosition];
            limitReady = std::min(limitReady + 1, limiter.size());
            const auto maximum = holdPeak(peak * compression);
            const auto required = std::min(1.0f, limit / std::max(maximum, 1.0e-8f));
            gain = required < gain ? required : required + release * (gain - required);
            l[i] = gain * delayed[0];
            r[i] = gain * delayed[1];
        }
    }

    float holdPeak(float level)
    {
        const auto now = limitTime++;
        const auto size = peaks.size();
        if (peakCount > 0 && peaks[nextPeak].sample + size <= now)
        {
            nextPeak = (nextPeak + 1) % size;
            --peakCount;
        }
        while (peakCount > 0 && peaks[(nextPeak + peakCount - 1) % size].amplitude <= level)
            --peakCount;
        peaks[(nextPeak + peakCount) % size] = {now, level};
        ++peakCount;
        return peaks[nextPeak].amplitude;
    }

    void tameSpectrum(juce::AudioBuffer<float>& audio)
    {
        auto& data = *spectrum;
        const auto bottom = std::min(low->get(), high->get()), top = std::max(low->get(), high->get());
        const auto limit = db(threshold->get()) * Spectrum::size * 0.25f;
        const auto minimum = db(-depth->get()), blend = percent(mix);
        const auto release = DynamicsProcessorState::coefficient(time->get(), rate / Spectrum::hop);
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto position = static_cast<size_t>(data.cursor);
            data.input[0][position] = l[i];
            data.input[1][position] = r[i];
            l[i] = std::exchange(data.output[0][position], 0);
            r[i] = std::exchange(data.output[1][position], 0);
            data.cursor = (data.cursor + 1) % Spectrum::size;
            if (--data.next != 0) continue;
            data.next = Spectrum::hop;
            const auto ring = [&](size_t index) { return (index + static_cast<size_t>(data.cursor)) % Spectrum::size; };
            for (size_t channel = 0; channel < 2; ++channel)
            {
                auto& buffer = data.buffers[channel];
                for (size_t n = 0; n < data.window.size(); ++n) buffer[n] = data.input[channel][ring(n)] * data.window[n];
                data.transform.performRealOnlyForwardTransform(buffer.data(), true);
            }
            for (size_t bin = 0; bin < Spectrum::bins; ++bin)
            {
                const auto hz = bin * rate / Spectrum::size;
                auto target = 1.0f;
                if (hz >= bottom && hz <= top)
                {
                    const auto level = std::max(std::hypot(data.buffers[0][2 * bin], data.buffers[0][2 * bin + 1]),
                                                std::hypot(data.buffers[1][2 * bin], data.buffers[1][2 * bin + 1]));
                    target = std::clamp(limit / std::max(level, 1.0e-8f), minimum, 1.0f);
                }
                auto& previous = data.reductions[bin];
                previous = target < previous ? target : target + release * (previous - target);
                const auto reduction = std::lerp(1.0f, previous, blend);
                for (auto& buffer : data.buffers)
                {
                    buffer[2 * bin] *= reduction;
                    buffer[2 * bin + 1] *= reduction;
                }
            }
            for (size_t channel = 0; channel < 2; ++channel)
            {
                auto& buffer = data.buffers[channel];
                data.transform.performRealOnlyInverseTransform(buffer.data());
                for (size_t n = 0; n < data.window.size(); ++n)
                    data.output[channel][ring(n)] += buffer[n] * data.window[n];
            }
        }
    }

    void enhance(juce::AudioBuffer<float>& audio)
    {
        const auto& colour = characters[static_cast<size_t>(shape->getIndex())];
        const auto lowCut = pole(180), highCut = pole(3500);
        const auto blend = percent(mix), trim = db(drive->get());
        const auto attack = DynamicsProcessorState::coefficient(5, rate);
        const auto release = DynamicsProcessorState::coefficient(55, rate);
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const Stereo dry {l[i], r[i]};
            std::array<Stereo, 3> signals;
            for (size_t channel = 0; channel < 2; ++channel)
            {
                auto& [lowpass, highpass] = filterMemory[0][channel];
                lowpass += lowCut * (dry[channel] - lowpass);
                highpass += highCut * (dry[channel] - highpass);
                signals[0][channel] = lowpass;
                signals[1][channel] = highpass - lowpass;
                signals[2][channel] = dry[channel] - highpass;
            }
            Stereo wet {};
            for (size_t band = 0; band < signals.size(); ++band)
            {
                const auto peak = std::max(std::abs(signals[band][0]), std::abs(signals[band][1]));
                auto& env = bandEnvelope[band];
                const auto coefficient = peak > env ? attack : release;
                env = peak + coefficient * (env - peak);
                const auto scale = colour[band] / (1.0f + 1.6f * std::max(0.0f, env - 0.14f));
                for (size_t channel = 0; channel < 2; ++channel) wet[channel] += signals[band][channel] * scale;
            }
            l[i] = trim * std::lerp(dry[0], wet[0], blend);
            r[i] = trim * std::lerp(dry[1], wet[1], blend);
        }
    }

    static constexpr size_t spaceCount = 8;
    const Kind kind;
    Choice *mode = nullptr, *shape = nullptr;
    Float *depth = nullptr, *tone = nullptr, *time = nullptr, *mix = nullptr, *offset = nullptr,
          *width = nullptr, *low = nullptr, *high = nullptr, *threshold = nullptr, *drive = nullptr, *ceiling = nullptr;
    std::array<Float*, 3> bandFrequencies {}, bandDepths {};
    std::array<Float*, 8> steps {};
    std::array<std::array<std::array<float, 2>, 2>, 3> filterMemory {};
    std::array<float, 3> bandEnvelope {};
    double rate = 48000, quarter = 0, phase = 0;
    float gain = 1;
    int previousRoute = -1;
    Delay predelay;
    std::array<Delay, spaceCount> space;
    std::array<Stereo, spaceCount> reflections {};
    std::vector<Stereo> limiter;
    struct Peak { uint64_t sample; float amplitude; };
    std::vector<Peak> peaks;
    size_t limitPosition = 0, limitReady = 0;
    size_t nextPeak = 0, peakCount = 0;
    uint64_t limitTime = 0;
    std::unique_ptr<Spectrum> spectrum;
};
}
