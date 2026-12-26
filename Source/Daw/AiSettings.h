#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <optional>

namespace ai
{
enum class Provider { none, openai, gemini, grok, claude, codexCli };

inline constexpr std::array providerNames {"Off", "OpenAI (GPT)", "Google (Gemini)", "xAI (Grok)", "Anthropic (Claude)", "Codex CLI"};
inline constexpr std::array defaultModels {"", "gpt-6-luna", "gemini-3.8-flash", "grok-4.7", "claude-haiku-5-5", ""};
inline bool usesApiKey(Provider provider) { return provider != Provider::none && provider != Provider::codexCli; }

struct Settings
{
    Provider provider = Provider::none;
    bool debugMode = false;
    std::array<juce::String, providerNames.size()> models;
    juce::String model() const
    {
        const auto index = static_cast<size_t>(provider);
        return models[index].isNotEmpty() ? models[index] : defaultModels[index];
    }
    bool operator==(const Settings&) const = default;
};

std::optional<juce::String> readStoredKey(Provider);
juce::String readKey(Provider);
bool saveKey(Provider, const juce::String&);
bool validKey(const juce::String&);
bool validModel(const juce::String&);
}
