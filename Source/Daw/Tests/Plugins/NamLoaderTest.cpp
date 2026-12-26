#include "PluginCases.h"
#include "../../PluginHost.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int runNamLoaderTest()
{
    const auto description = PluginRuntime::installedUdawPlugin("uDAW NAM Loader");
    if (!description) return 2260;
    PluginSlot slot {description->name, description->createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, 48000, false, error);
    if (!slot.live) return 2260;
    const auto initial = slot.live->captureState();

    const auto restoreCapture = [&](const juce::String& name, const juce::String& model) {
        juce::MemoryBlock component;
        juce::MemoryOutputStream content(component, false);
        content.writeInt(1);
        content.writeFloat(0.5f);
        content.writeFloat(0.75f);
        content.writeString(name);
        content.writeInt(static_cast<int>(model.getNumBytesAsUTF8()));
        {
            juce::GZIPCompressorOutputStream compressed(content);
            compressed.write(model.toRawUTF8(), model.getNumBytesAsUTF8());
        }
        content.flush();

        juce::XmlElement wrapped("VST3PluginState");
        wrapped.createNewChildElement("IComponent")->addTextElement(component.toBase64Encoding());
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary(wrapped, state);
        slot.live->restorePreviewState(state, slot.live->changes());
    };
    const auto render = [&slot](double rate) {
        slot.live->prepare(rate);
        constexpr int frames = 4960;
        juce::AudioBuffer<float> result(2, frames);
        for (int at = 0; at < frames;)
        {
            const auto size = std::min((at % 2 == 0) ? 193 : 511, frames - at);
            auto* left = result.getWritePointer(0, at);
            auto* right = result.getWritePointer(1, at);
            std::fill_n(left, size, 0.25f);
            std::fill_n(right, size, -0.125f);
            slot.live->process(left, right, size, at, rate, {120, {}, {}});
            at += size;
        }
        return result;
    };
    const auto halfGain = [&](double rate) {
        const auto audio = render(rate);
        if ((rate != 48000) != (slot.live->latencySamples() > 0))
        {
            std::fprintf(stderr, "NAM at %.0f Hz reported %d samples of latency.\n", rate, slot.live->latencySamples());
            return false;
        }
        for (int i = 4096; i < audio.getNumSamples(); ++i)
            if (std::abs(audio.getSample(0, i) - .125f) > .001f ||
                std::abs(audio.getSample(1, i) + .0625f) > .001f)
            {
                std::fprintf(stderr, "NAM at %.0f Hz produced %.5f and %.5f on stereo sample %d.\n", rate,
                             static_cast<double>(audio.getSample(0, i)), static_cast<double>(audio.getSample(1, i)), i);
                return false;
            }
        return true;
    };

    const auto dry = render(48000);
    if (dry.getSample(0, 10) != .25f || dry.getSample(1, 10) != -.125f) return 2261;
    restoreCapture("Half gain", R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":1,"bias":false},"weights":[0.5]})");
    if (slot.live->captureState() == initial)
    {
        std::fprintf(stderr, "Could not load the linear NAM fixture.\n");
        return 2262;
    }
    if (!halfGain(48000) || !halfGain(44100) || !halfGain(96000)) return 2262;
    const auto stored = slot.live->captureState();
    for (const auto sampleRate : {44100., 96000.})
    {
        juce::AudioPluginFormatManager formats;
        formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
        constexpr int capacity = 127;
        const auto effect = formats.createPluginInstance(*description, sampleRate, capacity, error);
        if (!effect) return 2266;
        effect->prepareToPlay(sampleRate, capacity);
        effect->setStateInformation(stored.getData(), static_cast<int>(stored.getSize()));
        const auto latency = effect->getLatencySamples();
        if (latency <= 0 || !effect->getBypassParameter()) return 2266;

        juce::AudioBuffer<float> audio(2, capacity);
        juce::MidiBuffer midi;
        constexpr std::array impulse {.125f, -.25f};
        const auto prime = [&](bool bypassed) {
            juce::AudioBuffer<float> one(audio.getArrayOfWritePointers(), 2, 1);
            for (int ch = 0; ch < 2; ++ch) one.setSample(ch, 0, impulse[ch]);
            if (bypassed) effect->processBlockBypassed(one, midi);
            else effect->processBlock(one, midi);
        };
        const auto checkDry = [&](bool audible) {
            const auto end = 2 * latency + 1;
            for (int first = 1; first < end;)
            {
                const auto count = std::min(first == 1 ? 1 : 13, end - first);
                juce::AudioBuffer<float> block(audio.getArrayOfWritePointers(), 2, count);
                block.clear();
                effect->processBlockBypassed(block, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < count; ++i)
                        if (block.getSample(ch, i) != (audible && first + i == latency ? impulse[ch] : 0.f))
                            return false;
                first += count;
            }
            return true;
        };
        prime(false);
        if (!checkDry(true)) return 2266;
        prime(true);
        effect->reset();
        if (!checkDry(false)) return 2266;
        effect->setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
        if (effect->getLatencySamples() != 0) return 2266;
        prime(true);
        for (int ch = 0; ch < 2; ++ch)
            if (audio.getSample(ch, 0) != impulse[ch]) return 2266;
    }
    for (const auto* invalid : {
             "invalid",
             R"({"version":"0.5.4","architecture":"LSTM","weights":[]})",
             R"({"version":"0.5.4","architecture":"LSTM","config":{"input_size":1,"hidden_size":8,"num_layers":1},"weights":[0]})"
         })
    {
        restoreCapture("Invalid capture", invalid);
        if (slot.live->captureState() != stored) return 2263;
    }
    if (!halfGain(48000)) return 2263;

    slot.savedState = std::make_shared<juce::MemoryBlock>(stored);
    slot.live = PluginRuntime::load(slot, 48000, false, error);
    if (!slot.live || !halfGain(48000)) return 2264;

    const auto upstream = juce::SystemStats::getEnvironmentVariable("UDAW_TEST_NAM_EXAMPLES", {});
    if (juce::File::isAbsolutePath(upstream))
        for (const auto* fixture : {"lstm.nam", "wavenet.nam", "A2.nam"})
        {
            const auto previous = slot.live->captureState();
            const auto model = juce::File(upstream).getChildFile(fixture).loadFileAsString();
            const auto parsed = juce::JSON::parse(model);
            auto* config = parsed.getDynamicObject();
            if (!config) return 2265;
            auto* weightedModel = config;
            if (config->getProperty("architecture").toString() == "SlimmableContainer")
            {
                const auto submodels = config->getProperty("config").getProperty("submodels", {});
                if (const auto* entries = submodels.getArray(); entries && !entries->isEmpty())
                    weightedModel = entries->getReference(0).getProperty("model", {}).getDynamicObject();
            }
            if (!weightedModel) return 2265;
            weightedModel->setProperty("weights", juce::Array<juce::var>{});
            restoreCapture(fixture, juce::JSON::toString(parsed));
            if (slot.live->captureState() != previous)
            {
                std::fprintf(stderr, "NAM accepted an incomplete %s model.\n", fixture);
                return 2265;
            }
            restoreCapture(fixture, model);
            if (slot.live->captureState() == previous)
            {
                std::fprintf(stderr, "NAM did not load the valid %s fixture.\n", fixture);
                return 2265;
            }
            for (const auto rate : {44100., 48000., 96000.})
            {
                const auto audio = render(rate);
                if (!std::all_of(audio.getReadPointer(0), audio.getReadPointer(0) + audio.getNumSamples(),
                                 [](float sample) { return std::isfinite(sample); }) ||
                    audio.getMagnitude(0, 4096, audio.getNumSamples() - 4096) < 1.e-6f) return 2265;
            }
        }
    return 0;
}
}
