#pragma once

#include <array>
#include <cstddef>

// The first five IDs are the original mixer lanes stored in older projects.
enum class AutomationParameter
{
    gain, balance, tone, reverb, compression,
    preGain, preBalance, preTone, preReverb, preCompression,
    postGain, postBalance, postTone, postReverb, postCompression,
    count
};
enum class AutomationStage { mixer, preFx, postFx };
enum class AutomationShape { linear, stepped, smooth };

using AutomationLaneMask = unsigned int;
inline constexpr auto automationLaneCount = static_cast<std::size_t>(AutomationParameter::count);
inline constexpr auto automationParametersPerStage = static_cast<std::size_t>(AutomationParameter::preGain);
inline constexpr std::array automationStageOrder {AutomationStage::preFx, AutomationStage::postFx, AutomationStage::mixer};
static_assert(automationLaneCount == automationStageOrder.size() * automationParametersPerStage);

inline constexpr AutomationParameter automationParameter(AutomationStage stage, AutomationParameter parameter)
{
    return static_cast<AutomationParameter>(static_cast<std::size_t>(stage) * automationParametersPerStage +
                                           static_cast<std::size_t>(parameter) % automationParametersPerStage);
}

inline constexpr AutomationStage automationStage(AutomationParameter parameter)
{
    return static_cast<AutomationStage>(static_cast<std::size_t>(parameter) / automationParametersPerStage);
}

inline constexpr auto automationLaneOrder = [] {
    std::array<AutomationParameter, automationLaneCount> lanes {};
    std::size_t position = 0;
    for (const auto stage : automationStageOrder)
        for (std::size_t field = 0; field < automationParametersPerStage; ++field)
            lanes[position++] = automationParameter(stage, static_cast<AutomationParameter>(field));
    return lanes;
}();

inline constexpr std::array automationStageNames {"Mixer", "Pre-FX", "Post-FX"};
inline constexpr std::array automationParameterNames {"Gain", "Pan / Balance", "Tone", "Reverb", "Compression"};
inline constexpr AutomationLaneMask automationLaneBit(AutomationParameter parameter)
{
    return 1u << static_cast<unsigned int>(parameter);
}
inline constexpr AutomationLaneMask allAutomationLaneBits = (1u << automationLaneCount) - 1u;
inline constexpr AutomationLaneMask mixerAutomationLaneBits = (1u << automationParametersPerStage) - 1u;

struct AutomationLaneSettings
{
    static constexpr int compactHeight = 36, minimumHeight = 54, defaultHeight = 82, maximumHeight = 304;
    int height = defaultHeight;
    bool compact = false, bypassed = false;
    AutomationShape shape = AutomationShape::linear;

    int displayedHeight() const { return compact ? compactHeight : height; }
    bool operator==(const AutomationLaneSettings&) const = default;
};

inline float automationFraction(float fraction, AutomationShape shape)
{
    switch (shape)
    {
        case AutomationShape::stepped: return fraction >= 1.0f ? 1.0f : 0.0f;
        case AutomationShape::smooth: return fraction * fraction * (3.0f - 2.0f * fraction);
        default: return fraction;
    }
}

struct AutomationField
{
    const char* label;
    const char* property;
    float low, high;
};

inline constexpr std::array<AutomationField, automationLaneCount> automationFields {{
    {"Gain", "gainAutomation", 0, 2},
    {"Pan / Balance", "balanceAutomation", -1, 1},
    {"Tone", "toneAutomation", -12, 12},
    {"Reverb", "reverbAutomation", 0, 1},
    {"Comp.", "compressionAutomation", 0, 1},
    {"Gain", "preGainAutomation", 0, 2},
    {"Pan / Balance", "preBalanceAutomation", -1, 1},
    {"Tone", "preToneAutomation", -12, 12},
    {"Reverb", "preReverbAutomation", 0, 1},
    {"Comp.", "preCompressionAutomation", 0, 1},
    {"Gain", "postGainAutomation", 0, 2},
    {"Pan / Balance", "postBalanceAutomation", -1, 1},
    {"Tone", "postToneAutomation", -12, 12},
    {"Reverb", "postReverbAutomation", 0, 1},
    {"Comp.", "postCompressionAutomation", 0, 1}
}};
