#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace studio
{
class ReferenceEffect final : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.reference-ab";
    static juce::PluginDescription description() { return describe(id, "Reference A/B", 338); }
    void fillInPluginDescription(juce::PluginDescription& info) const override { info = description(); }
    const juce::String getName() const override { return tr("Reference A/B"); }
    double getTailLengthSeconds() const override { return 0; }

    ReferenceEffect()
    {
        input = options("listen", "Listen to", {"Mix", "Reference"});
        match = options("match", "Level matching", {"Off", "RMS match"}, 1);
        trim = amount("trim", "Reference trim", -24, 12, 0.1f, 0, "dB");
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto graph = std::make_unique<PluginGraph>("Comparison levels", [this](const auto& plot) {
            const auto mixLevel = displayedMix.load(std::memory_order_relaxed);
            const auto refLevel = displayedReference.load(std::memory_order_relaxed);
            plot.curve([=](float x) { return x < 0.5f ? mixLevel : refLevel; });
        });
        auto action = std::make_shared<std::function<void()>>();
        auto* editor = new EffectEditor(*this, "Reference A/B",
            "Compare your mix with a local audio file. Reference audio is excluded from offline renders.",
            "Load reference...", [action] { if (*action) (*action)(); }, std::move(graph));
        *action = [this, safe = juce::Component::SafePointer<EffectEditor>(editor)] { choose(safe); };
        return editor;
    }

    struct MonitorState { bool loaded, listening; };

    MonitorState monitorState() const
    {
        const juce::ScopedLock lock(getCallbackLock());
        return {samples.getNumSamples() >= 2, input->getIndex() != 0};
    }

    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; reset(); }
    void reset() override
    {
        index = 0;
        blend = 0;
        mixPower = 0;
        displayedMix.store(0, std::memory_order_relaxed);
        displayedReference.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        processMonitor(audio.getWritePointer(0), audio.getWritePointer(1), audio.getNumSamples(), rate, true);
    }

    void processMonitor(float* left, float* right, int frames, double playbackRate, bool allowReference)
    {
        const auto count = samples.getNumSamples();
        if (isNonRealtime() || count < 2) return;
        if (!allowReference) blend = 0;
        const auto enabled = allowReference && input->getIndex() != 0;
        const auto matching = match->getIndex() != 0;
        const auto meterStep = static_cast<float>(1 - std::exp(-1.0 / playbackRate));
        const auto fade = static_cast<float>(1 - std::exp(-1.0 / (playbackRate * 0.02)));
        const auto trimGain = juce::Decibels::decibelsToGain(trim->get());
        auto refGain = trimGain;
        for (int i = 0; i < frames; ++i)
        {
            const auto level = 0.5f * (left[i] * left[i] + right[i] * right[i]);
            mixPower += meterStep * (level - mixPower);
            refGain = trimGain * (matching && mixPower > 1.0e-8f && refPower > 1.0e-8f
                ? std::clamp(std::sqrt(mixPower / refPower), 0.063f, 4.0f) : 1.0f);
            blend += fade * ((enabled ? 1.0f : 0.0f) - blend);
            if (blend > 0.0001f)
            {
                const auto current = static_cast<int>(index);
                const auto next = (current + 1) % count;
                const auto fraction = static_cast<float>(index - current);
                const auto sample = [&](int channel) {
                    return std::lerp(samples.getSample(channel, current), samples.getSample(channel, next), fraction);
                };
                left[i] = std::lerp(left[i], sample(0) * refGain, blend);
                right[i] = std::lerp(right[i], sample(1) * refGain, blend);
                index = std::fmod(index + sourceRate / playbackRate, static_cast<double>(count));
            }
        }
        const auto meter = [](float power) { return std::clamp(1.0f + 0.2f * std::log10(std::max(power, 1.0e-10f)), 0.0f, 1.0f); };
        displayedMix.store(meter(mixPower), std::memory_order_relaxed);
        displayedReference.store(meter(refPower * refGain * refGain), std::memory_order_relaxed);
    }

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(1);
        writeParameters(stream);
        stream.writeString(file.getFullPathName());
    }

    void setStateInformation(const void* data, int size) override
    {
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1 || stream.getNumBytesRemaining() < parameterBytes() + 1) return;
        ++loadRequest;
        readParameters(stream);
        const auto path = stream.readString();
        const auto restoredFile = juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
        auto decoded = !isNonRealtime() && restoredFile != juce::File{} ? read(restoredFile) : std::nullopt;
        replace(restoredFile, std::move(decoded).value_or(Reference{}));
    }

private:
    struct Reference
    {
        juce::AudioBuffer<float> samples;
        double rate = 48000;
        float power = 0;
    };

    static std::optional<Reference> read(const juce::File& path)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(path));
        if (!reader || !std::isfinite(reader->sampleRate) || reader->sampleRate < 8000 || reader->sampleRate > 192000 ||
            reader->lengthInSamples < 2 || reader->lengthInSamples > 24000000)
            return std::nullopt;
        juce::AudioBuffer<float> decoded(2, static_cast<int>(reader->lengthInSamples));
        if (!reader->read(&decoded, 0, decoded.getNumSamples(), 0, true, true)) return std::nullopt;
        const auto duration = decoded.getNumSamples();
        double power = 0;
        for (int c = 0; c < 2; ++c)
        {
            auto* samples = decoded.getWritePointer(c);
            for (int i = 0; i < duration; ++i)
            {
                if (!std::isfinite(samples[i])) samples[i] = 0;
                power += samples[i] * samples[i];
            }
        }
        return Reference{std::move(decoded), reader->sampleRate, static_cast<float>(power / (2.0 * duration))};
    }

    void replace(const juce::File& path, Reference decoded)
    {
        juce::AudioBuffer<float> previous;
        const juce::ScopedLock lock(getCallbackLock());
        file = path;
        previous = std::move(samples);
        samples = std::move(decoded.samples);
        sourceRate = decoded.rate;
        refPower = decoded.power;
        reset();
    }

    void choose(juce::Component::SafePointer<EffectEditor> editor)
    {
        chooser = std::make_unique<juce::FileChooser>(tr("Load reference"), file, "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, editor](const juce::FileChooser& picker) {
                const auto selected = picker.getResult();
                if (!editor || selected == juce::File{}) return;
                const auto request = ++loadRequest;
                if (!juce::Thread::launch([editor, selected, request] {
                    std::shared_ptr<Reference> result;
                    try
                    {
                        if (auto decoded = read(selected)) result = std::make_shared<Reference>(std::move(*decoded));
                    }
                    catch (...) {}
                    juce::MessageManager::callAsync([editor, selected, request, result] {
                        if (!editor) return;
                        auto& effect = static_cast<ReferenceEffect&>(*editor->getAudioProcessor());
                        if (request != effect.loadRequest) return;
                        if (result)
                        {
                            effect.replace(selected, std::move(*result));
                            effect.updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
                        }
                        else showLoadError();
                    });
                })) showLoadError();
            });
    }

    static void showLoadError()
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            tr("Reference A/B"), tr("Could not open this reference audio file."));
    }

    juce::AudioParameterChoice *input, *match;
    juce::AudioParameterFloat* trim;
    std::unique_ptr<juce::FileChooser> chooser;
    std::atomic<uint64_t> loadRequest {0};
    juce::AudioBuffer<float> samples;
    juce::File file;
    std::atomic<float> displayedMix {0}, displayedReference {0};
    double rate = 48000, sourceRate = 48000, index = 0;
    float refPower = 0, mixPower = 0, blend = 0;
};
}
