#include "PluginCatalog.h"
#include "../Shared/UserWorkspace.h"
#include <map>

namespace studio
{
namespace
{
constexpr auto catalogTag = "UDAW_VST3_CATALOG";
constexpr int catalogVersion = 5;
constexpr int64_t cacheSizeLimit = 16 * 1024 * 1024;

std::mutex discoveryMutex;
std::optional<juce::var> discoverySettings;

const juce::var& discoverySettingsLocked()
{
    if (!discoverySettings)
    {
        const auto file = PluginRuntime::discoverySettingsFile();
        discoverySettings = file.existsAsFile() && file.getSize() <= 1024 * 1024 ? juce::JSON::parse(file) : juce::var{};
    }
    return *discoverySettings;
}

juce::String moduleKey(const juce::PluginDescription& entry)
{
    const auto name = PluginRuntime::isSoundMeadow(entry) ? juce::String(PluginRuntime::formerSoundMeadowName) : entry.name;
    return (entry.pluginFormatName == "CLAP" ? juce::String("CLAP|") : juce::String{}) +
           entry.manufacturerName + "|" + name + "|" + juce::String(entry.uniqueId) +
           (entry.isInstrument ? "|instrument" : "|effect");
}

bool isEnabledLocked(const juce::var& settings, const juce::PluginDescription& entry)
{
    const auto plugins = settings.getProperty("disabledPlugins", {});
    if (const auto* rows = plugins.getArray(); rows && rows->contains(moduleKey(entry))) return false;
    const auto folders = settings.getProperty("disabledFolders", {});
    if (const auto* paths = folders.getArray())
        for (const auto& path : *paths)
            if (juce::File::isAbsolutePath(path.toString()) &&
                juce::File(entry.fileOrIdentifier).isAChildOf(juce::File(path.toString()))) return false;
    return true;
}

juce::String insertLocations()
{
    juce::Array<juce::var> result;
    const auto locations = PluginRuntime::searchLocations();
    for (int i = 0; i < locations.getNumPaths(); ++i)
    {
        const auto path = locations[i];
        result.add(juce::Array<juce::var>{path.getFullPathName(), path.getLastModificationTime().toMilliseconds()});
    }
    for (const auto& module : PluginRuntime::configuredIndividualModules())
        result.add(juce::Array<juce::var>{module.getFullPathName(), module.getLastModificationTime().toMilliseconds()});
    return juce::JSON::toString(result, true);
}

void addUnique(juce::Array<juce::PluginDescription>& entries, const juce::PluginDescription& entry)
{
    if (std::none_of(entries.begin(), entries.end(), [&](const auto& prior) { return PluginRuntime::sameExternalClass(prior, entry); }))
        entries.add(entry);
}

bool removeUnavailable(juce::Array<juce::PluginDescription>& entries)
{
    std::map<juce::String, bool> installed;
    const auto locations = PluginRuntime::searchLocations();
    const auto individual = PluginRuntime::configuredIndividualModules();
    return entries.removeIf([&](const auto& entry) {
        const auto [module, first] = installed.try_emplace(entry.fileOrIdentifier, false);
        if (first)
        {
            const juce::File file(entry.fileOrIdentifier);
            module->second = PluginRuntime::isInstalledModule(file, locations) || (file.exists() && individual.contains(file));
        }
        return !module->second;
    }) != 0;
}

std::optional<PluginCatalog::Snapshot> readCatalog(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() > cacheSizeLimit) return {};
    const auto xml = juce::XmlDocument::parse(file);
    if (!xml || !xml->hasTagName(catalogTag) || xml->getIntAttribute("version") != catalogVersion) return {};
    PluginCatalog::Snapshot result;
    result.failures = std::max(0, xml->getIntAttribute("failures"));
    for (const auto* child : xml->getChildIterator())
    {
        juce::PluginDescription entry;
        if (!entry.loadFromXml(*child) || !PluginRuntime::isExternalFormat(entry) ||
            !juce::File::isAbsolutePath(entry.fileOrIdentifier)) return {};
        result.entries.add(std::move(entry));
    }
    removeUnavailable(result.entries);
    return result;
}

bool saveCatalog(const juce::File& file, const PluginCatalog::Snapshot& catalog, const juce::String& locations)
{
    juce::XmlElement xml(catalogTag);
    xml.setAttribute("version", catalogVersion);
    xml.setAttribute("insertLocations", locations);
    xml.setAttribute("failures", catalog.failures);
    for (const auto& entry : catalog.entries) xml.addChildElement(entry.createXml().release());
    const auto content = xml.toString();
    if (content.getNumBytesAsUTF8() > cacheSizeLimit || !file.getParentDirectory().createDirectory().wasOk()) return false;
    juce::TemporaryFile next(file);
    return next.getFile().replaceWithText(content) && next.overwriteTargetFileWithTemporary();
}
}

PluginCatalog::PluginCatalog(juce::File cacheFile, juce::File settingsFile)
    : file(std::move(cacheFile)), discoveryFile(std::move(settingsFile)) {}

PluginCatalog::~PluginCatalog()
{
    scanner.removeAllJobs(true, -1);
    cancelPendingUpdate();
}

void PluginCatalog::ensureLoaded()
{
    if (!current && !scanning) current = readCatalog(file).value_or(Snapshot{});
    if (current) removeUnavailable(current->entries);
}

void PluginCatalog::open()
{
    ensureLoaded();
    sendChangeMessage();
}

void PluginCatalog::scanBundled()
{
    ensureLoaded();
    if (!scanning) startScan(true);
}

void PluginCatalog::openManager()
{
    ensureLoaded();
    if (!scanning || scanningBundled) refresh();
}

juce::Array<juce::PluginDescription> PluginCatalog::enabledEntries() const
{
    juce::Array<juce::PluginDescription> entries;
    const std::scoped_lock lock(discoveryMutex);
    if (current)
        for (const auto& entry : current->entries)
            if (isEnabledLocked(discoverySettingsLocked(), entry)) addUnique(entries, entry);
    return entries;
}

bool PluginCatalog::isEnabled(const juce::PluginDescription& entry)
{
    if (!PluginRuntime::isExternalFormat(entry) || !juce::File::isAbsolutePath(entry.fileOrIdentifier)) return true;
    const std::scoped_lock lock(discoveryMutex);
    return isEnabledLocked(discoverySettingsLocked(), entry);
}

bool PluginCatalog::setEnabled(const juce::PluginDescription& entry, bool enabled)
{
    return setSetting("disabledPlugins", moduleKey(entry), !enabled);
}

bool PluginCatalog::isIndividuallyEnabled(const juce::PluginDescription& entry)
{
    const std::scoped_lock lock(discoveryMutex);
    const auto value = discoverySettingsLocked().getProperty("disabledPlugins", {});
    const auto* entries = value.getArray();
    return !entries || !entries->contains(moduleKey(entry));
}

bool PluginCatalog::folderEnabled(const juce::File& folder)
{
    const std::scoped_lock lock(discoveryMutex);
    const auto value = discoverySettingsLocked().getProperty("disabledFolders", {});
    const auto* entries = value.getArray();
    return !entries || !entries->contains(folder.getFullPathName());
}

bool PluginCatalog::setFolderEnabled(const juce::File& folder, bool enabled)
{
    return setSetting("disabledFolders", folder.getFullPathName(), !enabled);
}

bool PluginCatalog::addFolder(const juce::File& folder)
{
    if (!folder.isDirectory() || PluginRuntime::isPluginModule(folder))
        return false;
    if (discoveryFile == PluginRuntime::discoverySettingsFile())
    {
        const auto locations = PluginRuntime::searchLocations();
        for (int i = 0; i < locations.getNumPaths(); ++i)
            if (folder == locations[i]) return true;
    }
    if (!setSetting("folders", folder.getFullPathName(), true))
        return false;
    startScan();
    return true;
}

bool PluginCatalog::addModule(const juce::File& module)
{
    if (!module.exists() || !PluginRuntime::isPluginModule(module) || !setSetting("modules", module.getFullPathName(), true))
        return false;
    startScan();
    return true;
}

bool PluginCatalog::setSetting(const char* name, const juce::String& key, bool present)
{
    juce::InterProcessLock writeLock("uDAW-PluginManager");
    if (!writeLock.enter(200)) return false;
    const juce::ScopeGuard release{[&] { writeLock.exit(); }};
    const auto& file = discoveryFile;
    auto settings = file.existsAsFile() && file.getSize() <= 1024 * 1024 ? juce::JSON::parse(file) : juce::var{};
    if (!settings.isObject()) settings = juce::var(new juce::DynamicObject());
    auto value = settings.getProperty(name, juce::Array<juce::var>{});
    auto* list = value.getArray();
    if (!list) return false;
    if (present) list->addIfNotAlreadyThere(key);
    else list->removeAllInstancesOf(key);
    settings.getDynamicObject()->setProperty(name, value);
    const auto content = juce::JSON::toString(settings);
    if (content.getNumBytesAsUTF8() > 1024 * 1024 || file.getParentDirectory().createDirectory().failed()) return false;
    juce::TemporaryFile pending(file);
    if (!pending.getFile().replaceWithText(content) || !pending.overwriteTargetFileWithTemporary()) return false;
    if (discoveryFile == PluginRuntime::discoverySettingsFile())
    {
        const std::scoped_lock lock(discoveryMutex);
        discoverySettings = std::move(settings);
    }
    sendChangeMessage();
    return true;
}

void PluginCatalog::refresh()
{
    PluginRuntime::invalidateDiscoveryCache();
    if (current) removeUnavailable(current->entries);
    startScan();
}

void PluginCatalog::startScan(bool bundledOnly)
{
    if (scanning)
    {
        refreshPending = true;
        sendChangeMessage();
        return;
    }
    scanning = true;
    scanningBundled = bundledOnly;
    sendChangeMessage();
    juce::Array<juce::PluginDescription> otherEntries;
    if (bundledOnly && current)
    {
        const auto bundled = userWorkspace::bundledInserts();
        for (const auto& entry : current->entries)
            if (!juce::File(entry.fileOrIdentifier).isAChildOf(bundled)) otherEntries.add(entry);
    }
    scanner.addJob([this, bundledOnly, otherEntries = std::move(otherEntries)] {
        const auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        const auto cancelled = [job] { return job && job->shouldExit(); };
        Snapshot result;
        try
        {
            const auto locations = insertLocations();
            auto lastUpdate = juce::Time::getMillisecondCounter();
            int publishedCount = 0;
            for (const auto& path : PluginRuntime::installedModules(bundledOnly))
            {
                if (cancelled()) return;
                juce::String error;
                for (const auto& entry : PluginRuntime::inspectModule(juce::File(path), &error))
                    result.entries.add(entry);
                if (error.isNotEmpty()) ++result.failures;
                const auto now = juce::Time::getMillisecondCounter();
                if (result.entries.size() != publishedCount && now - lastUpdate >= 150)
                {
                    {
                        const std::scoped_lock lock(completionMutex);
                        progress = result;
                    }
                    publishedCount = result.entries.size();
                    lastUpdate = now;
                    triggerAsyncUpdate();
                }
            }
            if (cancelled()) return;
            for (const auto& entry : otherEntries) result.entries.add(entry);
            removeUnavailable(result.entries);
            result.saved = saveCatalog(file, result, locations);
        }
        catch (...)
        {
            if (cancelled()) return;
            // Keep the catalog usable and let the next refresh retry the scan.
            result.saved = false;
            result.interrupted = true;
            ++result.failures;
        }
        {
            const std::scoped_lock lock(completionMutex);
            progress.reset();
            completed.emplace(std::move(result));
        }
        triggerAsyncUpdate();
    });
}

void PluginCatalog::handleAsyncUpdate()
{
    std::optional<Snapshot> partial, done;
    {
        const std::scoped_lock lock(completionMutex);
        partial = std::exchange(progress, std::nullopt);
        done = std::exchange(completed, std::nullopt);
    }
    if (!done)
    {
        if (!partial) return;
        removeUnavailable(partial->entries);
        if (current)
            for (const auto& entry : current->entries)
                if (std::none_of(partial->entries.begin(), partial->entries.end(), [&](const auto& scanned) {
                        return scanned.fileOrIdentifier == entry.fileOrIdentifier && PluginRuntime::sameExternalClass(scanned, entry);
                    }))
                    partial->entries.add(entry);
        current = std::move(partial);
        sendChangeMessage();
        return;
    }
    if (done->interrupted && current)
    {
        current->failures = std::max(current->failures, done->failures);
        current->saved = false;
        current->interrupted = true;
    }
    else
    {
        current = std::move(done);
    }
    scanning = false;
    scanningBundled = false;
    const auto pending = std::exchange(refreshPending, false);
    if (current) removeUnavailable(current->entries);
    if (pending)
    {
        startScan();
        return;
    }
    sendChangeMessage();
}

#if defined(UDAW_ENABLE_TESTS)
int testPluginCatalog()
{
    const auto roots = PluginRuntime::searchLocations();
    const auto bundled = userWorkspace::bundledInserts();
    const auto workspace = userWorkspace::root().getChildFile(userWorkspace::inserts);
    if (roots.getNumPaths() < 2 || roots[0] != bundled || (workspace != bundled && roots[1] != workspace))
        return 790;
    const juce::TemporaryFile cache(".xml");
    const auto file = cache.getFile();
    juce::PluginDescription effect;
    effect.name = "Fixture effect";
    effect.pluginFormatName = "VST3";
    effect.fileOrIdentifier = userWorkspace::bundledInserts().getChildFile("uDAW Guitar Pedalboard.vst3").getFullPathName();
    effect.uniqueId = 1;
    effect.numInputChannels = effect.numOutputChannels = 2;
    auto instrument = effect;
    instrument.name = "Fixture instrument";
    instrument.uniqueId = 2;
    instrument.isInstrument = true;
    instrument.numInputChannels = 0;
    instrument.fileOrIdentifier = userWorkspace::bundledInserts().getChildFile("uDAW Copper Duo.vst3").getFullPathName();
    auto duplicate = effect;
    duplicate.fileOrIdentifier = instrument.fileOrIdentifier;
    duplicate.version = "older";
    auto otherClass = duplicate;
    otherClass.uniqueId = 3;
    {
        const auto settings = juce::var(new juce::DynamicObject());
        auto* options = settings.getDynamicObject();
        options->setProperty("disabledFolders", juce::Array<juce::var>{bundled.getFullPathName()});
        if (isEnabledLocked(settings, effect) || isEnabledLocked(settings, instrument)) return 788;
        options->removeProperty("disabledFolders");
        options->setProperty("disabledPlugins", juce::Array<juce::var>{moduleKey(effect)});
        if (isEnabledLocked(settings, effect) || isEnabledLocked(settings, duplicate) ||
            !isEnabledLocked(settings, instrument)) return 788;
    }
    juce::Array<juce::PluginDescription> unique;
    for (const auto& row : {effect, duplicate, otherClass, instrument}) addUnique(unique, row);
    if (unique.size() != 3 || unique[0].fileOrIdentifier != effect.fileOrIdentifier ||
        unique[1].uniqueId != otherClass.uniqueId || unique[2].uniqueId != instrument.uniqueId)
        return 796;
    const juce::TemporaryFile unrelated(".vst3");
    if (!unrelated.getFile().replaceWithText("fixture") || PluginRuntime::isInstalledModule(unrelated.getFile())) return 797;
    if (!saveCatalog(file, {{effect, duplicate, instrument}, 1}, insertLocations())) return 791;

    PluginCatalog picker(file);
    picker.ensureLoaded();
    const auto& first = picker.snapshot();
    const auto enabled = picker.enabledEntries();
    if (picker.isScanning() || !first || first->failures != 1 || first->entries.size() != 3 || enabled.size() != 2 ||
        enabled[0].name != effect.name || enabled[1].name != instrument.name || !enabled[1].isInstrument)
        return 792;
    if (!saveCatalog(file, {}, insertLocations())) return 793;
    picker.ensureLoaded();
    if (picker.isScanning() || first->entries.size() != 3) return 794;

    PluginCatalog reopened(file);
    reopened.ensureLoaded();
    if (reopened.isScanning() || !reopened.snapshot() || !reopened.snapshot()->entries.isEmpty()) return 795;
    if (!saveCatalog(file, {{effect, instrument}, 0}, insertLocations())) return 789;
    {
        PluginCatalog opening(file);
        opening.open();
        if (opening.isScanning() || !opening.snapshot() || opening.snapshot()->entries.size() != 2) return 789;
    }

    // A catalog written before stereo negotiation must be scanned again.
    const auto oldCatalog = juce::XmlDocument::parse(file);
    if (!oldCatalog) return 789;
    oldCatalog->setAttribute("version", 4);
    if (!file.replaceWithText(oldCatalog->toString()) || readCatalog(file)) return 789;

    // Removing a nested module leaves the search root's timestamp unchanged.
    const auto folder = userWorkspace::bundledInserts().getChildFile("catalog-test-" + juce::Uuid().toString());
    if (!folder.createDirectory().wasOk()) return 798;
    const juce::ScopeGuard cleanup {[&] { folder.deleteRecursively(); }};
    const auto module = folder.getChildFile("Removed.vst3");
    auto removed = effect;
    removed.name = "Removed fixture";
    removed.uniqueId = 4;
    removed.fileOrIdentifier = module.getFullPathName();
    for (int scenario = 0; scenario < 3; ++scenario)
    {
        const juce::TemporaryFile scenarioCache(".xml");
        const auto locations = insertLocations();
        if (!module.replaceWithText("fixture") || !saveCatalog(scenarioCache.getFile(), {{effect, removed}, 0}, locations))
            return 799;

        PluginCatalog catalog(scenarioCache.getFile());
        if (scenario != 0)
        {
            catalog.ensureLoaded();
            if (catalog.isScanning() || !catalog.snapshot() || catalog.snapshot()->entries.size() != 2) return 799;
        }
        if (!module.deleteFile() || insertLocations() != locations) return 799;

        if (scenario == 2) catalog.refresh();
        else catalog.ensureLoaded();
        if (catalog.isScanning() != (scenario == 2) || !catalog.snapshot() || catalog.snapshot()->entries.size() != 1 ||
            catalog.snapshot()->entries[0].fileOrIdentifier != effect.fileOrIdentifier)
            return 799;
    }
    {
        const juce::TemporaryFile customCache(".xml"), customSettings(".json");
        PluginCatalog manager(customCache.getFile(), customSettings.getFile());
        if (!manager.addFolder(folder) || !manager.isScanning()) return 787;
        const auto settings = juce::JSON::parse(customSettings.getFile());
        if (!PluginRuntime::readCustomLocations(settings).contains(folder)) return 787;
    }
    return 0;
}
#endif

}
