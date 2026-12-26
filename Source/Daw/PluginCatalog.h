#pragma once

#include "PluginHost.h"
#include <mutex>
#include <optional>
#include <set>

namespace studio
{
class PluginCatalog final : public juce::ChangeBroadcaster, private juce::AsyncUpdater
{
public:
    struct Snapshot
    {
        juce::Array<juce::PluginDescription> entries;
        int failures = 0;
        bool saved = true;
        bool interrupted = false;
    };

    struct PickerState
    {
        juce::String search, category;
        int sort = 1, scroll = 0;
        bool ascending = true;
        std::optional<juce::Point<int>> position;
    };

    explicit PluginCatalog(juce::File cacheFile, juce::File settingsFile = PluginRuntime::discoverySettingsFile());
    ~PluginCatalog() override;

    void open();
    void ensureLoaded();
    void scanBundled();
    void openManager();
    void refresh();
    const std::optional<Snapshot>& snapshot() const { return current; }
    juce::Array<juce::PluginDescription> enabledEntries() const;
    static bool isEnabled(const juce::PluginDescription&);
    static bool isIndividuallyEnabled(const juce::PluginDescription&);
    bool setEnabled(const juce::PluginDescription&, bool enabled);
    static bool folderEnabled(const juce::File&);
    bool setFolderEnabled(const juce::File&, bool);
    bool addFolder(const juce::File&);
    bool addModule(const juce::File&);
    bool isScanning() const { return scanning; }
    PickerState& pickerState(bool instrument) { return pickerStates[static_cast<size_t>(instrument)]; }
    std::set<juce::File>& managerOpenFolders() { return openFolders; }

private:
    bool setSetting(const char*, const juce::String&, bool);
    void startScan(bool bundledOnly = false);
    void handleAsyncUpdate() override;

    const juce::File file, discoveryFile;
    std::optional<Snapshot> current, progress, completed;
    bool scanning = false, scanningBundled = false, refreshPending = false;
    std::mutex completionMutex;
    juce::ThreadPool scanner {1};
    std::array<PickerState, 2> pickerStates;
    std::set<juce::File> openFolders;
};

int testPluginCatalog();
}
