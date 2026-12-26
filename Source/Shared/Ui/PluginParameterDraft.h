#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <bitset>
#include <limits>

namespace studio
{
// Mirror the sound parameters for a modeless editor. Host automation still updates
// untouched controls, and only Apply publishes edited values to the processor.
template<class Sound>
class PluginParameterDraft
{
public:
    explicit PluginParameterDraft(juce::AudioProcessor& processor) : callbackLock(processor.getCallbackLock())
    {
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto& host = static_cast<juce::RangedAudioParameter&>(*processor.getParameters()[static_cast<int>(i)]);
            auto& entry = entries[i];
            entry.host = &host;
            entry.local = std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{host.paramID, 1},
                host.getName(128), host.getNormalisableRange(), host.convertFrom0to1(host.getDefaultValue()),
                juce::AudioParameterFloatAttributes{}.withLabel(host.getLabel())
                    .withStringFromValueFunction([&host](float v, int n) { return host.getText(host.convertTo0to1(v), n); })
                    .withValueFromStringFunction([&host](const juce::String& s) { return host.convertFrom0to1(host.getValueForText(s)); }));
            entry.local->setValueNotifyingHost(host.getValue());
            entry.receive = std::make_unique<juce::ParameterAttachment>(host, [this, i](float) {
                if (syncing || dirty[i]) return;
                {
                    const juce::ScopedValueSetter guard(syncing, true);
                    entries[i].local->setValueNotifyingHost(entries[i].host->getValue());
                }
                if (dirty.any()) preview();
            });
            entry.edit = std::make_unique<juce::ParameterAttachment>(*entry.local, [this, i](float) {
                if (syncing) return;
                dirty.set(i);
                preview();
            });
        }
    }

    juce::RangedAudioParameter& parameter(const juce::RangedAudioParameter& host)
    {
        return *entries[static_cast<size_t>(host.getParameterIndex())].local;
    }

    void select(const Sound& patch)
    {
        {
            const juce::ScopedValueSetter guard(syncing, true);
            dirty.set();
            for (size_t i = 0; i < entries.size(); ++i)
                entries[i].local->setValueNotifyingHost(patch[i]);
        }
        preview();
    }

    void finish(bool apply)
    {
        // Apply and Cancel must see the base values after the host restores its
        // temporary automation. Only the editor waits. The host uses a try-lock.
        const juce::ScopedLock lock(callbackLock);
        const juce::ScopedValueSetter guard(syncing, true);
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto& entry = entries[i];
            auto& local = static_cast<juce::RangedAudioParameter&>(*entry.local);
            if (apply && dirty[i] && entry.host->getValue() != local.getValue())
            {
                entry.host->beginChangeGesture();
                entry.host->setValueNotifyingHost(local.getValue());
                entry.host->endChangeGesture();
            }
            local.setValueNotifyingHost(entry.host->getValue());
        }
        dirty.reset();
    }

    std::function<void(const Sound&)> onPreview;

    template<class Output = Sound>
    Output denormalizedEdits() const
    {
        static_assert(std::tuple_size_v<Output> >= std::tuple_size_v<Sound>);
        Output edits {};
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& entry = entries[i];
            edits[i] = dirty[i] ? entry.local->get()
                                : std::numeric_limits<float>::quiet_NaN();
        }
        return edits;
    }

    Sound values() const
    {
        Sound sound {};
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto& local = static_cast<juce::RangedAudioParameter&>(*entries[i].local);
            sound[i] = dirty[i] ? local.getValue() : entries[i].host->getValue();
        }
        return sound;
    }

private:
    void preview() { if (onPreview) onPreview(values()); }

    struct Entry
    {
        juce::RangedAudioParameter* host = nullptr;
        std::unique_ptr<juce::AudioParameterFloat> local;
        std::unique_ptr<juce::ParameterAttachment> receive, edit;
    };
    const juce::CriticalSection& callbackLock;
    std::array<Entry, std::tuple_size_v<Sound>> entries;
    std::bitset<std::tuple_size_v<Sound>> dirty;
    bool syncing = false;
};
}
