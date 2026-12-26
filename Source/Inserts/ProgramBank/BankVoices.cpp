#include "BankVoices.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio::programBank
{
namespace
{
float tame(float sample)
{
    const float over = std::abs(sample) - .8f;
    if (over <= 0) return sample;
    return std::copysign(.8f + over / (1.f + 5.f * over), sample);
}

// Time in ms to reach -80 dB. Multipliers are calculated on note-on only.
float fade(float duration, float tick)
{
    return std::exp(-9210.34f * tick / duration);
}
}

void Voices::prepare(double sampleRate)
{
    tick = 1.f / static_cast<float>(std::max(8000., sampleRate));
    for (size_t i = 0; i < wave.size(); ++i)
        wave[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * i / (wave.size() - 1)));
    reset();
}

void Voices::reset()
{
    channels = {};
    voices = {};
    levels = {};
    for (auto& level : meter.levels) level.store(0, std::memory_order_relaxed);
    for (auto& program : meter.programs) program.store(-1, std::memory_order_relaxed);
    meter.focus.store(-1, std::memory_order_relaxed);
}

void Voices::process(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& events, Controls knobs)
{
    audio.clear();
    if (audio.getNumChannels() < 2) return;
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    const auto end = audio.getNumSamples();
    const auto fall = std::exp(-8.f * end * tick);
    for (auto& level : levels) level *= fall;
    int first = 0;
    for (auto event : events)
    {
        // Ignore unrelated and long messages without copying SysEx data.
        if (event.numBytes < 2 || event.numBytes > 3) continue;
        const auto at = std::clamp(event.samplePosition, first, end);
        render(left, right, first, at, knobs);
        handle(event.getMessage(), knobs);
        first = at;
    }
    render(left, right, first, end, knobs);
    for (int i = 0; i < end; ++i)
    {
        left[i] = tame(left[i] * knobs.gain);
        right[i] = tame(right[i] * knobs.gain);
    }
    for (size_t i = 0; i < levels.size(); ++i)
    {
        meter.levels[i].store(levels[i], std::memory_order_relaxed);
        meter.programs[i].store(channels[i].program, std::memory_order_relaxed);
    }
}

void Voices::handle(const juce::MidiMessage& message, Controls knobs)
{
    const int channel = message.getChannel() - 1;
    if (!juce::isPositiveAndBelow(channel, 16)) return;
    auto& state = channels[static_cast<size_t>(channel)];
    if (message.isProgramChange())
    {
        if (channel != 9)
        {
            state.program = message.getProgramChangeNumber();
            meter.focus.store(channel, std::memory_order_relaxed);
        }
        return;
    }
    if (message.isNoteOn())
    {
        start(channel, message.getNoteNumber(), message.getFloatVelocity(), knobs);
        return;
    }
    if (message.isPitchWheel())
    {
        state.bend = std::exp2((message.getPitchWheelValue() - 8192) / 49152.f);
        return;
    }

    const auto off = message.isNoteOff();
    if (!message.isController() && !off) return;
    const auto cc = off ? -1 : message.getControllerNumber();
    const auto value = off ? 0 : message.getControllerValue();
    switch (cc)
    {
        case 1: state.modulation = value / 127.f; return;
        case 7: state.volume = value / 127.f; return;
        case 10: state.pan = (value - 64) / (value < 64 ? 64.f : 63.f); return;
        case 11: state.expression = value / 127.f; return;
        case 64: state.pedal = value >= 64; break;
        case 121:
            state.modulation = 0;
            state.pedal = false;
            state.bend = state.expression = 1;
            break;
        case -1: case 120: case 123: break;
        default: return;
    }

    for (auto& voice : voices)
    {
        if (voice.channel != channel) continue;
        if (cc == 120) { voice = {}; continue; }
        if (voice.drum) continue; // percussion rings independently of key length
        if (cc == 123 || (off && voice.note == message.getNoteNumber())) voice.held = false;
        if (!voice.held && !state.pedal) voice.releasing = true;
    }
}

void Voices::start(int channel, int key, float velocity, Controls knobs)
{
    const auto& state = channels[static_cast<size_t>(channel)];
    const Drum* drum = nullptr;
    if (channel == 9)
    {
        if (key < 35 || key > 81) return;
        drum = &drums[static_cast<size_t>(key - 35)];
        if (drum->choke)
            for (auto& voice : voices)
                if (voice.drum && voice.drum->choke == drum->choke)
                {
                    voice.releasing = true;
                    voice.release = fade(7, tick);
                }
    }

    auto slot = std::find_if(voices.begin(), voices.end(), [](const Voice& v) { return v.channel < 0; });
    if (slot == voices.end())
        slot = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
            if (a.releasing != b.releasing) return a.releasing;
            return a.level * a.gain < b.level * b.gain;
        });
    meter.focus.store(channel, std::memory_order_relaxed);
    auto& v = *slot;
    v = {};
    v.note = key;
    v.channel = channel;
    v.seed = 0x965dc47u + static_cast<uint32_t>(key * 8191 + channel * 599);
    v.gain = velocity * (.63f + .37f * velocity);
    v.drum = drum;
    if (drum)
    {
        v.gain *= .32f;
        v.attack = std::min(1.f, 2000 * tick);
        v.step = drum->hz * tick;
        v.decay = fade(drum->durationMs, tick);
        v.soften = fade(drum->hit == Hit::kick ? 94.f : 165.f, tick);
        v.pan = ((key * 13) % 23 - 11) / 30.f;
        if (drum->hit == Hit::kick || drum->hit == Hit::snare) v.pan = 0;
        return;
    }

    // An active note always keeps its original timbre, even if the next
    // program selection arrives on the same MIDI channel during its release.
    const int index = state.program < 0 ? knobs.program : state.program;
    const auto& patch = programs[static_cast<size_t>(index)];
    v.patch = &patch;
    v.step = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(key)) * tick;
    v.attack = std::min(1.f, 1000.f * tick / (patch.attackMs * knobs.attack));
    v.decay = std::exp(-3400.f * tick / patch.decayMs);
    v.release = fade(patch.releaseMs * knobs.release, tick);
    v.soften = std::exp(-4800.f * tick / patch.decayMs);
    v.detune = std::exp2(patch.driftCents / 1200.f) - 1;
    v.colour = patch.brilliance * (.46f + .54f * velocity);
    v.pan = std::clamp((key - 60) * .013f, -.5f, .5f);
    v.gain *= .17f;
    const auto& shape = spectrum(patch.colour);
    for (size_t i = 0; i < v.weights.size(); ++i)
    {
        // Taper near Nyquist with headroom for two semitones of bend.
        const auto hz = v.step * shape.ratios[i];
        v.weights[i] = shape.weights[i] * std::clamp((.43f - hz) * 18.f, 0.f, 1.f);
    }
}

void Voices::render(float* left, float* right, int first, int end, Controls knobs)
{
    if (first == end) return;
    for (auto& v : voices)
    {
        if (v.channel < 0) continue;
        const auto index = static_cast<size_t>(v.channel);
        const auto& state = channels[index];
        const auto pan = state.pan + v.pan * knobs.width * (1.f - std::abs(state.pan));
        const auto l = std::sqrt(1.f - pan);
        const auto r = std::sqrt(1.f + pan);
        const auto gain = state.volume * state.expression * v.gain;
        const auto step = v.step * state.bend;
        for (int i = first; i < end; ++i)
        {
            if (v.releasing) v.level *= v.release;
            else if (v.age * v.attack < 1.f) v.level = std::min(1.f, v.level + v.attack);
            else
            {
                const auto sustain = v.patch ? v.patch->sustain : 0.f;
                v.level = sustain + (v.level - sustain) * v.decay;
                v.transient *= v.soften;
            }
            if (v.level <= .0001f && (v.releasing || v.age * v.attack >= 1.f))
            {
                v = {};
                break;
            }
            const auto sample = gain * v.level * (v.drum ? strike(v) :
                tonal(v, step, state.modulation, knobs.brightness));
            left[i] += sample * l;
            right[i] += sample * r;
            levels[index] = std::max(levels[index], std::abs(sample));
            if (v.age < 1000000000) ++v.age;
        }
    }
}
}
