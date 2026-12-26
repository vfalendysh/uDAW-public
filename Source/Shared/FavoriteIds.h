#pragma once

#include <juce_core/juce_core.h>

namespace studio::favoriteIds
{
inline juce::Array<int> read(const juce::File& file)
{
    juce::Array<int> result;
    if (!file.existsAsFile() || file.getSize() > 16384) return result;
    const auto stored = juce::JSON::parse(file);
    if (const auto* ids = stored.getArray())
        for (const auto& id : *ids)
            if (id.isInt() && static_cast<int>(id) >= 0) result.addIfNotAlreadyThere(static_cast<int>(id));
    return result;
}

inline bool set(const juce::File& file, const juce::String& lockName, juce::Array<int>& favorites, int id, bool enabled)
{
    juce::InterProcessLock lock(lockName + " " + juce::String(file.getFullPathName().hashCode64()));
    if (!lock.enter(60)) return false;
    const juce::ScopeGuard unlock {[&] { lock.exit(); }};
    auto saved = read(file);
    if (saved.contains(id) != enabled)
    {
        if (enabled) saved.add(id);
        else saved.removeFirstMatchingValue(id);
        juce::Array<juce::var> ids;
        for (const auto item : saved) ids.add(item);
        const juce::TemporaryFile pending(file);
        if (!file.getParentDirectory().createDirectory().wasOk() ||
            !pending.getFile().replaceWithText(juce::JSON::toString(ids, true)) ||
            !pending.overwriteTargetFileWithTemporary()) return false;
    }
    favorites = std::move(saved);
    return true;
}
}
