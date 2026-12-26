#pragma once

#include <juce_dsp/juce_dsp.h>

namespace studio
{
// The passive treble, middle and bass network used by most guitar amps, after D. T. Yeh's
// discretization of a late-1950s American tone stack.
class AmpToneStack
{
public:
    struct Parts { double treble, bass, middle, slope, c1, c2, c3; };

    void prepare(double sampleRate, const Parts& values)
    {
        rate = sampleRate;
        parts = values;
        makeup = 1;
        set(0.5, 0.5, 0.5);
        const auto z = std::polar(1.0, -juce::MathConstants<double>::twoPi * 650 / rate);
        const auto top = b[0] + z * (b[1] + z * (b[2] + z * b[3]));
        const auto bottom = 1.0 + z * (a[0] + z * (a[1] + z * a[2]));
        makeup = std::abs(bottom) / std::max(0.001, std::abs(top));
        set(0.5, 0.5, 0.5);
    }

    void set(double t, double m, double bassKnob)
    {
        const auto l = std::exp((bassKnob - 1) * 3.4);
        const auto [r1, r2, r3, r4, c1, c2, c3] = parts;
        const auto c12 = c1 * c2, c13 = c1 * c3, c23 = c2 * c3, c123 = c12 * c3, mm = m * m, lm = l * m;
        const auto b1 = t * c1 * r1 + m * c3 * r3 + l * (c1 + c2) * r2 + (c1 + c2) * r3;
        const auto b2 = t * (c12 + c13) * r1 * r4 - mm * (c13 + c23) * r3 * r3 + m * (c13 * r1 * r3 + (c13 + c23) * r3 * r3)
                      + l * (c12 * r1 * r2 + (c12 + c13) * r2 * r4) + lm * (c13 + c23) * r2 * r3
                      + c12 * r1 * r3 + (c12 + c13) * r3 * r4;
        const auto wide = c123 * r3 * (r1 * r3 + r3 * r4);
        const auto b3 = lm * c123 * r2 * r3 * (r1 + r4) + (m - mm) * wide + t * (1 - m) * c123 * r1 * r3 * r4 + t * l * c123 * r1 * r2 * r4;
        const auto a1 = c1 * r1 + (c1 + c2) * r3 + (c2 + c3) * r4 + m * c3 * r3 + l * (c1 + c2) * r2;
        const auto a2 = m * (c13 * r1 * r3 - c23 * r3 * r4 + (c13 + c23) * r3 * r3) + lm * (c13 + c23) * r2 * r3
                      - mm * (c13 + c23) * r3 * r3 + l * (c12 * r2 * r4 + c12 * r1 * r2 + (c13 + c23) * r2 * r4)
                      + (c12 + c13) * r1 * r4 + c12 * r3 * r4 + c12 * r1 * r3 + (c13 + c23) * r3 * r4;
        const auto a3 = lm * c123 * r2 * r3 * (r1 + r4) + (m - mm) * wide - m * c123 * r1 * r3 * r4
                      + l * c123 * r1 * r2 * r4 + c123 * r1 * r3 * r4;
        const auto k = 2 * rate, k2 = k * k, k3 = k2 * k;
        const auto scale = 1 / (1 + a1 * k + a2 * k2 + a3 * k3);
        b = {makeup * scale * (b1 * k + b2 * k2 + b3 * k3), makeup * scale * (b1 * k - b2 * k2 - 3 * b3 * k3),
             makeup * scale * (-b1 * k - b2 * k2 + 3 * b3 * k3), makeup * scale * (-b1 * k + b2 * k2 - b3 * k3)};
        a = {scale * (3 + a1 * k - a2 * k2 - 3 * a3 * k3), scale * (3 - a1 * k - a2 * k2 + 3 * a3 * k3),
             scale * (1 - a1 * k + a2 * k2 - a3 * k3)};
    }

    float process(size_t lane, float input)
    {
        auto& s = state[lane];
        const auto output = b[0] * input + s[0];
        s[0] = b[1] * input - a[0] * output + s[1];
        s[1] = b[2] * input - a[1] * output + s[2];
        s[2] = b[3] * input - a[2] * output;
        return static_cast<float>(output);
    }

    void reset() { state = {}; }

private:
    Parts parts {250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9};
    double rate = 192000, makeup = 1;
    std::array<double, 4> b {};
    std::array<double, 3> a {};
    std::array<std::array<double, 3>, 2> state {};
};

// Delay and reverb between the preamp and power amp. Adds only the wet signal.
class AmpEffectsLoop
{
public:
    static constexpr double maxSeconds = 2;
    struct Settings { float delayMix = 0, seconds = 0.35f, feedback = 0.3f, reverbMix = 0; };

    void prepare(double sampleRate)
    {
        rate = sampleRate;
        for (auto& line : lines) line.assign(static_cast<size_t>(rate * maxSeconds) + 4, 0.0f);
        reverb.setSampleRate(rate);
        reverb.setParameters({0.62f, 0.48f, 0.40f, 0.0f, 1.0f, 0.0f});
        delayMix.reset(rate, 0.03);
        reverbMix.reset(rate, 0.03);
        time.reset(rate, 0.12);
        reset();
    }

    void reset()
    {
        clear();
        delayMix.setCurrentAndTargetValue(settings.delayMix);
        reverbMix.setCurrentAndTargetValue(settings.reverbMix);
        time.setCurrentAndTargetValue(settings.seconds);
        active = settings.delayMix > 0 || settings.reverbMix > 0;
    }

    void set(const Settings& next)
    {
        settings = next;
        settings.seconds = std::clamp(settings.seconds, 0.02f, static_cast<float>(maxSeconds));
        delayMix.setTargetValue(settings.delayMix);
        reverbMix.setTargetValue(settings.reverbMix);
        time.setTargetValue(settings.seconds);
        if (settings.delayMix > 0 || settings.reverbMix > 0) active = true;
        else if (active && delayMix.getCurrentValue() == 0 && reverbMix.getCurrentValue() == 0)
        {
            active = false;
            clear();
        }
    }

    bool enabled() const { return active; }

    // One step at the project rate.
    std::array<float, 2> step(std::array<float, 2> dry)
    {
        const auto offset = time.getNextValue() * static_cast<float>(rate);
        const auto whole = static_cast<size_t>(offset);
        const auto part = offset - static_cast<float>(whole);
        const auto wet = delayMix.getNextValue();
        std::array<float, 2> echo, space;
        for (size_t lane = 0; lane < 2; ++lane)
        {
            auto& line = lines[lane];
            const auto read = cursor >= whole ? cursor - whole : cursor + line.size() - whole;
            const auto sample = std::lerp(line[read], line[read == 0 ? line.size() - 1 : read - 1], part);
            tone[lane] += toneAmount() * (sample - tone[lane]);
            line[cursor] = dry[lane] + settings.feedback * tone[lane];
            echo[lane] = tone[lane] * wet;
            space[lane] = dry[lane] + echo[lane];
        }
        if (++cursor == lines[0].size()) cursor = 0;
        const auto ambience = reverbMix.getNextValue();
        if (ambience > 0)
        {
            reverb.processStereo(&space[0], &space[1], 1);
            for (size_t lane = 0; lane < 2; ++lane) echo[lane] += space[lane] * ambience;
        }
        return echo;
    }

    // One step inside the oversampled amp. Runs the effects once for every factor frames.
    void processOversampled(std::array<float, 2>& samples, int factor)
    {
        for (size_t lane = 0; lane < 2; ++lane) sum[lane] += samples[lane];
        if (++phase >= factor)
        {
            phase = 0;
            previous = current;
            current = step({sum[0] / static_cast<float>(factor), sum[1] / static_cast<float>(factor)});
            sum = {};
        }
        const auto blend = static_cast<float>(phase) / static_cast<float>(factor);
        for (size_t lane = 0; lane < 2; ++lane) samples[lane] += std::lerp(previous[lane], current[lane], blend);
    }

private:
    float toneAmount() const { return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * 4200 / rate)); }
    void clear()
    {
        for (auto& line : lines) std::fill(line.begin(), line.end(), 0.0f);
        reverb.reset();
        tone = sum = previous = current = {};
        cursor = 0;
        phase = 0;
    }

    Settings settings;
    double rate = 48000;
    std::array<std::vector<float>, 2> lines;
    juce::Reverb reverb;
    juce::SmoothedValue<float> delayMix, reverbMix, time;
    std::array<float, 2> tone {}, sum {}, previous {}, current {};
    size_t cursor = 0;
    int phase = 0;
    bool active = false;
};

// Component-style amp stages: bright cap, cascaded triodes, the amp's own tone stack, and a separate power amp.
class AmpCircuit
{
public:
    struct Controls { float drive, bass, middle, treble, presence, levelDb, power; bool bright; };
    static constexpr size_t modelCount = 14, bassModel = 13;

    void prepare(double oversampledRate)
    {
        rate = oversampledRate;
        for (size_t i = 0; i < stacks.size(); ++i) stacks[i].prepare(rate, networks[i]);
        for (auto& value : values) value.reset(rate, 0.018);
        reset();
    }

    void reset()
    {
        for (auto& stack : stacks) stack.reset();
        lanes = {};
        snap = true;
    }

    void set(size_t selected, const Controls& next)
    {
        if (model != selected)
        {
            model = selected;
            snap = true;
        }
        const auto& profile = profiles[model];
        const auto powerGain = juce::Decibels::decibelsToGain((next.power - 3) * 2.6f);
        const std::array targets {profile.gain * juce::Decibels::decibelsToGain((next.drive - 5) * 3.6f),
            next.bright ? 0.25f + 0.17f * (10 - next.drive) : 0.0f, powerGain * profile.power,
            juce::Decibels::decibelsToGain((next.presence - 5) * 1.4f) - 1.0f,
            profile.trim * juce::Decibels::decibelsToGain(next.levelDb) * std::pow(powerGain, -0.7f)};
        for (size_t i = 0; i < targets.size(); ++i)
            if (snap) values[i].setCurrentAndTargetValue(targets[i]);
            else values[i].setTargetValue(targets[i]);
        toneTarget = {next.treble * 0.1f, next.middle * 0.1f, next.bass * 0.1f};
        if (snap)
        {
            tone = toneTarget;
            stacks[profile.stack].set(tone[0], tone[1], tone[2]);
        }
        snap = false;
    }

    void process(juce::dsp::AudioBlock<float> block, AmpEffectsLoop* loop, int factor)
    {
        const auto& profile = profiles[model];
        auto& stack = stacks[profile.stack];
        const auto input = pole(profile.lowCut), brightSplit = pole(1700), tight = pole(profile.tightHz), coupling = pole(22),
                   presenceSplit = pole(3400), transformer = pole(11000), attack = pole(30), release = pole(5);
        const auto firstBias = clip(profile.bias), lateBias = clip(-0.6f * profile.bias);
        std::array channels {block.getChannelPointer(0), block.getChannelPointer(1)};
        for (size_t frame = 0; frame < block.getNumSamples(); ++frame)
        {
            if (frame % 32 == 0 && tone != toneTarget)
            {
                for (size_t i = 0; i < tone.size(); ++i)
                    tone[i] = std::abs(toneTarget[i] - tone[i]) < 0.0005f ? toneTarget[i] : tone[i] + 0.03f * (toneTarget[i] - tone[i]);
                stack.set(tone[0], tone[1], tone[2]);
            }
            const auto gain = values[0].getNextValue(), bright = values[1].getNextValue(), power = values[2].getNextValue(),
                       presence = values[3].getNextValue(), level = values[4].getNextValue();
            std::array<float, 2> signal;
            for (size_t lane = 0; lane < signal.size(); ++lane)
            {
                auto& s = lanes[lane];
                auto x = channels[lane][frame] - follow(s.input, channels[lane][frame], input);
                x += bright * (x - follow(s.bright, x, brightSplit));
                x = clip(gain * x + profile.bias) - firstBias;
                if (profile.early) x = stack.process(lane, x);
                x -= profile.tighten * follow(s.tight, x, tight);
                if (profile.second > 0) x = clip(profile.second * x - 0.6f * profile.bias) - lateBias;
                if (profile.third > 0) x = clip(profile.third * x + profile.bias) - firstBias;
                if (!profile.early) x = stack.process(lane, x);
                signal[lane] = x - follow(s.coupling, x, coupling);
            }
            if (loop) loop->processOversampled(signal, factor);
            for (size_t lane = 0; lane < signal.size(); ++lane)
            {
                auto& s = lanes[lane];
                auto x = power * signal[lane];
                x += presence * (x - follow(s.presence, x, presenceSplit));
                const auto loudness = std::abs(x);
                x /= 1 + profile.sag * follow(s.envelope, loudness, loudness > s.envelope ? attack : release);
                // Push-pull output tubes stay clean longer than a triode, then flatten quickly.
                const auto squared = x * x;
                x /= std::sqrt(std::sqrt(1 + squared * squared));
                channels[lane][frame] = level * follow(s.transformer, x, transformer);
            }
        }
    }

private:
    enum Stack : size_t { blackface, tweed, chime, british, lead, bassStack };
    static constexpr std::array networks {
        AmpToneStack::Parts{250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9},
        AmpToneStack::Parts{250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9},
        AmpToneStack::Parts{1e6, 1e6, 10e3, 100e3, 50e-12, 22e-9, 22e-9},
        AmpToneStack::Parts{220e3, 1e6, 25e3, 33e3, 470e-12, 22e-9, 22e-9},
        AmpToneStack::Parts{250e3, 250e3, 25e3, 47e3, 500e-12, 20e-9, 20e-9},
        AmpToneStack::Parts{250e3, 1e6, 50e3, 68e3, 470e-12, 100e-9, 47e-9}
    };
    struct Profile
    {
        Stack stack;
        bool early;
        float gain, second, third, bias, tighten, tightHz, lowCut, power, sag, trim;
    };
    static constexpr std::array<Profile, modelCount> profiles {{
        {blackface, true, 1.5f, 0.9f, 0, 0.05f, 0.10f, 120, 40, 0.75f, 0.10f, 1},
        {tweed, false, 3.2f, 1.5f, 0, 0.18f, 0.12f, 130, 40, 1.10f, 0.38f, 1},
        {chime, false, 2.6f, 1.8f, 0, 0.12f, 0.35f, 160, 60, 1.20f, 0.24f, 1},
        {lead, true, 7.0f, 5.5f, 2.6f, 0.12f, 0.80f, 170, 70, 0.70f, 0.06f, 1},
        {lead, false, 8.5f, 4.5f, 2.4f, 0.08f, 0.55f, 130, 55, 0.85f, 0.22f, 1},
        {british, false, 5.2f, 3.0f, 0, 0.16f, 0.55f, 150, 60, 1.15f, 0.18f, 1},
        {blackface, true, 0.9f, 0, 0, 0.02f, 0.05f, 100, 35, 0.60f, 0.04f, 1},
        {tweed, false, 2.8f, 1.4f, 0, 0.20f, 0.20f, 130, 45, 1.10f, 0.32f, 1},
        {british, false, 4.4f, 2.4f, 0, 0.13f, 0.45f, 150, 60, 1.20f, 0.16f, 1},
        {blackface, true, 0.75f, 0, 0, 0, 0.05f, 100, 35, 0.50f, 0, 1},
        {blackface, true, 1.8f, 1.0f, 0, 0.08f, 0.18f, 140, 50, 1.05f, 0.18f, 1},
        {tweed, false, 3.0f, 1.3f, 0, 0.20f, 0.10f, 120, 45, 1.25f, 0.42f, 1},
        {lead, true, 6.5f, 5.0f, 2.4f, 0.12f, 0.80f, 170, 70, 0.75f, 0.08f, 1},
        {bassStack, true, 1.7f, 1.1f, 0, 0.10f, 0, 100, 22, 0.90f, 0.12f, 1}
    }};

    static float clip(float value) { return value / std::sqrt(1.0f + value * value); }
    static float follow(float& history, float value, float amount) { return history += amount * (value - history); }
    float pole(double hz) const { return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * hz / rate)); }

    struct Lane { float input = 0, bright = 0, tight = 0, coupling = 0, presence = 0, envelope = 0, transformer = 0; };
    std::array<Lane, 2> lanes {};
    std::array<AmpToneStack, networks.size()> stacks;
    std::array<juce::SmoothedValue<float>, 5> values;
    std::array<float, 3> tone {}, toneTarget {};
    double rate = 192000;
    size_t model = 0;
    bool snap = true;
};

// Stereo-linked input gate with 6 dB of hysteresis.
class AmpInputGate
{
public:
    void prepare(double sampleRate)
    {
        fall = static_cast<float>(std::exp(-1 / (0.012 * sampleRate)));
        open = static_cast<float>(-std::expm1(-1 / (0.0015 * sampleRate)));
        close = static_cast<float>(-std::expm1(-1 / (0.06 * sampleRate)));
        hold = static_cast<int>(0.04 * sampleRate);
        reset();
    }

    void reset()
    {
        envelope = 0;
        gain = 1;
        held = 0;
    }

    void process(juce::AudioBuffer<float>& audio, bool enabled, float thresholdDb)
    {
        if (!enabled && gain == 1) return;
        const auto threshold = juce::Decibels::decibelsToGain(thresholdDb, -120.0f);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            envelope = std::max(std::max(std::abs(left[i]), std::abs(right[i])), envelope * fall);
            if (envelope > threshold) held = hold;
            else if (envelope > threshold * 0.5f) held = held > 0 ? std::max(held, 1) : 0;
            else if (held > 0) --held;
            const auto target = !enabled || held > 0 ? 1.0f : 0.0f;
            gain += (target > gain ? open : close) * (target - gain);
            if (std::abs(gain - target) < 1e-5f) gain = target;
            left[i] *= gain;
            right[i] *= gain;
        }
    }

private:
    float envelope = 0, gain = 1, fall = 0, open = 1, close = 1;
    int hold = 0, held = 0;
};
}
