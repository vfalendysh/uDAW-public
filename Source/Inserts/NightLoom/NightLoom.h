#pragma once

#include "../../Shared/Dsp/SoundscapeDsp.h"

#include "AdvancedPanel.h"
#include <numbers>

namespace studio
{
class NightLoom : public ParameterEffect
{
public:
    NightLoom() : ParameterEffect(true)
    {
        character = options("character", "Character", {"Glass", "Reed", "Choir", "Dust"});
        intervals = options("intervals", "Intervals", {"Unison", "Open fifth", "Octaves", "Close cluster"}, 1);
        gate = options("gate", "Gate mode", {"Held notes", "Latch"});
        bloom = amount("bloom", "Bloom", 0, 100, 1, 58, "%");
        drift = amount("drift", "Drift", 0, 100, 1, 40, "%");
        tone = amount("tone", "Tone", 0, 100, 1, 55, "%");
        space = amount("space", "Space", 0, 100, 1, 58, "%");
        level = amount("level", "Level", -24, 0, 0.1f, -5, "dB");

        // Append only. Existing projects and automation use the first eight IDs.
        const auto detail = [this](const char* id, const char* name, float maximum, const char* unit, float minimum = 0.f) {
            // -1 is Auto. Snap explicit values to integer units the DSP can use.
            juce::NormalisableRange<float> range(nightLoom::automatic, maximum, {}, {},
                [minimum](float, float end, float value) {
                    return value < -.5f ? nightLoom::automatic : std::clamp(std::round(value), minimum, end);
                });
            range.interval = 1.f;
            if (minimum > 0) range.skew = .45f;
            return parameter<juce::AudioParameterFloat>(id, name, range, nightLoom::automatic,
                juce::AudioParameterFloatAttributes{}.withLabel(unit)
                    .withStringFromValueFunction([](float value, int) {
                        return value < 0 ? tr("Auto") : juce::String(juce::roundToInt(value));
                    })
                    .withValueFromStringFunction([](const juce::String& text) {
                        return text.trim().equalsIgnoreCase(tr("Auto")) ? nightLoom::automatic : text.getFloatValue();
                    }));
        };
        advanced = {detail("attack", "Attack", 2500, "ms", 1), detail("release", "Release", 1550, "ms", 1),
                    detail("cutoff", "Cutoff", 12000, "Hz", 20), detail("roomSize", "Room size", 100, "%"),
                    detail("wetMix", "Wet mix", 100, "%"), detail("damping", "Damping", 100, "%"),
                    detail("driftRate", "Drift rate", 100, "%"), detail("pitchDepth", "Pitch depth", 100, "%"),
                    detail("panDepth", "Pan depth", 100, "%")};
    }

    void getStateInformation(juce::MemoryBlock& state) override
    {
        juce::MemoryOutputStream stream(state, false);
        stream.writeInt(2);
        writeParameters(stream);
    }

    void setStateInformation(const void* data, int size) override
    {
        if (!data || size < 4) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const auto version = stream.readInt();
        const auto count = version == 1 ? nightLoom::quickCount : controlCount;
        if ((version != 1 && version != 2) || stream.getNumBytesRemaining() != static_cast<int64_t>(count * sizeof(float))) return;
        // Normalized zero restores Auto even if the previous patch set overrides.
        std::array<float, controlCount> values {};
        for (size_t i = 0; i < count; ++i)
        {
            const auto value = stream.readFloat();
            if (!std::isfinite(value)) return;
            values[i] = std::clamp(value, 0.f, 1.f);
        }
        audition.stop();
        for (size_t i = 0; i < controlCount; ++i)
            getParameters()[static_cast<int>(i)]->setValueNotifyingHost(values[i]);
    }

    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.night-loom", "Night Loom", 394);
        info.isInstrument = true;
        info.numInputChannels = 0;
        info.category = "Synth";
    }

    const juce::String getName() const override { return "Night Loom"; }
    bool acceptsMidi() const override { return true; }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.inputBuses.isEmpty() && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    double getTailLengthSeconds() const override
    {
        return gate->getIndex() == 1 ? std::numeric_limits<double>::infinity() : 10.0;
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        soundscapeDsp::Oscillator::prepare();
        room.setSampleRate(rate);
        master.reset(rate, 0.025);
        reset();
    }

    void reset() override
    {
        voices = {};
        bends.fill(0.f);
        low.fill(0.f);
        room.reset();
        master.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(level->get()));
        for (auto& value : voiceActivity) value.store(0.f, std::memory_order_relaxed);
        for (auto& value : trace) value.store(0.f, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        audio.clear();
        if (audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        const auto shape = values.get(bloom) * .01f;
        const auto movement = values.get(drift) * .01f;
        const auto colour = values.get(tone) * .01f;
        const auto ambience = values.get(space) * .01f;
        nightLoom::Details edits {};
        for (size_t i = 0; i < edits.size(); ++i) edits[i] = values.get(advanced[i]);
        const auto sound = nightLoom::resolve(shape, colour, ambience, movement, edits);
        master.setTargetValue(juce::Decibels::decibelsToGain(values.get(level)));
        const auto smooth = [this](float seconds) { return static_cast<float>(-std::expm1(-1.0 / (rate * seconds))); };
        const Sound settings {values.get(character), values.get(intervals), values.get(gate) != 0,
            smooth(sound[nightLoom::attack]), smooth(sound[nightLoom::release]), movement, colour,
            static_cast<float>(-std::expm1(-twoPi * sound[nightLoom::cutoff] / rate)),
            sound[nightLoom::driftRate], sound[nightLoom::pitchDepth], sound[nightLoom::panDepth]};

        juce::Reverb::Parameters verb;
        verb.roomSize = sound[nightLoom::roomSize];
        verb.damping = sound[nightLoom::damping];
        verb.wetLevel = .23f * sound[nightLoom::wetMix];
        verb.dryLevel = .47f;
        verb.width = .88f;
        room.setParameters(verb);

        int rendered = 0;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (const auto message : midi)
        {
            if (message.numBytes > 3) continue;
            const auto at = std::clamp(message.samplePosition, rendered, audio.getNumSamples());
            render(left, right, rendered, at, settings);
            dispatch(message.getMessage());
            rendered = at;
        }
        render(left, right, rendered, audio.getNumSamples(), settings);
        midi.clear();

        for (size_t i = 0; i < voices.size(); ++i)
        {
            notePositions[i].store(voices[i].note / 127.f, std::memory_order_relaxed);
            voiceActivity[i].store(voices[i].envelope, std::memory_order_relaxed);
        }
        for (size_t i = 0; i < trace.size(); ++i)
        {
            const auto at = static_cast<int>(i * static_cast<size_t>(audio.getNumSamples()) / trace.size());
            trace[i].store(.5f * (left[at] + right[at]), std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Voices and overtones", [this](const PluginGraph::Plot& plot) {
            plot.curve([this](float x) {
                const auto at = static_cast<size_t>(x * static_cast<float>(trace.size() - 1));
                return .50f + 1.2f * trace[at].load(std::memory_order_relaxed);
            }, reverbLab::mint);
            for (size_t i = 0; i < voiceActivity.size(); ++i)
            {
                const auto activity = voiceActivity[i].load(std::memory_order_relaxed);
                if (activity < .002f) continue;
                const auto position = notePositions[i].load(std::memory_order_relaxed);
                plot.bar(position, activity * .38f, reverbLab::amber.withAlpha(.65f), 5.f);
                plot.marker(position, .58f + .24f * activity, reverbLab::amber);
            }
        });
        auto& graph = *display;
        auto* editor = new EffectEditor(*this, "Night Loom",
            "Layer drifting voices and sustained harmonies for cinematic drones.", nullptr, {}, std::move(display), 112, 525,
            [](const auto& control) { return static_cast<size_t>(control.getParameterIndex()) < nightLoom::quickCount; });
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*character, characterIcon);
        editor->setChoiceIcon(*intervals, intervalIcon);
        editor->setChoiceIcon(*gate, gateIcon);
        auto draft = std::make_shared<nightLoom::Draft>(*this);
        addEffectPresets(editor, *this, "Night Loom presets", factory, groups, audition, draft);
        nightLoom::AdvancedPanel::install(*editor, graph, std::move(draft));
        return editor;
    }

private:
    static constexpr size_t voiceCount = 8, controlCount = nightLoom::controlCount;
    static constexpr auto twoPi = 2.0 * std::numbers::pi;
    static constexpr std::array groups {"Drones", "Motion", "Textures"};
    static constexpr std::array quickPresets {
        FactoryEffectPreset<controlCount>{"Last Light", 0, {0, 1, 0, 68, 39, 53, 68, -5}},
        FactoryEffectPreset<controlCount>{"Deep Reservoir", 0, {1, 2, 0, 91, 28, 20, 75, -6}},
        FactoryEffectPreset<controlCount>{"Window at Dusk", 0, {2, 0, 0, 76, 46, 42, 62, -6}},
        FactoryEffectPreset<controlCount>{"Murmuring Towers", 0, {1, 1, 1, 54, 63, 35, 56, -7}},
        FactoryEffectPreset<controlCount>{"Tidal Beacon", 1, {0, 2, 0, 50, 78, 62, 74, -7}},
        FactoryEffectPreset<controlCount>{"Drift Current", 1, {2, 1, 1, 66, 94, 47, 72, -8}},
        FactoryEffectPreset<controlCount>{"Pressure Wave", 1, {1, 3, 0, 30, 75, 55, 46, -8}},
        FactoryEffectPreset<controlCount>{"Bright Meridian", 1, {0, 0, 0, 45, 55, 83, 48, -6}},
        FactoryEffectPreset<controlCount>{"Salt on Glass", 2, {3, 1, 0, 55, 73, 77, 79, -8}},
        FactoryEffectPreset<controlCount>{"Threadbare Choir", 2, {2, 3, 0, 57, 28, 71, 62, -7}},
        FactoryEffectPreset<controlCount>{"Unlit Corridor", 2, {3, 2, 0, 71, 56, 20, 89, -6}},
        FactoryEffectPreset<controlCount>{"Amber Thread", 2, {0, 1, 0, 27, 12, 89, 28, -5}}
    };

    static constexpr auto factory = [] {
        auto presets = quickPresets;
        for (auto& preset : presets)
            std::fill(preset.values.begin() + nightLoom::quickCount, preset.values.end(), nightLoom::automatic);
        return presets;
    }();

    struct Voice
    {
        int note = 0, channel = 0;
        bool active = false, down = false, forcedRelease = false;
        float velocity = 0, envelope = 0, position = 0, frequency = 0;
        double root = 0, overtone = 0, movement = 0, wander = 0;
    };

    struct Sound
    {
        int character, intervals;
        bool latch;
        float attack, release, drift, tone, filter, driftRate, pitchDepth, panDepth;
    };

    static void advance(double& phase, double increment)
    {
        phase += increment;
        if (phase >= 1.0) phase -= 1.0;
    }

    static float timbre(double phase, double increment, int colour)
    {
        const auto position = static_cast<float>(phase);
        const auto wave = soundscapeDsp::Oscillator::sine(position);
        const auto overtoneGain = [increment](double multiple) {
            return static_cast<float>(std::clamp((.48 - increment * multiple) / .07, 0.0, 1.0));
        };
        const auto second = soundscapeDsp::Oscillator::sine(2.f * position) * overtoneGain(2.0);
        const auto third = wave * (3.f - 4.f * wave * wave) * overtoneGain(3.0);
        const auto fourth = soundscapeDsp::Oscillator::sine(4.f * position) * overtoneGain(4.0);
        constexpr std::array thirdAmount {.11f, .35f, -.12f, -.24f};
        constexpr std::array secondAmount {.10f, .06f, .29f, .22f};
        constexpr std::array fourthAmount {.024f, -.017f, .055f, .089f};
        const auto index = static_cast<size_t>(colour);
        return .70f * wave + thirdAmount[index] * third + secondAmount[index] * second + fourthAmount[index] * fourth;
    }

    void render(float* left, float* right, int first, int end, const Sound& sound)
    {
        constexpr std::array ratios {1.003f, 1.498307f, 2.f, 1.059463f};
        const auto partialRatio = ratios[static_cast<size_t>(sound.intervals)];
        std::array<double, voiceCount> increments {};
        for (size_t i = 0; i < voices.size(); ++i)
            if (voices[i].active)
                increments[i] = voices[i].frequency * bendsRatio(voices[i].channel) / rate;

        for (int frame = first; frame < end; ++frame)
        {
            float sumLeft = 0, sumRight = 0, weight = 0;
            for (size_t i = 0; i < voices.size(); ++i)
            {
                auto& voice = voices[i];
                if (!voice.active) continue;
                const auto target = (voice.down || sound.latch) && !voice.forcedRelease ? voice.velocity : 0.f;
                voice.envelope += (target - voice.envelope) * (target > voice.envelope ? sound.attack : sound.release);
                if (target == 0.f && voice.envelope < 0.0001f)
                {
                    voice.active = false;
                    voice.envelope = 0.f;
                    continue;
                }

                const auto tide = soundscapeDsp::Oscillator::sine(static_cast<float>(voice.movement));
                const auto wander = soundscapeDsp::Oscillator::sine(static_cast<float>(voice.wander));
                const auto driftDepth = .014f * sound.pitchDepth;
                const auto fundamental = std::min(.44, increments[i] * (1.f + driftDepth * (.74f * tide + .26f * wander)));
                const auto partial = std::min(.44, increments[i] * partialRatio *
                                                     (1.f + driftDepth * (.35f * wander - .52f * tide)));
                const auto primary = timbre(voice.root, fundamental, sound.character);
                const auto halo = timbre(voice.overtone, partial, (sound.character + 1) % 4);
                const auto toneBlend = (.18f + .32f * sound.tone) *
                    (1.f + (.14f * tide + .21f * wander) * sound.drift) * (.81f + .19f * voice.velocity);
                const auto pan = voice.position + sound.panDepth * (.11f * tide + .065f * wander);
                sumLeft += voice.envelope * (primary * (.70f - .26f * pan) + toneBlend * halo * (.62f + .32f * pan));
                sumRight += voice.envelope * (primary * (.70f + .26f * pan) + toneBlend * halo * (.62f - .32f * pan));
                weight += voice.envelope;
                advance(voice.root, fundamental);
                advance(voice.overtone, partial);
                advance(voice.movement, (.08 + .12 * sound.driftRate + .011 * i) / rate);
                advance(voice.wander, (.043 + .067 * sound.driftRate + .004 * (voice.note % 11)) / rate);
            }
            const auto trim = .21f * master.getNextValue() / std::sqrt(std::max(1.f, weight));
            low[0] += sound.filter * (sumLeft * trim - low[0]);
            low[1] += sound.filter * (sumRight * trim - low[1]);
            left[frame] = low[0];
            right[frame] = low[1];
        }
        if (end > first) room.processStereo(left + first, right + first, end - first);
    }

    double bendsRatio(int channel) const { return std::exp2(static_cast<double>(bends[static_cast<size_t>(channel)]) / 6.0); }

    void dispatch(const juce::MidiMessage& message)
    {
        const auto channel = message.getChannel() - 1;
        if (channel < 0 || channel >= static_cast<int>(bends.size())) return;
        if (message.isPitchWheel())
        {
            bends[static_cast<size_t>(channel)] = static_cast<float>(message.getPitchWheelValue() - 8192) / 8192.f;
            return;
        }
        if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            const auto immediate = message.isAllSoundOff();
            for (auto& voice : voices)
                if (voice.channel == channel)
                {
                    if (immediate) voice = {};
                    else
                    {
                        voice.down = false;
                        voice.forcedRelease = true;
                    }
                }
            if (immediate && std::none_of(voices.begin(), voices.end(), [](const Voice& voice) { return voice.active; }))
            {
                room.reset();
                low.fill(0.f);
            }
            return;
        }
        if (!message.isNoteOnOrOff()) return;
        const auto note = message.getNoteNumber();
        auto voice = std::find_if(voices.begin(), voices.end(), [note, channel](const Voice& item) {
            return item.active && item.note == note && item.channel == channel;
        });
        if (message.isNoteOff())
        {
            if (voice != voices.end()) voice->down = false;
            return;
        }
        if (voice == voices.end())
        {
            voice = std::find_if(voices.begin(), voices.end(), [](const Voice& item) { return !item.active; });
            if (voice == voices.end())
                voice = std::min_element(voices.begin(), voices.end(),
                    [](const Voice& left, const Voice& right) { return left.envelope < right.envelope; });
            voice->note = note;
            voice->channel = channel;
            voice->frequency = static_cast<float>(juce::MidiMessage::getMidiNoteInHertz(note));
            voice->position = static_cast<float>((note * 7) % 13 - 6) / 7.f;
            voice->movement = static_cast<double>(note % 17) / 17.0;
            voice->wander = static_cast<double>((note * 5 + channel) % 19) / 19.0;
        }
        voice->active = voice->down = true;
        voice->forcedRelease = false;
        voice->velocity = message.getFloatVelocity();
    }

    static void characterIcon(juce::Graphics& g, int choice)
    {
        juce::Path wave;
        for (int i = 0; i <= 24; ++i)
        {
            const auto phase = static_cast<float>(i) / 24.f;
            const auto x = phase * 22.f - 11.f;
            const auto y = -5.5f * std::sin(phase * static_cast<float>(twoPi)) +
                choice * 1.3f * std::sin(phase * static_cast<float>(twoPi) * 3.f);
            if (i == 0) wave.startNewSubPath(x, y);
            else wave.lineTo(x, y);
        }
        g.strokePath(wave, juce::PathStrokeType(1.55f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void intervalIcon(juce::Graphics& g, int choice)
    {
        const auto notes = [&g](float y) { g.fillEllipse(-2.7f, y - 1.7f, 5.4f, 3.4f); };
        g.drawLine(-9.f, 7.f, 9.f, 7.f, 1.2f);
        switch (choice)
        {
            case 0: notes(0.f); break;
            case 1: notes(2.f); notes(-4.f); break;
            case 2: notes(3.f); notes(-8.f); break;
            default: notes(3.f); notes(-1.f); notes(-5.f); break;
        }
    }

    static void gateIcon(juce::Graphics& g, int choice)
    {
        g.drawRoundedRectangle(-9.f, -2.f, 18.f, 10.f, 2.f, 1.4f);
        juce::Path arch;
        arch.addCentredArc(choice == 0 ? 3.f : 0.f, -2.f, 4.5f, 6.5f, 0, -std::numbers::pi_v<float> / 2,
                            std::numbers::pi_v<float> / 2, true);
        g.strokePath(arch, juce::PathStrokeType(1.4f));
        g.fillEllipse(-1.35f, 1.5f, 2.7f, 2.7f);
    }

    EffectPresetAudition<controlCount> audition;
    juce::AudioParameterChoice *character, *intervals, *gate;
    juce::AudioParameterFloat *bloom, *drift, *tone, *space, *level;
    std::array<juce::AudioParameterFloat*, nightLoom::detailCount> advanced {};
    std::array<Voice, voiceCount> voices;
    std::array<std::atomic<float>, voiceCount> notePositions {}, voiceActivity {};
    std::array<std::atomic<float>, 96> trace {};
    std::array<float, 16> bends {};
    std::array<float, 2> low {};
    juce::SmoothedValue<float> master;
    juce::Reverb room;
    double rate = 48000;
};
}
