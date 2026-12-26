#pragma once

#include <juce_core/juce_core.h>
#include <array>

namespace studio::userWorkspace
{
inline constexpr auto projects = "Projects";
inline constexpr auto patches = "Patches";
inline constexpr auto templates = "Templates";
inline constexpr auto sections = "Presets/Sections";
inline constexpr auto fxPresets = "Presets/FX Chains";
inline constexpr auto pedalboardPresets = "Presets/Guitar Pedalboard";
inline constexpr auto copperDuoPresets = "Presets/Copper Duo";
inline constexpr auto ampStudioPresets = "Presets/Amp Studio";
inline constexpr auto glassCurrentPresets = "Presets/Glass Current";
inline constexpr auto renderPresets = "Presets/Render";
inline constexpr auto groovePresets = "Presets/Grooves";
inline constexpr auto impulseResponses = "Impulse Responses";
inline constexpr auto namCaptures = "NAM Captures";
inline constexpr auto samples = "Samples";
inline constexpr auto loops = "Loops";
inline constexpr auto exports = "Exports";
inline constexpr auto inserts = "Plugins/Inserts";
inline constexpr std::array folders {projects, patches, templates, sections, fxPresets, pedalboardPresets,
                                     copperDuoPresets, ampStudioPresets, glassCurrentPresets, renderPresets, groovePresets,
                                     impulseResponses, namCaptures, samples, loops, exports, inserts};

inline juce::File home()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("uDAW");
}

inline juce::File documents()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("uDAW");
}

inline juce::File settingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("MyDaw").getChildFile("Workspace.json");
}

inline juce::File root(const juce::File& settings = settingsFile())
{
    if (settings.existsAsFile() && settings.getSize() <= 32768)
    {
        const auto json = juce::JSON::parse(settings);
        const auto* data = json.getDynamicObject();
        const auto path = data ? data->getProperty("root").toString() : juce::String{};
        if (juce::File::isAbsolutePath(path)) return juce::File(path);
    }
    return home();
}

inline juce::File folder(const char* area, const juce::File& settings = settingsFile())
{
    const auto path = root(settings).getChildFile(area);
    path.createDirectory();
    return path;
}

inline juce::File lastFileFolder(const char* area, const juce::File& settings = settingsFile())
{
    const auto record = settings.getParentDirectory().getChildFile("Last folders")
                            .getChildFile(juce::String(area) + ".txt");
    if (record.existsAsFile() && record.getSize() <= 32768)
    {
        const auto path = record.loadFileAsString();
        if (juce::File::isAbsolutePath(path))
        {
            const juce::File directory(path);
            if (directory.isDirectory()) return directory;
        }
    }
    return folder(area, settings);
}

inline bool rememberFileFolder(const char* area, const juce::File& directory, const juce::File& settings = settingsFile())
{
    const auto storage = settings.getParentDirectory().getChildFile("Last folders");
    if (!directory.isDirectory() || storage.createDirectory().failed()) return false;
    juce::TemporaryFile pending(storage.getChildFile(juce::String(area) + ".txt"));
    return pending.getFile().replaceWithText(directory.getFullPathName()) && pending.overwriteTargetFileWithTemporary();
}

inline juce::File droppedAudioFile(const juce::StringArray& paths, const juce::String& extension)
{
    if (paths.size() != 1 || !juce::File::isAbsolutePath(paths[0])) return {};
    const juce::File file(paths[0]);
    return file.hasFileExtension(extension) ? file : juce::File{};
}

inline juce::File bundledInserts()
{
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile)
        .getParentDirectory().getChildFile(inserts);
}

inline juce::String initialize(const juce::File& directory, const juce::File& settings = settingsFile())
{
    if (directory == juce::File{}) return "Choose an absolute path for the uDAW workspace.";
    for (const auto* relative : folders)
    {
        const auto path = directory.getChildFile(relative);
        if (const auto result = path.createDirectory(); result.failed()) return result.getErrorMessage();
    }
    {
        juce::TemporaryFile probe(directory.getChildFile("Workspace"), juce::TemporaryFile::useHiddenFile);
        if (!probe.getFile().replaceWithText("uDAW")) return "The uDAW workspace is not writable.";
    }
    if (!settings.getParentDirectory().createDirectory().wasOk()) return "Could not save the uDAW workspace location.";
    juce::var config(new juce::DynamicObject);
    config.getDynamicObject()->setProperty("root", directory.getFullPathName());
    juce::TemporaryFile pending(settings);
    if (!pending.getFile().replaceWithText(juce::JSON::toString(config)) || !pending.overwriteTargetFileWithTemporary())
        return "Could not save the uDAW workspace location.";
    return {};
}
}
