#include "TimelineControls.h"
#include "../Inserts/Voice/VoiceEffects.h"
#include "PluginHost.h"
#include "../Shared/UserWorkspace.h"

namespace
{
constexpr double rate = 48000;
constexpr int frames = 48000;

bool set(juce::AudioProcessor& effect, const juce::String& id, float value)
{
    for (auto* param : effect.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param); ranged && ranged->getParameterID() == id)
        {
            ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
            return true;
        }
    return false;
}

template<typename Signal>
std::vector<float> render(juce::AudioProcessor& effect, Signal signal, int block = 127)
{
    std::vector<float> output(frames);
    effect.prepareToPlay(rate, block);
    juce::MidiBuffer midi;
    for (int start = 0; start < frames;)
    {
        const auto count = std::min(block, frames - start);
        juce::AudioBuffer<float> buffer(2, count);
        for (int i = 0; i < count; ++i)
            for (int side = 0; side < 2; ++side)
                buffer.setSample(side, i, static_cast<float>(signal(start + i)));
        effect.processBlock(buffer, midi);
        std::copy_n(buffer.getReadPointer(0), count, output.begin() + start);
        start += count;
    }
    return output;
}

double powerAt(const std::vector<float>& audio, double hz)
{
    constexpr int start = 12000, count = 24000;
    double sine = 0, cosine = 0;
    for (int i = start; i < start + count; ++i)
    {
        const auto phase = i * 2 * std::numbers::pi * hz / rate;
        sine += audio[static_cast<size_t>(i)] * std::sin(phase);
        cosine += audio[static_cast<size_t>(i)] * std::cos(phase);
    }
    return 4 * (sine * sine + cosine * cosine) / (static_cast<double>(count) * count);
}

double tone(int frame, double hz) { return std::sin(frame * 2 * std::numbers::pi * hz / rate); }

bool finite(const std::vector<float>& audio)
{
    return std::all_of(audio.begin(), audio.end(), [](auto sample) { return std::isfinite(sample) && std::abs(sample) < 4; });
}

template<typename Signal>
std::vector<float> renderVst3(const char* name, Signal signal, bool withLatency)
{
    const auto description = PluginRuntime::installedUdawPlugin(name);
    if (!description) return {};
    juce::String error;
    PluginSlot slot {description->name, description->createXml()->toString()};
    slot.live = PluginRuntime::load(slot, rate, false, error);
    if (!slot.live || (slot.live->latencySamples() > 0) != withLatency) return {};
    slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
    const auto reopened = PluginRuntime::load(slot, rate, false, error);
    if (!reopened || reopened->captureState() != *slot.savedState) return {};

    std::vector<float> output(frames);
    std::array<float, 256> right {};
    for (int start = 0; start < frames;)
    {
        const auto count = std::min(static_cast<int>(right.size()), frames - start);
        for (int i = 0; i < count; ++i)
            output[static_cast<size_t>(start + i)] = right[static_cast<size_t>(i)] = static_cast<float>(signal(start + i));
        reopened->process(output.data() + start, right.data(), count, start, rate, {120, {}, {}});
        start += count;
    }
    return output;
}

bool bypassPreservesLatency(const char* name, double sampleRate, bool mono)
{
    // The compatibility build also stages retired products. Never substitute
    // a different installed version when a test fixture is missing.
    const auto expected = studio::userWorkspace::bundledInserts().getChildFile(juce::String(name) + ".vst3");
    const auto candidates = PluginRuntime::inspect(expected, false);
    const auto description = std::find_if(candidates.begin(), candidates.end(), [&](const auto& candidate) {
        return candidate.manufacturerName == "uDAW" && candidate.name == name;
    });
    if (description == candidates.end())
    {
        std::fprintf(stderr, "Bypass check: missing fixture %s.\n", expected.getFullPathName().toRawUTF8());
        return false;
    }
    juce::AudioPluginFormatManager formats;
    formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
    constexpr int capacity = 127;
    juce::String error;
    const auto effect = formats.createPluginInstance(*description, sampleRate, capacity, error);
    if (!effect) { std::fprintf(stderr, "Bypass check: load failed (%s).\n", error.toRawUTF8()); return false; }
    auto buses = effect->getBusesLayout();
    if (mono)
    {
        buses.inputBuses.set(0, juce::AudioChannelSet::mono());
        buses.outputBuses.set(0, juce::AudioChannelSet::mono());
        if (!effect->setBusesLayout(buses)) return false;
    }
    effect->prepareToPlay(sampleRate, capacity);
    const auto latency = effect->getLatencySamples();
    if (latency <= 1 || !effect->getBypassParameter())
    {
        std::fprintf(stderr, "Bypass check: latency %d, bypass parameter %d.\n", latency, int(effect->getBypassParameter() != nullptr));
        return false;
    }
    const int channels = mono ? 1 : 2;
    juce::AudioBuffer<float> audio(channels, capacity);
    juce::MidiBuffer midi;
    constexpr std::array impulse {.125f, -.25f};
    const auto prime = [&](bool bypassed) {
        juce::AudioBuffer<float> one(audio.getArrayOfWritePointers(), channels, 1);
        for (int ch = 0; ch < channels; ++ch) one.setSample(ch, 0, impulse[ch]);
        if (bypassed) effect->processBlockBypassed(one, midi);
        else effect->processBlock(one, midi);
    };
    const auto checkDelayed = [&](bool audible) {
        constexpr std::array sizes {1, 61, capacity, 17};
        int step = 0;
        for (int first = 1; first < 2 * latency;)
        {
            const auto count = std::min(sizes[step++ % sizes.size()], 2 * latency - first);
            juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), channels, count);
            block.clear();
            effect->processBlockBypassed(block, midi);
            for (int ch = 0; ch < channels; ++ch)
                for (int i = 0; i < count; ++i)
                    if (block.getSample(ch, i) != (audible && first + i == latency ? impulse[ch] : 0.f))
                    {
                        std::fprintf(stderr, "Bypass check: latency %d, after reset %d, frame %d, channel %d, actual %.9g.\n",
                                     latency, int(!audible), first + i, ch, block.getSample(ch, i));
                        return false;
                    }
            first += count;
        }
        return true;
    };

    prime(false);
    if (!checkDelayed(true)) return false;
    prime(true);
    effect->reset();
    return checkDelayed(false);
}
}

int runVoiceEffectsTest()
{
    studio::VoiceChanger change;
    const auto input = [](int i) { return 0.32 * tone(i, 220) + 0.08 * tone(i, 440); };
    const auto down = render(change, input);
    const auto target = 220 * std::exp2(-5.0 / 12.0);
    if (!finite(down) || change.getLatencySamples() <= 0 ||
        powerAt(down, target) < 0.0001 || powerAt(down, target) < 8 * powerAt(down, 220)) return 1860;

    if (!set(change, "voice", 0) || !set(change, "pitch", 7) || !set(change, "formant", -2) ||
        !set(change, "mix", 0)) return 1861;
    const auto dry = render(change, [](int i) { return i == 0 ? 0.5 : 0; }, 257);
    const auto latency = static_cast<size_t>(change.getLatencySamples());
    if (dry[latency] != 0.5f || std::count_if(dry.begin(), dry.end(), [](auto sample) { return sample != 0; }) != 1)
        return 1862;

    if (!set(change, "mix", 100)) return 1863;
    juce::MemoryBlock preset, restored;
    change.getStateInformation(preset);
    studio::VoiceChanger copy;
    copy.setStateInformation(preset.getData(), static_cast<int>(preset.getSize()));
    copy.getStateInformation(restored);
    const auto up = render(copy, input, 257);
    const auto upPower = powerAt(up, 220 * std::exp2(7.0 / 12.0));
    // With pitch and formants moving in opposite directions, a pure harmonic
    // can be attenuated substantially. Verify its destination and separation.
    if (restored != preset || !finite(up) || upPower < 0.00001 || upPower < 8 * powerAt(up, 220))
    {
        std::fprintf(stderr, "Voice Changer upward shift: state matches %d, finite %d, target power %.7f.\n",
                     restored == preset, finite(up), upPower);
        return 1863;
    }

    studio::RobotVoice robot;
    const auto voice = [](int i) { return i < 36000 ? 0.35 * tone(i, 220) + 0.14 * tone(i, 690) + 0.08 * tone(i, 1600) : 0; };
    const auto vocoder = render(robot, voice);
    const auto isAudible = [](const auto& samples) { return std::any_of(samples.begin(), samples.end(), [](auto x) { return std::abs(x) > 0.01f; }); };
    if (!finite(vocoder) || !isAudible(vocoder) || robot.getLatencySamples() != 0 ||
        isAudible(render(robot, [](int) { return 0; }))) return 1864;

    if (!set(robot, "style", 1)) return 1865;
    const auto ring = render(robot, [](int i) { return 0.4 * tone(i, 330); });
    if (!finite(ring) || powerAt(ring, 220) < 0.02 || powerAt(ring, 440) < 0.02 || powerAt(ring, 330) > 0.0001)
        return 1865;

    if (!set(robot, "style", 2)) return 1866;
    const auto radio = render(robot, [](int i) { return 0.1 * (tone(i, 80) + tone(i, 1100)); });
    if (!finite(radio) || powerAt(radio, 1100) < 4 * powerAt(radio, 80)) return 1866;

    for (int style = 0; style < 3; ++style)
    {
        set(robot, "style", static_cast<float>(style));
        for (const auto rightGain : {0.0f, -1.0f})
        {
            constexpr int count = 4096;
            robot.prepareToPlay(rate, count);
            juce::AudioBuffer<float> stereo(2, count);
            for (int i = 0; i < count; ++i)
            {
                const auto sample = static_cast<float>(voice(i));
                stereo.setSample(0, i, sample);
                stereo.setSample(1, i, rightGain * sample);
            }
            juce::MidiBuffer midi;
            robot.processBlock(stereo, midi);
            const auto left = stereo.getMagnitude(0, 0, count), right = stereo.getMagnitude(1, 0, count);
            if (!(left > 0.01f) || (rightGain == 0 ? right != 0 : !(right > 0.01f))) return 1867;
        }
    }

    const auto hostedShift = renderVst3("uDAW Voice Changer", input, true);
    if (hostedShift.empty() || !finite(hostedShift) || powerAt(hostedShift, target) < 0.0001) return 1868;
    const auto hostedRobot = renderVst3("uDAW Robot Voice", voice, false);
    if (hostedRobot.empty() || !finite(hostedRobot) || !isAudible(hostedRobot)) return 1869;
    for (const auto* name : {"uDAW True-Peak Limiter", "uDAW Voice Changer",
                             "uDAW Pitch Correction", "uDAW Pitch Harmonizer",
                             "uDAW Amp Studio", "uDAW Sound Meadow Amp Studio"})
        for (const auto mono : {false, true})
        {
            const auto sampleRate = mono ? 44100. : 96000.;
            if (bypassPreservesLatency(name, sampleRate, mono)) continue;
            std::fprintf(stderr, "%s: host bypass verification failed at %.0f Hz (%s).\n",
                         name, sampleRate, mono ? "mono" : "stereo");
            return 1870;
        }
    return 0;
}
