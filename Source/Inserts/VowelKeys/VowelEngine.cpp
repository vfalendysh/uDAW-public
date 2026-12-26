#include "VowelEngine.h"

namespace studio::vowel
{
namespace
{
using Formants = std::array<float, formantCount>;
constexpr std::array<Formants, 5> vowels {{
    {760, 1150, 2600, 3380}, {520, 1840, 2480, 3420}, {300, 2320, 2960, 3500},
    {480, 850, 2500, 3400}, {330, 690, 2240, 3360}
}};

float excitation(float phase, float step)
{
    auto saw = 2 * phase - 1;
    if (phase < step)
    {
        const auto x = phase / step - 1;
        saw += x * x;
    }
    else if (phase > 1 - step)
    {
        const auto x = (phase - 1) / step + 1;
        saw -= x * x;
    }
    return saw;
}
}

void Engine::Resonator::tune(float hz, float width, float gain, float rate)
{
    const auto g = std::tan(juce::MathConstants<float>::pi * std::min(hz / rate, .42f));
    const auto damping = width / hz;
    a = 1.f / (1.f + g * (g + damping));
    b = g * a;
    c = g * b;
    scale = gain * damping;
}

float Engine::Resonator::tick(float input, int side)
{
    const auto delta = input - z2[side];
    const auto band = a * z1[side] + b * delta;
    const auto low = z2[side] + b * z1[side] + c * delta;
    z1[side] = 2 * band - z1[side];
    z2[side] = 2 * low - z2[side];
    return band * scale;
}

void Engine::Voice::start(int number, int source, float strength, const Channel& controls, const Patch& p,
                          float rate, uint64_t age)
{
    key = number;
    channel = source;
    order = age;
    down = true;
    pressure = 0;
    expression = controls.expression;
    shape = controls.vowel < 0 ? p[vowelShape] : controls.vowel;
    seed = 1u + static_cast<uint32_t>(key * 37 + channel * 1009);
    filters = {};
    lfo = 0;
    update = 0;
    for (int i = 0; i < layers; ++i) phase[i] = std::fmod(i * i * .157f, 1.f);
    note.reset(rate, p[glide] * .001);
    note.setCurrentAndTargetValue(static_cast<float>(controls.lastNote < 0 ? key : controls.lastNote));
    note.setTargetValue(static_cast<float>(key));
    level = std::lerp(1.f, strength, p[velocity] * .01f);
    amp.reset();
    amp.setParameters({p[attack] * .001f, p[decay] * .001f, p[sustain] * .01f, p[release] * .001f});
    amp.noteOn();
}

void Engine::Voice::tune(const Patch& p, float rate)
{
    constexpr Formants widths {105, 145, 210, 300};
    constexpr Formants gains {1.5f, 1.2f, .70f, .42f};
    const auto lo = std::clamp(static_cast<int>(shape), 0, 3);
    const auto ratio = std::exp2(p[formant] / 12);
    // Keep the factory resonance gain at the original 19% direct blend.
    const auto formantMix = (100.f - p[directSource]) / (100.f - sourceRange.defaultValue);
    for (size_t i = 0; i < filters.size(); ++i)
    {
        const auto hz = std::lerp(vowels[lo][i], vowels[lo + 1][i], shape - lo) * ratio;
        const auto width = widths[i] * ratio * (1.7f - p[clarity] * .011f);
        const auto bandwidth = p[firstBandwidth + i] / 100.f;
        const auto gain = p[firstLevel + i] / 100.f;
        filters[i].tune(hz, width * bandwidth, (gains[i] * gain) * formantMix, rate);
    }
}

void Engine::Voice::play(juce::AudioBuffer<float>& audio, int start, int length, const Channel& controls,
                         const Patch& p, float rate)
{
    auto* left = audio.getWritePointer(0, start);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1, start) : nullptr;
    const auto size = std::clamp(juce::roundToInt(p[unison]), 1, layers);
    std::array<float, layers> tuning {}, panL {}, panR {};
    for (int i = 0; i < size; ++i)
    {
        const auto position = size > 1 ? 2.f * i / (size - 1) - 1.f : 0.f;
        tuning[i] = std::exp2(position * p[detune] / 1200.f);
        const auto pan = position * p[spread] * .0095f;
        panL[i] = std::sqrt((1.f - pan) / size);
        panR[i] = std::sqrt((1.f + pan) / size);
    }
    const auto colour = controls.vowel < 0 ? p[vowelShape] : controls.vowel;
    const auto air = std::clamp(p[breath] * .01f + controls.air * .8f, 0.f, 1.f);
    const auto depth = (p[vibrato] + 60 * controls.wheel + 32 * std::max(controls.pressure, pressure)) * .01f;
    const auto trim = level * juce::Decibels::decibelsToGain(p[output]) * .38f;
    const auto unfiltered = p[directSource] / 100.f;
    for (int sample = 0; sample < length && amp.isActive(); ++sample)
    {
        if (--update <= 0)
        {
            shape += (colour - shape) * std::min(1.f, 1800.f / rate);
            tune(p, rate);
            update = 32;
        }
        const auto pitch = note.getNextValue() + controls.bend + depth * std::sin(juce::MathConstants<float>::twoPi * lfo);
        const auto base = 440.f * std::exp2((pitch - 69) / 12) / rate;
        lfo += p[speed] / rate;
        if (lfo >= 1) lfo -= 1;
        std::array<float, 2> source {};
        for (int i = 0; i < size; ++i)
        {
            const auto step = std::min(.45f, base * tuning[i]);
            const auto x = excitation(phase[i], step);
            source[0] += x * panL[i];
            source[1] += x * panR[i];
            phase[i] += step;
            if (phase[i] >= 1) phase[i] -= 1;
        }
        seed = seed * 1664525u + 1013904223u;
        const auto noise = air * (static_cast<float>(seed >> 8) / 8388608.f - 1.f);
        expression += (controls.expression - expression) * std::min(1.f, 220.f / rate);
        const auto gain = trim * amp.getNextSample() * expression;
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto input = source[ch] * (1.f - .75f * air) + noise;
            float sum = unfiltered * input;
            for (auto& filter : filters) sum += filter.tick(input, ch);
            source[ch] = sum * gain;
        }
        if (right)
        {
            left[sample] += source[0];
            right[sample] += source[1];
        }
        else left[sample] += .5f * (source[0] + source[1]);
    }
}

void Engine::prepare(double sampleRate)
{
    rate = static_cast<float>(sampleRate);
    for (auto& voice : voices) voice.amp.setSampleRate(sampleRate);
    reset();
}

void Engine::reset()
{
    for (auto& voice : voices) voice.amp.reset();
    channels = {};
    serial = 0;
    activeNotes.store(0, std::memory_order_relaxed);
}

Engine::Voice& Engine::allocate(int channel, int note)
{
    for (auto& voice : voices)
        if (voice.amp.isActive() && voice.channel == channel && voice.key == note) return voice;
    for (auto& voice : voices)
        if (!voice.amp.isActive()) return voice;
    // Prefer sustained or releasing voices before stealing a held note.
    return *std::min_element(voices.begin(), voices.end(), [](const auto& a, const auto& b) {
        return a.down == b.down ? a.order < b.order : !a.down;
    });
}

const Patch& Engine::patchFor(const Channel& channel, const Patch& current)
{
    return channel.program >= 0 ? catalog[channel.program].sound : current;
}

void Engine::event(const juce::MidiMessage& message, const Patch& current)
{
    const auto index = message.getChannel() - 1;
    if (index < 0 || index >= 16) return;
    auto& channel = channels[index];
    if (message.isNoteOn())
    {
        const auto key = message.getNoteNumber();
        allocate(index, key).start(key, index, message.getFloatVelocity(), channel,
                                   patchFor(channel, current), rate, ++serial);
        channel.lastNote = key;
        return;
    }
    if (message.isProgramChange())
    {
        const auto program = message.getProgramChangeNumber();
        if (program < static_cast<int>(catalog.size())) channel.program = program;
        return;
    }
    if (message.isPitchWheel()) channel.bend = (message.getPitchWheelValue() - 8192) / 4096.f;
    if (message.isChannelPressure()) channel.pressure = message.getChannelPressureValue() / 127.f;
    if (message.isController())
    {
        const auto value = message.getControllerValue() / 127.f;
        switch (message.getControllerNumber())
        {
            case 1: channel.wheel = value; break;
            case 2: channel.air = value; break;
            case 11: channel.expression = value; break;
            case 64: channel.pedal = message.isSustainPedalOn(); break;
            case 74: channel.vowel = 4.f * value; break;
            case 121:
                channel = Channel{.program = channel.program};
                break;
            default: break;
        }
    }
    const auto panic = message.isAllSoundOff() || message.isAllNotesOff();
    if (panic) { channel.pedal = false; channel.lastNote = -1; }
    for (auto& voice : voices)
    {
        if (!voice.amp.isActive() || voice.channel != index) continue;
        if (message.isAftertouch() && message.getNoteNumber() == voice.key)
            voice.pressure = message.getAfterTouchValue() / 127.f;
        if (message.isControllerOfType(121)) voice.pressure = 0;
        if (message.isAllSoundOff()) { voice.amp.reset(); continue; }
        if (panic || (message.isNoteOff() && message.getNoteNumber() == voice.key))
        {
            voice.down = false;
            if (!channel.pedal) voice.amp.noteOff();
        }
        else if (!voice.down && !channel.pedal &&
                 (message.isControllerOfType(64) || message.isControllerOfType(121))) voice.amp.noteOff();
    }
}

void Engine::play(juce::AudioBuffer<float>& audio, int start, int length, const Patch& current)
{
    if (length <= 0) return;
    for (auto& voice : voices)
        if (voice.amp.isActive())
        {
            const auto& channel = channels[voice.channel];
            voice.play(audio, start, length, channel, patchFor(channel, current), rate);
        }
}

void Engine::render(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi, const Patch& current)
{
    audio.clear();
    if (audio.getNumChannels() == 0) return;
    int cursor = 0;
    for (const auto packet : midi)
    {
        if (packet.numBytes > 3 || packet.numBytes < 1) continue;
        const auto offset = std::clamp(packet.samplePosition, cursor, audio.getNumSamples());
        play(audio, cursor, offset - cursor, current);
        event(packet.getMessage(), current);
        cursor = offset;
    }
    play(audio, cursor, audio.getNumSamples() - cursor, current);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        auto* values = audio.getWritePointer(ch);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            values[i] /= std::sqrt(1.f + values[i] * values[i]);
    }
    const auto active = std::count_if(voices.begin(), voices.end(), [](const auto& v) { return v.amp.isActive(); });
    activeNotes.store(static_cast<int>(active), std::memory_order_relaxed);
}
}
