#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../Mixer.h"
#include "../../../Inserts/InteractiveDynamicEq/InteractiveDynamicEq.h"
#include "../../../Inserts/TempoCurveShaper/TempoCurveShaper.h"
#include "../../../Inserts/TruePeakLimiter/TruePeakLimiter.h"
#include "../../ExportLoudness.h"
#include <cmath>
#include <thread>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testPluginLatency()
{
    for (const bool audited : {false, true})
    {
        struct SlowState final : SampleDelayPlugin
        {
            SlowState() : SampleDelayPlugin(1) {}
            void getStateInformation(juce::MemoryBlock& state) override
            {
                if (pause)
                {
                    started.signal();
                    resume.wait(5000);
                }
                juce::MemoryOutputStream stream(state, false);
                stream.writeFloat(level.load());
            }
            void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
            {
                ++processed;
                audio.applyGain(level.load());
            }
            int processed = 0;
            std::atomic<float> level {0.5f};
            bool pause = false;
            juce::WaitableEvent started, resume;
        };
        auto processor = std::make_unique<SlowState>();
        auto& slow = *processor;
        auto slot = dspFixture(std::move(processor));
        auto& runtime = *slot.live;
        if (runtime.concurrentStateRead) return 4280;
        if (audited) runtime.concurrentStateRead = true; // The fixture stores only an atomic gain.
        const auto baseline = runtime.captureState();
        std::array<float, 128> left, right;
        const auto render = [&](int block) {
            left.fill(.5f);
            right.fill(-.5f);
            runtime.process(left.data(), right.data(), 128, block * 128, 48000, {});
        };
        render(0);
        if (left.back() != .25f || right.back() != -.25f) return 4281;
        slow.pause = true;
        juce::MemoryBlock concurrent;
        std::thread save([&] { concurrent = runtime.captureState(); });
        bool continuous = slow.started.wait(5000);
        for (int block = 1; block <= 16; ++block)
        {
            render(block);
            for (size_t i = 0; i < left.size(); ++i)
                continuous &= (audited ? left[i] == .25f : left[i] >= .25f && left[i] <= .5f) && right[i] == -left[i];
            continuous &= left.back() == (audited ? .25f : .5f);
        }
        slow.resume.signal();
        save.join();
        const auto skipped = runtime.skippedBlocks.load();
        std::fprintf(stderr, "Slow state capture (%s): %llu/16 blocks skipped, saved bytes match %s\n",
                     audited ? "audited" : "opaque", static_cast<unsigned long long>(skipped),
                     concurrent == baseline ? "yes" : "no");
        if (!continuous || skipped != (audited ? 0u : 16u) || slow.processed != (audited ? 17 : 1) ||
            concurrent != baseline) return 4278;
        render(17);
        if (left.back() != .25f || right.back() != -.25f || runtime.skippedBlocks.load() != skipped) return 4282;
        slow.pause = false;
        slow.level = .25f;
        if (runtime.captureState() == baseline) return 4279;
    }
    for (const bool resetDuringOverflow : {false, true})
    {
        auto instrument = dspFixture(std::make_unique<SampleDelayPlugin>(8), 48000, true);
        auto& runtime = *instrument.live;
        Arrangement fixture;
        auto& track = fixture.tracks.emplace_back();
        track.isMidi = true;
        track.instrument = std::move(instrument);
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0.5, 3, 64, 100, 1}};
        for (int channel = 0; channel < 16; ++channel)
            for (int controller = 1; controller < 12; ++controller)
                if (controller != 6)
                    pattern->controls.push_back({0.25, 0xb0 + channel, controller, 42});
        // Overflow again in the first locked block after reset. Recovery must still restore
        // channel 1's historical modulation from the new generation's initial chase.
        if (resetDuringOverflow)
            for (int i = 0; i < 130; ++i)
                pattern->controls.push_back({48520.0 / 24000.0, 0xb1, 1, i % 128});
        fixture.midiClips.push_back({juce::Uuid{}, track.id, "Dense MIDI chase", 0, 4, pattern});
        Mixer mixer(48000, 1);
        juce::AudioBuffer<float> output(2, 512);
        juce::WaitableEvent acquired, release;
        std::thread hold([&] {
            const juce::ScopedLock lock(runtime.instance->getCallbackLock());
            acquired.signal();
            release.wait();
        });
        acquired.wait();
        mixer.render(fixture, output.getArrayOfWritePointers(), 2, 512, 48000);
        const auto missedMidi = runtime.needsMidiChase();
        if (resetDuringOverflow)
            runtime.requestReset();
        mixer.render(fixture, output.getArrayOfWritePointers(), 2, 512, 48512);
        release.signal();
        hold.join();
        mixer.render(fixture, output.getArrayOfWritePointers(), 2, 512, 49024);
        const auto& processed = static_cast<const SampleDelayPlugin&>(*runtime.instance);
        if (!missedMidi || runtime.needsMidiChase() || processed.noteOns != (1u << (64 % 32)) ||
            processed.modulation != 42) return 2209;
    }
    {
        auto instrument = dspFixture(std::make_unique<SampleDelayPlugin>(8), 48000, true);
        auto& runtime = *instrument.live;
        Arrangement fixture;
        auto& track = fixture.tracks.emplace_back();
        track.isMidi = true;
        track.instrument = std::move(instrument);
        constexpr auto wrapBeat = 1536.0 / 24000.0;
        auto first = std::make_shared<MidiPattern>();
        first->beats = wrapBeat;
        first->controls = {{0.005, 0xb0, 101, 0}, {0.006, 0xb0, 100, 0}, {0.007, 0xb0, 96, 0}};
        for (int i = 0; i < 130; ++i)
            first->controls.push_back({0.025, 0xb1, 1, i % 128});
        first->controls.push_back({0.05, 0xb0, 96, 0});
        first->controls.push_back({0.05, 0xb0, 1, 42});
        fixture.midiClips.push_back({juce::Uuid{}, track.id, "Controller writes", 0, wrapBeat, first});
        auto later = std::make_shared<MidiPattern>();
        later->notes.push_back({0, 0.25, 64, 100, 1});
        fixture.midiClips.push_back({juce::Uuid{}, track.id, "Next clip", wrapBeat, later->beats, later});
        Mixer mixer(48000, 1);
        juce::AudioBuffer<float> output(2, 512);
        const auto render = [&](int64_t frame) { mixer.render(fixture, output.getArrayOfWritePointers(), 2, 512, frame); };
        const auto& processed = static_cast<const SampleDelayPlugin&>(*runtime.instance);
        render(0);
        if (processed.increments != 1) return 2220;
        juce::WaitableEvent acquired, release;
        std::thread hold([&] {
            const juce::ScopedLock lock(runtime.instance->getCallbackLock());
            acquired.signal();
            release.wait();
        });
        acquired.wait();
        render(512);
        render(1024);
        const auto overflow = runtime.needsMidiChase();
        release.signal();
        hold.join();
        render(1536);
        if (!overflow || runtime.needsMidiChase() || processed.increments != 2 || processed.modulation != 42 ||
            processed.noteOns != (1u << (64 % 32))) return 2220;
        // A seek inside the first clip must not apply its earlier relative write again.
        mixer.resetMidi();
        render(256);
        if (processed.increments != 2) return 2220;
    }
    {
        auto slot = dspFixture(std::make_unique<SampleDelayPlugin>(8));
        auto session = std::make_unique<Session>();
        PreparedProject fixture;
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, 4800);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.25f, 4800);
        fixture.arrangement.tracks.resize(1);
        fixture.arrangement.tracks.front().plugins.push_back(slot);
        fixture.arrangement.clips.push_back({source, 0, 0, 0.1});
        if (session->installProject(std::move(fixture), true).isNotEmpty()) return 2206;
        session->setRange({0, 0.1});
        session->setLoopEnabled(true);
        session->seek(0.099);
        session->togglePlayback();
        juce::WaitableEvent acquired, release, finished;
        std::thread hold([&] {
            const juce::ScopedLock lock(slot.live->instance->getCallbackLock());
            acquired.signal();
            release.wait();
        });
        acquired.wait();
        std::array<float, 512> left {}, right {};
        float* outputs[] {left.data(), right.data()};
        std::thread audio([&] {
            session->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
            finished.signal();
        });
        const auto stayedRealtime = finished.wait(1000);
        release.signal();
        hold.join();
        audio.join();
        if (!stayedRealtime || session->position() >= 0.099 || !session->isPlaying()) return 2206;
    }
    {
        bool passed = true;
        constexpr double rate = 48000;
        constexpr int frames = 113;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, frames);
        const auto limiterStorage = std::make_unique<studio::TruePeakLimiter>();
        auto& limiter = *limiterStorage;
        auto& input = *static_cast<juce::RangedAudioParameter*>(limiter.getParameters()[0]);
        input.setValueNotifyingHost(input.convertTo0to1(-12));
        limiter.prepareToPlay(rate, frames);
        studio::StereoLoudnessMeter meter(rate);
        for (int step = 0; step < 96; ++step)
        {
            input.setValueNotifyingHost(input.convertTo0to1(step % 12 < 6 ? -12.0f : 12.0f));
            for (int channel = 0; channel < 2; ++channel)
                juce::FloatVectorOperations::fill(block.getWritePointer(channel), step < 84 ? 0.42f : 0.0f, frames);
            limiter.processBlock(block, midi);
            meter.add(block, frames);
        }
        const auto peak = meter.finish().truePeak;
        if (!std::isfinite(peak) || peak > -0.98)
        {
            std::fprintf(stderr, "Review: limiter input gain steps measured %.3f dBTP at a -1 dBTP ceiling\n", peak);
            passed = false;
        }

        const auto eqStorage = std::make_unique<studio::InteractiveDynamicEq>();
        auto& eq = *eqStorage;
        const auto set = [](juce::RangedAudioParameter& parameter, float value) {
            parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
        };
        const auto verifyDetector = [&] {
            auto instance = std::make_unique<studio::InteractiveDynamicEq>();
            instance->prepareToPlay(rate, frames);
            if (instance->getParameters().size() != 26) return false;
            auto* attack = dynamic_cast<juce::RangedAudioParameter*>(instance->getParameters()[24]);
            auto* release = dynamic_cast<juce::RangedAudioParameter*>(instance->getParameters()[25]);
            if (!attack || !release || attack->paramID != "detector-attack" || release->paramID != "detector-release")
                return false;
            juce::MemoryBlock legacy, changed;
            instance->getStateInformation(legacy);
            if (legacy.getSize() != 4 + 24 * sizeof(float)) return false;
            set(*instance->band(0).range, -12.f);
            const auto envelope = [&](float rise, float fall) {
                instance->reset();
                set(*attack, rise);
                set(*release, fall);
                std::array<float, 2> response {};
                for (int n = 0; n < 150; ++n)
                {
                    block.clear();
                    if (n < 45)
                        for (int j = 0; j < frames; ++j)
                            block.setSample(0, j, .7f * std::sin(juce::MathConstants<float>::twoPi *
                                                              (n * frames + j) / 480.f));
                    instance->processBlock(block, midi);
                    if (n == 4) response[0] = instance->dynamicGain(0);
                }
                response[1] = instance->dynamicGain(0);
                return response;
            };
            const auto slow = envelope(180, 10);
            const auto shortTail = envelope(1, 10);
            const auto longTail = envelope(1, 900);
            if (!(shortTail[0] < slow[0] - 1.f && longTail[1] < shortTail[1] - 1.f)) return false;
            instance->getStateInformation(changed);
            if (changed.getSize() != legacy.getSize() + 8) return false;
            instance->setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
            if (attack->getValue() != attack->getDefaultValue() || release->getValue() != release->getDefaultValue())
                return false;
            instance->setStateInformation(changed.getData(), static_cast<int>(changed.getSize()));
            return std::abs(attack->convertFrom0to1(attack->getValue()) - 1.f) < .01f &&
                   std::abs(release->convertFrom0to1(release->getValue()) - 900.f) < .01f;
        };
        if (!verifyDetector())
        {
            std::fprintf(stderr, "Dynamic EQ detector response, IDs or state recall failed.\n");
            return 2207;
        }
        auto& band = eq.band(0);
        set(*band.frequency, 20);
        set(*band.quality, 12);
        set(*band.gain, 18);
        eq.prepareToPlay(rate, frames);
        for (int at = 0; at < static_cast<int>(rate); at += frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                const auto wave = static_cast<float>(0.1 * std::sin(juce::MathConstants<double>::twoPi * 20 * (at + i) / rate));
                block.setSample(0, i, wave);
                block.setSample(1, i, wave);
            }
            eq.processBlock(block, midi);
        }
        eq.setListening(1);
        for (int at = 0; at < static_cast<int>(rate * 2); at += frames)
        {
            block.clear();
            eq.processBlock(block, midi);
        }
        eq.setListening(-1);
        block.clear();
        eq.processBlock(block, midi);
        if (const auto residue = block.getMagnitude(0, frames); residue > 1e-5f)
        {
            std::fprintf(stderr, "Review: EQ audition left %.5f peak audio after two seconds of silence\n", residue);
            passed = false;
        }

        constexpr double lowRate = 44100, tone = 16000;
        set(*band.frequency, 19000);
        set(*band.quality, 2);
        set(*band.gain, 12);
        eq.prepareToPlay(lowRate, frames);
        double output = 0, inputPower = 0;
        for (int at = 0; at < 128 * frames; at += frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                const auto wave = static_cast<float>(0.1 * std::sin(juce::MathConstants<double>::twoPi * tone * (at + i) / lowRate));
                block.setSample(0, i, wave);
                block.setSample(1, i, wave);
            }
            if (at >= 64 * frames)
            {
                const auto rms = block.getRMSLevel(0, 0, frames);
                inputPower += static_cast<double>(rms) * rms;
            }
            eq.processBlock(block, midi);
            if (at >= 64 * frames)
            {
                const auto rms = block.getRMSLevel(0, 0, frames);
                output += static_cast<double>(rms) * rms;
            }
        }
        const auto measured = 10 * std::log10(output / inputPower);
        if (std::abs(measured - eq.response(tone, 0)) > 0.12)
        {
            std::fprintf(stderr, "Review: EQ graph reports %.2f dB at 16 kHz, output measures %.2f dB\n", eq.response(tone, 0), measured);
            passed = false;
        }
        if (!passed) return 1570;
    }
    {
        constexpr double samplerate = 48000;
        constexpr auto radians = juce::MathConstants<double>::twoPi;
        constexpr int frames = 512;
        juce::MidiBuffer midi;
        auto cutoff = std::make_unique<studio::InteractiveDynamicEq>();
        auto& band = cutoff->band(1);
        band.frequency->setValueNotifyingHost(band.frequency->convertTo0to1(450));
        band.range->setValueNotifyingHost(band.range->convertTo0to1(-12));
        band.threshold->setValueNotifyingHost(band.threshold->convertTo0to1(-40));
        band.route->setValueNotifyingHost(band.route->convertTo0to1(2));
        juce::AudioBuffer<float> block(2, frames);
        cutoff->prepareToPlay(samplerate, frames);
        const auto measure = [&](float polarity) {
            cutoff->reset();
            for (int at = 0; at < 48 * frames; at += frames)
            {
                for (int i = 0; i < frames; ++i)
                {
                    const auto wave = static_cast<float>(0.28 * std::sin(radians * 450 * (at + i) / samplerate));
                    block.setSample(0, i, wave);
                    block.setSample(1, i, polarity * wave);
                }
                cutoff->processBlock(block, midi);
            }
            return block.getRMSLevel(0, 0, frames);
        };
        const auto centre = measure(1), sides = measure(-1);
        if (centre < 0.18f || sides > centre * 0.52f || cutoff->dynamicGain(1) >= -5) return 1543;
    }
    {
        using Curve = studio::TempoCurveShaper;
        auto slot = dspFixture(std::make_unique<Curve>());
        auto& effect = static_cast<Curve&>(*slot.live->instance);
        effect.clearCurve(0, false);
        for (int i = 0; i < 8; ++i) effect.setPoint(0, i, 0);
        effect.setPoint(2, 13, 0.12f);
        std::array<float, 512> left, right;
        const auto measure = [&](int64_t time) {
            left.fill(0.3f);
            right.fill(0.3f);
            slot.live->process(left.data(), right.data(), 512, time, 48000, {120, {}, {}}, nullptr, {}, nullptr, nullptr, true);
            return left[300];
        };
        if (measure(0) != 0 || measure(48000) < 0.28f || measure(96000) != 0) return 1544;
        slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
        juce::String failure;
        const auto recovered = PluginRuntime::load(slot, 48000, false, failure);
        if (!recovered || !containsComponentState(recovered->captureState(), *slot.savedState)) return 1544;
    }
    {
        constexpr double samplerate = 48000;
        constexpr int frames = 512;
        studio::TruePeakLimiter limiter;
        limiter.prepareToPlay(samplerate, frames);
        if (limiter.getLatencySamples() < 240) return 1545;
        juce::AudioBuffer<float> block(2, frames);
        juce::MidiBuffer midi;
        for (int signal = 0; signal < 3; ++signal)
        {
            studio::StereoLoudnessMeter meter(samplerate);
            limiter.reset();
            for (int at = 0; at < 64 * frames; at += frames)
            {
                for (int i = 0; i < frames; ++i)
                {
                    const auto time = at + i;
                    constexpr auto radians = juce::MathConstants<double>::twoPi;
                    const auto amplitude = time % 2700 < 650 ? 1.55 : 0.18;
                    const auto wave = signal == 0 ? std::sin(radians * 0.25 * time + radians / 8)
                        : signal == 1 ? 0.72 * std::sin(radians * 0.113 * time) + 0.30 * std::sin(radians * 0.21 * time)
                                      : (time % 141 < 40 ? std::sin(radians * 0.06 * time) : 0.0);
                    const auto sample = static_cast<float>(amplitude * wave);
                    block.setSample(0, i, sample);
                    block.setSample(1, i, sample * 0.52f);
                }
                limiter.processBlock(block, midi);
                meter.add(block, frames);
            }
            const auto peak = meter.finish().truePeak;
            if (!(peak >= -2.3 && peak <= -0.98))
            {
                std::fprintf(stderr, "Limiter fixture %d measured %.3f dBTP\n", signal, peak);
                return 1545;
            }
        }
    }
    return 0;
}
}
