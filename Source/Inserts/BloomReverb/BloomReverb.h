#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/ReverbEditor.h"
#include "../../Shared/Ui/AdvancedSettingsButton.h"
#include <memory>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

namespace studio
{
class BloomReverb : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.bloom-reverb";
    static constexpr auto name = "Bloom Reverb";
    static juce::PluginDescription description() { return describe(id, name, 310); }
    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
    const juce::String getName() const override { return tr(name); }

    BloomReverb()
    {
        wet = amount("level", "Effect level", 0, 100, 1, 32, "%");
        tone = amount("tone", "Tone", 0, 100, 1, 55, "%");
        decay = amount("time", "Time", 0.15f, 12, 0.01f, 2.7f, "s", 0.5f);
        space = options("mode", "Mode", {"Room", "Hall", "Plate", "Spring", "Modulate", "Delay + reverb", "Shimmer", "Dynamic"}, hall);
        predelay = amount("predelayOffset", "Predelay offset", -28, 80, 1, 0, "ms");
        balance = amount("earlyLate", "Early/late balance", -100, 100, 1, 0, "%");
        dampingOffset = amount("tankDamping", "Tank damping", -100, 100, 1, 0, "%");
    }

    juce::AudioProcessorEditor* createEditor() override;

    void getStateInformation(juce::MemoryBlock& state) override
    {
        // Preserve the four-control payload when the profile is unmodified.
        juce::MemoryOutputStream stream(state, false);
        stream.writeInt(1);
        std::array<float, 7> values {};
        for (int i = 0; i < 7; ++i) values[i] = getParameters()[i]->getValue();
        const auto extended = values[4] != getParameters()[4]->getDefaultValue() || values[5] != getParameters()[5]->getDefaultValue()
                           || values[6] != getParameters()[6]->getDefaultValue();
        for (int i = 0; i < (extended ? 7 : 4); ++i) stream.writeFloat(values[i]);
    }

    void setStateInformation(const void* data, int size) override
    {
        constexpr int legacyBytes = sizeof(juce::int32) + 4 * sizeof(float);
        constexpr int extendedBytes = legacyBytes + 3 * sizeof(float);
        if (!data || (size != legacyBytes && size != extendedBytes)) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        std::array<float, 7> values {};
        for (int i = 0; i < 7; ++i)
        {
            values[i] = size == legacyBytes && i >= 4 ? getParameters()[i]->getDefaultValue() : stream.readFloat();
            if (!std::isfinite(values[i])) return;
        }
        editing.store(false, std::memory_order_release);
        for (int i = 0; i < 7; ++i) getParameters()[i]->setValueNotifyingHost(std::clamp(values[i], 0.f, 1.f));
    }

    double getTailLengthSeconds() const override
    {
        const auto mode = static_cast<size_t>(space->getIndex());
        const auto& profile = spaces[mode];
        return wet->get() <= 0 ? 0 : decay->get() * profile.decay + (mode == echo ? 3.3 : 0.35)
                                     + std::max(0.f, predelay->get()) * .001;
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        // Maximum profile + offset + shimmer window is 28 + 80 + 57 ms.
        for (auto& line : input) line.prepare(rate * 0.18);
        for (auto& line : tank) line.prepare(rate * 0.28);
        for (auto& line : delayLine) line.prepare(rate * 0.66);
        for (auto& channel : springDiffusers)
            for (auto& line : channel) line.prepare(rate * 0.004);
        reset();
    }

    void reset() override
    {
        for (auto& line : input) line.reset();
        for (auto& line : tank) line.reset();
        for (auto& line : delayLine) line.reset();
        for (auto& channel : springDiffusers)
            for (auto& line : channel) line.reset();
        damped = {};
        wetTone = {};
        low = {};
        phases = {};
        currentSize = 0;
        currentPredelay = predelayMs(spaces[static_cast<size_t>(space->getIndex())], predelay->get());
        currentWet = wet->get() * 0.01f;
        shimmerPhase = envelope = 0;
        level.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals silence;
        const auto channels = std::min(2, audio.getNumChannels());
        if (channels == 0 || input.front().samples.empty()) return;
        auto* left = audio.getWritePointer(0);
        auto* right = channels == 2 ? audio.getWritePointer(1) : nullptr;
        const auto controls = effectiveSettings();
        const auto spaceIndex = static_cast<size_t>(controls.mode);
        const auto& profile = spaces[spaceIndex];
        const auto delayScale = profile.scale;
        if (currentSize <= 0) currentSize = delayScale;
        const auto decaySetting = controls.decay;
        const auto decayTime = decaySetting * profile.decay;
        const auto earlyAmount = profile.early * earlyGain(controls.balance);
        const auto lateAmount = .39f * lateGain(controls.balance);
        const auto depth = profile.modulation * 0.001 * rate;
        const auto stereo = profile.stereo;
        const auto targetPredelay = predelayMs(profile, controls.predelay);
        const auto targetWet = controls.wet * 0.01f;
        const auto smooth = static_cast<float>(1 - std::exp(-1 / (rate * 0.032)));
        const auto hiPass = coefficient(spaceIndex == spring ? 210.0f : 95.0f);
        const auto damping = coefficient(toneHz(profile, controls.tone));
        const auto tankDamping = controls.damping == 0 ? damping : coefficient(tankHz(profile, controls));
        const auto release = static_cast<float>(std::exp(-1 / (rate * 0.24)));
        const auto echoTime = (0.11 + 0.43 * decaySetting / 12) * rate;
        const auto shiftWindow = rate * 0.048;
        std::array<float, 8> feedback {};
        std::array<double, 8> sine {}, cosine {}, sineStep {}, cosineStep {};
        constexpr auto cycle = 2 * std::numbers::pi;
        for (size_t line = 0; line < tank.size(); ++line)
        {
            feedback[line] = static_cast<float>(std::pow(0.001, tankMs[line] * delayScale * 0.001 / decayTime));
            const auto step = (0.13 + 0.042 * line) / rate;
            const auto angle = cycle * (phases[line] + 0.137 * line);
            sine[line] = std::sin(angle);
            cosine[line] = std::cos(angle);
            sineStep[line] = std::sin(cycle * step);
            cosineStep[line] = std::cos(cycle * step);
            phases[line] += step * audio.getNumSamples();
            phases[line] -= std::floor(phases[line]);
        }

        float peak = 0;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            currentSize += (delayScale - currentSize) * smooth;
            currentPredelay += (targetPredelay - currentPredelay) * smooth;
            currentWet += (targetWet - currentWet) * smooth;
            const std::array dry {left[frame], right ? right[frame] : left[frame]};
            const auto pre = currentPredelay * rate * 0.001;
            std::array<float, 2> injected {}, reflections {}, repeat {};
            if (spaceIndex == dynamic)
                envelope = std::max(std::max(std::abs(dry[0]), std::abs(dry[1])), envelope * release);
            if (spaceIndex == echo)
            {
                repeat = {delayLine[0].tap(echoTime), delayLine[1].tap(echoTime * 1.13)};
                delayLine[0].push(dry[0] + repeat[1] * 0.31f);
                delayLine[1].push(dry[1] + repeat[0] * 0.31f);
            }
            for (size_t channel = 0; channel < 2; ++channel)
            {
                low[channel] += hiPass * (dry[channel] - low[channel]);
                auto signal = dry[channel] - low[channel];
                if (spaceIndex == spring)
                    for (size_t stage = 0; stage < springDiffusers[channel].size(); ++stage)
                    {
                        auto& diffuser = springDiffusers[channel][stage];
                        const auto delayed = diffuser.tap(rate * (0.00092 + stage * 0.00083 + channel * 0.00016));
                        constexpr float amount = 0.66f;
                        const auto shaped = delayed - amount * signal;
                        diffuser.push(signal + amount * shaped);
                        signal = shaped;
                    }
                input[channel].push(signal);
            }
            if (spaceIndex == shimmer)
            {
                shimmerPhase += 1 / shiftWindow;
                if (shimmerPhase >= 1) shimmerPhase -= 1;
            }
            for (size_t channel = 0; channel < 2; ++channel)
            {
                const auto signal = input[channel].tap(pre);
                if (spaceIndex == shimmer)
                {
                    const auto alternate = std::fmod(shimmerPhase + 0.5, 1.0);
                    const auto shifted = [&](double phase) {
                        const auto weight = static_cast<float>(0.5 - 0.5 * std::cos(cycle * phase));
                        return weight * input[channel].tap(pre + rate * 0.009 + (1 - phase) * shiftWindow);
                    };
                    injected[channel] = signal * 0.58f + (shifted(shimmerPhase) + shifted(alternate)) * 0.57f;
                }
                else injected[channel] = signal + repeat[channel] * 0.47f;
                for (size_t tap = 0; tap < reflectionMs.size(); ++tap)
                {
                    const auto at = pre + (reflectionMs[tap] + channel * (tap + 1) * 0.71) * currentSize * rate * 0.001;
                    reflections[channel] += earlyGains[tap] * input[(tap % 3 == 2) ? 1 - channel : channel].tap(at);
                }
            }

            std::array<float, 8> echoes {};
            float sum = 0, outL = 0, outR = 0;
            for (size_t line = 0; line < tank.size(); ++line)
            {
                const auto motion = sine[line] * depth;
                const auto nextSine = sine[line] * cosineStep[line] + cosine[line] * sineStep[line];
                cosine[line] = cosine[line] * cosineStep[line] - sine[line] * sineStep[line];
                sine[line] = nextSine;
                const auto delay = tankMs[line] * currentSize * rate * 0.001 + motion;
                const auto delayed = tank[line].tap(std::max(1.0, delay));
                damped[line] += tankDamping * (delayed - damped[line]);
                echoes[line] = damped[line];
                sum += echoes[line];
                outL += delayed * signL[line];
                outR += delayed * signR[line];
            }
            for (size_t line = 0; line < tank.size(); ++line)
            {
                const auto source = (injected[0] * signL[line] + injected[1] * signR[line]) * 0.18f;
                const auto value = source + (echoes[line] - sum * 0.25f) * feedback[line];
                tank[line].push(value);
            }
            outL = outL * lateAmount + reflections[0] * earlyAmount + repeat[0] * 0.53f;
            outR = outR * lateAmount + reflections[1] * earlyAmount + repeat[1] * 0.53f;
            wetTone[0] += damping * (outL - wetTone[0]);
            wetTone[1] += damping * (outR - wetTone[1]);
            const auto mid = (wetTone[0] + wetTone[1]) * 0.5f;
            const auto side = (wetTone[0] - wetTone[1]) * stereo * 0.5f;
            peak = std::max(peak, std::abs(mid) + std::abs(side));
            const auto mix = currentWet / (spaceIndex == dynamic ? 1 + envelope * 12 : 1.0f);
            left[frame] = dry[0] + (right ? mid + side : mid) * mix;
            if (right) right[frame] = dry[1] + (mid - side) * mix;
        }
        const auto meterRelease = static_cast<float>(std::exp(-audio.getNumSamples() / (rate * 0.11)));
        level.store(std::max(peak, level.load(std::memory_order_relaxed) * meterRelease), std::memory_order_relaxed);
    }

private:
    enum Mode { room, hall, plate, spring, modulate, echo, shimmer, dynamic };
    static constexpr std::array groups {"Rooms and plates", "Guitar and motion", "Ambient"};
    static constexpr std::array factory {
        FactoryEffectPreset<4>{"Close Wood Room", 0, {19, 61, 0.42f, room}},
        FactoryEffectPreset<4>{"Warm Recital Hall", 0, {31, 42, 2.75f, hall}},
        FactoryEffectPreset<4>{"Bright Vocal Plate", 0, {32, 74, 1.65f, plate}},
        FactoryEffectPreset<4>{"Practice Amp Spring", 1, {25, 55, 1.8f, spring}},
        FactoryEffectPreset<4>{"Soft Modulated Wash", 1, {38, 50, 3.8f, modulate}},
        FactoryEffectPreset<4>{"Lantern Echoes", 1, {34, 44, 2.35f, echo}},
        FactoryEffectPreset<4>{"Pale Sky Shimmer", 2, {52, 62, 6.5f, shimmer}},
        FactoryEffectPreset<4>{"Clear Attack Hall", 2, {43, 54, 3.5f, dynamic}},
        FactoryEffectPreset<4>{"Dark Plate Tail", 0, {30, 28, 2.8f, plate}},
        FactoryEffectPreset<4>{"Bright Open Spring", 1, {35, 81, 1.35f, spring}}
    };

    bool presetPanelOpen = false;
    class Editor;

    struct ReverbSettings
    {
        float wet = 32, tone = 55, decay = 2.7f;
        int mode = hall;
        float predelay = 0, balance = 0, damping = 0;

        bool operator==(const ReverbSettings&) const = default;
        bool neutral() const { return predelay == 0 && balance == 0 && damping == 0; }
    };

    ReverbSettings effectiveSettings() const
    {
        if (editing.load(std::memory_order_acquire) && !isNonRealtime())
            return {editWet.load(std::memory_order_relaxed), editTone.load(std::memory_order_relaxed),
                    editDecay.load(std::memory_order_relaxed), editMode.load(std::memory_order_relaxed),
                    editPredelay.load(std::memory_order_relaxed), editBalance.load(std::memory_order_relaxed),
                    editDamping.load(std::memory_order_relaxed)};
        return {wet->get(), tone->get(), decay->get(), space->getIndex(),
                predelay->get(), balance->get(), dampingOffset->get()};
    }

    void applyEdit()
    {
        const juce::ScopedLock guard(getCallbackLock());
        for (const auto& value : std::array<std::pair<juce::RangedAudioParameter*, float>, 7>{{
                {wet, editWet.load()}, {tone, editTone.load()}, {decay, editDecay.load()},
                {space, static_cast<float>(editMode.load())}, {predelay, editPredelay.load()},
                {balance, editBalance.load()}, {dampingOffset, editDamping.load()}}})
        {
            auto& parameter = *value.first;
            if (parameter.getValue() != parameter.convertTo0to1(value.second))
            {
                juce::ParameterAttachment attachment(parameter, [](float) {});
                attachment.setValueAsCompleteGesture(value.second);
            }
        }
        editing.store(false, std::memory_order_release);
    }

    std::atomic<bool> editing {false};
    std::atomic<float> editWet {32}, editTone {55}, editDecay {2.7f};
    std::atomic<int> editMode {hall};
    std::atomic<float> editPredelay {0}, editBalance {0}, editDamping {0};
    struct Profile { double scale, predelay; float decay, early, modulation, stereo, brightness; };
    static float predelayMs(const Profile& profile, float offset)
    {
        return std::max(0.f, static_cast<float>(profile.predelay) + offset);
    }
    static float earlyGain(float mix) { return 1.f - std::max(0.f, mix) * .01f; }
    static float lateGain(float mix) { return 1.f + std::min(0.f, mix) * .01f; }
    static float toneHz(const Profile& profile, float tone)
    {
        return 1200.f * std::pow(profile.brightness, tone * .01f);
    }
    static float tankHz(const Profile& profile, const ReverbSettings& controls)
    {
        return toneHz(profile, controls.tone) * std::exp2(-controls.damping * .04f);
    }
    static constexpr std::array<Profile, 8> spaces {{
        {0.46, 4, 0.48f, 0.39f, 0.13f, 0.70f, 12.0f},
        {1.05, 22, 1.00f, 0.22f, 0.33f, 1.00f, 13.4f},
        {0.69, 9, 0.88f, 0.12f, 0.39f, 1.10f, 16.0f},
        {0.53, 5, 0.63f, 0.27f, 0.07f, 0.73f, 11.1f},
        {0.99, 18, 1.10f, 0.14f, 2.30f, 1.14f, 13.4f},
        {0.78, 12, 0.53f, 0.22f, 0.70f, 1.12f, 12.3f},
        {1.37, 28, 1.34f, 0.07f, 1.65f, 1.19f, 15.3f},
        {1.11, 18, 1.06f, 0.22f, 0.54f, 1.00f, 12.6f}
    }};
    static constexpr std::array tankMs {28.7, 33.9, 39.1, 46.3, 53.7, 61.3, 73.1, 89.3};
    static constexpr std::array reflectionMs {4.7, 8.9, 14.2, 19.8, 27.1, 36.3};
    static constexpr std::array earlyGains {0.72f, -0.53f, 0.39f, 0.31f, -0.23f, 0.19f};
    static constexpr std::array signL {1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f};
    static constexpr std::array signR {1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f};

    struct Delay
    {
        void prepare(double length) { samples.resize(static_cast<size_t>(std::ceil(length)) + 2); }
        void reset() { cursor = ready = 0; }
        float tap(double delay) const
        {
            const auto whole = static_cast<size_t>(delay);
            if (whole >= ready) return 0;
            const auto capacity = samples.size();
            const auto at = (cursor + capacity - 1 - whole) % capacity;
            return std::lerp(samples[at], whole + 1 < ready ? samples[(at + capacity - 1) % capacity] : 0.0f,
                             static_cast<float>(delay - whole));
        }
        void push(float value)
        {
            samples[cursor] = value;
            if (++cursor == samples.size()) cursor = 0;
            ready = std::min(ready + 1, samples.size());
        }
        std::vector<float> samples;
        size_t cursor = 0, ready = 0;
    };

    class TailView final : public juce::Component, private juce::Timer
    {
    public:
        explicit TailView(const BloomReverb& effect) : reverb(effect)
        {
            setComponentID("bloom-decay-display");
            startTimerHz(20);
        }

        bool advanced = false;

        void paint(juce::Graphics& graphics) override
        {
            const auto frame = getLocalBounds().toFloat();
            reverbLab::screen(graphics,frame);
            const auto settings = reverb.effectiveSettings();
            const auto& mode = spaces[static_cast<size_t>(settings.mode)];
            if (advanced)
            {
                drawReflections(graphics, settings, mode);
                return;
            }
            const auto pre = predelayMs(mode, settings.predelay);
            const auto plot = frame.reduced(28,18).withTrimmedTop(21).withTrimmedBottom(12);
            const float signal = std::clamp(reverb.level.load()*3.f,0.f,1.f);
            const float damping = 1.4f + 7.f / (1.f + settings.decay * mode.decay);
            const float toneRatio = settings.tone * .01f;
            for (int ridge = 0; ridge < 35; ++ridge)
            {
                const float depth = ridge / 34.f;
                juce::Path trace;
                for (int i = 0; i <= 128; ++i)
                {
                    const float t = i / 128.f;
                    const float time = std::max(0.f,t - pre*.0006f);
                    const float phase = t * (18.f + 9.f*toneRatio) + 4.f*depth;
                    const float grain = .65f + .21f*std::cos(phase) + .14f*std::cos(2.7f*phase);
                    const float attack = 1.f - std::exp(-time * (86.f - 32.f*depth));
                    const float amplitude = attack * std::exp(-time*(damping + 2.f*depth)) * grain
                        * (.87f + .18f*settings.wet*.01f + .12f*signal);
                    const float x = plot.getX() + plot.getWidth()*(.09f*depth + (1.f-.09f*depth)*t);
                    const float y = plot.getBottom() - plot.getHeight()*(.035f*depth + amplitude);
                    if (i == 0) trace.startNewSubPath(x,y);
                    else trace.lineTo(x,y);
                }
                juce::ColourGradient glow(reverbLab::amber, plot.getTopLeft(), reverbLab::mint, plot.getTopRight(), false);
                glow.addColour(.35,reverbLab::mint);
                glow.multiplyOpacity(.42f + .52f*(1.f-depth));
                graphics.setGradientFill(glow);
                graphics.strokePath(trace,juce::PathStrokeType(.9f));
            }
            graphics.setColour(reverbLab::mint);
            graphics.setFont(juce::FontOptions(12.f));
            graphics.drawText(tr("Decay"),frame.reduced(24,13),juce::Justification::bottomLeft);
            graphics.drawText(juce::String(settings.decay,2)+" s",frame.reduced(24,13),juce::Justification::bottomRight);
        }

    private:
        void drawReflections(juce::Graphics& g, const ReverbSettings& settings, const Profile& mode) const
        {
            auto area = getLocalBounds().reduced(24, 16);
            const auto heading = area.removeFromTop(22);
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            g.setColour(reverbLab::mint);
            g.drawFittedText(tr("Advanced settings"), heading.withTrimmedLeft(heading.getWidth() / 2),
                             juce::Justification::centredRight, 1);
            area.removeFromTop(SettingsPanel::padding);
            auto values = area.removeFromBottom(26);
            auto legend = area.removeFromBottom(22);
            area.removeFromBottom(SettingsPanel::padding);

            // Show the nominal left-channel taps, before modulation and feedback.
            const auto pre = predelayMs(mode, settings.predelay);
            const auto plot = PluginGraph::Plot {g, area.toFloat()};
            plot.drawGrid(reverbLab::mint.withAlpha(.14f));
            for (size_t i = 0; i < reflectionMs.size(); ++i)
                plot.bar(static_cast<float>((pre + reflectionMs[i] * mode.scale) / 250.),
                         std::abs(earlyGains[i]) * mode.early * 3.f * earlyGain(settings.balance), reverbLab::amber, 4.f);
            for (const auto time : tankMs)
                plot.bar(static_cast<float>((pre + time * mode.scale) / 250.),
                         .39f * lateGain(settings.balance), reverbLab::mint, 3.f);
            plot.marker(pre / 250.f, .025f, reverbLab::amber);

            g.setFont(juce::FontOptions(13.f));
            g.setColour(reverbLab::amber);
            g.drawText(tr("Early"), legend, juce::Justification::centredLeft);
            g.setColour(reverbLab::mint);
            g.drawText(tr("Late"), legend, juce::Justification::centred);
            g.drawText("250 ms", legend, juce::Justification::centredRight);
            g.setFont(juce::FontOptions(15.f, juce::Font::bold));
            const auto width = values.getWidth() / 3;
            const auto hz = std::min(tankHz(mode, settings), static_cast<float>(reverb.rate * .47));
            g.drawFittedText(tr("Predelay") + "  " + juce::String(juce::roundToInt(pre)) + " ms",
                             values.removeFromLeft(width), juce::Justification::centred, 1);
            const auto offset = juce::roundToInt(settings.balance);
            const auto side = offset == 0 ? juce::String{} : tr(offset < 0 ? "Early" : "Late") + "  ";
            g.drawFittedText(side + juce::String(std::abs(offset)) + "%", values.removeFromLeft(width),
                             juce::Justification::centred, 1);
            g.drawText(juce::String(juce::roundToInt(hz)) + " Hz", values, juce::Justification::centred);
        }

        void timerCallback() override
        {
            const auto next = juce::roundToInt(reverb.level.load()*80);
            if (next != lastLevel) { lastLevel = next; repaint(); }
        }
        int lastLevel = -1;
        const BloomReverb& reverb;
    };

    class ModeView final : public juce::Component
    {
        static void drawMode(juce::Graphics& g, int choice)
        {
            juce::Path path;
            switch (static_cast<Mode>(choice))
            {
                case room:
                    path.startNewSubPath(-8, -6); path.lineTo(0, -9); path.lineTo(8, -6);
                    path.lineTo(8, 6); path.lineTo(0, 9); path.lineTo(-8, 6); path.closeSubPath();
                    path.startNewSubPath(-8, 6); path.lineTo(0, 3); path.lineTo(8, 6);
                    path.startNewSubPath(0, -9); path.lineTo(0, 3);
                    break;
                case hall:
                    path.startNewSubPath(-8, 7); path.lineTo(-8, -1);
                    path.cubicTo(-8, -11, 8, -11, 8, -1); path.lineTo(8, 7); path.closeSubPath();
                    path.startNewSubPath(-4, 7); path.lineTo(-4, 0);
                    path.cubicTo(-4, -5, 4, -5, 4, 0); path.lineTo(4, 7);
                    break;
                case plate:
                    path.addRoundedRectangle(-8, -7, 16, 14, 1.5f);
                    path.startNewSubPath(-4, -1); path.lineTo(4, -1);
                    path.startNewSubPath(-4, 2); path.lineTo(4, 2);
                    break;
                case spring:
                    path.startNewSubPath(-9, 0); path.lineTo(-7, 0);
                    for (int i = 0; i < 7; ++i) path.lineTo(static_cast<float>(i * 2 - 6), i % 2 == 0 ? -4.0f : 4.0f);
                    path.lineTo(8, 0); path.lineTo(9, 0);
                    break;
                case modulate:
                    for (const auto y : {-3.5f, 3.5f})
                    {
                        path.startNewSubPath(-9, y);
                        path.cubicTo(-6, y - 6, -2, y - 6, 0, y);
                        path.cubicTo(2, y + 6, 6, y + 6, 9, y);
                    }
                    break;
                case echo:
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto x = -8.0f + 6.0f * static_cast<float>(i);
                        const auto span = 7.0f - 2.0f * static_cast<float>(i);
                        path.startNewSubPath(x, -span);
                        path.quadraticTo(x + 9 - static_cast<float>(i), 0, x, span);
                    }
                    break;
                case shimmer:
                    path.addStar({-2, 0}, 4, 2.5f, 7.5f);
                    path.addStar({6, -6.0f}, 4, 1.2f, 3.6f);
                    break;
                case dynamic:
                    path.startNewSubPath(-9, 0); path.lineTo(-5, 0); path.lineTo(-2, -7);
                    path.lineTo(1, 6); path.lineTo(4, -4); path.lineTo(7, 0); path.lineTo(9, 0);
                    break;
            }
            g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

    public:
        explicit ModeView(BloomReverb& effect, std::function<void(int)> previewMode)
            : graph(effect)
        {
            addAndMakeVisible(graph);
            instrumentPanel::styleSelectorCaption(modeCaption, "Mode");
            modes.addAndMakeVisible(modeCaption);
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                auto& button = buttons[i];
                button.icon = drawMode;
                button.choice = static_cast<int>(i);
                styleButton(button);
                const auto title = effect.space->choices[static_cast<int>(i)];
                button.setButtonText(title);
                button.setTitle(title);
                button.setTooltip(button.getTitle());
                button.setComponentID("bloom-mode-" + juce::String(static_cast<int>(i)));
                button.setWantsKeyboardFocus(true);
                button.setToggleable(true);
                button.onClick = [previewMode, i] { previewMode(static_cast<int>(i)); };
                modes.addAndMakeVisible(button);
            }
        }

        void resized() override
        {
            graph.setBounds(getLocalBounds());
        }

        void attachControls(juce::Component& parent) { parent.addAndMakeVisible(modes); }

        void layoutControls(juce::Rectangle<int> bounds)
        {
            const auto count = static_cast<int>(buttons.size());
            const auto width = reverbLab::selectorRowWidth(count);
            modes.setBounds(bounds.withSizeKeepingCentre(width, bounds.getHeight()));
            auto row = modes.getLocalBounds();
            auto keys = row.removeFromTop(reverbLab::selectorSize);
            modeCaption.setBounds(row);
            for (auto& button : buttons)
            {
                button.setBounds(keys.removeFromLeft(reverbLab::selectorSize));
                keys.removeFromLeft(SettingsPanel::padding);
            }
        }

        void showAdvanced(bool advanced)
        {
            graph.advanced = advanced;
            graph.repaint();
        }

        void select(int index)
        {
            for (size_t i = 0; i < buttons.size(); ++i)
                buttons[i].setToggleState(static_cast<int>(i) == index, juce::dontSendNotification);
            graph.repaint();
        }

    private:
        TailView graph;
        juce::Component modes;
        juce::Label modeCaption;
        std::array<instrumentPanel::SwitchButton, dynamic + 1> buttons;
    };

    float coefficient(float hz) const
    {
        return static_cast<float>(1 - std::exp(-2 * std::numbers::pi * std::min<double>(hz, rate * 0.47) / rate));
    }
    juce::AudioParameterChoice* space = nullptr;
    juce::AudioParameterFloat *wet = nullptr, *decay = nullptr, *tone = nullptr;
    juce::AudioParameterFloat *predelay = nullptr, *balance = nullptr, *dampingOffset = nullptr;
    std::array<Delay, 2> input, delayLine;
    std::array<std::array<Delay, 3>, 2> springDiffusers;
    std::array<Delay, 8> tank;
    std::array<double, 8> phases {};
    std::array<float, 8> damped {};
    std::array<float, 2> low {}, wetTone {};
    std::atomic<float> level {0};
    double rate = 48000, currentSize = 0, shimmerPhase = 0;
    float currentWet = 0, currentPredelay = 0, envelope = 0;
};

class BloomReverb::Editor final : public ReverbEditor, private juce::Timer
{
public:
    explicit Editor(BloomReverb& processor)
        : ReverbEditor(processor, processor.presetPanelOpen), reverb(processor),
          modes(processor, [this](int mode) {
              draft.mode = mode;
              preview();
          })
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(modes);
        page.addAndMakeVisible(controls);
        controls.addAndMakeVisible(knobPlate);
        modes.attachControls(knobPlate);
        juce::Path flower;
        for (int i = 0; i < 5; ++i)
        {
            const auto angle = static_cast<float>(i) * juce::MathConstants<float>::twoPi / 5;
            juce::Path petal;
            petal.startNewSubPath(12, 9);
            petal.cubicTo(5, 5, 12, 0, 15, 4);
            petal.quadraticTo(17, 7, 12, 9);
            petal.applyTransform(juce::AffineTransform::rotation(angle, 12, 12));
            flower.addPath(petal);
        }
        flower.addEllipse(10, 10, 4, 4);
        page.setBadgeGlyph(std::move(flower));

        showPage(false);
        for (auto* button : {&cancel, &ok})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        ok.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.setComponentID("bloom-edit-cancel");
        instrumentPanel::useFooterIcon(cancel, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(ok, instrumentPanel::FooterAction::accept);
        ok.setComponentID("bloom-edit-ok");
        ok.onClick = [this] {
            if (reverb.editing.load(std::memory_order_acquire))
                reverb.applyEdit();
            closeEditorWindow();
        };
        cancel.onClick = [this] {
            reverb.editing.store(false, std::memory_order_release);
            refresh();
            closeEditorWindow();
        };
        SoundPresetBrowser::Options options {"Bloom Reverb presets", "Audition a factory preset while audio plays.",
                                             TrackBadge::effects, "effect-presets", {}, {}};
        for (const auto* group : groups) options.groups.push_back(tr(group));
        for (size_t index = 0; index < factory.size(); ++index)
        {
            const auto& entry = factory[index];
            options.factory.push_back({tr(entry.name), options.groups[entry.group], {}, entry.group, index});
        }
        refresh();
        addPresetPanel(page, std::move(options), "effect-factory-presets", "effect-presets-browser",
            [this](size_t index) {
                const auto& values = factory[index].values;
                draft = {values[0], values[1], values[2], static_cast<int>(values[3])};
                updateDials();
                preview();
            }, cancel.onClick, [this]() -> std::optional<size_t> {
                for (size_t i = 0; i < factory.size(); ++i)
                {
                    const auto& values = factory[i].values;
                    if (draft.neutral() && draft.wet == values[0] && draft.tone == values[1] && std::abs(draft.decay - values[2]) < 0.001f
                        && draft.mode == static_cast<int>(values[3])) return i;
                }
                return std::nullopt;
            }, [this] { return reverb.space->choices[draft.mode]; });
        auto advancedButton = std::make_unique<AdvancedSettingsButton>();
        advancedButton->onPageChange = [this](bool show) { showPage(show); };
        page.addHeaderAction(std::move(advancedButton));
        page.layout = [this](juce::Rectangle<int> bounds) {
            layoutKnobPlate(bounds, modes, controls, knobPlate, dials, labels, standardSpaceDialSize);
            modes.layoutControls(SpaceControls::selectorRow(knobPlate.getLocalBounds()));
        };
        setSpaceEditorSize();
        startTimerHz(15);
    }

    ~Editor() override
    {
        reverb.editing.store(false, std::memory_order_release);
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }


    void resized() override
    {
        layoutSpaceFooter(page, cancel, ok);
    }

private:
    void showPage(bool show)
    {
        advanced = show;
        modes.showAdvanced(show);
        if (show)
        {
            setupDial(0, *reverb.predelay, &ReverbSettings::predelay);
            setupDial(1, *reverb.balance, &ReverbSettings::balance);
            setupDial(2, *reverb.dampingOffset, &ReverbSettings::damping);
        }
        else
        {
            setupDial(0, *reverb.wet, &ReverbSettings::wet);
            setupDial(1, *reverb.tone, &ReverbSettings::tone);
            setupDial(2, *reverb.decay, &ReverbSettings::decay);
        }
        updateDials();
    }

    void setupDial(size_t index, juce::RangedAudioParameter& parameter, float ReverbSettings::*member)
    {
        auto& dial = dials[index];
        auto& label = labels[index];
        const auto caption = parameter.getName(64);
        const auto range = parameter.getNormalisableRange();
        dial.onValueChange = nullptr;
        styleDial(dial, caption);
        dial.setComponentID(parameter.paramID);
        dial.setWantsKeyboardFocus(true);
        dial.setNormalisableRange({range.start, range.end, range.interval, range.skew, range.symmetricSkew});
        dial.setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
        dial.setTextValueSuffix(" " + parameter.getLabel());
        dial.onDragStart = [&parameter] {
            parameter.beginChangeGesture();
            parameter.endChangeGesture();
        };
        dial.onValueChange = [this, &dial, member] {
            draft.*member = static_cast<float>(dial.getValue());
            preview();
        };
        SettingsPanel::styleLabel(label, caption);
        label.setJustificationType(juce::Justification::centred);
        if (!dial.getParentComponent())
        {
            knobPlate.addAndMakeVisible(dial);
            knobPlate.addAndMakeVisible(label);
        }
        label.setBorderSize({});
    }

    void preview()
    {
        reverb.editWet.store(draft.wet, std::memory_order_relaxed);
        reverb.editTone.store(draft.tone, std::memory_order_relaxed);
        reverb.editDecay.store(draft.decay, std::memory_order_relaxed);
        reverb.editMode.store(draft.mode, std::memory_order_relaxed);
        reverb.editPredelay.store(draft.predelay, std::memory_order_relaxed);
        reverb.editBalance.store(draft.balance, std::memory_order_relaxed);
        reverb.editDamping.store(draft.damping, std::memory_order_relaxed);
        modes.select(draft.mode);
        const bool changed = draft.mode != reverb.space->getIndex() || draft.wet != reverb.wet->get() ||
            draft.tone != reverb.tone->get() || std::abs(draft.decay - reverb.decay->get()) > 0.001f ||
            draft.predelay != reverb.predelay->get() || draft.balance != reverb.balance->get() ||
            draft.damping != reverb.dampingOffset->get();
        reverb.editing.store(changed, std::memory_order_release);
    }

    void timerCallback() override
    {
        if (!reverb.editing.load(std::memory_order_acquire))
            refresh();
    }

    void refresh()
    {
        const auto next = reverb.effectiveSettings();
        if (initialized && draft == next)
            return;
        initialized = true;
        draft = next;
        updateDials();
        modes.select(draft.mode);
    }

    void updateDials()
    {
        dials[0].setValue(advanced ? draft.predelay : draft.wet, juce::dontSendNotification);
        dials[1].setValue(advanced ? draft.balance : draft.tone, juce::dontSendNotification);
        dials[2].setValue(advanced ? draft.damping : draft.decay, juce::dontSendNotification);
    }

    BloomReverb& reverb;
    SettingsPage page {name, "Shape the reverb level, tone, and decay.", TrackBadge::effects, 0};
    juce::Component controls;
    KnobPlate knobPlate;
    ModeView modes;
    std::array<ValueHintSlider, 3> dials;
    std::array<StampedLegend, 3> labels;
    instrumentPanel::SwitchButton cancel {tr("Cancel")}, ok {tr("OK")};
    juce::TooltipWindow tips {this, 550};
    bool initialized = false, advanced = false;
    ReverbSettings draft;
};

inline juce::AudioProcessorEditor* BloomReverb::createEditor() { return new Editor(*this); }
}
