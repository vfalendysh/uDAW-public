#pragma once

#include "PedalboardExtras.h"

namespace studio
{
class PedalboardDrive
{
public:
    using Values = PedalboardExtras::Values;

    void prepare(double sampleRate) { rate = sampleRate; reset(); }
    void reset() { channels = {}; }

    void transparent(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]);
        const auto bass = gain(v[2]), treble = gain(v[3]);
        const auto inputPole = pole(230), outputPole = pole(2900);
        const auto mode = static_cast<int>(v[4]);
        const auto headroom = mode == 0 ? 0.8f : 0.49f;
        const auto shape = [=](float x) { return soft(x, x < 0 && mode == 2 ? 0.31f : headroom); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto low = follow(state.input, sample, inputPole);
            const auto wet = nonlinear(state, (sample + (bass - 1) * low) * drive, shape);
            const auto smoothed = follow(state.high, wet, outputPole);
            return smoothed + (wet - smoothed) * treble;
        });
    }

    void american(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto saturation = v[4] * 0.01f;
        const auto drive = gain(v[1] + saturation * 7.0f);
        const auto bass = gain(v[2]), treble = gain(v[3]);
        const auto inputPole = pole(52), bassPole = pole(190), treblePole = pole(2650);
        const auto shape = [=](float sample) { return soft(sample, sample < 0 ? 0.52f : 0.77f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto input = sample - 0.7f * follow(state.input, sample, inputPole);
            const auto wet = nonlinear(state, input * drive, shape);
            const auto coloured = std::lerp(input, wet, 0.8f + saturation * 0.2f);
            const auto low = follow(state.low, coloured, bassPole);
            const auto high = coloured - follow(state.high, coloured, treblePole);
            return coloured + (bass - 1) * low + (treble - 1) * high;
        });
    }

    void gold(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto knob = v[1] * 0.01f;
        const auto drive = 1.0f + 34.0f * knob * knob;
        const auto mix = 0.1f + 0.82f * knob;
        const auto treble = gain(v[2]);
        const auto inputPole = pole(655), shelf = pole(2450);
        const auto shape = [](float x) { return 0.75f * soft(x, 0.37f) + 0.25f * std::clamp(x, -0.54f, 0.54f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto input = sample - 0.91f * follow(state.input, sample, inputPole);
            const auto wet = nonlinear(state, input * drive, shape);
            const auto combined = std::lerp(sample, wet, mix);
            return combined + (treble - 1) * (combined - follow(state.high, combined, shelf));
        });
    }

    void midDrive(juce::AudioBuffer<float>& audio, const Values& v, float clean = 0.13f, float cleanGain = 1)
    {
        const auto drive = gain(v[1]);
        const auto tone = v[2] * 0.01f;
        const auto inputPole = pole(660), ceiling = pole(1250 + 4300 * tone * tone);
        const auto shape = [](float x) { return soft(x, 0.47f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto high = sample - 0.96f * follow(state.input, sample, inputPole);
            const auto dirty = nonlinear(state, high * drive, shape);
            return clean * cleanGain * sample + (1 - clean) * follow(state.high, dirty, ceiling);
        });
    }

    void crimsonOverdrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto thick = v[6] != 0.0f;
        const auto boost = v[8] > 0.5f;
        const auto driveLift = boost && v[7] != 0.0f ? gain(8.0f) : 1.0f;
        const auto levelLift = boost && v[7] == 0.0f ? gain(5.0f) : 1.0f;
        const auto drive = gain(v[5] - (thick ? 2.0f : 6.0f));
        const auto bass = gain(v[0]) - 1, mid = gain(v[1]) - 1;
        const auto treble = gain(v[2]) - 1, presence = gain(v[3]) - 1;
        const auto inputPoint = pole(thick ? 105.0 : 69.0);
        const auto bassPoint = pole(150.0), midPoint = pole(1320.0), treblePoint = pole(2700.0);
        const auto presencePoint = pole(5100.0), top = pole(thick ? 5700.0 : 8200.0);
        const auto glide = pole(37.0);
        const auto bias = thick ? 0.13f : 0.035f;
        const auto ceiling = thick ? 0.53f : 0.79f;
        const auto centre = soft(bias, ceiling);
        const auto clip = [=](float input) { return soft(input + bias, ceiling) - centre; };

        render(audio, v[4], [&](Channel& state, float sample) {
            const auto coupled = sample - 0.82f * follow(state.coupling, sample, inputPoint);
            const auto gainAtInput = drive * follow(state.crimsonDriveLift, driveLift, glide);
            const auto clipped = nonlinear(state, coupled * gainAtInput, clip);
            const auto voiced = follow(state.finish, clipped, top);
            const auto lows = follow(state.low, voiced, bassPoint);
            const auto mids = follow(state.body, voiced, midPoint) - lows;
            const auto highs = voiced - follow(state.high, voiced, treblePoint);
            const auto air = voiced - follow(state.crimsonPresence, voiced, presencePoint);
            const auto shaped = voiced + bass * lows + mid * mids + treble * highs + presence * air;
            return shaped * follow(state.crimsonLevelLift, levelLift, glide);
        });
    }

    void goldCascade(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto driveA = gain(v[0] - 3), driveB = gain(v[2] + 2);
        const auto toneA = v[1] * 0.01f, toneB = v[3] * 0.01f;
        const auto cutA = pole(120), cutB = pole(205);
        const auto colourA = pole(1150 + 6100 * toneA * toneA);
        const auto colourB = pole(840 + 6600 * toneB * toneB);
        const auto blend = v[4] * 0.01f;
        const auto series = v[6];
        const auto bassBoost = v[7] * 0.68f;
        const auto bassCorner = pole(240);
        const auto pathStep = static_cast<float>(1.0 / std::max(1.0, 0.004 * rate));
        for (auto& state : channels)
            if (state.seriesMix < 0) state.seriesMix = series;
        const auto clipA = [](float x) { return soft(x, 0.73f); };
        const auto clipB = [](float x) {
            const auto diodes = std::clamp(x, -0.56f, 0.49f);
            return 0.73f * soft(x, 0.55f) + 0.27f * diodes;
        };

        render(audio, v[5], [&](Channel& state, float sample) {
            auto& a = state.cascade[0];
            auto& b = state.cascade[1];
            const auto inputA = sample - 0.56f * follow(a.input, sample, cutA);
            const auto first = follow(a.tone, nonlinear(a, inputA * driveA, clipA), colourA);
            auto& path = state.seriesMix;
            path += std::clamp(series - path, -pathStep, pathStep);
            const auto next = std::lerp(sample, first, path);
            const auto inputB = next - 0.73f * follow(b.input, next, cutB);
            const auto second = follow(b.tone, nonlinear(b, inputB * driveB, clipB), colourB);
            const auto combined = std::lerp(first, second, std::lerp(blend, 1.0f, path));
            return combined + bassBoost * follow(state.low, combined, bassCorner);
        });
    }

    void graniteDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto focused = v[4] != 0.f;
        const auto drive = gain(v[1]);
        const auto bass = gain(v[2]) - 1.f, treble = gain(v[3]) - 1.f;
        const auto input = pole(focused ? 165 : 76);
        const auto low = pole(235), high = pole(2140), edge = pole(focused ? 4600 : 6700);
        const auto clip = [focused](float x) {
            if (focused) return soft(1.3f * x, .56f);
            const auto clipped = std::clamp(1.75f * x, -.61f, .48f);
            return .7f * clipped + .3f * soft(x, .92f);
        };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto filtered = sample - .84f * follow(state.input, sample, input);
            const auto dirty = nonlinear(state, filtered * drive, clip);
            const auto bottom = follow(state.low, dirty, low);
            const auto top = dirty - follow(state.high, dirty, high);
            const auto coloured = dirty + bass * bottom + treble * top - (focused ? .08f : .23f) * (dirty - bottom - top);
            return follow(state.finish, coloured, edge);
        });
    }

    void radioCut(juce::AudioBuffer<float>& audio, const Values& v)
    {
        struct Voice { float drive, headroom; };
        constexpr std::array voices {Voice{0, 0.78f}, Voice{1.5f, 1.08f}, Voice{9, 0.50f}};
        const auto& voice = voices[static_cast<size_t>(juce::jlimit(0, 2, juce::roundToInt(v[4])))];
        const auto drive = gain(v[0] + voice.drive);
        const auto lowCut = juce::IIRCoefficients::makeHighPass(rate, std::min<double>(v[1], rate * 0.45));
        const auto highCut = juce::IIRCoefficients::makeLowPass(rate, std::min<double>(v[2], rate * 0.45));
        const auto clip = [limit = voice.headroom](float x) { return soft(x, limit); };
        render(audio, v[3], [&](Channel& state, float sample) {
            const auto filtered = filterSample(lowCut, state.radioLowCut, sample);
            const auto clipped = nonlinear(state, filtered * drive, clip);
            return filterSample(highCut, state.radioHighCut, clipped);
        });
    }

    void hardClip(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(0.8f * v[1] - 8.0f);
        const auto tone = v[2] * 0.01f;
        const auto coupling = pole(29), bass = pole(145), top = pole(5100);
        const auto dark = pole(255), bright = pole(1050), output = pole(6600);
        const auto diodes = [](float x) {
            constexpr float threshold = 0.36f, knee = 0.085f;
            const auto magnitude = std::abs(x);
            const auto excess = std::max(0.0f, magnitude - threshold);
            return std::copysign(std::min(magnitude, threshold) + knee * excess / (knee + excess), x);
        };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto coupled = sample - follow(state.coupling, sample, coupling);
            const auto tight = coupled - 0.79f * follow(state.input, coupled, bass);
            const auto preamp = soft(1.6f * tight, 0.75f);
            const auto wet = nonlinear(state, drive * follow(state.body, preamp, top), diodes);
            const auto low = follow(state.low, wet, dark);
            const auto high = wet - follow(state.high, wet, bright);
            return follow(state.finish, 1.35f * std::lerp(low, high, tone), output);
        });
    }

    void filteredClip(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]);
        const auto filter = v[2] * 0.01f;
        const auto bass = pole(100), clippingPole = pole(920), ceiling = pole(10000 * std::exp2(-3.8 * filter));
        const auto shape = [](float x) { return 0.82f * std::clamp(x, -0.58f, 0.58f) + 0.18f * soft(x, 0.72f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto tight = sample - 0.88f * follow(state.input, sample, bass);
            const auto preEmphasis = tight - follow(state.low, tight, clippingPole);
            const auto wet = nonlinear(state, (0.68f * tight + 0.55f * preEmphasis) * drive, shape);
            return follow(state.high, wet, ceiling);
        });
    }

    void bassDi(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]), blend = v[2] * 0.01f;
        const auto bass = gain(v[3]), mid = gain(v[4]), treble = gain(v[5]);
        const auto crossover = pole(145), cabinet = pole(4600);
        const auto bassShelf = pole(100), trebleShelf = pole(1600);
        const auto shape = [](float x) { return soft(x, x < 0 ? 0.44f : 0.66f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto upper = sample - follow(state.input, sample, crossover);
            const auto driven = nonlinear(state, upper * drive, shape);
            // The low band stays on the clean path even with Blend at 100%.
            const auto mixed = sample + blend * (follow(state.high, driven, cabinet) - upper);
            const auto low = follow(state.low, mixed, bassShelf);
            const auto high = mixed - follow(state.body, mixed, trebleShelf);
            return low * bass + (mixed - low - high) * mid + high * treble;
        });
    }

    void resonantDistortion(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[0]);
        const auto resonance = v[1] * 0.01f;
        const auto input = pole(33), bass = pole(185), ceiling = pole(11500 * std::exp2(-4.0 * v[2] * 0.01));
        const auto shape = [](float x) { return 0.55f * std::clamp(x, -0.51f, 0.63f) + 0.45f * soft(x, 0.77f); };
        render(audio, v[3], [&](Channel& state, float sample) {
            const auto tight = sample - follow(state.input, sample, input);
            const auto bottom = follow(state.low, tight, bass);
            const auto wet = nonlinear(state, (tight + 1.2f * resonance * bottom) * drive, shape);
            return follow(state.high, wet, ceiling) + resonance * 0.32f * soft(bottom * drive, 0.55f);
        });
    }

    void octaveFuzz(juce::AudioBuffer<float>& audio, const Values& v, bool fuzz)
    {
        const bool octave = v[4] > 0;
        const auto drive = gain(v[3]);
        const auto cutoff = pole(800 + 7300 * v[1] * 0.01);
        const auto input = pole(82), upper = pole(1450), lower = pole(440), octavePole = pole(88);
        const auto mid = gain(v[2]);
        const auto shape = [](float x) { return std::clamp(soft(x, 0.63f) * 1.85f, -0.79f, 0.79f); };
        render(audio, v[0], [&](Channel& state, float sample) {
            const auto band = sample - follow(state.input, sample, input);
            const auto rectified = std::abs(band);
            const auto harmonic = rectified - follow(state.octaveDc, rectified, octavePole);
            const auto dirty = fuzz ? nonlinear(state, (band + (octave ? 0.85f * harmonic : 0.0f)) * drive, shape)
                                    : harmonic * 1.9f;
            const auto shaped = follow(state.high, dirty, cutoff);
            const auto middle = follow(state.body, shaped, upper) - follow(state.low, shaped, lower);
            return shaped + (mid - 1.0f) * middle;
        });
    }

    void vintageFuzz(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const int voice = static_cast<int>(v[3]);
        const auto drive = gain(5 + v[1] * 0.27f);
        const auto offset = v[2] * 0.004f;
        const auto coupling = pole(voice == 0 ? 38 : 105);
        const auto interstage = pole(voice == 2 ? 390 : 84);
        const auto treble = pole(voice == 0 ? 3100 : 4600);
        const auto envelope = pole(12);
        render(audio, v[0], [&](Channel& s, float x) {
            const auto ac = x - follow(s.input, x, coupling);
            const auto magnitude = std::abs(ac);
            s.body = std::max(magnitude, s.body + envelope * (magnitude - s.body));
            const auto first = soft(ac * drive + offset, 0.8f) - soft(offset, 0.8f);
            const auto second = first - follow(s.low, first, interstage);
            float y = soft(second * (voice == 0 ? 2.1f : 3.7f), 0.83f);
            if (voice != 0) y = soft((y + 0.12f) * 2.0f, 0.75f) - soft(0.24f, 0.75f);
            if (voice == 2) y *= std::clamp((s.body - 0.009f) * 42.0f, 0.0f, 1.0f);
            return follow(s.high, y, treble);
        });
    }

    void twinDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto first = gain(v[1]), second = gain(v[2]);
        const auto bass = pole(190), tone = pole(1450 + 58 * v[3]);
        const auto stage = [bass](float x, float& memory, float drive, int mode) {
            if (mode == 0) return x;
            const auto low = follow(memory, x, bass);
            const auto hot = (x - 0.42f * low) * drive;
            if (mode == 1) return 1.5f * soft(hot, 1.3f);
            if (mode == 2) return soft(hot, 0.72f) + 0.16f * x;
            return std::clamp(hot, -0.56f, 0.62f);
        };
        render(audio, v[0], [&](Channel& s, float x) {
            const auto a = stage(x, s.input, first, static_cast<int>(v[4]));
            const auto b = stage(a, s.low, second, static_cast<int>(v[5]));
            if (v[4] == 0 && v[5] == 0) return x;
            return follow(s.high, b, tone);
        });
    }

    void ironwoodPreamp(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]), bass = gain(v[2]), mids = gain(v[3]), treble = gain(v[4]);
        const auto coupling = pole(46), bottom = pole(165), top = pole(2370), limit = pole(7800);
        const auto stage = [](float x) { return soft(x + 0.11f, 0.84f) - soft(0.11f, 0.84f); };
        render(audio, v[0] + v[5], [&](Channel& state, float sample) {
            const auto input = (sample - follow(state.input, sample, coupling)) * drive;
            const auto first = nonlinear(state, input, stage);
            const auto warm = follow(state.body, 1.32f * soft(first, first < 0 ? 1.05f : 1.45f), limit);
            const auto low = follow(state.low, warm, bottom);
            const auto high = warm - follow(state.high, warm, top);
            return low * bass + (warm - low - high) * mids + high * treble;
        });
    }

    void lowlineDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]), blend = v[2] * 0.01f;
        const auto bass = gain(v[3]), treble = gain(v[4]);
        const auto crossover = pole(v[5]), bassPole = pole(120), treblePole = pole(2550);
        const auto fizz = pole(6300);
        const auto clip = [](float x) { return soft(x, x >= 0 ? 0.60f : 0.36f); };
        render(audio, v[0], [&](Channel& s, float x) {
            const auto high = x - follow(s.input, x, crossover);
            const auto upper = high - follow(s.lowlineInput, high, crossover);
            const auto dirty = follow(s.body, nonlinear(s, upper * drive, clip), fizz);
            // Filter the change again so clipping products below the split stay out of the dry lows.
            const auto change = dirty - upper;
            const auto first = change - follow(s.lowlineCut[0], change, crossover);
            const auto mixed = x + blend * (first - follow(s.lowlineCut[1], first, crossover));
            const auto low = follow(s.low, mixed, bassPole);
            const auto trebleBand = mixed - follow(s.high, mixed, treblePole);
            return mixed + (bass - 1) * low + (treble - 1) * trebleBand;
        });
    }

    void relayDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]), lift = gain(v[3]);
        const auto boostFirst = v[5] == 0;
        const auto mode = static_cast<int>(v[4]);
        const auto bass = pole(mode == 1 ? 65 : 220);
        const auto colour = pole(1500 + 65 * v[2]);
        const auto clip = [mode](float x) {
            if (mode == 1) return soft(x, 1.6f);
            if (mode == 2) return soft(x, x >= 0 ? 0.68f : 0.35f);
            return soft(x, 0.55f);
        };
        render(audio, v[0], [&](Channel& s, float x) {
            const auto input = boostFirst ? x * lift : x;
            const auto low = follow(s.input, input, bass);
            const auto dirty = nonlinear(s, (input - (mode == 1 ? 0.16f : 0.63f) * low) * drive, clip);
            const auto toned = std::lerp(follow(s.high, dirty, colour), dirty, 0.15f);
            return boostFirst ? toned : toned * lift;
        });
    }

    void glassforgeDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto boostMode = static_cast<int>(v[4]), ampVoice = static_cast<int>(v[5]);
        if (boostMode == 0 && ampVoice == 0) return;

        const auto boost = v[0] / 100.0f;
        const auto boostGain = 1.5f + 27.0f * boost * boost;
        const auto blend = 0.22f + 0.56f * boost;
        const auto threshold = boostMode == 2 ? 0.78f : 0.36f;
        const auto treble = gain(v[1]);
        const auto boostCut = pole(620), boostShelf = pole(2350);

        const auto bloom = ampVoice == 2;
        const auto ampGain = gain(v[2] + (bloom ? 5.0f : 0.0f));
        const auto ampLow = pole(240), ampMid = pole(1250);
        const auto tone = pole(1600.0 + 60.0 * v[3]);
        const auto bias = bloom ? 0.14f : 0.035f;
        const auto headroom = bloom ? 0.55f : 0.9f;
        const auto idle = soft(bias, headroom);

        render(audio, 0, [&](Channel& s, float x) {
            if (boostMode != 0)
            {
                const auto input = x - 0.82f * follow(s.input, x, boostCut);
                const auto clipped = nonlinear(s, input * boostGain, [threshold](float hot) { return soft(hot, threshold); });
                x = std::lerp(x, clipped, blend);
                x += (treble - 1.0f) * (x - follow(s.high, x, boostShelf));
            }
            if (ampVoice == 0) return x;

            const auto low = follow(s.low, x, ampLow);
            const auto mids = follow(s.octaveDc, x, ampMid) - low;
            const auto driven = (x - 0.26f * low + (bloom ? 0.58f : 0.0f) * mids) * ampGain;
            const auto saturated = soft(driven + bias, headroom) - idle;
            return (bloom ? 0.86f : 0.92f) * follow(s.body, saturated, tone);
        });
    }

    void spectrumDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto drive = gain(v[1]), contour = (v[2] - 50) * 0.014f;
        const auto input = pole(v[3] > 0 ? 205 : 45), low = pole(270), high = pole(2300);
        render(audio, v[0], [&](Channel& s, float x) {
            const auto hot = (x - follow(s.input, x, input)) * drive;
            const auto clipped = 0.86f * soft(hot, 0.8f) + 0.14f * x;
            const auto bass = follow(s.low, clipped, low);
            const auto treble = clipped - follow(s.high, clipped, high);
            return clipped + contour * (bass + treble);
        });
    }

    void openDrive(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const bool high = v[3] > 0;
        const auto bass = pole(high ? 340 : 110), tone = pole(1400 + 63 * v[2]);
        const auto drive = gain(v[1] + (high ? 3 : 0));
        render(audio, v[0], [&](Channel& s, float x) {
            const auto filtered = x - 0.64f * follow(s.input, x, bass);
            const auto clipped = nonlinear(s, filtered * drive, [](float hot) {
                const float threshold = hot > 0 ? 0.69f : 0.91f;
                const auto magnitude = std::abs(hot);
                return std::copysign(std::min(magnitude, threshold)
                    + 0.13f * std::tanh(std::max(0.0f, magnitude - threshold)), hot);
            });
            return follow(s.high, clipped, tone);
        });
    }

    void vintageBoost(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const int mode = static_cast<int>(v[2]);
        const auto input = pole(mode == 0 ? 160 + 9 * v[1] : 48);
        const auto drive = gain(v[0]);
        const auto top = pole(4300 + 55 * v[1]);
        render(audio, 0, [&](Channel& s, float x) {
            const auto bass = follow(s.input, x, input);
            if (mode == 2) return soft(x * drive, 2.6f);
            const auto hot = (x - (mode == 0 ? 0.94f : 0.22f) * bass) * drive;
            const auto bias = mode == 0 ? 0.17f : 0.39f;
            const auto limit = mode == 0 ? 0.82f : 1.35f;
            return follow(s.high, soft(hot + bias, limit) - soft(bias, limit), top);
        });
    }

private:
    struct CascadeStage { float input = 0, tone = 0, previous = 0; };
    struct Channel
    {
        float input = 0, low = 0, high = 0, previous = 0, dc = 0, body = 0, octaveDc = 0;
        float lowlineInput = 0, coupling = 0, finish = 0;
        float crimsonDriveLift = 1, crimsonLevelLift = 1, crimsonPresence = 0;
        std::array<float, 2> lowlineCut {}, radioLowCut {}, radioHighCut {};
        std::array<CascadeStage, 2> cascade {};
        float seriesMix = -1.0f;
    };
    std::array<Channel, 2> channels {};
    double rate = 48000;

    float pole(double hz) const
    {
        return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * std::min(hz, rate * 0.45) / rate));
    }
    static float follow(float& state, float input, float amount) { return state += (input - state) * amount; }
    static float gain(float db) { return juce::Decibels::decibelsToGain(db); }
    static float soft(float sample, float limit) { return limit * std::tanh(sample / limit); }

    static float filterSample(const juce::IIRCoefficients& filter, std::array<float, 2>& state, float input)
    {
        const auto& c = filter.coefficients;
        const auto output = c[0] * input + state[0];
        state[0] = c[1] * input - c[3] * output + state[1];
        state[1] = c[2] * input - c[4] * output;
        return output;
    }

    template<typename State, typename Shape>
    static float nonlinear(State& state, float input, const Shape& shape)
    {
        const auto midpoint = (state.previous + input) * 0.5f;
        state.previous = input;
        return 0.5f * (shape(midpoint) + shape(input));
    }

    template<typename Process>
    void render(juce::AudioBuffer<float>& audio, float level, const Process& process)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto output = gain(level);
        const auto dcPole = pole(11);
        for (size_t lane = 0; lane < channels.size(); ++lane)
        {
            auto& state = channels[lane];
            auto* samples = audio.getWritePointer(static_cast<int>(lane));
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto value = process(state, samples[i]);
                samples[i] = (value - follow(state.dc, value, dcPole)) * output;
            }
        }
    }
};
}
