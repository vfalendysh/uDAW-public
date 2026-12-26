#include "PluginManagerView.h"

namespace studio
{
namespace
{
constexpr auto locationKey = "Plugins";
#if JUCE_WINDOWS
constexpr bool useNativePicker = true;
#else
constexpr bool useNativePicker = false;
#endif

int selectionFlags(bool module)
{
    using Browser = juce::FileBrowserComponent;
    if (!module) return Browser::openMode | Browser::canSelectDirectories;
    // Combining both flags forces JUCE's non-native chooser on Windows.
   #if JUCE_WINDOWS
    return Browser::openMode | Browser::canSelectFiles;
   #else
    return Browser::openMode | Browser::canSelectFiles | Browser::canSelectDirectories;
   #endif
}

juce::File moduleRoot(const juce::File& file)
{
   #if JUCE_WINDOWS
    // Explorer navigates into a VST3 bundle. Register its root if the user
    // chooses the binary from Contents/<architecture> instead.
    if (file.hasFileExtension("vst3") && file.existsAsFile())
    {
        const auto contents = file.getParentDirectory().getParentDirectory();
        const auto bundle = contents.getParentDirectory();
        if (contents.getFileName().equalsIgnoreCase("Contents") && bundle.hasFileExtension("vst3"))
            return bundle;
    }
   #endif
    return file;
}

bool addLocation(PluginCatalog& catalog, const juce::File& selection, bool module, const juce::File& settings)
{
    if (selection == juce::File{}) return true;
    const bool isModule = module || PluginRuntime::isPluginModule(selection);
    const auto target = isModule ? moduleRoot(selection) : selection;
    if (!(isModule ? catalog.addModule(target) : catalog.addFolder(target))) return false;
    userWorkspace::rememberFileFolder(locationKey, isModule ? target.getParentDirectory() : target, settings);
    return true;
}
}

void PluginManagerView::choose(bool module)
{
    if (chooser) return;
    const auto settings = userWorkspace::settingsFile();
    chooser = std::make_unique<juce::FileChooser>(tr(module ? "Add plug-in" : "Add plug-in folder"),
        userWorkspace::lastFileFolder(locationKey, settings), module ? "*.vst3;*.clap" : "*",
        useNativePicker, false, this);
    chooser->launchAsync(selectionFlags(module),
        [safe = juce::Component::SafePointer<PluginManagerView>(this), module, settings](const auto& browser) {
            const auto result = browser.getResult();
            juce::MessageManager::callAsync([safe, module, settings, result] {
                if (!safe) return;
                safe->chooser.reset();
                if (!addLocation(*safe->catalog, result, module, settings))
                    safe->setStatus(module ? "Choose a VST3 or CLAP plug-in." : "Could not add the plug-in folder.");
            });
        });
}

#if defined(UDAW_ENABLE_TESTS)
bool PluginManagerView::testLocationPicker()
{
    using Browser = juce::FileBrowserComponent;
    if (selectionFlags(false) != (Browser::openMode | Browser::canSelectDirectories)) return false;
   #if JUCE_WINDOWS
    if (selectionFlags(true) != (Browser::openMode | Browser::canSelectFiles)) return false;
   #endif
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    if (dir.createDirectory().failed()) return false;
    const juce::ScopeGuard cleanup{[&] { dir.deleteRecursively(); }};
    const auto settings = dir.getChildFile("Workspace.json");
    const auto discovery = dir.getChildFile("Manager.json");
    PluginCatalog manager(dir.getChildFile("Cache.xml"), discovery);
    const auto folder = dir.getChildFile("Scan");
    const auto bundle = dir.getChildFile("Instruments/Synth.vst3");
    const auto binary = bundle.getChildFile("Contents/x86_64-win/Synth.vst3");
    const auto clap = dir.getChildFile("Effects/Delay.clap");
    const auto last = [&] { return userWorkspace::lastFileFolder(locationKey, settings); };
    if (folder.createDirectory().failed() || binary.getParentDirectory().createDirectory().failed() ||
        clap.getParentDirectory().createDirectory().failed() || !binary.replaceWithText("fixture") ||
        !clap.replaceWithText("fixture")) return false;
    if (!addLocation(manager, folder, false, settings) || last() != folder ||
        !addLocation(manager, {}, true, settings) || addLocation(manager, folder, true, settings) ||
        last() != folder || !addLocation(manager, bundle, false, settings) || last() != bundle.getParentDirectory())
        return false;
   #if JUCE_WINDOWS
    if (!addLocation(manager, binary, true, settings) || last() != bundle.getParentDirectory()) return false;
   #endif
    if (!addLocation(manager, clap, true, settings) || last() != clap.getParentDirectory()) return false;
    const auto saved = juce::JSON::parse(discovery);
    const auto modules = PluginRuntime::readIndividualModules(saved);
    return modules.size() == 2 && modules.contains(bundle) && modules.contains(clap) &&
           PluginRuntime::readCustomLocations(saved).contains(folder);
}
#endif
}
