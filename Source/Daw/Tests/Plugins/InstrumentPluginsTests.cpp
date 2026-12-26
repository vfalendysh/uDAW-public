#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/CabinetIR/CabinetIR.h"
#include "../../../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "../../../Inserts/Pitch/PitchCorrection.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include <cmath>

namespace plugin_tests
{
int PluginCases::testInstrumentPlugins()
{
    {
        const auto catalog = PluginRuntime::stockEffects();
        const auto studioStorage = std::make_unique<Session>();
        auto& studio = *studioStorage;
        studio.addTrack();
        auto track = studio.arrangement().tracks.front();
        constexpr std::array identifiers {"udaw.parametric-eq", "udaw.tempo-delay", "udaw.de-esser",
            "udaw.modulation-rack", "udaw.saturation", "udaw.cabinet-ir", "udaw.pitch-harmonizer"};
        for (const auto* identifier : identifiers)
        {
            const juce::String id(identifier);
            if (id == "udaw.tempo-delay")
            {
                track.plugins.push_back(dspFixture(std::make_unique<studio::CreativeEffect>(studio::CreativeEffect::Kind::delay)));
                continue;
            }
            if (id == studio::CabinetIR::identifier)
            {
                track.plugins.push_back(dspFixture(std::make_unique<studio::CabinetIR>()));
                continue;
            }
            if (id == studio::PitchCorrection::harmonyIdentifier)
            {
                track.plugins.push_back(dspFixture(std::make_unique<studio::PitchCorrection>(true)));
                continue;
            }
            const auto description = std::find_if(catalog.begin(), catalog.end(), [&](const auto& item) {
                return item.fileOrIdentifier == identifier;
            });
            if (description == catalog.end()) return 986;
            juce::String error;
            PluginSlot slot {description->name, description->createXml()->toString(), {}, {}, false};
            slot.live = PluginRuntime::load(slot, 48000, false, error);
            if (!slot.live || !slot.live->createEditor()) return 987;
            track.plugins.push_back(std::move(slot));
        }
        const auto set = [&](size_t effect, const char* id, float value) {
            auto& processor = *track.plugins[effect].live->instance;
            for (int i = 0; i < processor.getParameters().size(); ++i)
                if (auto* control = dynamic_cast<juce::RangedAudioParameter*>(processor.getHostedParameter(i));
                    control && control->getParameterID() == id)
                {
                    control->setValueNotifyingHost(control->convertTo0to1(value));
                    return true;
                }
            return false;
        };
        constexpr double rate = 48000;
        constexpr auto tau = juce::MathConstants<double>::twoPi;
        std::array<float, 512> left {}, right {};
        const auto signal = [&](size_t effect, double frequency) {
            auto& runtime = *track.plugins[effect].live;
            runtime.reset();
            float peak = 0;
            for (int at = 0; at < 16384; at += 512)
            {
                for (int i = 0; i < 512; ++i)
                    left[i] = right[i] = 0.2f * static_cast<float>(std::sin(tau * frequency * (at + i) / rate));
                runtime.process(left.data(), right.data(), 512, at, rate, {120, {}, {}});
                if (at >= 8192)
                    for (const auto sample : left) peak = std::max(peak, std::abs(sample));
            }
            return peak;
        };
        if (!set(0, "band-2-gain", 6) || std::abs(signal(0, 1000) - 0.399) > 0.01 ||
            std::abs(signal(0, 100) - 0.2) > 0.01) return 988;
        if (!set(1, "division", 1) || !set(1, "mix", 100) || !set(1, "routing", 1) || !set(1, "feedback", 50))
            return 989;
        float first = 0, second = 0;
        for (int at = 0; at < 49152; at += 512)
        {
            left.fill(0);
            right.fill(0);
            if (at == 0) left[0] = right[0] = 0.4f;
            track.plugins[1].live->process(left.data(), right.data(), 512, at, rate, {120, {}, {}});
            if (at <= 24000 && at + 512 > 24000) first = left[24000 - at];
            if (at <= 48000 && at + 512 > 48000) second = right[48000 - at];
        }
        if (first < 0.1 || second < 0.025 || track.plugins[1].live->tailSeconds(60) <= track.plugins[1].live->tailSeconds(120))
            return 990;
        if (!set(2, "focus", 6000) || signal(2, 6000) >= 0.16 || std::abs(signal(2, 300) - 0.2) > 0.01)
            return 991;
        if (!set(3, "mode", 1) || !set(3, "mix", 100) || !set(3, "depth", 100) || !set(3, "rate", 2) ||
            signal(3, 1000) < 0.18) return 992;
        const auto tape = signal(4, 750);
        if (!set(4, "mode", 1) || std::abs(signal(4, 750) - tape) < 0.005) return 993;
        const juce::TemporaryFile impulse(".wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = impulse.getFile().createOutputStream();
            auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                .withNumChannels(1).withBitsPerSample(24));
            juce::AudioBuffer<float> samples(1, 256);
            samples.clear();
            samples.setSample(0, 0, 0.5f);
            samples.setSample(0, 50, 0.25f);
            if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, 256) || !writer->flush()) return 994;
        }
        auto& cabinet = static_cast<studio::CabinetIR&>(*track.plugins[5].live->instance);
        if (cabinet.loadWav(impulse.getFile()).isNotEmpty() || track.plugins[5].live->tailSeconds() <= 0) return 995;
        if (!set(6, "interval", 5) || !set(6, "strength", 100) || !set(6, "speed", 0)) return 996;
        int zeroCrossings = 0;
        float previous = 0;
        for (int at = 0; at < 32768; at += 512)
        {
            for (int i = 0; i < 512; ++i)
                left[i] = right[i] = 0.2f * static_cast<float>(std::sin(tau * 440 * (at + i) / rate));
            track.plugins[6].live->process(left.data(), right.data(), 512, at, rate, {120, {}, {}});
            for (const auto sample : left)
            {
                if (at >= 8192 && previous <= 0 && sample > 0) ++zeroCrossings;
                previous = sample;
            }
        }
        if (std::abs(zeroCrossings - 220 * 24576 / rate) > 2) return 997;
        Files files;
        const auto reopenedStorage = std::make_unique<Session>();
        auto& reopened = *reopenedStorage;
        if (!studio.setTrackSettings(0, track) || studio.saveProject(files.project).isNotEmpty() ||
            !impulse.getFile().deleteFile() || reopened.openProject(files.project).isNotEmpty()) return 998;
        const auto restored = reopened.arrangement().tracks.front().plugins;
        if (restored.size() != track.plugins.size()) return 999;
        for (size_t i = 0; i < restored.size(); ++i)
        {
            if (!restored[i].live) return 1000;
            const auto actual = restored[i].live->captureState();
            const auto expected = track.plugins[i].live->captureState();
            if (actual != expected && !containsComponentState(actual, expected)) return 1000;
        }
        left.fill(0);
        right.fill(0);
        left[0] = right[0] = 1;
        restored[5].live->process(left.data(), right.data(), 512, 0, rate, {120, {}, {}});
        if (std::abs(left[0] - 0.5f) > 0.01 || std::abs(left[50] - 0.25f) > 0.01 ||
            std::abs(right[50] - 0.25f) > 0.01) return 1001;
    }
    {
        const auto builtIn = PluginRuntime::stockEffects();
        const auto limiter = std::find_if(builtIn.begin(), builtIn.end(), [](const auto& description) {
            return description.fileOrIdentifier == "udaw.limiter";
        });
        if (limiter == builtIn.end()) return 961;
        juce::String error;
        const auto stockStorage = std::make_unique<Session>();
        auto& stock = *stockStorage;
        stock.addTrack();
        auto track = stock.arrangement().tracks.front();
        PluginSlot slot {limiter->name, limiter->createXml()->toString(), {}, {}, false};
        slot.live = PluginRuntime::load(slot, stock.sampleRate(), false, error);
        if (!slot.live) return 962;
        track.plugins.push_back(slot);
        if (!stock.setTrackSettings(0, track)) return 963;
        Files files;
        const auto reopenedStorage = std::make_unique<Session>();
        auto& reopened = *reopenedStorage;
        if (stock.saveProject(files.project).isNotEmpty() || reopened.openProject(files.project).isNotEmpty())
            return 964;
        const auto saved = reopened.arrangement().tracks.front().plugins.front();
        if (!saved.live || !PluginRuntime::isStockEffect(saved) || saved.live->captureState() != slot.live->captureState())
            return 965;
        auto processor = PluginRuntime::cloneForOffline(saved, 48000, error);
        if (!processor) return 966;
        std::array<float, 128> left, right;
        left.fill(1);
        right.fill(0.5f);
        processor->process(left.data(), right.data(), static_cast<int>(left.size()), 0, 48000, {120, {}, {}});
        const auto expected = juce::Decibels::decibelsToGain(-1.0f);
        if (std::abs(left.back() - expected) > 0.001f || std::abs(right.back() - expected * 0.5f) > 0.001f)
            return 967;
    }
    {
        juce::String error;
        auto slot = dspFixture(std::make_unique<studio::GuitarPedalboard>());
        if (!slot.live || slot.live->tailSeconds() != 0) return 969;
        // This fixture covers the original drives, which add no delay.
        static_cast<studio::GuitarPedalboard&>(*slot.live->instance).setFineDrives(false);
        const auto original = slot.live->captureState();
        std::array<float, 512> left, right;
        const auto process = [&](float level) {
            left.fill(level);
            right.fill(level * 0.5f);
            slot.live->process(left.data(), right.data(), static_cast<int>(left.size()), 0, 48000, {120, {}, {}});
        };
        process(0.17f);
        if (left.front() != 0.17f || right.back() != 0.085f) return 970;
        const auto enable = [&](size_t pedal) {
            auto state = original;
            juce::MemoryOutputStream stream(state, true);
            stream.setPosition(static_cast<int64_t>((pedal + 1) * sizeof(float)));
            stream.writeFloat(1.0f);
            stream.flush();
            slot.live->restorePreviewState(state, 0);
        };
        enable(0);
        process(0.25f);
        if (left.front() != 0 || right.back() != 0) return 971;
        enable(2);
        process(0.25f);
        const auto blues = left[256];
        enable(4);
        process(0.25f);
        if (std::abs(blues - left[256]) <= 0.01f) return 972;
        auto clone = PluginRuntime::cloneForOffline(slot, 48000, error);
        if (!clone || !containsComponentState(clone->captureState(), slot.live->captureState())) return 973;
        enable(5);
        if (slot.live->tailSeconds() <= 0) return 974;
        enable(2);
        if (slot.live->tailSeconds() != 0) return 975;
    }
    return 0;
}
}
