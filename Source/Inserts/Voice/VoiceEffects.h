#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include <numbers>
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace studio
{
class VoiceChanger : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.voice-changer";

    VoiceChanger()
    {
        voice = options("voice", "Voice style", {"Manual", "Deep voice", "Bright voice", "Giant", "Tiny voice"}, 1);
        pitch = amount("pitch", "Pitch adjustment", -12, 12, 0.1f, 0, "st");
        formant = amount("formant", "Formant adjustment", -8, 8, 0.1f, 0, "st");
        mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
        level = amount("level", "Output trim", -18, 6, 0.1f, 0, "dB");
    }

    const juce::String getName() const override { return tr("Voice Changer"); }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe(identifier, "Voice Changer", 380);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Pitch and formant", [this](const PluginGraph::Plot& plot) {
            const auto preview = audition.displayValues();
            const EffectControlValues controls {preview ? preview->data() : nullptr};
            const auto pitchPoint = 0.5f + targetPitch(controls) / 24.f;
            const auto formantPoint = 0.5f + targetFormant(controls) / 16.f;
            plot.curve([](float) { return 0.68f; }, reverbLab::mint.withAlpha(.38f));
            plot.curve([](float) { return 0.30f; }, reverbLab::amber.withAlpha(.45f));
            plot.marker(0.5f, 0.68f, reverbLab::mint.withAlpha(.26f));
            plot.marker(0.5f, 0.30f, reverbLab::amber.withAlpha(.26f));
            plot.marker(pitchPoint, 0.68f, reverbLab::mint);
            plot.marker(formantPoint, 0.30f, reverbLab::amber);
        });
        auto* editor = new EffectEditor(*this, "Voice Changer",
            "Shift vocal pitch and resonance independently, or blend in a second voice.", nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*voice, drawVoiceIcon);
        return addEffectPresets(editor, *this, "Voice Changer presets", factory, factoryGroups, audition);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        const auto window = std::max(64, juce::roundToInt(sampleRate * 0.032));
        stretch.configure(2, window, window / 4, true);
        const auto latency = stretch.inputLatency() + stretch.outputLatency();
        setLatencySamples(latency);
        for (auto& channel : dry) channel.resize(static_cast<size_t>(latency));
        shiftedPitch.reset(sampleRate, 0.035);
        shiftedFormant.reset(sampleRate, 0.035);
        blend.reset(sampleRate, 0.015);
        gain.reset(sampleRate, 0.015);
        reset();
    }

    void reset() override
    {
        stretch.reset();
        for (auto& channel : dry) std::fill(channel.begin(), channel.end(), 0.0f);
        cursor = 0;
        untilShift = 0;
        shiftedPitch.setCurrentAndTargetValue(targetPitch());
        shiftedFormant.setCurrentAndTargetValue(targetFormant());
        blend.setCurrentAndTargetValue(mix->get() * 0.01f);
        gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(level->get()));
    }

    double getTailLengthSeconds() const override { return 0.045; }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (dry.front().empty() || audio.getNumChannels() < 2) return;
        const auto controls = audition.playback(*this);
        shiftedPitch.setTargetValue(targetPitch(controls));
        shiftedFormant.setTargetValue(targetFormant(controls));
        blend.setTargetValue(controls.get(mix) * 0.01f);
        gain.setTargetValue(juce::Decibels::decibelsToGain(controls.get(level)));
        std::array<std::array<float, 128>, 2> wet {};
        for (int start = 0; start < audio.getNumSamples();)
        {
            if (untilShift == 0)
            {
                untilShift = static_cast<int>(wet.front().size());
                stretch.setTransposeSemitones(shiftedPitch.getCurrentValue());
                stretch.setFormantSemitones(shiftedFormant.getCurrentValue(), true);
            }
            const auto count = std::min(audio.getNumSamples() - start, untilShift);
            const std::array input {audio.getReadPointer(0, start), audio.getReadPointer(1, start)};
            const std::array output {wet[0].data(), wet[1].data()};
            stretch.process(input, count, output, count);
            for (int frame = 0; frame < count; ++frame)
            {
                const auto wetAmount = blend.getNextValue();
                const auto trim = gain.getNextValue();
                for (int side = 0; side < 2; ++side)
                {
                    auto* samples = audio.getWritePointer(side, start);
                    const auto aligned = std::exchange(dry[static_cast<size_t>(side)][cursor], samples[frame]);
                    samples[frame] = std::lerp(aligned, output[static_cast<size_t>(side)][frame], wetAmount) * trim;
                }
                if (++cursor == dry.front().size()) cursor = 0;
            }
            shiftedPitch.skip(count);
            shiftedFormant.skip(count);
            untilShift -= count;
            start += count;
        }
    }

private:
    static constexpr std::array factoryGroups {"Lower voices", "Upper voices", "Doubles"};

    static void drawVoiceIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawEllipse(-7.f, -7.f, 14.f, 14.f, 1.5f);
            g.drawLine(0.f, 0.f, 3.5f, -3.5f, 1.5f);
            return;
        }
        const float direction = choice == 1 || choice == 3 ? 1.f : -1.f;
        const float spread = choice >= 3 ? 5.f : 0.f;
        g.drawArrow(juce::Line<float>(-spread, -7.f * direction, -spread, 7.f * direction), 1.5f, 6.f, 5.f);
        if (spread > 0.f)
            g.drawArrow(juce::Line<float>(spread, -7.f * direction, spread, 7.f * direction), 1.5f, 6.f, 5.f);
    }

    static constexpr std::array factory {
        FactoryEffectPreset<5>{"Soft Chest", 0, {0, -1.2f, -1.7f, 100, 0}},
        FactoryEffectPreset<5>{"Deep Double", 0, {1, 0, 0, 41, -1}},
        FactoryEffectPreset<5>{"Quiet Lower Third", 2, {0, -4, -.9f, 32, -1.1f}},
        FactoryEffectPreset<5>{"Giant Narrator", 0, {3, -2, -1, 92, -1.5f}},
        FactoryEffectPreset<5>{"Full Low Octave", 0, {0, -12, -3.1f, 79, -2}},
        FactoryEffectPreset<5>{"Clean Upper Double", 2, {0, 3, .8f, 33, -1}},
        FactoryEffectPreset<5>{"Bright Monologue", 1, {2, -1, -.5f, 95, 0}},
        FactoryEffectPreset<5>{"Tiny Sidekick", 1, {4, 2, 1.3f, 84, -1.6f}},
        FactoryEffectPreset<5>{"Hollow Formants", 0, {0, 0, -5.4f, 72, 0}},
        FactoryEffectPreset<5>{"High Air Blend", 2, {0, 7, 4.5f, 46, -1.5f}}
    };

    float targetPitch(EffectControlValues controls = {}) const
    {
        constexpr std::array offsets {0.0f, -5.0f, 4.0f, -9.0f, 8.0f};
        return std::clamp(offsets[static_cast<size_t>(controls.get(voice))] + controls.get(pitch), -12.0f, 12.0f);
    }

    float targetFormant(EffectControlValues controls = {}) const
    {
        constexpr std::array offsets {0.0f, -3.0f, 3.0f, -5.0f, 4.0f};
        return std::clamp(offsets[static_cast<size_t>(controls.get(voice))] + controls.get(formant), -8.0f, 8.0f);
    }

    EffectPresetAudition<5> audition;
    juce::AudioParameterChoice* voice;
    juce::AudioParameterFloat *pitch, *formant, *mix, *level;
    signalsmith::stretch::SignalsmithStretch<float> stretch {0};
    juce::SmoothedValue<float> shiftedPitch, shiftedFormant, blend, gain;
    std::array<std::vector<float>, 2> dry;
    size_t cursor = 0;
    int untilShift = 0;
};

class RobotVoice : public ParameterEffect
{
public:
    static constexpr auto identifier = "udaw.robot-voice";

    RobotVoice()
    {
        style = options("style", "Voice effect", {"Vocoder", "Ring robot", "Radio voice"});
        carrier = amount("carrier", "Carrier pitch", 55, 440, 1, 110, "Hz", 0.65f);
        articulation = amount("articulation", "Clarity", 0, 100, 1, 55, "%");
        mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
        level = amount("level", "Output trim", -18, 6, 0.1f, 0, "dB");
    }

    const juce::String getName() const override { return tr("Robot Voice"); }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe(identifier, "Robot Voice", 381);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Voice analysis", [this](const PluginGraph::Plot& plot) {
            const auto preview = audition.displayValues();
            const EffectControlValues controls {preview ? preview->data() : nullptr};
            switch (static_cast<Style>(controls.get(style)))
            {
                case Style::vocoder:
                    for (size_t i = 0; i < bandLevels.size(); ++i)
                    {
                        const auto x = (static_cast<float>(i) + 0.5f) / bandLevels.size();
                        const auto amplitude = bandLevels[i].load(std::memory_order_relaxed);
                        plot.bar(x, 0.018f + std::sqrt(amplitude), reverbLab::mint, 7.f);
                    }
                    break;
                case Style::ring:
                    plot.curve([frequency = controls.get(carrier)](float x) {
                        return 0.5f + 0.38f * std::sin(0.04f * std::numbers::pi_v<float> * frequency * x);
                    }, reverbLab::amber);
                    break;
                case Style::radio:
                    plot.curve([](float x) {
                        const auto hz = PluginGraph::Plot::frequency(x);
                        return (hz / std::hypot(hz, radioLowHz)) * (radioHighHz / std::hypot(hz, radioHighHz));
                    }, reverbLab::mint);
                    break;
            }
        });
        auto* editor = new EffectEditor(*this, "Robot Voice",
            "Use the built-in synth vocoder, ring modulation, or a narrow radio voice on a vocal.",
            nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*style, drawStyleIcon);
        return addEffectPresets(editor, *this, "Robot Voice presets", factory, factoryGroups, audition);
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        for (size_t band = 0; band < bands.size(); ++band)
        {
            const auto position = static_cast<double>(band) / (bands.size() - 1);
            const auto hz = std::min(145.0 * std::pow(39.0, position), rate * 0.43);
            bands[band].prepare(static_cast<float>(std::tan(std::numbers::pi * hz / rate)));
        }
        attack = coefficient(0.004);
        release = coefficient(0.048);
        lowCut = cutoff(radioLowHz);
        highCut = cutoff(radioHighHz);
        consonantCut = cutoff(1700);
        pitch.reset(rate, 0.025);
        blend.reset(rate, 0.015);
        gain.reset(rate, 0.015);
        fadeStep = static_cast<float>(1.0 / (0.008 * rate));
        reset();
    }

    void reset() override
    {
        for (auto& band : bands) band.reset();
        for (auto& amplitude : bandLevels) amplitude.store(0.f, std::memory_order_relaxed);
        current = static_cast<Style>(style->getIndex());
        noise = 1;
        phase = 0;
        modeBlend = 1;
        radioLow = radioHigh = consonantLow = {};
        pitch.setCurrentAndTargetValue(carrier->get());
        blend.setCurrentAndTargetValue(mix->get() * 0.01f);
        gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(level->get()));
    }

    // The vocoder's detector and filters ring briefly after the last syllable.
    double getTailLengthSeconds() const override { return 0.45; }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (audio.getNumChannels() < 2) return;
        juce::ScopedNoDenormals noDenormals;
        const auto controls = audition.playback(*this);
        const auto requested = static_cast<Style>(controls.get(style));
        const auto clarity = controls.get(articulation) * 0.01f;
        pitch.setTargetValue(controls.get(carrier));
        blend.setTargetValue(controls.get(mix) * 0.01f);
        gain.setTargetValue(juce::Decibels::decibelsToGain(controls.get(level)));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            if (requested != current)
            {
                modeBlend = std::max(0.0f, modeBlend - fadeStep);
                if (modeBlend == 0)
                {
                    current = requested;
                    for (auto& band : bands) band.reset();
                    radioLow = radioHigh = consonantLow = {};
                }
            }
            else modeBlend = std::min(1.0f, modeBlend + fadeStep);

            const std::array input {left[frame], right[frame]};
            const auto increment = static_cast<float>(pitch.getNextValue() / rate);
            std::array<float, 2> wet {};
            switch (current)
            {
                case Style::vocoder: wet = vocode(input, increment, clarity); break;
                case Style::ring:
                {
                    const auto modulator = std::sin(phase * 2 * std::numbers::pi_v<float>);
                    wet = {input[0] * modulator, input[1] * modulator};
                    break;
                }
                case Style::radio:
                    for (size_t side = 0; side < input.size(); ++side)
                    {
                        radioLow[side] += lowCut * (input[side] - radioLow[side]);
                        radioHigh[side] += highCut * (input[side] - radioLow[side] - radioHigh[side]);
                        wet[side] = std::tanh(radioHigh[side] * (1.5f + clarity * 5.0f)) * 0.58f;
                    }
                    break;
            }
            phase += increment;
            if (phase >= 1) phase -= 1;
            const auto wetAmount = modeBlend * blend.getNextValue();
            const auto trim = gain.getNextValue();
            left[frame] = std::lerp(input[0], wet[0], wetAmount) * trim;
            right[frame] = std::lerp(input[1], wet[1], wetAmount) * trim;
        }
        for (size_t i = 0; i < bands.size(); ++i)
            bandLevels[i].store(std::max(bands[i].envelope[0], bands[i].envelope[1]), std::memory_order_relaxed);
    }

private:
    static constexpr std::array factoryGroups {"Vocoder", "Ring robot", "Radio voice"};
    static constexpr float radioLowHz = 335.f, radioHighHz = 2900.f;

    static void drawStyleIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            for (int i = 0; i < 5; ++i)
            {
                const float height = static_cast<float>(5 + (4 - std::abs(i - 2)) * 2);
                g.fillRoundedRectangle(-9.f + i * 4.f, -height / 2, 2.f, height, 1.f);
            }
        }
        else if (choice == 1)
        {
            juce::Path sine;
            sine.startNewSubPath(-10, 0);
            sine.cubicTo(-7, -12, -3, -12, 0, 0);
            sine.cubicTo(3, 12, 7, 12, 10, 0);
            g.strokePath(sine, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            g.drawRoundedRectangle(-9.f, -3.f, 18.f, 12.f, 2.f, 1.5f);
            g.drawLine(-7.f, -3.f, 7.f, -9.f, 1.5f);
            g.drawEllipse(-6.f, 0.f, 6.f, 6.f, 1.2f);
            g.drawLine(2.f, 2.f, 6.f, 2.f, 1.2f);
        }
    }

    static constexpr std::array factory {
        FactoryEffectPreset<5>{"Clear Synth Voice", 0, {0, 110, 82, 94, 0}},
        FactoryEffectPreset<5>{"Low Wired Voice", 0, {0, 66, 49, 88, 1}},
        FactoryEffectPreset<5>{"Soft Carrier Double", 0, {0, 147, 43, 45, -1}},
        FactoryEffectPreset<5>{"Bright Vocoder", 0, {0, 262, 92, 91, -1}},
        FactoryEffectPreset<5>{"Metal Whisper", 1, {1, 83, 25, 49, -1}},
        FactoryEffectPreset<5>{"Ring Announcement", 1, {1, 220, 55, 85, 0}},
        FactoryEffectPreset<5>{"High Alloy Voice", 1, {1, 392, 62, 69, -1.4f}},
        FactoryEffectPreset<5>{"Clean Comms", 2, {2, 110, 29, 82, -1}},
        FactoryEffectPreset<5>{"Rough Talkback", 2, {2, 110, 91, 91, -2}},
        FactoryEffectPreset<5>{"Roomy Radio Blend", 2, {2, 110, 58, 38, 0}}
    };

    enum class Style { vocoder, ring, radio };

    struct Band
    {
        struct State { float first = 0, second = 0; };
        std::array<State, 2> analysis {};
        State synthesis;
        std::array<float, 2> envelope {};
        float a = 0, b = 0, c = 0;

        void prepare(float g)
        {
            a = 1.0f / (1.0f + g * (g + 0.34f));
            b = g * a;
            c = g * b;
        }

        void reset() { analysis = {}; synthesis = {}; envelope = {}; }

        float filter(float input, State& state) const
        {
            const auto high = input - state.second;
            const auto band = a * state.first + b * high;
            const auto low = state.second + b * state.first + c * high;
            state.first = 2 * band - state.first;
            state.second = 2 * low - state.second;
            return band * 0.34f;
        }
    };

    float coefficient(double seconds) const { return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * rate))); }
    float cutoff(double hz) const { return coefficient(1.0 / (2 * std::numbers::pi * hz)); }

    std::array<float, 2> vocode(const std::array<float, 2>& input, float increment, float clarity)
    {
        // Band-limited saw carrier, with noise in the top bands for consonants.
        auto saw = 2 * phase - 1;
        if (phase < increment)
        {
            const auto edge = phase / increment;
            saw -= 2 * edge - edge * edge - 1;
        }
        else if (phase > 1 - increment)
        {
            const auto edge = (phase - 1) / increment;
            saw -= edge * edge + 2 * edge + 1;
        }
        noise = noise * 1664525u + 1013904223u;
        const auto air = static_cast<float>(noise >> 8) / 8388608.0f - 1.0f;
        std::array<float, 2> sum {};
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto& band = bands[i];
            const auto carrierSignal = i < 8 ? saw : std::lerp(saw, air, clarity * 0.8f);
            const auto filtered = band.filter(carrierSignal, band.synthesis);
            for (size_t side = 0; side < input.size(); ++side)
            {
                const auto signal = std::abs(band.filter(input[side], band.analysis[side]));
                auto& envelope = band.envelope[side];
                envelope += (signal - envelope) * (signal > envelope ? attack : release);
                sum[side] += filtered * envelope;
            }
        }
        for (size_t side = 0; side < input.size(); ++side)
        {
            consonantLow[side] += consonantCut * (input[side] - consonantLow[side]);
            sum[side] = std::tanh(4.0f * sum[side] + (input[side] - consonantLow[side]) * clarity * 0.23f);
        }
        return sum;
    }

    EffectPresetAudition<5> audition;
    juce::AudioParameterChoice* style;
    juce::AudioParameterFloat *carrier, *articulation, *mix, *level;
    juce::SmoothedValue<float> pitch, blend, gain;
    static constexpr size_t bandCount = 12;
    std::array<Band, bandCount> bands;
    std::array<std::atomic<float>, bandCount> bandLevels {};
    double rate = 48000;
    float phase = 0, modeBlend = 1, fadeStep = 0.0025f;
    float attack = 0, release = 0, lowCut = 0, highCut = 0, consonantCut = 0;
    std::array<float, 2> radioLow {}, radioHigh {}, consonantLow {};
    uint32_t noise = 1;
    Style current = Style::vocoder;
};
}
