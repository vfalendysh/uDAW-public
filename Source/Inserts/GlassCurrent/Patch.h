#pragma once

#include "GlassCurrentFactory.h"
#include <juce_core/juce_core.h>
#include <cmath>
#include <optional>

namespace studio::glassCurrent
{
enum AdvancedDial : size_t
{
    toneAttack, toneDecay, toneSustain, toneRelease, cutoffExpression, phaseExpression,
    cutoffWheel, cutoffPressure, phaseWheel, phasePressure, advancedCount
};
inline constexpr auto automatic = -1.f;
inline constexpr size_t legacyParameterCount = dialCount + 1;
using Patch = std::array<float, legacyParameterCount + advancedCount>;
using AdvancedValues = std::array<float, advancedCount>;

inline constexpr auto patchExtension = ".udawglasscurrent";
inline constexpr int patchMagic = 0x50434755; // UGCP
inline constexpr int legacyVersion = 1, sharedExpressionVersion = 2, stateVersion = 3;

// Factory presets and old patches use the original tone behavior and full expression amounts.
inline constexpr Patch legacyDefaults()
{
    Patch patch {};
    for (size_t i = cutoffExpression; i < advancedCount; ++i)
        patch[legacyParameterCount + i] = 1.f;
    return patch;
}

inline std::optional<Patch> readValues(juce::InputStream& stream, int version)
{
    size_t count = 0;
    switch (version)
    {
        case legacyVersion: count = legacyParameterCount; break;
        case sharedExpressionVersion: count = legacyParameterCount + cutoffWheel; break;
        case stateVersion: count = Patch{}.size(); break;
        default: return {};
    }
    if (stream.getNumBytesRemaining() != static_cast<int64_t>(count * sizeof(float))) return {};

    auto patch = legacyDefaults();
    for (size_t i = 0; i < count; ++i)
    {
        const auto value = stream.readFloat();
        if (!std::isfinite(value) || value < 0.f || value > 1.f) return {};
        patch[i] = value;
    }
    return patch;
}

inline std::optional<Patch> readPatch(const juce::File& file)
{
    if (!file.hasFileExtension(patchExtension)) return {};
    auto stream = file.createInputStream();
    if (!stream || stream->getTotalLength() < static_cast<int64_t>(2 * sizeof(int32_t)) || stream->readInt() != patchMagic)
        return {};
    const auto version = stream->readInt();
    return readValues(*stream, version);
}

inline juce::String savePatch(const juce::File& file, const Patch& patch)
{
    if (!file.hasFileExtension(patchExtension)) return "Use the .udawglasscurrent extension for Glass Current patches.";
    juce::MemoryOutputStream data;
    data.writeInt(patchMagic);
    data.writeInt(stateVersion);
    for (const auto value : patch) data.writeFloat(value);
    const juce::TemporaryFile pending(file);
    if (!pending.getFile().replaceWithData(data.getData(), data.getDataSize()) ||
        !pending.overwriteTargetFileWithTemporary()) return "Could not save the patch.";
    return {};
}
}
