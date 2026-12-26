#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <vector>

namespace studio
{
enum class PedalType : unsigned
{
    tuner = 0, gate, blues, super, distortion, delay, reverb,
    equalizer, metal, fuzz, overdrive, hyperFuzz, chorus, tremolo, flanger, harmonist, synth, compressor,
    wah, phaser, booster, polyPitch, swell, rotary, vibe,
    transparentDrive, americanDrive, goldDrive, midDrive, hardClip, filteredClip, split, routeMix,
    chordHold, acousticSim, stereoDetune, harmonicTremolo, pitchVibrato, slicer, feedback, octaveMixer,
    sustainFuzz, tapeHeads, bucketEcho, filterMatrix, diodeDrive, deepChorus, bassDi,
    chainsaw, dimension, touchEcho, dualDigital, overtone, turboDrive, blendDrive, crunchLead,
    warpDelay, glitchDelay, keyHarmony, keyedGate, bassChorus, bassLimit, bassSynth,
    expressionPitch, octaveFuzz, resonantDistortion, compactReverb,
    parametricEq, ringMod, loFi, looper, scaleHarmony, pitchEcho, biasFuzz, octaveOrgan, graphicEq, triChorus, dualPitch, vintageFuzz, twinDrive, spectrumDrive, openDrive,
    vintageBoost, envelopeFilter, fetComp, opticalTrem, glassforgeDrive,
    railSweep, lowlineDrive, centerlineBoost, relayDrive, twinCabinet,
    tailguardGate, clearpathGate,
    ironwoodPreamp, squarefoldSynth, cabinetSpin, breakwaterReverb,
    ivoryLift, violetSweep, blueRelay, amberSustain, midnightMotion, aquaChorus, parallelDrive, crimsonOverdrive,
    goldCascade, radioCut, hushGate, contourComp, graniteDrive,
    tideChorus, prismFlange, cascadePhase, signalDelay, glimmerReverb, envelopeTremolo
};

class PedalboardExtras
{
public:
    using Values = std::array<float, 9>;

    void prepare(double sampleRate, int type)
    {
        rate = sampleRate;
        const auto capacity = static_cast<size_t>(std::ceil(0.065 * rate)) + 2;
        for (size_t i = 0; i < lines.size(); ++i)
            if (type == -1 || type == static_cast<int>(PedalType::chorus) + static_cast<int>(i) ||
                ((type == static_cast<int>(PedalType::midnightMotion) || type == static_cast<int>(PedalType::aquaChorus) ||
                  type == static_cast<int>(PedalType::tideChorus)) && i == 0))
                for (auto& channel : lines[i].audio) channel.resize(capacity);
        if (type == -1 || type == static_cast<int>(PedalType::railSweep) || type == static_cast<int>(PedalType::prismFlange))
            for (auto& channel : sweep.audio) channel.resize(static_cast<size_t>(std::ceil(0.014 * rate)) + 2);
        reset();
    }

    void reset()
    {
        for (auto& line : lines) line.reset();
        sweep.reset();
        sweepDelay = {};
        tone = {};
        chorusLow = chorusHigh = {};
        synthState = {};
    }

    void railSweep(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto centre = rate * v[0] * 0.001;
        const auto width = v[2] > 0 ? std::min(centre - 0.00024 * rate, 0.004 * rate) * v[1] * 0.01 : 0.0;
        const auto step = v[2] / rate;
        const auto feedback = v[3] * 0.01f;
        const auto glide = -std::expm1(-1 / (0.007 * rate));
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (size_t lane = 0; lane < samples.size(); ++lane)
            {
                const auto target = centre + width * std::sin(circle * (sweep.phase + lane * 0.22));
                auto& delay = sweepDelay[lane];
                delay = sweep.written == 0 ? target : delay + glide * (target - delay);
                const auto wet = sweep.read(lane, delay);
                auto& dry = samples[lane][i];
                sweep.audio[lane][static_cast<size_t>(sweep.cursor)] = dry + feedback * wet;
                dry = 0.58f * dry + 0.42f * wet;
            }
            sweep.next();
            sweep.phase += step;
            sweep.phase -= std::floor(sweep.phase);
        }
    }

    void tideChorus(juce::AudioBuffer<float>& audio, const Values& v)
    {
        auto& delay = lines[0];
        const auto mix = v[0] * .01f;
        const auto voices = static_cast<int>(v[3]) + 1;
        const auto crossover = pole(170);
        const auto depthMs = v[2] * .05;
        std::array channels {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            for (size_t lane = 0; lane < channels.size(); ++lane)
            {
                auto& dry = channels[lane][frame];
                const auto top = dry - lowPass(chorusLow[lane], dry, crossover);
                float wet = 0;
                for (int voice = 0; voice < voices; ++voice)
                {
                    const auto phase = delay.phase + lane * .27 + voice * .29;
                    const auto milliseconds = 12 + voice * 2.9 + depthMs * std::sin(circle * phase);
                    wet += delay.read(lane, rate * milliseconds * .001);
                }
                delay.audio[lane][static_cast<size_t>(delay.cursor)] = top;
                dry += mix * (wet / static_cast<float>(voices) - top * .25f);
            }
            delay.next();
            delay.phase += v[1] / rate;
            delay.phase -= std::floor(delay.phase);
        }
    }

    void prismFlange(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto mode = static_cast<int>(v[4]);
        const auto mix = v[3] * .01f;
        const auto glide = -std::expm1(-1 / (.007 * rate));
        std::array channels {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            for (size_t lane = 0; lane < channels.size(); ++lane)
            {
                const auto phase = std::fmod(sweep.phase + lane * .19, 1.0);
                const auto sine = .5 + .5 * std::sin(circle * phase);
                const auto travel = mode == 0 ? sine : mode == 1 ? phase : mode == 2 ? std::floor(4 * sine) / 4 : .5;
                const auto milliseconds = mode == 3 ? .3 + .07 * v[1] : .32 + .069 * v[1] * travel;
                const auto target = rate * milliseconds * .001;
                auto& offset = sweepDelay[lane];
                offset = sweep.written == 0 ? target : std::lerp(offset, target, glide);
                auto& dry = channels[lane][frame];
                const auto wet = sweep.read(lane, offset);
                sweep.audio[lane][static_cast<size_t>(sweep.cursor)] = dry + v[2] * .009f * wet;
                dry = std::lerp(dry, wet - .25f * dry, mix);
            }
            sweep.next();
            sweep.phase += v[0] / rate;
            sweep.phase -= std::floor(sweep.phase);
        }
    }

    void alignPhase(PedalType kind, double cycles)
    {
        // Tremolo reaches full level on the beat.
        cycles += kind == PedalType::tremolo ? 0.25 : 0.0;
        lines[static_cast<size_t>(kind) - static_cast<size_t>(PedalType::chorus)].phase = cycles - std::floor(cycles);
    }

    void process(PedalType kind, juce::AudioBuffer<float>& audio, const Values& values)
    {
        if (kind == PedalType::equalizer || kind == PedalType::metal || kind == PedalType::fuzz ||
            kind == PedalType::overdrive || kind == PedalType::hyperFuzz)
            drive(kind, audio, values);
        else if (kind == PedalType::synth)
            synth(audio, values);
        else
            modulate(kind, audio, values);
    }

    void aquaChorus(juce::AudioBuffer<float>& audio, const Values& v)
    {
        modulate(PedalType::chorus, audio, {v[0], v[1], v[2], 0, v[3], v[4]});
    }

private:
    static constexpr auto circle = juce::MathConstants<double>::twoPi;

    struct Delay
    {
        float read(size_t channel, double requested) const
        {
            const auto length = static_cast<int>(audio[channel].size());
            const auto delay = std::clamp(requested, 1.0, length - 2.0);
            const auto whole = static_cast<int>(delay);
            if (written <= whole) return 0;
            const auto index = (cursor + length - whole) % length;
            const auto& samples = audio[channel];
            return std::lerp(samples[static_cast<size_t>(index)], samples[static_cast<size_t>((index + length - 1) % length)],
                             static_cast<float>(delay - whole));
        }

        void next()
        {
            const auto length = static_cast<int>(audio.front().size());
            if (++cursor == length) cursor = 0;
            if (written < length) ++written;
        }

        void reset() { cursor = written = 0; phase = 0; }
        std::array<std::vector<float>, 2> audio;
        int cursor = 0, written = 0;
        double phase = 0;
    };

    float pole(double hz) const { return static_cast<float>(-std::expm1(-circle * std::min(hz, rate * 0.45) / rate)); }
    static float lowPass(float& state, float input, float step) { return state += step * (input - state); }
    static float gain(float db) { return juce::Decibels::decibelsToGain(db); }

    void drive(PedalType kind, juce::AudioBuffer<float>& audio, const Values& values)
    {
        const auto eq = kind == PedalType::equalizer;
        const auto metal = kind == PedalType::metal;
        const auto index = static_cast<size_t>(kind) - static_cast<size_t>(PedalType::equalizer);
        const auto output = gain(values[0]);
        const auto saturation = gain(values[1]);
        const auto low = gain(values[2]), mid = gain(values[3]), high = gain(values[4]);
        const auto bottom = pole(metal ? values[5] * 0.44 : 220.0);
        const auto top = pole(metal ? values[5] * 2.3 : 2300.0);
        const auto colour = pole(750 + 6000 * std::clamp(values[2] * 0.01f, 0.0f, 1.0f));
        const auto highPass = pole(metal ? 180 : 90), dc = pole(24);
        for (size_t lane = 0; lane < 2; ++lane)
        {
            auto* outputSamples = audio.getWritePointer(static_cast<int>(lane));
            auto& state = tone[index][lane];
            for (int frame = 0; frame < audio.getNumSamples(); ++frame)
            {
                auto processed = outputSamples[frame];
                if (!eq)
                {
                    const auto filtered = processed - lowPass(state.input, processed, highPass);
                    const auto x = std::clamp(filtered * saturation, -32.0f, 32.0f);
                    const auto clip = [](float sample) { return sample / std::sqrt(1 + sample * sample); };
                    if (metal) processed = 0.72f * std::clamp(1.25f * x, -1.0f, 1.0f) + 0.28f * clip(x * 0.4f);
                    else if (kind == PedalType::fuzz) processed = clip(3 * x + 0.26f) - clip(0.26f);
                    else if (kind == PedalType::hyperFuzz)
                        processed = std::lerp(clip(2.5f * x), clip(4.2f * std::abs(x)), values[3] * 0.01f);
                    else processed = clip(x);
                    processed -= lowPass(state.dc, processed, dc);
                }
                if (eq || metal)
                {
                    const auto bass = lowPass(state.low, processed, bottom);
                    const auto treble = processed - lowPass(state.high, processed, top);
                    processed = bass * low + (processed - bass - treble) * mid + treble * high;
                }
                else processed = lowPass(state.high, processed, colour);
                outputSamples[frame] = output * processed;
            }
        }
    }

    void modulate(PedalType kind, juce::AudioBuffer<float>& audio, const Values& values)
    {
        const auto harmony = kind == PedalType::harmonist;
        const auto index = static_cast<size_t>(kind) - static_cast<size_t>(PedalType::chorus);
        auto& line = lines[index];
        const auto chorusMode = kind == PedalType::chorus ? static_cast<int>(values[3]) : 0;
        const auto shapeChorus = kind == PedalType::chorus && (values[4] != 0 || values[5] != 0);
        const auto lowGain = shapeChorus ? juce::Decibels::decibelsToGain(values[4]) - 1 : 0;
        const auto highGain = shapeChorus ? juce::Decibels::decibelsToGain(values[5]) - 1 : 0;
        const auto lowPole = shapeChorus ? pole(330) : 0;
        const auto highPole = shapeChorus ? pole(2400) : 0;
        const auto baseDelay = rate * (kind == PedalType::flanger ? 0.0035 : chorusMode == 1 ? 0.018 : 0.013);
        const auto depth = values[1] * 0.01f;
        const auto mix = (harmony ? values[1] : values[2]) * 0.01f;
        const auto feedback = kind == PedalType::flanger ? values[3] * 0.009f : 0.0f;
        const auto interval = static_cast<size_t>(values[0]);
        constexpr std::array semitones {-12.0, -7.0, -5.0, 3.0, 4.0, 5.0, 7.0, 12.0};
        const auto grain = rate * 0.042;
        const auto shift = harmony ? (1 - std::exp2(semitones[std::min(interval, semitones.size() - 1)] / 12)) / grain
                                   : values[0] / rate;
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (size_t lane = 0; lane < samples.size(); ++lane)
            {
                auto& dry = samples[lane][i];
                const auto wave = std::sin(circle * (line.phase + lane * (chorusMode == 1 ? 0.42 : 0.18)));
                if (kind == PedalType::tremolo)
                {
                    dry *= 1 - mix * depth * static_cast<float>(0.5 - 0.5 * wave);
                    continue;
                }
                auto processed = 0.0f;
                if (harmony)
                {
                    const auto grainAt = [&](double at) {
                        const auto weight = 0.5 - 0.5 * std::cos(circle * at);
                        return static_cast<float>(weight) * line.read(lane, 1 + at * grain);
                    };
                    processed = grainAt(line.phase) + grainAt(std::fmod(line.phase + 0.5, 1.0));
                }
                else processed = line.read(lane, baseDelay * (1 + 0.8 * depth * wave));
                line.audio[lane][static_cast<size_t>(line.cursor)] = dry + feedback * processed;
                if (shapeChorus)
                {
                    chorusLow[lane] += lowPole * (processed - chorusLow[lane]);
                    chorusHigh[lane] += highPole * (processed - chorusHigh[lane]);
                    processed += lowGain * chorusLow[lane] + highGain * (processed - chorusHigh[lane]);
                }
                dry = std::lerp(dry, processed, chorusMode == 2 ? 1.0f : mix);
            }
            line.next();
            line.phase += shift;
            line.phase -= std::floor(line.phase);
        }
    }

    void synth(juce::AudioBuffer<float>& audio, const Values& values)
    {
        const auto mix = values[0] * 0.01f;
        const auto octave = std::exp2(static_cast<double>(values[2]) - 1);
        const auto colour = pole(values[3]);
        const auto inputLow = pole(720), inputHigh = pole(42), envelopeRate = pole(14);
        auto& state = synthState;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto signal = (left[i] + right[i]) * 0.5f;
            const auto band = lowPass(state.low, signal, inputLow);
            const auto detected = band - lowPass(state.high, band, inputHigh);
            lowPass(state.envelope, std::abs(detected), envelopeRate);
            if (state.samples < rate) ++state.samples;
            if (detected < -0.003f) state.ready = true;
            if (detected > 0.003f && state.ready)
            {
                if (state.samples >= rate / 850 && state.samples <= rate / 45)
                    state.target = std::lerp(state.target, 1.0 / state.samples, 0.35);
                state.samples = 0;
                state.ready = false;
            }
            state.increment += 0.006 * (state.target - state.increment);
            state.phase += state.increment * octave;
            state.phase -= std::floor(state.phase);
            auto wave = static_cast<float>(std::sin(circle * state.phase));
            if (values[1] == 1) wave = static_cast<float>(4 * std::abs(state.phase - 0.5) - 1);
            if (values[1] == 2) wave += 0.32f * static_cast<float>(std::sin(circle * state.phase * 3));
            const auto toneSample = lowPass(state.colour, wave, colour) * std::min(1.0f, 2 * state.envelope);
            const auto blend = state.target > 0 && state.samples < rate / 20 ? mix : 0.0f;
            state.wet += 0.004f * (blend - state.wet);
            left[i] = std::lerp(left[i], toneSample, state.wet);
            right[i] = std::lerp(right[i], toneSample, state.wet);
        }
    }

    struct Filter { float input = 0, dc = 0, low = 0, high = 0; };
    struct SynthState
    {
        float low = 0, high = 0, envelope = 0, colour = 0, wet = 0;
        double phase = 0, target = 0, increment = 0;
        int samples = 0;
        bool ready = false;
    };
    std::array<std::array<Filter, 2>, 5> tone {};
    std::array<float, 2> chorusLow {}, chorusHigh {};
    std::array<Delay, 4> lines;
    Delay sweep;
    std::array<double, 2> sweepDelay {};
    SynthState synthState;
    double rate = 48000;
};
}
