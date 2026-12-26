#pragma once

#include "PedalboardExtras.h"
#include <atomic>

namespace studio
{
// Second-order section with coefficients refreshed once per block.
class PedalboardBiquad
{
public:
    enum class Shape { lowShelf, peak, highShelf, lowPass, highPass };

    void set(Shape shape, double frequency, double q, float decibels, double rate)
    {
        const auto w = juce::MathConstants<double>::twoPi * std::min(frequency, rate * 0.45) / rate;
        const auto cosine = std::cos(w), alpha = std::sin(w) / (2 * q);
        const auto a = std::pow(10.0, decibels / 40.0), slope = 2 * std::sqrt(a) * alpha;
        double a0 = 1;
        switch (shape)
        {
            case Shape::peak:
                assign(1 + alpha * a, -2 * cosine, 1 - alpha * a, -2 * cosine, 1 - alpha / a);
                a0 = 1 + alpha / a;
                break;
            case Shape::lowShelf:
                assign(a * (a + 1 - (a - 1) * cosine + slope), 2 * a * (a - 1 - (a + 1) * cosine),
                       a * (a + 1 - (a - 1) * cosine - slope), -2 * (a - 1 + (a + 1) * cosine), a + 1 + (a - 1) * cosine - slope);
                a0 = a + 1 + (a - 1) * cosine + slope;
                break;
            case Shape::highShelf:
                assign(a * (a + 1 + (a - 1) * cosine + slope), -2 * a * (a - 1 + (a + 1) * cosine),
                       a * (a + 1 + (a - 1) * cosine - slope), 2 * (a - 1 - (a + 1) * cosine), a + 1 - (a - 1) * cosine - slope);
                a0 = a + 1 - (a - 1) * cosine + slope;
                break;
            case Shape::lowPass:
                assign((1 - cosine) / 2, 1 - cosine, (1 - cosine) / 2, -2 * cosine, 1 - alpha);
                a0 = 1 + alpha;
                break;
            case Shape::highPass:
                assign((1 + cosine) / 2, -(1 + cosine), (1 + cosine) / 2, -2 * cosine, 1 - alpha);
                a0 = 1 + alpha;
                break;
        }
        for (auto* value : {&b0, &b1, &b2, &a1, &a2}) *value /= a0;
    }

    float process(float input, size_t lane)
    {
        auto& z = history[lane];
        const auto output = b0 * input + z[0];
        z[0] = b1 * input - a1 * output + z[1];
        z[1] = b2 * input - a2 * output;
        return static_cast<float>(output);
    }

    void reset() { history = {}; }

private:
    void assign(double x0, double x1, double x2, double y1, double y2) { b0 = x0; b1 = x1; b2 = x2; a1 = y1; a2 = y2; }
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<std::array<double, 2>, 2> history {};
};

// Linkwitz-Riley split. The two bands sum back to a flat response.
class PedalboardCrossover
{
public:
    void reset() { for (auto& filter : filters) filter.reset(); }
    void process(juce::AudioBuffer<float>& low, juce::AudioBuffer<float>& high, double frequency, double rate)
    {
        for (size_t i = 0; i < filters.size(); ++i)
            filters[i].set(i < 2 ? PedalboardBiquad::Shape::lowPass : PedalboardBiquad::Shape::highPass,
                           frequency, juce::MathConstants<double>::sqrt2 / 2, 0, rate);
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto lane = static_cast<size_t>(channel);
            auto* bottom = low.getWritePointer(channel);
            auto* top = high.getWritePointer(channel);
            for (int i = 0; i < low.getNumSamples(); ++i)
            {
                bottom[i] = filters[1].process(filters[0].process(bottom[i], lane), lane);
                top[i] = filters[3].process(filters[2].process(top[i], lane), lane);
            }
        }
    }

private:
    std::array<PedalboardBiquad, 4> filters;
};

class PedalboardAdditions
{
public:
    using Values = PedalboardExtras::Values;

    void prepare(double sampleRate) { rate = sampleRate; reset(); }
    void reset()
    {
        for (auto& band : bands) band.reset();
        phase = drift = clock = 0;
        held = tone = {};
        liftEq = 1;
        noise = 0x2545f491u;
    }

    void process(PedalType type, juce::AudioBuffer<float>& audio, const Values& values)
    {
        if (type == PedalType::parametricEq) equalize(audio, values);
        else if (type == PedalType::ringMod) ringModulate(audio, values);
        else if (type == PedalType::centerlineBoost) boost(audio, values);
        else if (type == PedalType::ivoryLift) ivoryLift(audio, values);
        else if (type == PedalType::twinCabinet) cabinet(audio, values);
        else crush(audio, values);
    }

    void modulationLoFi(juce::AudioBuffer<float>& audio, float amount)
    {
        const auto mix = amount * 0.01f;
        crush(audio, {amount, std::lerp(16.0f, 7.0f, mix), std::lerp(24000.0f, 4800.0f, mix),
                      std::lerp(100.0f, 16.0f, mix), 0, 0});
    }

private:
    static constexpr auto circle = juce::MathConstants<double>::twoPi;
    float pole(double hz) const { return static_cast<float>(-std::expm1(-circle * std::min(hz, rate * 0.45) / rate)); }

    void ivoryLift(juce::AudioBuffer<float>& audio, const Values& v)
    {
        using Shape = PedalboardBiquad::Shape;
        bands[0].set(Shape::lowShelf, 95 + 1.4 * v[3], 0.71, -0.17f * v[3], rate);
        bands[1].set(Shape::lowShelf, 160, 0.71, v[0], rate);
        bands[2].set(Shape::peak, 720, 0.86, v[1], rate);
        bands[3].set(Shape::highShelf, 3150, 0.71, v[2], rate);
        const auto gain = juce::Decibels::decibelsToGain(v[4]);
        const auto target = v[5] == 0 ? 1.0f : 0.0f;
        const auto fade = pole(35);
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            liftEq += fade * (target - liftEq);
            for (size_t lane = 0; lane < samples.size(); ++lane)
            {
                auto& sample = samples[lane][i];
                const auto tight = bands[0].process(sample, lane);
                const auto bass = bands[1].process(tight, lane);
                const auto mids = bands[2].process(bass, lane);
                const auto shaped = bands[3].process(mids, lane);
                sample = gain * std::lerp(tight, shaped, liftEq);
            }
        }
    }

    void equalize(juce::AudioBuffer<float>& audio, const Values& v)
    {
        using Shape = PedalboardBiquad::Shape;
        const auto level = juce::Decibels::decibelsToGain(v[0]);
        bands[0].set(Shape::lowShelf, 110, 0.71, v[1], rate);
        bands[1].set(Shape::peak, v[3], v[4], v[2], rate);
        bands[2].set(Shape::highShelf, 4200, 0.71, v[5], rate);
        for (size_t lane = 0; lane < 2; ++lane)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(lane));
            for (int i = 0; i < audio.getNumSamples(); ++i)
                samples[i] = level * bands[2].process(bands[1].process(bands[0].process(samples[i], lane), lane), lane);
        }
    }

    void boost(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto level = juce::Decibels::decibelsToGain(v[0]);
        bands[0].set(PedalboardBiquad::Shape::peak, v[2], v[3] == 0 ? 0.7 : 2.15, v[1], rate);
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        {
            auto* samples = audio.getWritePointer(channel);
            for (int i = 0; i < audio.getNumSamples(); ++i)
                samples[i] = level * bands[0].process(samples[i], static_cast<size_t>(channel));
        }
    }

    void cabinet(juce::AudioBuffer<float>& audio, const Values& v)
    {
        using Shape = PedalboardBiquad::Shape;
        struct Speaker { double low, high, resonance, presence; float bump, bite; };
        constexpr std::array speakers {
            Speaker{100, 5300, 145, 2300, 1.3f, 2.0f},
            Speaker{74, 4800, 117, 1850, 2.2f, 0.9f},
            Speaker{65, 3900, 103, 1550, 3.4f, 2.4f},
            Speaker{45, 3200, 83, 985, 3.0f, -1.5f}
        };
        constexpr size_t filtersPerCab = 4;
        for (size_t cab = 0; cab < 2; ++cab)
        {
            const auto& shape = speakers[static_cast<size_t>(v[3 + cab])];
            auto* filters = bands.data() + cab * filtersPerCab;
            filters[0].set(Shape::highPass, shape.low, 0.707, 0, rate);
            filters[1].set(Shape::peak, shape.resonance, 0.85, shape.bump, rate);
            filters[2].set(Shape::peak, shape.presence, 0.9, shape.bite, rate);
            filters[3].set(Shape::lowPass, shape.high, 0.62, 0, rate);
        }
        const auto blend = v[1] * 0.01f, spread = v[2] * 0.01f;
        const auto width = std::min(blend, 1.0f - blend) * spread;
        const auto level = juce::Decibels::decibelsToGain(v[0]);
        for (size_t lane = 0; lane < 2; ++lane)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(lane));
            const auto mix = blend + (lane == 0 ? -width : width);
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto voice = [&](size_t cab) {
                    auto signal = samples[i];
                    for (size_t filter = 0; filter < filtersPerCab; ++filter)
                        signal = bands[cab * filtersPerCab + filter].process(signal, lane);
                    return signal;
                };
                samples[i] = level * std::lerp(voice(0), voice(1), mix);
            }
        }
    }

    void ringModulate(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto mix = v[0] * 0.01f, level = juce::Decibels::decibelsToGain(v[5]);
        const auto colour = pole(900 + 110 * v[4]);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto carrier = static_cast<float>(std::sin(circle * phase));
            for (size_t lane = 0; lane < 2; ++lane)
            {
                auto& sample = *audio.getWritePointer(static_cast<int>(lane), i);
                tone[lane] += colour * (1.4f * sample * carrier - tone[lane]);
                sample = level * std::lerp(sample, tone[lane], mix);
            }
            phase += v[1] * std::exp2(v[3] * 0.01 * std::sin(circle * drift)) / rate;
            phase -= std::floor(phase);
            drift += v[2] / rate;
            drift -= std::floor(drift);
        }
    }

    void crush(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto mix = v[0] * 0.01f, level = juce::Decibels::decibelsToGain(v[5]);
        const auto steps = std::exp2(v[1] - 1);
        const auto advance = std::min(1.0, v[2] / rate);
        const auto colour = pole(700 + 133 * v[3]);
        const auto hiss = v[4] * 0.0004f;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            clock += advance;
            const auto capture = clock >= 1;
            if (capture) clock -= std::floor(clock);
            for (size_t lane = 0; lane < 2; ++lane)
            {
                auto& sample = *audio.getWritePointer(static_cast<int>(lane), i);
                if (capture)
                {
                    noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
                    const auto dirt = hiss * (static_cast<float>(noise) / 2147483648.0f - 1.0f);
                    held[lane] = std::round(std::clamp(sample + dirt, -1.0f, 1.0f) * steps) / steps;
                }
                tone[lane] += colour * (held[lane] - tone[lane]);
                sample = level * std::lerp(sample, tone[lane], mix);
            }
        }
    }

    double rate = 48000, phase = 0, drift = 0, clock = 0;
    std::array<PedalboardBiquad, 8> bands;
    std::array<float, 2> held {}, tone {};
    float liftEq = 1;
    uint32_t noise = 1;
};

class PedalboardLooper
{
public:
    enum Transport { stopped, recording, playing, overdubbing };
    static constexpr double maximumSeconds = 60;

    // The message thread publishes the buffer once. The audio callback ignores the pedal until it is available.
    void allocate(double rate)
    {
        const auto frames = static_cast<int>(std::ceil(rate * maximumSeconds));
        if (capacity.load(std::memory_order_acquire) == frames) return;
        capacity.store(0, std::memory_order_release);
        for (auto& channel : audio) channel.assign(static_cast<size_t>(frames), 0.0f);
        seam = std::max(1, juce::roundToInt(rate * 0.008));
        smoothing = static_cast<float>(-std::expm1(-1 / (rate * 0.003)));
        length = position = blend = 0;
        capacity.store(frames, std::memory_order_release);
    }

    void halt()
    {
        if (capacity.load(std::memory_order_acquire) == 0) return;
        mode = stopped;
        position = 0;
        blend = gain = 0;
    }
    void clear()
    {
        if (capacity.load(std::memory_order_acquire) == 0) return;
        halt();
        length = 0;
    }
    bool hasLoop() const { return frames() > 0; }
    int frames() const { return capacity.load(std::memory_order_acquire) != 0 ? length : 0; }

    // Returns the transport actually in use after a recording reaches the memory limit.
    Transport process(juce::AudioBuffer<float>& buffer, Transport wanted, float level, float retain, int playback = 0)
    {
        const auto limit = capacity.load(std::memory_order_acquire);
        if (limit == 0) return wanted;
        const bool reverse = playback == 1 || playback == 3, halfSpeed = playback >= 2;
        if (wanted != mode)
        {
            const auto previous = mode;
            change(wanted);
            if (reverse && length > 0 && (previous == recording || previous == stopped) && wanted != recording)
            {
                position = length - 1;
                blend = 0;
            }
        }
        if (!halfSpeed) halfStep = false;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (mode == recording && position == limit) change(playing);
            const auto sounding = length > 0 && (mode == playing || mode == overdubbing);
            gain += smoothing * ((sounding ? level : 0.0f) - gain);
            const auto at = static_cast<size_t>(position);
            const int next = length == 0 ? 0 : reverse ? (position == 0 ? length - 1 : position - 1)
                                                       : (position + 1 == length ? 0 : position + 1);
            for (size_t lane = 0; lane < audio.size(); ++lane)
            {
                auto& sample = *buffer.getWritePointer(static_cast<int>(lane), i);
                const auto input = sample;
                if (mode == recording) audio[lane][at] = input;
                else if (length > 0)
                {
                    const auto loop = audio[lane][at];
                    sample += gain * (halfSpeed && halfStep ? 0.5f * (loop + audio[lane][static_cast<size_t>(next)]) : loop);
                    auto written = loop;
                    if (mode == overdubbing)
                    {
                        if (!halfSpeed) written = loop * retain + input;
                        else if (halfStep) written = loop * retain + 0.5f * (firstHalfInput[lane] + input);
                        else firstHalfInput[lane] = input;
                    }
                    if (blend > 0 && mode != stopped)
                    {
                        // Fold the audio played after the cut into the start so the seam stays continuous.
                        const auto mix = static_cast<float>(blend) / seam;
                        written = std::lerp(written, input, mix);
                    }
                    if (mode != stopped) audio[lane][at] = written;
                }
            }
            if (mode == recording) ++position;
            else if (mode == stopped)
            {
                if (gain < 0.0005f || length == 0) { gain = 0; position = 0; }
                else position = next;
            }
            else if (mode != stopped && length > 0)
            {
                if (halfSpeed) halfStep = !halfStep;
                if (!halfStep) position = next;
                if (blend > 0) --blend;
            }
        }
        return mode;
    }

private:
    void change(Transport next)
    {
        halfStep = false;
        firstHalfInput = {};
        if (next == recording) { position = length = blend = 0; }
        else if (mode == recording)
        {
            length = position > 2 * seam ? position : 0;
            position = 0;
            blend = length > 0 && next != stopped ? seam : 0;
            if (next == stopped)
                for (int i = 0; i < std::min(seam, length); ++i)
                    for (auto& channel : audio)
                    {
                        channel[static_cast<size_t>(i)] *= static_cast<float>(i) / seam;
                        channel[static_cast<size_t>(length - 1 - i)] *= static_cast<float>(i) / seam;
                    }
        }
        else if (next == stopped) blend = 0;
        else if (mode == stopped) position = 0;
        mode = next;
    }

    std::array<std::vector<float>, 2> audio;
    std::atomic<int> capacity {0};
    Transport mode = stopped;
    bool halfStep = false;
    std::array<float, 2> firstHalfInput {};
    int length = 0, position = 0, seam = 384, blend = 0;
    float gain = 0, smoothing = 0.01f;
};

struct PedalboardTiming
{
    int knob = -1;
    bool isRate = false;
    static constexpr std::array names {"Off", "1/1", "1/2 D", "1/2", "1/2 T", "1/4 D", "1/4", "1/4 T",
                                       "1/8 D", "1/8", "1/8 T", "1/16 D", "1/16", "1/16 T", "1/32"};
    static constexpr std::array<double, names.size()> beats {0, 4, 3, 2, 4.0 / 3, 1.5, 1, 2.0 / 3,
                                                             0.75, 0.5, 1.0 / 3, 0.375, 0.25, 1.0 / 6, 0.125};

    static PedalboardTiming of(PedalType type)
    {
        switch (type)
        {
            case PedalType::delay: case PedalType::tapeHeads: case PedalType::bucketEcho: case PedalType::dualDigital:
            case PedalType::warpDelay: case PedalType::glitchDelay: return {2, false};
            case PedalType::touchEcho: case PedalType::blueRelay: return {1, false};
            case PedalType::signalDelay: return {2, false};
            case PedalType::chorus: case PedalType::tremolo: case PedalType::flanger: case PedalType::phaser:
            case PedalType::vibe: case PedalType::harmonicTremolo: case PedalType::pitchVibrato:
            case PedalType::deepChorus: case PedalType::violetSweep: case PedalType::aquaChorus: return {0, true};
            default: return {};
        }
    }

    // Move by octaves when the division falls outside the pedal's own range.
    float value(size_t division, double bpm, juce::Range<float> range) const
    {
        const auto seconds = beats[division] * 60 / bpm;
        auto result = isRate ? 1 / seconds : seconds * 1000;
        while (result > range.getEnd()) result *= 0.5;
        while (result < range.getStart()) result *= 2;
        return std::min(static_cast<float>(result), range.getEnd());
    }
};

class PedalboardTap
{
public:
    // Returns zero until two taps have arrived within a usable interval.
    double tap(double seconds)
    {
        const auto interval = seconds - last;
        last = seconds;
        if (interval <= 0.18 || interval > 2.0) { average = 0; return 0; }
        average = average > 0 && std::abs(interval / average - 1) < 0.25 ? std::lerp(average, interval, 0.4) : interval;
        return 60 / average;
    }

private:
    double last = -10, average = 0;
};
}
