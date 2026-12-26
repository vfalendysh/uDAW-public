#pragma once

#include "../../Daw/MidiPattern.h"
#include <array>
#include <bitset>
#include <numbers>
#include <optional>

struct SynthSettings
{
    static constexpr std::array shapes {"Saw", "Square", "Triangle", "Sine"};
    static constexpr std::array divisions {"1/1", "1/2", "1/4", "1/8", "1/16", "1/32"};
    static constexpr std::array<double, 6> divisionBeats {4, 2, 1, 0.5, 0.25, 0.125};
    static constexpr std::array presets {"Warm Bass", "Bright Lead", "Soft Pad", "Pulse Arp", "FM Bell", "FM Keys"};

    struct Layer
    {
        int shape = 3, semitones = 0;
        float level = 0;
        bool operator==(const Layer&) const = default;
    };

    int oscA = 0, oscB = 2, octaveB = -1, lfoRate = 2, arpRate = 0;
    float blend = 30, detune = 6, cutoff = 900, resonance = 29;
    float attack = 10, decay = 205, sustain = 63, release = 160, lfoDepth = 0;
    std::array<Layer, 2> layers {};
    int transpose = 0;
    bool frequencyModulation = false;

    struct Control
    {
        const char* name;
        const char* unit;
        float low, high;
        float SynthSettings::* value;
    };
    static const std::array<Control, 9> controls;
    static SynthSettings preset(int);
    bool valid() const;
    bool operator==(const SynthSettings&) const = default;
};

inline const std::array<SynthSettings::Control, 9> SynthSettings::controls {{
    {"Blend", "%", 0, 100, &SynthSettings::blend},
    {"Detune", " cents", -40, 40, &SynthSettings::detune},
    {"Cutoff", " Hz", 50, 12000, &SynthSettings::cutoff},
    {"Resonance", "%", 0, 85, &SynthSettings::resonance},
    {"Attack", " ms", 3, 2000, &SynthSettings::attack},
    {"Decay", " ms", 10, 2500, &SynthSettings::decay},
    {"Sustain", "%", 0, 100, &SynthSettings::sustain},
    {"Release", " ms", 10, 2500, &SynthSettings::release},
    {"LFO depth", "%", 0, 100, &SynthSettings::lfoDepth}
}};

inline SynthSettings SynthSettings::preset(int index)
{
    switch (index)
    {
        case 1: return {0, 1, 0, 2, 0, 36, 12, 3600, 38, 9, 180, 79, 125, 7};
        case 2: return {2, 0, 0, 1, 0, 30, -10, 2270, 18, 420, 720, 67, 790, 14};
        case 3: return {1, 0, -1, 3, 4, 23, 6, 2100, 43, 14, 170, 52, 110, 33};
        case 4: return {3, 3, 1, 2, 0, 72, 10, 9200, 5, 4, 950, 18, 750, 0, {}, 0, true};
        case 5: return {3, 3, 0, 2, 0, 42, 0, 5400, 12, 7, 500, 55, 420, 0, {}, 0, true};
        default: return {};
    }
}

inline bool SynthSettings::valid() const
{
    if (!juce::isPositiveAndBelow(oscA, 4) || !juce::isPositiveAndBelow(oscB, 4) || octaveB < -2 || octaveB > 2 ||
        !juce::isPositiveAndBelow(lfoRate, 6) || !juce::isPositiveAndBelow(arpRate, 7) || transpose < -24 || transpose > 24)
        return false;
    for (const auto& layer : layers)
        if (!juce::isPositiveAndBelow(layer.shape, 4) || layer.semitones < -24 || layer.semitones > 24 ||
            !std::isfinite(layer.level) || layer.level < 0 || layer.level > 100)
            return false;
    return std::all_of(controls.begin(), controls.end(), [this](const auto& control) {
        const auto value = this->*control.value;
        return std::isfinite(value) && value >= control.low && value <= control.high;
    });
}

class AnalogSynth
{
public:
    void reset()
    {
        voices = {};
        sustained = {};
        bend = {};
        held = {};
        ladder = {};
        activeKey = -1;
        renderedStep = -1;
        activeArpRate = -1;
        arpSustain = {};
        heldCount = 0;
        lastPatch.reset();
    }

    void render(const SynthSettings& patch, const juce::MidiBuffer& events, float* left, float* right,
                int count, double rate, int64_t start, double bpm, std::optional<double> quarter = {})
    {
        if (patch.arpRate != activeArpRate)
        {
            reset();
            activeArpRate = patch.arpRate;
        }
        if (!lastPatch)
            lastPatch = patch;
        const auto transitionFrames = std::max(1, std::min(count, static_cast<int>(rate * 0.005)));
        const auto framesPerBeat = rate * 60 / bpm;
        const auto phaseFrame = quarter ? *quarter * framesPerBeat : static_cast<double>(start);
        if (patch.arpRate)
        {
            arpEvents.clear();
            scheduleArp(patch, events, count, phaseFrame, framesPerBeat);
            renderNotes(patch, arpEvents, left, right, count, rate, transitionFrames);
        }
        else
            renderNotes(patch, events, left, right, count, rate, transitionFrames);
        lastPatch = patch;

        const auto framesPerLfo = framesPerBeat * SynthSettings::divisionBeats[static_cast<size_t>(patch.lfoRate)];
        const auto feedback = patch.resonance * 0.037f;
        constexpr auto tau = 2 * std::numbers::pi;
        const auto coefficient = [rate](double cutoff) {
            return static_cast<float>(1 - std::exp(-tau * std::min(rate * 0.16, cutoff) / rate));
        };
        const auto steady = coefficient(patch.cutoff);
        for (int i = 0; i < count; ++i)
        {
            const auto weight = patch.lfoDepth <= 0 ? steady : coefficient(patch.cutoff * (1 + 0.0082 * patch.lfoDepth *
                std::sin(tau * std::fmod(phaseFrame + i, framesPerLfo) / framesPerLfo)));
            auto sample = std::tanh(left[i] - feedback * ladder.back());
            for (auto& stage : ladder)
            {
                stage += weight * (sample - stage);
                sample = stage;
            }
            left[i] = right[i] = sample;
        }
    }

    AnalogSynth() { arpEvents.ensureSize(2048); }

private:
    enum class Stage { attack, decay, sustain, release };

    struct Voice
    {
        double phaseA = 0, phaseB = 0, frequency = 0;
        float level = 0, velocity = 0, releaseStart = 0;
        int key = -1, channel = 0;
        bool held = false;
        Stage stage = Stage::attack;
        std::array<double, 2> layerPhases {};
    };

    struct ArpPitch
    {
        std::array<juce::uint8, 16> velocity {};
        std::bitset<16> down;
    };

    static double bandlimit(double phase, double step)
    {
        if (phase < step)
        {
            const auto ramp = phase / step;
            return ramp + ramp - ramp * ramp - 1;
        }
        if (phase > 1 - step)
        {
            const auto ramp = (phase - 1) / step;
            return ramp * ramp + ramp + ramp + 1;
        }
        return 0;
    }

    static double oscillator(int shape, double phase, double step)
    {
        switch (shape)
        {
            case 0: return 2 * phase - 1 - bandlimit(phase, step);
            case 1: return (phase < 0.5 ? 1.0 : -1.0) + bandlimit(phase, step) - bandlimit(std::fmod(phase + 0.5, 1.0), step);
            case 2: return 1 - 4 * std::abs(phase - 0.5);
            default: return std::sin(2 * std::numbers::pi * phase);
        }
    }

    void apply(const juce::MidiMessage& message)
    {
        const auto channel = message.getChannel() - 1;
        if (!juce::isPositiveAndBelow(channel, 16))
            return;
        if (message.isNoteOn())
        {
            auto voice = std::find_if(voices.begin(), voices.end(), [](const Voice& value) { return value.key < 0; });
            if (voice == voices.end())
                voice = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) { return a.level < b.level; });
            const auto key = message.getNoteNumber();
            *voice = {0, 0.15, juce::MidiMessage::getMidiNoteInHertz(key), 0, message.getFloatVelocity(), 0, key, channel, true};
        }
        else if (message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (auto& voice : voices)
                if (voice.channel == channel && (!message.isNoteOff() || voice.key == message.getNoteNumber()))
                {
                    voice.held = false;
                    if (message.isAllSoundOff()) voice = {};
                }
        }
        else if (message.isSustainPedalOn() || message.isSustainPedalOff())
            sustained[static_cast<size_t>(channel)] = message.isSustainPedalOn();
        else if (message.isControllerOfType(121))
        {
            sustained[static_cast<size_t>(channel)] = false;
            bend[static_cast<size_t>(channel)] = 0;
        }
        else if (message.isPitchWheel())
            bend[static_cast<size_t>(channel)] = (message.getPitchWheelValue() - 8192) / 8192.0;
    }

    void renderNotes(const SynthSettings& patch, const juce::MidiBuffer& events, float* left, float* right,
                     int count, double rate, int transitionFrames)
    {
        int rendered = 0;
        for (const auto event : events)
        {
            const auto at = juce::jlimit(rendered, count, event.samplePosition);
            renderVoices(patch, left, right, rendered, at, rate, transitionFrames);
            apply(event.getMessage());
            rendered = at;
        }
        renderVoices(patch, left, right, rendered, count, rate, transitionFrames);
    }

    void renderVoices(const SynthSettings& patch, float* left, float* right, int first, int end, double rate, int transitionFrames)
    {
        const auto attack = static_cast<float>(1000 / (patch.attack * rate));
        const auto release = static_cast<float>(1000 / (patch.release * rate));
        const auto sustain = patch.sustain * 0.01f;
        const auto decay = static_cast<float>((1 - sustain) * 1000 / (patch.decay * rate));
        const auto tuning = std::exp2(patch.octaveB + patch.detune / 1200.0);
        const auto pitchShift = std::exp2(patch.transpose / 12.0);
        const auto& previous = *lastPatch;
        const bool changingWaves = previous.oscA != patch.oscA || previous.oscB != patch.oscB ||
            previous.blend != patch.blend || previous.layers != patch.layers ||
            previous.frequencyModulation != patch.frequencyModulation;
        const auto waveAt = [](int shape, int oldShape, double phase, double step, double fade) {
            const auto current = oscillator(shape, phase, step);
            return shape == oldShape || fade >= 1 ? current : std::lerp(oscillator(oldShape, phase, step), current, fade);
        };
        for (auto& voice : voices)
        {
            if (voice.key < 0)
                continue;
            const auto channel = static_cast<size_t>(voice.channel);
            if (!(voice.held || sustained[channel]) && voice.stage != Stage::release)
            {
                voice.stage = Stage::release;
                voice.releaseStart = voice.level;
            }
            const auto normalized = voice.frequency * pitchShift * std::exp2(bend[channel] / 6) / rate;
            const auto stepA = std::min(0.45, normalized);
            const auto stepB = std::min(0.45, normalized * tuning);
            std::array<double, 2> layerSteps {};
            for (size_t layer = 0; layer < patch.layers.size(); ++layer)
                layerSteps[layer] = std::min(0.45, normalized * std::exp2(patch.layers[layer].semitones / 12.0));
            for (int i = first; i < end; ++i)
            {
                if (voice.stage == Stage::attack)
                {
                    voice.level = std::min(1.0f, voice.level + attack);
                    if (voice.level >= 1) voice.stage = Stage::decay;
                }
                else if (voice.stage == Stage::decay)
                {
                    voice.level = std::max(sustain, voice.level - decay);
                    if (voice.level <= sustain) voice.stage = Stage::sustain;
                }
                else if (voice.stage == Stage::sustain)
                    voice.level = sustain;
                else
                    voice.level = std::max(0.0f, voice.level - voice.releaseStart * release);
                const auto fade = changingWaves ? std::min(1.0, static_cast<double>(i + 1) / transitionFrames) : 1.0;
                const auto mix = std::lerp(previous.blend, patch.blend, static_cast<float>(fade)) * 0.01f;
                const auto waveA = waveAt(patch.oscA, previous.oscA, voice.phaseA, stepA, fade);
                const auto waveB = waveAt(patch.oscB, previous.oscB, voice.phaseB, stepB, fade);
                auto wave = std::lerp(waveA, waveB, static_cast<double>(mix));
                if (patch.frequencyModulation || previous.frequencyModulation)
                {
                    auto phase = voice.phaseA + 0.52 * mix * (0.22 + 0.78 * voice.level) * waveB;
                    phase -= std::floor(phase);
                    const auto modulated = waveAt(patch.oscA, previous.oscA, phase, stepA, fade);
                    const auto amount = std::lerp(previous.frequencyModulation ? 1.0 : 0.0,
                                                  patch.frequencyModulation ? 1.0 : 0.0, fade);
                    wave = std::lerp(wave, modulated, amount);
                }
                float total = 1.0f;
                for (size_t layer = 0; layer < patch.layers.size(); ++layer)
                {
                    const auto& current = patch.layers[layer];
                    const auto& old = previous.layers[layer];
                    if (current.level == 0 && old.level == 0)
                        continue;
                    const auto level = std::lerp(old.level, current.level, static_cast<float>(fade)) * 0.01f;
                    auto& phase = voice.layerPhases[layer];
                    if (level > 0)
                    {
                        wave += level * waveAt(current.shape, old.shape, phase, layerSteps[layer], fade);
                        total += level;
                    }
                    phase += layerSteps[layer];
                    phase -= std::floor(phase);
                }
                const auto sample = static_cast<float>(wave / total) * voice.level * voice.velocity * 0.23f;
                left[i] += sample;
                right[i] += sample;
                voice.phaseA += stepA;
                voice.phaseA -= std::floor(voice.phaseA);
                voice.phaseB += stepB;
                voice.phaseB -= std::floor(voice.phaseB);
            }
            if (voice.stage == Stage::release && voice.level <= 0)
                voice = {};
        }
    }

    void scheduleArp(const SynthSettings& patch, const juce::MidiBuffer& events, int count, double start, double framesPerBeat);

    std::array<Voice, 8> voices;
    std::array<bool, 16> sustained {};
    std::array<double, 16> bend {};
    std::array<ArpPitch, 128> held {};
    std::array<float, 4> ladder {};
    juce::MidiBuffer arpEvents;
    std::optional<SynthSettings> lastPatch;
    int activeKey = -1, activeChannel = 1, activeArpRate = -1;
    int64_t renderedStep = -1;
    std::array<bool, 16> arpSustain {};
    int heldCount = 0;
};
