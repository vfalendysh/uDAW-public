#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <numbers>

namespace studio
{
class StockInstrument final : public ParameterEffect
{
public:
    static constexpr std::array ids {"udaw.layered-keys", "udaw.wavetable-synth", "udaw.electric-piano"};
    static constexpr std::array names {"Layered Keys", "Wavetable Synth", "Electric Piano"};

    static juce::PluginDescription description(size_t i)
    {
        auto info = describe(ids[i], names[i], 320 + static_cast<int>(i));
        info.isInstrument = true;
        info.numInputChannels = 0;
        return info;
    }

    explicit StockInstrument(size_t kind) : ParameterEffect(true), kind(kind), wavetable(kind == 1), piano(kind == 2)
    {
        if (wavetable)
        {
            waveTables = &tables();
            mode = options("table", "Wave bank", {"Classic", "Hollow", "Metallic"});
            morph = amount("morph", "Wave position", 0, 100, 1, 22, "%");
            movement = amount("movement", "Motion", 0, 100, 1, 12, "%");
        }
        else if (piano)
        {
            mode = options("model", "Pickup model", {"Tine", "Reed"});
            morph = amount("bite", "Pickup bite", 0, 100, 1, 36, "%");
            movement = amount("tremolo", "Tremolo depth", 0, 100, 1, 16, "%");
            lfoRate = amount("tremoloRate", "Tremolo rate", 0.25f, 12, 0.01f, 4.2f, "Hz");
            chorus = amount("chorus", "Stereo chorus", 0, 100, 1, 18, "%");
        }
        else
        {
            mode = options("sound", "Sound", {"Electric keys", "Glass keys", "Soft pad", "Drawbar keys", "Plucked keys", "Bass keys"});
            morph = amount("layer", "Layer mix", 0, 100, 1, 35, "%");
        }
        cutoff = amount("cutoff", "Filter cutoff", 80, 16000, 1, 5400, "Hz", 0.48f);
        attack = amount("attack", "Attack", 1, 900, 1, 7, "ms", 0.4f);
        release = amount("release", "Release", 8, 2300, 1, 200, "ms", 0.4f);
        width = amount("width", "Stereo width", 0, 100, 1, 48, "%");
        output = amount("output", "Output trim", -24, 3, 0.1f, -5, "dB");
        if (wavetable)
        {
            secondBank = options("secondBank", "Oscillator 2 wave bank", {"Follow oscillator 1", "Classic", "Hollow", "Metallic"});
            secondMorph = amount("secondMorph", "Oscillator 2 wave offset", -100, 100, 1, 0, "%");
            lfoRate = amount("lfoRate", "LFO rate", 0.05f, 12, 0.01f, 0.61f, "Hz");
            for (size_t i = 0; i < routes.size(); ++i)
            {
                const auto prefix = juce::String("Route ") + juce::String(i + 1);
                const auto id = juce::String("route") + juce::String(i + 1);
                routes[i].source = options((id + "Source").toRawUTF8(), (prefix + " source").toRawUTF8(),
                                           {"Off", "LFO", "Velocity", "Amplitude envelope"});
                routes[i].target = options((id + "Target").toRawUTF8(), (prefix + " destination").toRawUTF8(),
                                           {"Wave position", "Filter cutoff", "Oscillator 2 pitch"});
                routes[i].depth = amount(id + "Depth", prefix + " amount", -100, 100, 1, 0, "%");
            }
        }
    }

    bool acceptsMidi() const override { return true; }
    void fillInPluginDescription(juce::PluginDescription& value) const override { value = description(kind); }
    const juce::String getName() const override { return tr(names[kind]); }
    double getTailLengthSeconds() const override { return release->get() * 0.001; }

    void setStateInformation(const void* data, int size) override
    {
        constexpr int legacyWavetableParameters = 8;
        if (wavetable && size == sizeof(int32_t) + legacyWavetableParameters * sizeof(float))
        {
            juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
            if (stream.readInt() != 1) return;
            for (int i = 0; i < legacyWavetableParameters; ++i)
                if (const auto value = stream.readFloat(); std::isfinite(value))
                    getParameters()[i]->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
            return;
        }
        ParameterEffect::setStateInformation(data, size);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>(wavetable ? "Oscillator waveform" : "Key waveform", [this](const auto& plot) {
            Voice preview;
            preview.velocity = 1;
            const auto shape = mode->getIndex();
            const auto blend = morph->get() * 0.01f;
            plot.curve([&](float phase) { return 0.5f + 0.44f * oscillator(preview, phase, 1.0 / 256, shape, blend); });
            if (secondBank)
            {
                const auto bank = secondBank->getIndex() == 0 ? shape : secondBank->getIndex() - 1;
                const auto morphB = std::clamp(blend + secondMorph->get() * 0.01f, 0.0f, 1.0f);
                plot.curve([&](float phase) { return 0.5f + 0.44f * oscillator(preview, phase, 1.0 / 256, bank, morphB); },
                           accent.withAlpha(0.45f));
            }
        });
        return new EffectEditor(*this, names[kind], wavetable
            ? "Morph between band-limited waves with a detuned stereo layer."
            : piano ? "Play velocity-sensitive tine and reed keys with tremolo and stereo chorus."
                    : "Play original layered key, pad and bass sounds.", nullptr, {}, std::move(display));
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        if (piano)
            chorusDelay.assign(static_cast<size_t>(std::ceil(rate * 0.03)) + 2, 0);
        reset();
    }
    void reset() override
    {
        voices = {};
        held.fill(false);
        bends.fill(1);
        age = 0;
        phase = 0;
        chorusHead = 0;
        std::fill(chorusDelay.begin(), chorusDelay.end(), 0);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events) override
    {
        const auto size = audio.getNumSamples();
        auto* l = audio.getWritePointer(0);
        auto* r = audio.getWritePointer(1);
        const auto shape = mode->getIndex();
        const auto blend = morph->get() / 100;
        const auto spread = width->get() / 100;
        const auto modulation = movement ? movement->get() / 100 : 0;
        const auto sweepRate = lfoRate ? lfoRate->get() : 0.61f;
        const auto bankB = secondBank && secondBank->getIndex() > 0 ? secondBank->getIndex() - 1 : shape;
        const auto offsetB = secondMorph ? secondMorph->get() * 0.01f : 0.0f;
        const auto chorusMix = chorus ? chorus->get() * 0.007f : 0.0f;
        std::array<int, 2> sources {}, targets {};
        std::array<float, 2> depths {};
        if (wavetable)
            for (size_t route = 0; route < routes.size(); ++route)
            {
                sources[route] = routes[route].source->getIndex();
                targets[route] = routes[route].target->getIndex();
                depths[route] = routes[route].depth->get() * 0.01f;
            }
        const auto level = juce::Decibels::decibelsToGain(output->get()) * 0.28f;
        const auto open = static_cast<float>(1.0 - std::exp(-circle *
            std::min<double>(cutoff->get(), rate * 0.43) / rate));
        const auto attackTime = attack->get() * (shape == 2 && !wavetable ? 7.0f : 1.0f);
        const auto attackStep = static_cast<float>(1000.0 / (rate * attackTime));
        const auto releaseStep = static_cast<float>(std::exp(-6907.755 / (rate * release->get())));
        const auto decay = static_cast<float>(std::exp(-1.0 / (rate * (shape == 4 ? 0.24 : 1.35))));
        auto event = events.begin();
        for (int i = 0; i < size; ++i)
        {
            while (event != events.end() && (*event).samplePosition <= i)
            {
                receive((*event).getMessage());
                ++event;
            }
            const auto lfo = static_cast<float>(std::sin(circle * phase));
            const auto motion = piano ? 0.0f : 0.5f * modulation * lfo;
            phase += sweepRate / rate;
            if (phase >= 1) phase -= 1;
            float left = 0, right = 0;
            for (auto& voice : voices)
            {
                if (voice.note < 0) continue;
                if (voice.releasing)
                {
                    voice.envelope *= releaseStep;
                    if (voice.envelope < 0.0002f)
                    {
                        voice = {};
                        continue;
                    }
                }
                else voice.envelope = std::min(1.0f, voice.envelope + attackStep);
                voice.decay *= decay;
                const auto frequency = voice.step * bends[static_cast<size_t>(voice.channel)];
                std::array<float, 3> routed {};
                for (size_t route = 0; wavetable && route < sources.size(); ++route)
                {
                    const std::array signals {0.0f, lfo, voice.velocity, voice.envelope};
                    routed[static_cast<size_t>(targets[route])] += signals[static_cast<size_t>(sources[route])] * depths[route];
                }
                const auto detune = (piano ? 1.0 : 1.0 + spread * 0.009) * (routed[2] == 0 ? 1.0 : std::exp2(routed[2]));
                const auto x = oscillator(voice, voice.a, frequency, shape, std::clamp(blend + motion + routed[0], 0.0f, 1.0f));
                const auto y = oscillator(voice, voice.b, frequency * detune, bankB, std::clamp(blend - motion + offsetB + routed[0], 0.0f, 1.0f));
                voice.a = advance(voice.a, frequency);
                voice.b = advance(voice.b, frequency * detune);
                const auto amplitude = voice.envelope * voice.velocity * level * (piano ? voice.decay : 1.0f);
                const auto middle = (x + y) * 0.5f, side = (x - y) * 0.5f * spread;
                const auto filter = std::clamp(open * (1.0f + routed[1]), 0.002f, 1.0f);
                voice.left += filter * (middle + side - voice.left);
                voice.right += filter * (middle - side - voice.right);
                left += amplitude * voice.left;
                right += amplitude * voice.right;
            }
            if (piano && !chorusDelay.empty())
            {
                chorusDelay[chorusHead] = (left + right) * 0.5f;
                const auto readDelay = [&](double seconds) {
                    const auto samples = seconds * rate;
                    const auto offset = static_cast<size_t>(samples);
                    const auto previous = (chorusHead + chorusDelay.size() - offset) % chorusDelay.size();
                    const auto older = (previous + chorusDelay.size() - 1) % chorusDelay.size();
                    return std::lerp(chorusDelay[previous], chorusDelay[older], static_cast<float>(samples - offset));
                };
                left = (left + chorusMix * readDelay(0.012 + lfo * 0.003)) * (1.0f - modulation * (0.5f + 0.5f * lfo));
                right = (right + chorusMix * readDelay(0.014 - lfo * 0.003)) * (1.0f - modulation * (0.5f - 0.5f * lfo));
                chorusHead = (chorusHead + 1) % chorusDelay.size();
            }
            l[i] = left / (1 + 0.18f * std::abs(left));
            r[i] = right / (1 + 0.18f * std::abs(right));
        }
    }

private:
    struct Voice
    {
        int note = -1, channel = 0;
        uint64_t age = 0;
        bool releasing = false, keyDown = false;
        float envelope = 0, velocity = 0, decay = 1, left = 0, right = 0;
        double a = 0, b = 0, step = 0;
        size_t table = 0;
    };

    void receive(const juce::MidiMessage& message)
    {
        const auto channel = message.getChannel() - 1;
        if (!juce::isPositiveAndBelow(channel, 16)) return;
        if (message.isNoteOn())
        {
            const auto note = message.getNoteNumber();
            auto* voice = &*std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
                if ((a.note < 0) != (b.note < 0)) return a.note < 0;
                if (a.releasing != b.releasing) return a.releasing;
                return a.age < b.age;
            });
            for (auto& active : voices)
                if (active.channel == channel && active.note == note)
                {
                    voice = &active;
                    break;
                }
            *voice = {};
            voice->note = note;
            voice->channel = channel;
            voice->age = ++age;
            voice->keyDown = true;
            voice->velocity = std::sqrt(message.getFloatVelocity());
            voice->step = juce::MidiMessage::getMidiNoteInHertz(note) / rate;
            if (wavetable)
            {
                const auto safeHarmonics = 0.40 / voice->step;
                while (voice->table + 1 < waveHarmonics.size() && waveHarmonics[voice->table] > safeHarmonics)
                    ++voice->table;
            }
        }
        else if (message.isPitchWheel())
            bends[static_cast<size_t>(channel)] = std::exp2((message.getPitchWheelValue() - 8192) / 49152.0);
        else if (message.isAllSoundOff() || message.isAllNotesOff())
        {
            for (auto& voice : voices)
                if (voice.channel == channel) voice = {};
            held[static_cast<size_t>(channel)] = false;
        }
        else if (message.isControllerOfType(64))
        {
            auto& pedal = held[static_cast<size_t>(channel)];
            pedal = message.getControllerValue() >= 64;
            if (!pedal)
                for (auto& voice : voices)
                    if (voice.channel == channel && !voice.keyDown) voice.releasing = true;
        }
        else if (message.isNoteOff())
            for (auto& voice : voices)
                if (voice.channel == channel && voice.note == message.getNoteNumber())
                {
                    voice.keyDown = false;
                    voice.releasing = !held[static_cast<size_t>(channel)];
                }
    }

    static double advance(double phaseValue, double step)
    {
        const auto updated = phaseValue + step;
        return updated - std::floor(updated);
    }

    static double blep(double x, double step)
    {
        if (x < step)
        {
            const auto time = x / step;
            return 2 * time - time * time - 1;
        }
        if (x > 1 - step)
        {
            const auto time = (x - 1) / step;
            return time * time + 2 * time + 1;
        }
        return 0;
    }

    static float harmonic(double phaseValue, double step, int multiple)
    {
        return step * multiple < 0.46 ? static_cast<float>(std::sin(circle * multiple * phaseValue)) : 0.0f;
    }

    static constexpr size_t tableSize = 1024;
    inline static constexpr std::array waveHarmonics {64, 32, 16, 8, 4, 2, 1};
    using Wave = std::array<float, tableSize>;
    using WaveTables = std::array<std::array<std::array<Wave, 2>, 3>, waveHarmonics.size()>;
    static const WaveTables& tables()
    {
        static const auto result = [] {
            WaveTables bank {};
            for (size_t limit = 0; limit < bank.size(); ++limit)
                for (size_t sample = 0; sample < tableSize; ++sample)
                {
                    const auto x = circle * sample / tableSize;
                    const auto fundamental = static_cast<float>(std::sin(x));
                    float saw = 0, square = 0;
                    for (int n = 1; n <= waveHarmonics[limit]; ++n)
                    {
                        const auto partial = static_cast<float>(std::sin(x * n)) / n;
                        saw -= partial;
                        if (n % 2 != 0) square += partial;
                    }
                    const auto partial = [&](int n) {
                        return n <= waveHarmonics[limit] ? static_cast<float>(std::sin(x * n)) : 0.0f;
                    };
                    auto& waves = bank[limit];
                    waves[0][0][sample] = fundamental;
                    waves[0][1][sample] = 0.64f * saw;
                    waves[1][0][sample] = 0.77f * fundamental + 0.22f * partial(3);
                    waves[1][1][sample] = 1.12f * square;
                    waves[2][0][sample] = 0.52f * fundamental + 0.23f * partial(4) + 0.19f * partial(7);
                    waves[2][1][sample] = 0.35f * saw + 0.39f * partial(11);
                }
            return bank;
        }();
        return result;
    }

    float oscillator(const Voice& voice, double wave, double step, int shape, float morphValue) const
    {
        if (step >= 0.46) return 0;
        if (waveTables)
        {
            auto safeTable = voice.table;
            while (safeTable + 1 < waveHarmonics.size() && waveHarmonics[safeTable] * step > 0.45)
                ++safeTable;
            const auto& pair = (*waveTables)[safeTable][static_cast<size_t>(shape)];
            const auto position = wave * tableSize;
            const auto here = static_cast<size_t>(position) % tableSize;
            const auto next = (here + 1) % tableSize;
            const auto fraction = static_cast<float>(position - std::floor(position));
            return std::lerp(std::lerp(pair[0][here], pair[0][next], fraction),
                             std::lerp(pair[1][here], pair[1][next], fraction), morphValue);
        }
        const auto transient = voice.decay;
        const auto fundamental = harmonic(wave, step, 1);
        if (piano)
        {
            const auto strike = transient * transient * voice.velocity * morphValue;
            return shape == 0
                ? 0.82f * fundamental + strike * (0.48f * harmonic(wave, step, 2) + 0.32f * harmonic(wave, step, 7))
                : 0.64f * fundamental + 0.21f * harmonic(wave, step, 3) +
                    strike * (0.38f * harmonic(wave, step, 5) + 0.18f * harmonic(wave, step, 9));
        }
        const auto saw = [&] { return static_cast<float>(2 * wave - 1 - blep(wave, step)); };
        const auto square = [&] {
            return static_cast<float>((wave < 0.5 ? 1 : -1) + blep(wave, step) - blep(advance(wave, 0.5), step));
        };
        const auto octave = harmonic(wave, step, 2), fifth = harmonic(wave, step, 3);
        switch (shape)
        {
            case 1: return 0.67f * fundamental + transient * (0.25f * octave + morphValue * 0.35f * harmonic(wave, step, 5));
            case 2: return std::lerp(0.72f * fundamental + 0.18f * octave, 0.8f * saw(), morphValue);
            case 3: return 0.60f * fundamental + 0.20f * octave + morphValue * (0.27f * fifth + 0.15f * harmonic(wave, step, 4));
            case 4: return transient * (0.6f * fundamental + 0.24f * octave + morphValue * 0.38f * fifth);
            case 5: return std::lerp(fundamental, 0.78f * square(), morphValue * (0.35f + 0.65f * transient));
            default: return 0.80f * fundamental + transient * (0.22f * octave + morphValue * 0.35f * fifth);
        }
    }

    static constexpr auto circle = 2.0 * std::numbers::pi;
    const size_t kind;
    const bool wavetable, piano;
    juce::AudioParameterChoice* mode = nullptr;
    juce::AudioParameterChoice* secondBank = nullptr;
    struct Route
    {
        juce::AudioParameterChoice *source = nullptr, *target = nullptr;
        juce::AudioParameterFloat* depth = nullptr;
    };
    std::array<Route, 2> routes;
    juce::AudioParameterFloat *secondMorph = nullptr, *lfoRate = nullptr, *chorus = nullptr;
    std::vector<float> chorusDelay;
    size_t chorusHead = 0;
    juce::AudioParameterFloat *morph = nullptr, *movement = nullptr, *cutoff = nullptr,
                              *attack = nullptr, *release = nullptr, *width = nullptr, *output = nullptr;
    std::array<Voice, 16> voices;
    std::array<double, 16> bends;
    std::array<bool, 16> held;
    const WaveTables* waveTables = nullptr;
    double rate = 48000, phase = 0;
    uint64_t age = 0;
};
}
