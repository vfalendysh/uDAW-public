#include "PluginStateAssets.h"
#include "ProjectInternal.h"
#include <juce_cryptography/juce_cryptography.h>
#include <set>

namespace udaw::project
{
namespace
{
constexpr size_t maxState = 256 * 1024 * 1024;
constexpr size_t maxProjectStates = 1024 * 1024 * 1024;

bool validKey(const juce::var& key)
{
    return key.isString() && key.toString().length() == 64 &&
           key.toString().containsOnly("0123456789abcdef");
}

juce::File asset(const juce::File& audio, const juce::String& key)
{
    return audio.getChildFile(key + ".udawstate");
}

juce::String digest(const juce::MemoryBlock& data)
{
    return juce::SHA256(data.getData(), data.getSize()).toHexString();
}

// JUCE requests 64 bytes at a time. Buffer those reads and check cancellation
// on each disk refill, including verification of a file from an earlier save.
class StateInput final : public juce::FileInputStream
{
public:
    StateInput(const juce::File& file, const std::function<bool()>& stop)
        : FileInputStream(file), cancelled(stop) {}

    int read(void* buffer, int bytes) override
    {
        if (cancelled()) stopped = true;
        return stopped ? 0 : FileInputStream::read(buffer, bytes);
    }

    const std::function<bool()>& cancelled;
    bool stopped = false;
};

bool matches(const juce::File& file, const juce::String& key, const std::function<bool()>& cancel)
{
    if (file.isSymbolicLink() || !file.existsAsFile()) return false;
    StateInput input(file, cancel);
    if (!input.openedOk()) return false;
    const auto size = input.getTotalLength();
    if (size <= 0 || size > static_cast<juce::int64>(maxState)) return false;
    juce::BufferedInputStream buffered(input, 256 * 1024);
    const auto hash = juce::SHA256(buffered, size).toHexString();
    return !input.stopped && input.getStatus().wasOk() && !cancel() && buffered.getPosition() == size &&
           file.getSize() == size && hash == key;
}

// Only copy references in the final manifest. History may have been trimmed.
bool collect(const juce::var& value, std::set<juce::String>& keys, unsigned depth = 0)
{
    if (depth > 128) return false;
    static const juce::Identifier reference("stateAsset");
    if (const auto* object = value.getDynamicObject())
    {
        for (const auto& property : object->getProperties())
            if (property.name == reference)
            {
                if (!validKey(property.value)) return false;
                keys.insert(property.value.toString());
            }
            else if (!collect(property.value, keys, depth + 1)) return false;
    }
    else if (const auto* array = value.getArray())
    {
        for (const auto& entry : *array)
            if (!collect(entry, keys, depth + 1)) return false;
    }
    return true;
}
}

juce::String PluginStateAssets::remember(Block state)
{
    if (state->getSize() > maxState) return {};
    if (const auto it = keys.find(state.get()); it != keys.end()) return it->second;
    const auto key = digest(*state);
    if (!states.contains(key))
    {
        if (state->getSize() > maxProjectStates - totalBytes) return {};
        totalBytes += state->getSize();
        keys.emplace(state.get(), key);
        states.emplace(key, std::move(state));
    }
    return key;
}

PluginStateAssets::Block PluginStateAssets::read(const juce::var& reference)
{
    if (!validKey(reference) || audio.isSymbolicLink()) return {};
    const auto key = reference.toString();
    if (const auto it = states.find(key); it != states.end()) return it->second;
    const auto file = asset(audio, key);
    failed = file.getFileName();
    if (file.isSymbolicLink() || !file.existsAsFile()) return {};
    juce::FileInputStream stream(file);
    const auto length = stream.getTotalLength();
    if (!stream.openedOk() || length <= 0 || length > static_cast<juce::int64>(maxState) ||
        length > static_cast<juce::int64>(maxProjectStates - totalBytes)) return {};
    auto state = std::make_shared<juce::MemoryBlock>(static_cast<size_t>(length));
    if (stream.read(state->getData(), static_cast<int>(length)) != length ||
        !stream.isExhausted() || digest(*state) != key) return {};
    totalBytes += state->getSize();
    states.emplace(key, state);
    failed.clear();
    return state;
}

bool PluginStateAssets::write(const juce::var& manifest, std::vector<juce::File>& created,
                              const std::function<bool()>& cancel) const
{
    if (empty()) return true;
    std::set<juce::String> used;
    if (audio.isSymbolicLink() || !collect(manifest, used)) return false;
    for (const auto& key : used)
    {
        if (cancel()) return false;
        const auto file = asset(audio, key);
        if (file.exists())
        {
            if (!matches(file, key, cancel)) return false;
            continue;
        }
        const auto it = states.find(key);
        if (it == states.end() || file.isSymbolicLink()) return false;
        const auto& data = *it->second;
        juce::TemporaryFile temporary(file);
        {
            juce::FileOutputStream output(temporary.getFile());
            if (!output.openedOk() || output.getPosition() != 0) return false;
            constexpr size_t chunk = 256 * 1024;
            for (size_t offset = 0; offset < data.getSize(); offset += chunk)
            {
                const auto count = std::min(chunk, data.getSize() - offset);
                if (cancel() || !output.write(static_cast<const char*>(data.getData()) + offset, count)) return false;
            }
            output.flush();
            if (output.getStatus().failed()) return false;
        }
        if (cancel() || !matches(temporary.getFile(), key, cancel) ||
            !temporary.overwriteTargetFileWithTemporary()) return false;
        created.push_back(file);
    }
    return true;
}

bool PluginStateAssets::copyMilestone(const juce::var& manifest, const juce::File& source,
                                      const juce::File& destination, std::vector<juce::File>& created,
                                      const std::function<bool()>& proceed)
{
    std::set<juce::String> used;
    if (!collect(manifest, used)) return false;
    if (used.empty()) return true;
    if (source.isSymbolicLink() || destination.isSymbolicLink()) return false;
    const auto cancel = [&] { return proceed && !proceed(); };
    for (const auto& key : used)
    {
        const auto from = asset(source, key), to = asset(destination, key);
        if (proceed && !proceed()) return false;
        if (to.exists())
        {
            if (!matches(to, key, cancel)) return false;
            continue;
        }
        if (from.isSymbolicLink() || to.isSymbolicLink() || from.getSize() <= 0 ||
            from.getSize() > static_cast<juce::int64>(maxState)) return false;
        juce::TemporaryFile temporary(to);
        if (!copyProjectFile(from, temporary.getFile(), proceed) || !matches(temporary.getFile(), key, cancel) ||
            !temporary.overwriteTargetFileWithTemporary()) return false;
        created.push_back(to);
    }
    return true;
}
}
