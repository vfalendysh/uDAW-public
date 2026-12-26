#pragma once

#include <juce_core/juce_core.h>
#include <array>

namespace studio::projectFiles
{
inline constexpr auto extension = ".udaw";
inline constexpr auto legacyExtension = ".mydaw";
inline constexpr auto filter = "*.udaw;*.mydaw";
inline constexpr auto manifest = "Project.udaw";
inline constexpr auto legacyManifest = "Project.mydaw";
inline constexpr auto autosave = "Autosave.udaw";
inline constexpr auto legacyAutosave = "Autosave.mydaw";

inline bool hasProjectExtension(const juce::File& file)
{
    return file.hasFileExtension(extension) || file.hasFileExtension(legacyExtension);
}

inline std::array<juce::File, 2> manifests(const juce::File& folder)
{
    return {folder.getChildFile(manifest), folder.getChildFile(legacyManifest)};
}

inline bool isDefaultManifest(const juce::File& file)
{
    const auto name = file.getFileName();
    return name.equalsIgnoreCase(manifest) || name.equalsIgnoreCase(legacyManifest);
}

inline bool hasManifest(const juce::File& folder)
{
    const auto files = manifests(folder);
    return files[0].exists() || files[1].exists();
}

inline juce::String displayName(const juce::File& file)
{
    return isDefaultManifest(file) ? file.getParentDirectory().getFileName() : file.getFileNameWithoutExtension();
}
}
