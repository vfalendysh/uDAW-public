#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include <vector>

namespace udaw::project
{
// One cache per project operation, shared by the current arrangement, nested
// renders and history. Never persist an absolute path supplied by a plug-in.
class PluginStateAssets
{
public:
    using Block = std::shared_ptr<const juce::MemoryBlock>;
    static constexpr size_t inlineBytes = 1024 * 1024;

    explicit PluginStateAssets(juce::File directory) : audio(std::move(directory)) {}
    bool empty() const { return states.empty(); }
    juce::String remember(Block);
    Block read(const juce::var& key);
    juce::String failedFile() const { return failed; }
    bool write(const juce::var& manifest, std::vector<juce::File>& created,
               const std::function<bool()>& cancel) const;
    static bool copyMilestone(const juce::var& manifest, const juce::File& source,
                              const juce::File& destination, std::vector<juce::File>& created,
                              const std::function<bool()>& proceed);
private:
    juce::File audio;
    std::map<juce::String, Block> states;
    std::map<const juce::MemoryBlock*, juce::String> keys;
    juce::String failed;
    size_t totalBytes = 0;
};
}
