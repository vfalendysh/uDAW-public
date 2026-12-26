#include "VowelPatch.h"
#include <cmath>

namespace studio::vowel
{
namespace
{
constexpr int magic = 0x59454b56; // VKEY
bool valid(float value) { return std::isfinite(value) && value >= 0.f && value <= 1.f; }
}

std::optional<Patch> readValues(juce::InputStream& input, int version)
{
    const auto size = version == 1 ? quickCount : Patch{}.size();
    if ((version != 1 && version != stateVersion) ||
        input.getNumBytesRemaining() != static_cast<juce::int64>(size * sizeof(float))) return {};

    auto patch = withDefaultFormantControls({}, PatchUnits::normalized);
    for (size_t i = 0; i < size; ++i)
    {
        const auto value = input.readFloat();
        if (!valid(value)) return {};
        patch[i] = value;
    }
    return patch;
}

std::optional<Patch> readPatch(const juce::File& file)
{
    if (!file.hasFileExtension(extension)) return {};
    auto input = file.createInputStream();
    if (!input || input->getTotalLength() < static_cast<juce::int64>(2 * sizeof(int32_t)) || input->readInt() != magic)
        return {};
    const auto version = input->readInt();
    return readValues(*input, version);
}

juce::String savePatch(const juce::File& file, const Patch& patch)
{
    if (!file.hasFileExtension(extension)) return "Use the .udawvowelkeys extension for Vowel Keys patches.";
    juce::MemoryOutputStream data;
    data.writeInt(magic);
    data.writeInt(stateVersion);
    for (const auto value : patch)
    {
        if (!valid(value)) return "The patch contains an invalid value.";
        data.writeFloat(value);
    }
    juce::TemporaryFile pending(file);
    if (!pending.getFile().replaceWithData(data.getData(), data.getDataSize()) ||
        !pending.overwriteTargetFileWithTemporary()) return "Could not save the patch.";
    return {};
}
}
