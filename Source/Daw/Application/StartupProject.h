#pragma once

#include "../ProjectFiles.h"

namespace studio::app
{
// Explorer's Open With command supplies a single, already unquoted absolute path.
// Never interpret options, relative names or other file types as projects.
inline juce::File startupProject(const juce::StringArray& args)
{
    if (args.size() != 1 || !juce::File::isAbsolutePath(args[0])) return {};
    const juce::File file(args[0]);
    return file.hasFileExtension(projectFiles::extension) ? file : juce::File{};
}
}
