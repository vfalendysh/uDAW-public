#pragma once

#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <stdexcept>

namespace studio::factoryInsert
{
struct Setting { const char* id; float value; };

inline void set(juce::AudioPluginInstance& effect, std::initializer_list<Setting> settings)
{
    const auto& parameters = effect.getParameters();
    for (const auto& setting : settings)
    {
        const auto found = std::find_if(parameters.begin(), parameters.end(), [&](auto* parameter) {
            const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            return ranged && ranged->getParameterID() == setting.id;
        });
        if (found == parameters.end()) throw std::logic_error("Unknown factory track patch parameter");
        auto& parameter = *static_cast<juce::RangedAudioParameter*>(*found);
        const auto& range = parameter.getNormalisableRange();
        if (!std::isfinite(setting.value) || setting.value < range.start || setting.value > range.end)
            throw std::logic_error("Factory track patch parameter outside its range");
        parameter.setValueNotifyingHost(parameter.convertTo0to1(setting.value));
    }
}

inline PluginSlot slot(juce::AudioPluginInstance& effect)
{
    const auto description = effect.getPluginDescription();
    auto state = std::make_shared<juce::MemoryBlock>();
    effect.getStateInformation(*state);
    return {description.name, description.createXml()->toString(), std::move(state)};
}
}
