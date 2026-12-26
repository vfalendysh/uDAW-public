#include "TransportControls.h"
#include "TimelineControls.h"
#include "PluginHost.h"
#include "PluginPreflight.h"
#include "Project/PluginCapture.h"
#include "AutomationValues.h"
#include "PluginTempo.h"
#include "../Shared/Ui/PluginAbout.h"
#include "../Inserts/BuiltIn/StockEffects.h"
#include "../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../Inserts/Pitch/PitchCorrection.h"
#include "../Inserts/Voice/VoiceEffects.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "../Inserts/CabinetIR/CabinetIR.h"
#include "../Inserts/BuiltIn/MixingEffects.h"
#include "../Inserts/BloomReverb/BloomReverb.h"
#include "../Inserts/AmpStudio/AmpHead.h"
#include "../Inserts/AmpStudio/AmpStudio.h"
#include "../Inserts/ProductionEffects/ProductionEffects.h"
#include "../Inserts/InteractiveDynamicEq/InteractiveDynamicEq.h"
#include "../Inserts/TempoCurveShaper/TempoCurveShaper.h"
#include "../Inserts/TruePeakLimiter/TruePeakLimiter.h"
#include "../Inserts/BuiltIn/StockInstruments.h"
#include "../Inserts/BuiltIn/ModularSynth.h"
#include "../Inserts/ProgramBank/ProgramBank.h"
#include "../Inserts/Helix13/Identity.h"
#include "../Inserts/BuiltIn/LiveLoopEffect.h"
#include "../Inserts/BuiltIn/ReferenceEffect.h"
#include "../Inserts/Counterphrase/Counterphrase.h"
#include "../Inserts/EchoChamber/EchoChamber.h"
#include "../Inserts/PulseGrid/PulseGrid.h"
#include "../Shared/UserWorkspace.h"
#include <cmath>

namespace minihost::clapfmt
{
std::unique_ptr<juce::AudioPluginFormat> createFormat();
}

namespace
{
bool moduleExists(const juce::File& candidate)
{
    return PluginRuntime::isPluginModule(candidate) && candidate.exists();
}

std::unique_ptr<juce::AudioPluginFormat> pluginFormat(const juce::File& file)
{
    if (file.hasFileExtension("clap")) return minihost::clapfmt::createFormat();
    return std::make_unique<juce::VST3PluginFormat>();
}

constexpr int scanTimeoutMs = 8000;
constexpr int64_t scanResultLimit = 1024 * 1024;

enum DelayParameter { wetMix, syncDivision, freeTimeMs, repeatFeedback };

const auto tempoDelayParameterIds = [] {
    std::array<juce::String, 4> ids;
    constexpr std::array names {"mix", "division", "time", "feedback"};
    for (size_t i = 0; i < names.size(); ++i)
        ids[i] = juce::String(juce::VST3ClientExtensions::convertJuceParameterId(names[i], true));
    return ids;
}();

const juce::String scenePlaybackParameterId(juce::VST3ClientExtensions::convertJuceParameterId("playback", true));

struct ModuleStamp
{
    int64_t modified, binaryModified, manifestModified, binarySize;
    bool operator==(const ModuleStamp&) const = default;
};

ModuleStamp moduleStamp(const juce::File& file)
{
    const auto contents = file.getChildFile("Contents");
   #if JUCE_WINDOWS
    const auto binary = file.isDirectory() ? contents.getChildFile("x86_64-win").getChildFile(file.getFileName()) : file;
   #elif JUCE_MAC
    const auto binary = contents.getChildFile("MacOS").getChildFile(file.getFileNameWithoutExtension());
   #else
    const auto binary = contents.getChildFile("x86_64-linux").getChildFile(file.getFileNameWithoutExtension() + ".so");
   #endif
    return {file.getLastModificationTime().toMilliseconds(), binary.getLastModificationTime().toMilliseconds(),
            contents.getChildFile("Resources/moduleinfo.json").getLastModificationTime().toMilliseconds(), binary.getSize()};
}

struct DiscoveryCache
{
    using Key = std::pair<juce::String, juce::String>;
    struct Scan { ModuleStamp stamp; juce::Array<juce::PluginDescription> descriptions; };
    std::mutex mutex;
    std::map<juce::File, Scan> scans;
    std::set<Key> missing;
    uint64_t revision = 0;
};

DiscoveryCache discoveryCache;

// JUCE's PluginDescription stores a hash of the four canonical VST3 class-ID words.
int vst3ClassHash(const juce::String& id)
{
    uint32_t hash = 0;
    for (int offset = 0; offset < 32; offset += 8)
        hash = hash * 31 + id.substring(offset, offset + 8).getHexValue32();
    return static_cast<int>(hash);
}

bool isHelixVst3(const juce::PluginDescription& description)
{
    // JUCE component, manufacturer Udaw, plug-in Hlx3. A third-party Helix 13
    // already exists and must continue to resolve to its own class.
    static const auto uid = vst3ClassHash("ABCDEF019182FAEB55646177486C7833");
    return description.uniqueId == uid && description.isInstrument && description.pluginFormatName == "VST3" &&
           description.manufacturerName == "uDAW" && description.name == studio::helix13::productName;
}

bool legacyHelix(const juce::PluginDescription& description)
{
    return description.isInstrument && description.pluginFormatName == "uDAW" &&
           description.fileOrIdentifier == studio::helix13::instrumentId;
}

bool validHelixState(const juce::MemoryBlock& state)
{
    if (state.getSize() != sizeof(juce::int32) + studio::helix13::parameterIds.size() * sizeof(double)) return false;
    juce::MemoryInputStream stream(state, false);
    if (stream.readInt() != studio::helix13::stateTag) return false;
    while (!stream.isExhausted())
        if (!std::isfinite(stream.readDouble())) return false;
    return true;
}

// Keep readable project, macro, touch and automation IDs. Translate JUCE's
// hashed VST3 controls once, independently of their order and display language.
const auto helixParameterIds = [] {
    std::map<juce::String, juce::String> result;
    for (const auto* id : studio::helix13::parameterIds)
        result.emplace(juce::String(juce::VST3ClientExtensions::convertJuceParameterId(id, true)), id);
    return result;
}();

const juce::String& helixProjectParameterId(const juce::String& id)
{
    if (id.isNotEmpty() && id[0] >= '0' && id[0] <= '9')
        if (const auto found = helixParameterIds.find(id); found != helixParameterIds.end()) return found->second;
    return id;
}

struct MovedPlugin
{
    const char* identifier;
    const char* product;
};

constexpr std::array movedPlugins {
    MovedPlugin {studio::GuitarPedalboard::identifier, "uDAW Guitar Pedalboard"},
    MovedPlugin {studio::AmpStudio::id, "uDAW Amp Studio"},
    MovedPlugin {studio::SoundMeadow::id, PluginRuntime::soundMeadowName},
    MovedPlugin {studio::SoundMeadowAmpStudio::id, studio::SoundMeadowAmpStudio::product},
    MovedPlugin {studio::EchoChamber::id, "uDAW Echo Chamber"},
    MovedPlugin {studio::PulseGrid::identifier, "uDAW Pulse Grid"},
    MovedPlugin {studio::PitchCorrection::identifier, "uDAW Pitch Correction"},
    MovedPlugin {studio::PitchCorrection::harmonyIdentifier, "uDAW Pitch Harmonizer"},
    MovedPlugin {studio::VoiceChanger::identifier, "uDAW Voice Changer"},
    MovedPlugin {studio::RobotVoice::identifier, "uDAW Robot Voice"},
    MovedPlugin {studio::CabinetIR::identifier, "uDAW Cabinet IR Loader"},
    MovedPlugin {studio::BloomReverb::id, "uDAW Bloom Reverb"},
    MovedPlugin {studio::InteractiveDynamicEq::id, "uDAW Interactive Dynamic EQ"},
    MovedPlugin {studio::TempoCurveShaper::id, "uDAW Tempo Curve Shaper"},
    MovedPlugin {studio::TruePeakLimiter::id, "uDAW True-Peak Limiter"},
    MovedPlugin {studio::Counterphrase::id, "uDAW Counterphrase"},
    MovedPlugin {studio::CreativeEffect::ids[static_cast<size_t>(studio::CreativeEffect::Kind::delay)], "uDAW Stereo Tempo Delay"},
    MovedPlugin {studio::ProductionEffect::ids[static_cast<size_t>(studio::ProductionEffect::Kind::transient)], "uDAW Transient Designer"},
    MovedPlugin {studio::ProductionEffect::ids[static_cast<size_t>(studio::ProductionEffect::Kind::bands)], "uDAW Multiband Drive"},
    MovedPlugin {studio::ProductionEffect::ids[static_cast<size_t>(studio::ProductionEffect::Kind::retro)], "uDAW Retro Texture"}
};

constexpr std::array additionalBundledEffects {"uDAW Spring Tank", "uDAW Reflection Sequencer", "uDAW Resonance Room",
                                                "uDAW Acoustic Spaces", "uDAW Vinyl Crackle", "uDAW NAM Loader",
                                                "uDAW Ice Relay", "uDAW Signal Weather", "uDAW Switchyard",
                                                "uDAW Stereo Width", "uDAW Quickening Echo", "uDAW Spectral Duck",
                                                "uDAW Frequency Shift", "uDAW Tape Gesture", "uDAW Motion Filter",
                                                "uDAW Carrier Voice", "uDAW Beat Repeat",
                                                "uDAW Phase Align", "uDAW Optical Level", "uDAW Band Drive",
                                                "uDAW Band Image", "uDAW Band Dynamics", "uDAW Band Envelope"};

const char* movedPluginName(const juce::String& identifier)
{
    const auto found = std::find_if(movedPlugins.begin(), movedPlugins.end(), [&](const auto& entry) {
        return entry.identifier == identifier;
    });
    return found != movedPlugins.end() ? found->product : nullptr;
}

std::optional<juce::AudioProcessor::BusesLayout> sidechainLayout(const juce::AudioPluginInstance& processor)
{
    const auto current = processor.getBusesLayout();
    if (current.inputBuses.size() < 2 || !processor.getMainBusNumInputChannels()) return {};
    for (int index = 1; index < current.inputBuses.size(); ++index)
        for (const auto& mode : {juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono()})
        {
            auto layout = current;
            for (int bus = 1; bus < current.inputBuses.size(); ++bus)
                layout.inputBuses.set(bus, bus == index ? mode : juce::AudioChannelSet::disabled());
            if (processor.checkBusesLayoutSupported(layout)) return layout;
        }
    return {};
}

struct Vst3PresetAccess final : juce::ExtensionsVisitor
{
    juce::MemoryBlock captured;
    const juce::MemoryBlock* restore = nullptr;
    bool restored = false;

    void visitVST3Client(const VST3Client& client) override
    {
        if (restore)
            restored = client.setPreset(*restore);
        else
            captured = client.getPreset();
    }
};

constexpr int64_t presetHeaderSize = 48, presetListHeaderSize = 8, presetEntrySize = 20;
constexpr int64_t presetListOffsetPosition = 40;
constexpr int maxPresetEntries = 128, maxParameterSnapshotBytes = 256 * 1024;
constexpr auto parameterSnapshotTag = "uDAWParameters";
constexpr auto parameterMetadataId = "uDAW.Parameters";

bool preservesParameters(const juce::PluginDescription& description)
{
    if (description.pluginFormatName != "VST3") return false;
    if (description.manufacturerName != "uDAW" || isHelixVst3(description)) return true;
    // These processors can report the last rendered automation point in their
    // component state. Save the host's unautomated values alongside it.
    static const std::array ids {
        vst3ClassHash("ABCDEF019182FAEB556461774D6D5361"), // Memory Mosaic
        vst3ClassHash("ABCDEF019182FAEB5564617750724368"), // Prism Choir
        vst3ClassHash("ABCDEF019182FAEB556461774F725468"), // Orbit Theatre
        vst3ClassHash("ABCDEF019182FAEB55646177476C4374"), // Glass Comet
        vst3ClassHash("ABCDEF019182FAEB556461774F724C6D"), // Orbit Loom
        vst3ClassHash("ABCDEF019182FAEB5564617747653332"), // Graphic EQ 32
        vst3ClassHash("ABCDEF019182FAEB55646177536D4231"), // Smoozy Board
        vst3ClassHash("ABCDEF019182FAEB5564617752645776"), // Radio Wave
        vst3ClassHash("ABCDEF019182FAEB5564617754704773")  // Tape Gesture
    };
    return !description.isInstrument && std::find(ids.begin(), ids.end(), description.uniqueId) != ids.end();
}

struct PresetDirectory
{
    int64_t offset = 0;
    int count = 0;
    int64_t infoOffset = 0, infoLength = 0;
    bool hasComponentPayload = false;
};

std::optional<PresetDirectory> readPresetDirectory(const juce::MemoryBlock& preset)
{
    const auto size = static_cast<int64_t>(preset.getSize());
    if (size < presetHeaderSize || size > PluginRuntime::maxPresetBytes ||
        std::memcmp(preset.getData(), "VST3", 4) != 0) return {};
    juce::MemoryInputStream stream(preset, false);
    stream.setPosition(presetListOffsetPosition);
    PresetDirectory directory;
    directory.offset = stream.readInt64();
    if (directory.offset < presetHeaderSize || directory.offset > size - presetListHeaderSize ||
        !stream.setPosition(directory.offset)) return {};
    char tag[4];
    if (stream.read(tag, 4) != 4 || std::memcmp(tag, "List", 4) != 0) return {};
    directory.count = stream.readInt();
    if (directory.count < 1 || directory.count > maxPresetEntries ||
        directory.count > stream.getNumBytesRemaining() / presetEntrySize) return {};

    for (int i = 0; i < directory.count; ++i)
    {
        if (stream.read(tag, 4) != 4) return {};
        const auto offset = stream.readInt64();
        const auto length = stream.readInt64();
        if (offset < presetHeaderSize || offset > directory.offset || length < 0 ||
            length > directory.offset - offset) return {};
        if (length > 0 && std::memcmp(tag, "Comp", 4) == 0) directory.hasComponentPayload = true;
        if (std::memcmp(tag, "Info", 4) == 0)
        {
            if (directory.infoOffset != 0) return {};
            directory.infoOffset = offset;
            directory.infoLength = length;
        }
    }
    return directory;
}

std::unique_ptr<juce::XmlElement> readPresetParameters(const juce::MemoryBlock& preset)
{
    const auto directory = readPresetDirectory(preset);
    if (!directory || directory->infoLength == 0 || directory->infoLength > maxParameterSnapshotBytes) return {};
    const auto* bytes = static_cast<const char*>(preset.getData());
    const auto metadata = juce::parseXML(juce::String::fromUTF8(bytes + directory->infoOffset,
                                                               static_cast<int>(directory->infoLength)));
    if (!metadata || !metadata->hasTagName("MetaInfo")) return {};
    for (const auto* attribute : metadata->getChildIterator())
        if (attribute->hasTagName("Attribute") && attribute->getStringAttribute("id") == parameterMetadataId)
            return juce::parseXML(attribute->getStringAttribute("value"));
    return {};
}

void writePresetParameters(juce::MemoryBlock& preset, const juce::XmlElement& parameters)
{
    const auto directory = readPresetDirectory(preset);
    if (!directory || directory->infoOffset != 0 || directory->count == maxPresetEntries) return;
    const auto format = juce::XmlElement::TextFormat{}.singleLine().withoutHeader();
    juce::XmlElement metadata("MetaInfo");
    auto* attribute = metadata.createNewChildElement("Attribute");
    attribute->setAttribute("id", parameterMetadataId);
    attribute->setAttribute("type", "string");
    attribute->setAttribute("value", parameters.toString(format));
    const auto xml = metadata.toString(format);
    const auto xmlSize = xml.getNumBytesAsUTF8();
    const auto newOffset = directory->offset + static_cast<int64_t>(xmlSize);
    const auto newSize = newOffset + presetListHeaderSize + (directory->count + 1) * presetEntrySize;
    if (xmlSize > maxParameterSnapshotBytes || newSize > PluginRuntime::maxPresetBytes) return;

    const auto* bytes = static_cast<const char*>(preset.getData());
    juce::MemoryOutputStream updated(static_cast<size_t>(newSize));
    updated.write(bytes, static_cast<size_t>(directory->offset));
    updated.write(xml.toRawUTF8(), xmlSize);
    updated.write("List", 4);
    updated.writeInt(directory->count + 1);
    updated.write(bytes + directory->offset + presetListHeaderSize,
                  static_cast<size_t>(directory->count * presetEntrySize));
    updated.write("Info", 4);
    updated.writeInt64(directory->offset);
    updated.writeInt64(static_cast<juce::int64>(xmlSize));
    updated.setPosition(presetListOffsetPosition);
    updated.writeInt64(newOffset);
    preset = updated.getMemoryBlock();
}
}

bool udaw::project::hasVst3ComponentPayload(const juce::MemoryBlock& preset)
{
    const auto directory = readPresetDirectory(preset);
    return directory && directory->hasComponentPayload;
}

juce::StringArray PluginRuntime::installedModules(bool bundledOnly)
{
    juce::StringArray files;
    auto locations = bundledOnly ? juce::FileSearchPath{} : searchLocations();
    if (bundledOnly) locations.add(studio::userWorkspace::bundledInserts());
    std::set<juce::File> visited;
    for (int i = 0; i < locations.getNumPaths(); ++i)
    {
        juce::StringArray entries;
        std::vector<juce::File> remaining {locations[i]};
        while (!remaining.empty())
        {
            const auto folder = std::move(remaining.back());
            remaining.pop_back();
            if (!visited.insert(folder).second) continue;
            const auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
            if (job && job->shouldExit()) return files;
            for (const auto& child : juce::RangedDirectoryIterator(folder, false, "*", juce::File::findFilesAndDirectories))
            {
                const auto& file = child.getFile();
                if (isPluginModule(file))
                {
                    if (!bundledOnly || file.hasFileExtension("vst3")) entries.add(file.getFullPathName());
                }
                else if (file.isDirectory() && !file.isSymbolicLink()) remaining.push_back(file);
            }
        }
        entries.sortNatural();
        for (const auto& path : entries)
            files.addIfNotAlreadyThere(path, !juce::File::areFileNamesCaseSensitive());
    }
    if (!bundledOnly)
        for (const auto& module : configuredIndividualModules())
            if (moduleExists(module))
                files.addIfNotAlreadyThere(module.getFullPathName(), !juce::File::areFileNamesCaseSensitive());
    return files;
}

namespace
{
juce::var readDiscoverySettings()
{
    const auto file = PluginRuntime::discoverySettingsFile();
    if (file.existsAsFile() && file.getSize() <= 1024 * 1024)
        return juce::JSON::parse(file);
    return {};
}

juce::Array<juce::File> readDiscoveryPaths(const juce::var& settings, const char* property)
{
    juce::Array<juce::File> folders;
    const auto value = settings.getProperty(property, {});
    if (const auto* paths = value.getArray())
        for (const auto& path : *paths)
            if (path.isString() && juce::File::isAbsolutePath(path.toString()))
                folders.addIfNotAlreadyThere(juce::File(path.toString()));
    return folders;
}
}

juce::FileSearchPath PluginRuntime::searchLocations()
{
    auto locations = defaultSearchLocations();
    for (const auto& folder : readCustomLocations(readDiscoverySettings()))
        locations.addIfNotAlreadyThere(folder);
    return locations;
}

juce::File PluginRuntime::discoverySettingsFile()
{
    return studio::userWorkspace::settingsFile().getSiblingFile("Plug-in Manager.json");
}

juce::Array<juce::File> PluginRuntime::readCustomLocations(const juce::var& settings)
{
    return readDiscoveryPaths(settings, "folders");
}

juce::Array<juce::File> PluginRuntime::readIndividualModules(const juce::var& settings)
{
    auto modules = readDiscoveryPaths(settings, "modules");
    modules.removeIf([](const juce::File& file) { return !isPluginModule(file); });
    return modules;
}

juce::Array<juce::File> PluginRuntime::configuredIndividualModules()
{
    return readIndividualModules(readDiscoverySettings());
}

juce::FileSearchPath PluginRuntime::defaultSearchLocations()
{
    juce::FileSearchPath locations;
    locations.add(studio::userWorkspace::bundledInserts());
    locations.addIfNotAlreadyThere(studio::userWorkspace::root().getChildFile(studio::userWorkspace::inserts));
    const auto standard = juce::VST3PluginFormat().getDefaultLocationsToSearch();
    for (int i = 0; i < standard.getNumPaths(); ++i)
        locations.addIfNotAlreadyThere(standard[i]);
    const auto clap = minihost::clapfmt::createFormat()->getDefaultLocationsToSearch();
    for (int i = 0; i < clap.getNumPaths(); ++i)
        locations.addIfNotAlreadyThere(clap[i]);
    return locations;
}

bool PluginRuntime::isPluginModule(const juce::File& file)
{
    return file.hasFileExtension("vst3;clap");
}

bool PluginRuntime::isExternalFormat(const juce::PluginDescription& description)
{
    return description.pluginFormatName == "VST3" || description.pluginFormatName == "CLAP";
}

bool PluginRuntime::isInstalledModule(const juce::File& file)
{
    return isInstalledModule(file, searchLocations()) ||
        (moduleExists(file) && configuredIndividualModules().contains(file));
}

bool PluginRuntime::isInstalledModule(const juce::File& file, const juce::FileSearchPath& locations)
{
    if (!moduleExists(file))
        return false;
    for (int i = 0; i < locations.getNumPaths(); ++i)
        if (file.isAChildOf(locations[i]))
            return true;
    return false;
}

bool PluginRuntime::sameVst3Class(const juce::PluginDescription& a, const juce::PluginDescription& b)
{
    return a.pluginFormatName == "VST3" && b.pluginFormatName == "VST3" &&
        a.isInstrument == b.isInstrument && (a.uniqueId != 0 ? a.uniqueId == b.uniqueId : a.isDuplicateOf(b)) &&
        isHelixVst3(a) == isHelixVst3(b);
}

bool PluginRuntime::sameExternalClass(const juce::PluginDescription& a, const juce::PluginDescription& b)
{
    if (a.pluginFormatName == "CLAP" && b.pluginFormatName == "CLAP")
        return a.isInstrument == b.isInstrument && a.uniqueId == b.uniqueId &&
               a.manufacturerName == b.manufacturerName && a.name == b.name;
    return sameVst3Class(a, b);
}

bool PluginRuntime::isSoundMeadow(const juce::PluginDescription& entry)
{
    return entry.pluginFormatName == "VST3" && entry.manufacturerName == "uDAW" && !entry.isInstrument &&
           (entry.name == soundMeadowName || entry.name == formerSoundMeadowName);
}

std::optional<juce::PluginDescription> PluginRuntime::installedUdawPlugin(const juce::String& name, bool instrument)
{
    const auto matches = [&](const juce::PluginDescription& entry) {
        if (instrument && name == studio::helix13::productName) return isHelixVst3(entry);
        return entry.manufacturerName == "uDAW" && entry.name == name;
    };
    const auto filename = name + ".vst3";
    const auto bundled = studio::userWorkspace::bundledInserts().getChildFile(filename);
    if (moduleExists(bundled))
        for (const auto& entry : inspect(bundled, instrument))
            if (matches(entry)) return entry;
    for (const auto& path : installedModules())
    {
        const juce::File module(path);
        if (module == bundled || !module.getFileName().equalsIgnoreCase(filename)) continue;
        for (const auto& entry : inspect(module, instrument))
            if (matches(entry)) return entry;
    }
    return {};
}

namespace udaw::plugin_host
{
bool configureStereoBuses(juce::AudioPluginInstance& effect, bool instrument, juce::String& error)
{
    auto buses = effect.getBusesLayout();
    if ((!instrument && buses.inputBuses.isEmpty()) || buses.outputBuses.isEmpty())
    {
        error = "This effect has no main audio input or output.";
        return false;
    }
    for (int i = 0; i < buses.inputBuses.size(); ++i)
        buses.inputBuses.set(i, !instrument && i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
    // Groove Agent SE accesses its auxiliary outputs even during idle
    // processing. Keep all of its stereo buses active, including on offline clones.
    const auto info = effect.getPluginDescription();
    const bool keepOutputs = instrument && info.pluginFormatName == "VST3" &&
        info.manufacturerName.startsWithIgnoreCase("Steinberg") && info.name == "Groove Agent SE";
    for (int i = 0; i < buses.outputBuses.size(); ++i)
        buses.outputBuses.set(i, keepOutputs || i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
    if (effect.setBusesLayout(buses))
        return true;
    error = "This plug-in does not support stereo output in this configuration.";
    return false;
}
}

int runPluginScan(const juce::StringArray& arguments)
{
    if (arguments.size() != 4 || !juce::File::isAbsolutePath(arguments[1]) || !juce::File::isAbsolutePath(arguments[2]))
        return 1;
    const juce::File file(arguments[1]), destination(arguments[2]);
    if (!PluginRuntime::isInstalledModule(file) || !destination.hasFileExtension("json"))
        return 1;
    const auto mode = arguments[3];
    const auto instrument = mode == "instrument";
    auto format = pluginFormat(file);
    juce::OwnedArray<juce::PluginDescription> found;
    format->findAllTypesForFile(found, file.getFullPathName());
    juce::Array<juce::var> descriptions;
    bool failedToCreate = false;
    for (auto* item : found)
    {
        if (mode != "all" && item->isInstrument != instrument) continue;
        // Trust a usable channel report. Creating a second instance solely to
        // inspect already-active buses can crash some multi-output instruments.
        const bool vst3 = item->pluginFormatName == "VST3";
        const auto needsStereo = [&](int inputs, int outputs) {
            return outputs < 2 || (!item->isInstrument && inputs < 2);
        };
        if (vst3 ? needsStereo(item->numInputChannels, item->numOutputChannels) : item->numOutputChannels == 0)
        {
            juce::String error;
            auto instance = format->createInstanceFromDescription(*item, 48000.0, 512, error);
            if (!instance)
            {
                failedToCreate |= vst3;
                continue;
            }
            // Manifest-only descriptions can be empty even when the instance
            // starts in stereo. Only renegotiate disabled or mono buses.
            if (vst3 && needsStereo(instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()) &&
                !udaw::plugin_host::configureStereoBuses(*instance, item->isInstrument, error))
                continue;
            item->numInputChannels = instance->getTotalNumInputChannels();
            item->numOutputChannels = instance->getTotalNumOutputChannels();
        }
        if ((item->isInstrument || item->numInputChannels > 0) && item->numOutputChannels > 0)
            descriptions.add(item->createXml()->toString());
    }
    if (descriptions.isEmpty() && failedToCreate)
        return 1;
    const auto json = juce::JSON::toString(descriptions, true);
    return json.getNumBytesAsUTF8() <= scanResultLimit && destination.replaceWithText(json) ? 0 : 1;
}

namespace
{
juce::Array<juce::PluginDescription> scanPluginModule(const juce::File& file, const char* mode, juce::String* error)
{
    juce::Array<juce::PluginDescription> descriptions;
    if (!PluginRuntime::isInstalledModule(file))
    {
        if (error) *error = "Add the plug-in in Manage Plug-ins or install it in a scanned folder.";
        return descriptions;
    }
    const juce::TemporaryFile result(".json");
    const auto destination = result.getFile();
    juce::ChildProcess process;
    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!process.start(juce::StringArray{executable.getFullPathName(), "--plugin-scan", file.getFullPathName(),
                        destination.getFullPathName(), mode}, 0))
    {
        if (error) *error = "Could not start the plug-in scanner.";
        return descriptions;
    }
    const auto start = juce::Time::getMillisecondCounter();
    while (!process.waitForProcessToFinish(50))
    {
        const auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        if ((job && job->shouldExit()) || juce::Time::getMillisecondCounter() - start >= scanTimeoutMs)
        {
            process.kill();
            process.waitForProcessToFinish(100);
            if (error) *error = "The plug-in scan timed out.";
            return descriptions;
        }
    }
    const auto response = process.getExitCode() == 0 && destination.existsAsFile() && destination.getSize() <= scanResultLimit
        ? juce::JSON::parse(destination) : juce::var{};
    if (const auto* entries = response.getArray())
        for (const auto& item : *entries)
        {
            const auto xml = juce::parseXML(item.toString());
            juce::PluginDescription description;
            if (xml && description.loadFromXml(*xml))
                descriptions.add(std::move(description));
        }
    else if (error)
        *error = "The scanner could not read this plug-in.";
    return descriptions;
}
}

juce::Array<juce::PluginDescription> PluginRuntime::inspect(const juce::File& file, bool instrument, juce::String* error)
{
    auto descriptions = inspectModule(file, error);
    descriptions.removeIf([instrument](const auto& description) { return description.isInstrument != instrument; });
    return descriptions;
}

juce::Array<juce::PluginDescription> PluginRuntime::inspectModule(const juce::File& file, juce::String* error)
{
    if (!isInstalledModule(file)) return scanPluginModule(file, "all", error);
    const auto stamp = moduleStamp(file);
    juce::Array<juce::PluginDescription> descriptions;
    uint64_t revision;
    bool cached = false;
    {
        const std::scoped_lock guard(discoveryCache.mutex);
        revision = discoveryCache.revision;
        if (const auto found = discoveryCache.scans.find(file); found != discoveryCache.scans.end() && found->second.stamp == stamp)
        {
            descriptions = found->second.descriptions;
            cached = true;
        }
    }
    if (!cached)
    {
        juce::String problem;
        descriptions = scanPluginModule(file, "all", &problem);
        if (error) *error = problem;
        if (problem.isEmpty() && stamp == moduleStamp(file))
        {
            const std::scoped_lock guard(discoveryCache.mutex);
            if (revision == discoveryCache.revision)
            {
                if (discoveryCache.scans.size() >= 256) discoveryCache.scans.clear();
                discoveryCache.scans.insert_or_assign(file, DiscoveryCache::Scan{stamp, descriptions});
            }
        }
    }
    else if (error) error->clear();
    return descriptions;
}

void PluginRuntime::invalidateDiscoveryCache()
{
    const std::scoped_lock guard(discoveryCache.mutex);
    ++discoveryCache.revision;
    discoveryCache.scans.clear();
    discoveryCache.missing.clear();
}

juce::Array<juce::PluginDescription> PluginRuntime::stockEffects()
{
    juce::Array<juce::PluginDescription> results;
    for (size_t i = 0; i < studio::stockIds.size(); ++i) results.add(studio::stockDescription(i));
    for (size_t i = 0; i < studio::CreativeEffect::ids.size(); ++i)
        if (!movedPluginName(studio::CreativeEffect::ids[i]))
            results.add(studio::CreativeEffect::description(i));
    for (size_t i = 0; i < studio::MixingEffect::ids.size(); ++i)
        results.add(studio::MixingEffect::description(i));
    results.add(studio::AmpHead::description());
    for (size_t i = 0; i < studio::ProductionEffect::ids.size(); ++i)
        if (!movedPluginName(studio::ProductionEffect::ids[i]))
            results.add(studio::ProductionEffect::description(i));
    results.add(studio::LiveLoopEffect::description());
    results.add(studio::ReferenceEffect::description());
    return results;
}

juce::Array<juce::PluginDescription> PluginRuntime::stockInstruments()
{
    return {studio::StockInstrument::description(0), studio::StockInstrument::description(1), studio::StockInstrument::description(2),
            studio::ModularSynth::description(), studio::ProgramBank::description()};
}

juce::Array<juce::var> PluginRuntime::pedalCapabilities()
{
    juce::Array<juce::var> pedals;
    for (size_t index = 0; index < studio::GuitarPedalboard::names.size(); ++index)
    {
        const auto info = studio::describePedal(static_cast<studio::PedalType>(index));
        juce::var pedal(new juce::DynamicObject);
        auto* fields = pedal.getDynamicObject();
        fields->setProperty("id", static_cast<int>(index));
        fields->setProperty("name", studio::GuitarPedalboard::names[index]);
        fields->setProperty("description", info.sound);
        fields->setProperty("design", info.inspiration);
        if (info.controls) fields->setProperty("controls", info.controls);
        pedals.add(std::move(pedal));
    }
    return pedals;
}

juce::Array<juce::var> PluginRuntime::pedalboardPatches()
{
    juce::Array<juce::var> patches;
    for (size_t group = 0; group < studio::pedalboardFactoryStyles.size(); ++group)
    {
        const auto& style = studio::pedalboardFactoryStyles[group];
        for (size_t patch = 0; patch < style.patches.size(); ++patch)
        {
            juce::var entry(new juce::DynamicObject);
            auto* fields = entry.getDynamicObject();
            fields->setProperty("group", static_cast<int>(group));
            fields->setProperty("patch", static_cast<int>(patch));
            fields->setProperty("style", style.name);
            fields->setProperty("name", style.patches[patch].name);
            juce::StringArray chain;
            for (const auto& pedal : style.patches[patch].pedals)
            {
                if (pedal.count < 0) break;
                chain.add(studio::GuitarPedalboard::names[static_cast<size_t>(pedal.type)]);
            }
            fields->setProperty("pedals", chain.joinIntoString(", "));
            patches.add(std::move(entry));
        }
    }
    return patches;
}

std::shared_ptr<const juce::MemoryBlock> PluginRuntime::pedalboardPatchState(const PluginSlot& slot, size_t group, size_t patch)
{
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription details;
    if (!xml || !details.loadFromXml(*xml) || details.manufacturerName != "uDAW" ||
        (!isSoundMeadow(details) && details.name != "uDAW Guitar Pedalboard")) return {};
    auto board = std::make_unique<studio::GuitarPedalboard>();
    if (!board->loadFactoryPatch(group, patch)) return {};
    const auto state = board->capturePatch();
    juce::XmlElement wrapped("VST3PluginState");
    wrapped.createNewChildElement("IComponent")->addTextElement(state.toBase64Encoding());
    auto encoded = std::make_shared<juce::MemoryBlock>();
    juce::AudioProcessor::copyXmlToBinary(wrapped, *encoded);
    return encoded;
}

bool PluginRuntime::isStockPlugin(const juce::PluginDescription& description)
{
    if (!description.isInstrument) return isStockEffect(description);
    return description.pluginFormatName == "uDAW" &&
           (description.fileOrIdentifier == studio::ModularSynth::identifier ||
            description.fileOrIdentifier == studio::ProgramBank::identifier ||
            std::find(studio::StockInstrument::ids.begin(), studio::StockInstrument::ids.end(), description.fileOrIdentifier) !=
                studio::StockInstrument::ids.end());
}

bool PluginRuntime::patchPluginAvailable(const juce::String& xmlText, const juce::String& classId,
                                        bool instrument, const juce::Array<juce::PluginDescription>& enabled)
{
    const auto xml = juce::parseXML(xmlText);
    juce::PluginDescription required;
    const auto decoded = xml && required.loadFromXml(*xml) && required.isInstrument == instrument;
    if (decoded && isStockPlugin(required)) return true;
    const auto* moved = decoded && required.pluginFormatName == "uDAW" ? movedPluginName(required.fileOrIdentifier) : nullptr;
    const auto hasClassId = classId.length() == 32 && classId.containsOnly("0123456789ABCDEFabcdef");
    if (!decoded && !hasClassId) return false;
    const auto classHash = hasClassId ? vst3ClassHash(classId) : 0;
    return std::any_of(enabled.begin(), enabled.end(), [&](const auto& entry) {
        if (!isExternalFormat(entry) || entry.isInstrument != instrument) return false;
        if (decoded && legacyHelix(required)) return isHelixVst3(entry);
        if (entry.pluginFormatName == "CLAP") return decoded && sameExternalClass(required, entry);
        if (moved)
            return entry.manufacturerName == "uDAW" &&
                   (entry.name == moved || (required.fileOrIdentifier == studio::SoundMeadow::id && isSoundMeadow(entry)));
        if (decoded && isSoundMeadow(required) && isSoundMeadow(entry))
            return true;
        return hasClassId ? entry.uniqueId == classHash : sameVst3Class(required, entry);
    });
}

bool PluginRuntime::isStockPlugin(const PluginSlot& slot)
{
    if (slot.live) return slot.live->builtIn;
    if (!slot.description.contains("format=\"uDAW\"")) return false;
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    return xml && description.loadFromXml(*xml) && isStockPlugin(description);
}

bool PluginRuntime::isStockEffect(const juce::PluginDescription& description)
{
    return description.pluginFormatName == "uDAW" && !description.isInstrument && !movedPluginName(description.fileOrIdentifier) &&
           (description.fileOrIdentifier == studio::AmpHead::identifier ||
            description.fileOrIdentifier == studio::AmpHead::collectionIdentifier ||
            description.fileOrIdentifier == studio::LiveLoopEffect::id ||
            description.fileOrIdentifier == studio::ReferenceEffect::id ||
            std::find(studio::ProductionEffect::ids.begin(), studio::ProductionEffect::ids.end(), description.fileOrIdentifier) !=
                studio::ProductionEffect::ids.end() ||
            std::find(studio::CreativeEffect::ids.begin(), studio::CreativeEffect::ids.end(), description.fileOrIdentifier) !=
                studio::CreativeEffect::ids.end() ||
            std::find(studio::MixingEffect::ids.begin(), studio::MixingEffect::ids.end(), description.fileOrIdentifier) !=
                studio::MixingEffect::ids.end() ||
            std::find(studio::stockIds.begin(), studio::stockIds.end(), description.fileOrIdentifier) != studio::stockIds.end());
}

bool PluginRuntime::isStockEffect(const PluginSlot& slot)
{
    if (slot.live) return slot.live->builtIn && slot.live->instance->getMainBusNumInputChannels() != 0;
    if (!slot.description.contains("format=\"uDAW\"")) return false;
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    return xml && description.loadFromXml(*xml) && isStockEffect(description);
}

bool PluginRuntime::autoLoadsInsert(const PluginSlot& slot, bool includeBundled)
{
    if (isStockEffect(slot)) return true;
    if (!includeBundled) return false;
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    if (!xml || !description.loadFromXml(*xml)) return false;
    if (description.pluginFormatName == "uDAW") return movedPluginName(description.fileOrIdentifier) != nullptr;
    if (description.pluginFormatName != "VST3" || description.manufacturerName != "uDAW") return false;
    return isSoundMeadow(description) || std::any_of(additionalBundledEffects.begin(), additionalBundledEffects.end(), [&](const auto* name) {
        return description.name == name;
    }) || std::any_of(movedPlugins.begin(), movedPlugins.end(), [&](const auto& plugin) {
        return description.name == plugin.product;
    });
}

static bool bundledSynth(const PluginSlot& slot)
{
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    if (!xml || !description.loadFromXml(*xml) || !description.isInstrument) return false;
    if (legacyHelix(description) || isHelixVst3(description)) return true;
    return description.pluginFormatName == "VST3" && description.manufacturerName == "uDAW" &&
           (description.name == "uDAW Wave Atlas" || description.name == "uDAW Vowel Keys");
}

void PluginRuntime::loadStockInserts(Track& track, double rate, bool includeBundled)
{
    if (track.instrument && !track.instrument->live &&
        (isStockPlugin(*track.instrument) || (includeBundled && bundledSynth(*track.instrument))))
    {
        juce::String error;
        auto& slot = *track.instrument;
        slot.live = load(slot, rate, false, error, true);
        if (slot.live && slot.live->helixInstrument)
        {
            const auto installed = slot.live->description();
            slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
            slot.name = installed.name;
            slot.description = installed.createXml()->toString();
        }
    }
    for (auto& slot : track.plugins)
    {
        if (!slot.live && autoLoadsInsert(slot, includeBundled))
        {
            juce::String error;
            slot.live = load(slot, rate, false, error);
            if (slot.live && !isStockEffect(slot))
            {
                const auto installed = slot.live->description();
                slot.name = installed.name;
                slot.description = installed.createXml()->toString();
                slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
            }
        }
    }
}

void PluginRuntime::loadProjectInserts(Track& track, double rate)
{
    loadStockInserts(track, rate, true);
    for (auto& slot : track.plugins)
        if (!slot.live)
        {
            const auto xml = juce::parseXML(slot.description);
            juce::PluginDescription description;
            if (slot.vst3ClassId.isEmpty() &&
                (!xml || !description.loadFromXml(*xml) || !isExternalFormat(description) || description.isInstrument))
                continue;
            juce::String error;
            slot.live = load(slot, rate, false, error, false, false);
        }
}

std::shared_ptr<PluginRuntime> PluginRuntime::load(const PluginSlot& slot, double rate, bool offline, juce::String& error,
                                                   bool instrument, bool retryMissing) try
{
    const auto xml = juce::parseXML(slot.description);
    juce::PluginDescription description;
    const auto decoded = xml && description.loadFromXml(*xml);
    if (decoded && description.isInstrument == instrument && isStockPlugin(description))
    {
        std::unique_ptr<juce::AudioPluginInstance> effect;
        if (instrument && description.fileOrIdentifier == studio::ModularSynth::identifier)
            effect = std::make_unique<studio::ModularSynth>();
        else if (instrument && description.fileOrIdentifier == studio::ProgramBank::identifier)
            effect = std::make_unique<studio::ProgramBank>();
        else if (instrument)
        {
            const auto kind = std::find(studio::StockInstrument::ids.begin(), studio::StockInstrument::ids.end(), description.fileOrIdentifier);
            effect = std::make_unique<studio::StockInstrument>(static_cast<size_t>(kind - studio::StockInstrument::ids.begin()));
        }
        else if (description.fileOrIdentifier == studio::AmpHead::identifier ||
                 description.fileOrIdentifier == studio::AmpHead::collectionIdentifier)
            effect = std::make_unique<studio::AmpHead>(description.fileOrIdentifier == studio::AmpHead::collectionIdentifier);
        else if (description.fileOrIdentifier == studio::LiveLoopEffect::id)
            effect = std::make_unique<studio::LiveLoopEffect>();
        else if (description.fileOrIdentifier == studio::ReferenceEffect::id)
            effect = std::make_unique<studio::ReferenceEffect>();
        else if (const auto production = std::find(studio::ProductionEffect::ids.begin(), studio::ProductionEffect::ids.end(),
                                                   description.fileOrIdentifier); production != studio::ProductionEffect::ids.end())
            effect = std::make_unique<studio::ProductionEffect>(static_cast<studio::ProductionEffect::Kind>(production - studio::ProductionEffect::ids.begin()));
        else if (const auto creative = std::find(studio::CreativeEffect::ids.begin(), studio::CreativeEffect::ids.end(),
                                                 description.fileOrIdentifier); creative != studio::CreativeEffect::ids.end())
            effect = std::make_unique<studio::CreativeEffect>(static_cast<studio::CreativeEffect::Kind>(creative - studio::CreativeEffect::ids.begin()));
        else if (const auto mixing = std::find(studio::MixingEffect::ids.begin(), studio::MixingEffect::ids.end(),
                                                description.fileOrIdentifier); mixing != studio::MixingEffect::ids.end())
            effect = std::make_unique<studio::MixingEffect>(static_cast<studio::MixingEffect::Kind>(mixing - studio::MixingEffect::ids.begin()));
        else
        {
            const auto index = static_cast<size_t>(
                std::find(studio::stockIds.begin(), studio::stockIds.end(), description.fileOrIdentifier) - studio::stockIds.begin());
            effect = std::make_unique<studio::StockEffect>(index);
        }
        effect->setNonRealtime(offline);
        if (slot.savedState && slot.savedState->getSize() > 0)
            effect->setStateInformation(slot.savedState->getData(), static_cast<int>(slot.savedState->getSize()));
        auto runtime = std::shared_ptr<PluginRuntime>(new PluginRuntime(std::move(effect), offline, instrument));
        runtime->prepare(rate);
        error.clear();
        return runtime;
    }
    const auto migrateHelix = decoded && instrument && legacyHelix(description);
    const auto moved = migrateHelix ? studio::helix13::productName :
        decoded && description.pluginFormatName == "uDAW" && description.isInstrument == instrument
            ? movedPluginName(description.fileOrIdentifier) : nullptr;
    if (moved)
    {
        const auto installed = installedUdawPlugin(moved, instrument);
        if (!installed)
        {
            error = "The VST3 plug-in is missing: " + juce::String(moved);
            return {};
        }
        description = *installed;
    }
    const auto vst3 = decoded && description.pluginFormatName == "VST3" && description.isInstrument == instrument;
    if (vst3 && isSoundMeadow(description) && description.name == formerSoundMeadowName)
    {
        const auto replacement = studio::userWorkspace::bundledInserts().getChildFile(juce::String(soundMeadowName) + ".vst3");
        if (moduleExists(replacement))
            for (const auto& candidate : inspect(replacement, false))
                if (isSoundMeadow(candidate) && sameVst3Class(description, candidate))
                {
                    description = candidate;
                    break;
                }
    }
    if (vst3 && juce::File::isAbsolutePath(description.fileOrIdentifier))
    {
        const juce::File requested(description.fileOrIdentifier);
        const auto bundled = studio::userWorkspace::bundledInserts();
        if (!requested.isAChildOf(bundled))
        {
            const auto preferred = bundled.getChildFile(requested.getFileName());
            if (moduleExists(preferred))
                for (const auto& entry : inspect(preferred, instrument))
                    if (sameVst3Class(description, entry))
                    {
                        description = entry;
                        break;
                    }
        }
    }
    const auto clap = decoded && description.pluginFormatName == "CLAP" && description.isInstrument == instrument;
    const auto local = (vst3 || clap) &&
        description.isInstrument == instrument && juce::File::isAbsolutePath(description.fileOrIdentifier) &&
        juce::File(description.fileOrIdentifier).hasFileExtension(clap ? "clap" : "vst3") &&
        isInstalledModule(juce::File(description.fileOrIdentifier));
    juce::AudioPluginFormatManager manager;
    if (clap) manager.addFormat(minihost::clapfmt::createFormat());
    else manager.addFormat(std::make_unique<juce::VST3PluginFormat>());
    std::unique_ptr<juce::AudioPluginInstance> effect;
    const auto expectedUid = slot.vst3ClassId.isNotEmpty() ? vst3ClassHash(slot.vst3ClassId) : description.uniqueId;
    if (local)
    {
        if (!studio::preflight::check(slot, description, rate, error)) return {};
        effect = manager.createPluginInstance(description, rate, blockSize, error);
        if (effect && vst3)
        {
            const auto loaded = effect->getPluginDescription();
            // JUCE also accepts the deprecated UID. Prefer the canonical UID when one is known.
            if ((expectedUid != 0 && loaded.uniqueId != expectedUid) ||
                (instrument && isHelixVst3(description) != isHelixVst3(loaded)))
                effect.reset();
        }
    }
    if (!effect && !clap && (slot.vst3ClassId.isNotEmpty() || (vst3 && description.uniqueId != 0)))
    {
        const DiscoveryCache::Key lookup {slot.description, slot.vst3ClassId};
        uint64_t revision;
        {
            const std::scoped_lock guard(discoveryCache.mutex);
            revision = discoveryCache.revision;
            if (!retryMissing && discoveryCache.missing.contains(lookup))
            {
                error = "The VST3 plug-in is missing or is not supported: " + slot.name;
                return {};
            }
        }
        const auto tryModule = [&](const juce::File& module) {
            for (const auto& candidate : inspect(module, instrument))
            {
                if (slot.vst3ClassId.isNotEmpty() ? candidate.uniqueId != expectedUid : !sameVst3Class(description, candidate))
                    continue;
                if (!studio::preflight::check(slot, candidate, rate, error)) continue;
                auto instance = manager.createPluginInstance(candidate, rate, blockSize, error);
                if (!instance) continue;
                if (slot.vst3ClassId.isNotEmpty())
                {
                    Vst3PresetAccess preset;
                    instance->getExtensions(preset);
                    if (presetClassId(preset.captured) != slot.vst3ClassId) continue;
                }
                effect = std::move(instance);
                return;
            }
        };
        // JUCE matches the class name as well as the UID. Refresh a stale
        // description at its installed path before looking for a moved module.
        if (local) tryModule(juce::File(description.fileOrIdentifier));
        if (!effect)
        {
            const auto key = [](juce::String name) {
                return name.toLowerCase().removeCharacters(" _-()[]").replace("vst3", "");
            };
            const auto name = key(slot.name);
            juce::StringArray primary, secondary;
            for (const auto& path : installedModules())
            {
                const juce::File module(path);
                if (local && module == juce::File(description.fileOrIdentifier)) continue;
                const auto infoFile = module.getChildFile("Contents/Resources/moduleinfo.json");
                const auto manifest = infoFile.existsAsFile() && infoFile.getSize() <= scanResultLimit
                    ? infoFile.loadFileAsString() : juce::String{};
                const auto stem = key(module.getFileNameWithoutExtension());
                const auto likelyName = stem.isNotEmpty() && name.isNotEmpty() &&
                    (stem.contains(name) || name.contains(stem) || stem.getLastCharacters(9) == name.getLastCharacters(9));
                if (likelyName || (slot.vst3ClassId.isNotEmpty() && manifest.containsIgnoreCase(slot.vst3ClassId)))
                    primary.add(path);
                else if (slot.vst3ClassId.isNotEmpty() && manifest.isEmpty())
                    secondary.add(path);
            }
            primary.addArray(secondary);
            const auto start = juce::Time::getMillisecondCounter();
            for (const auto& path : primary)
            {
                tryModule(juce::File(path));
                if (effect || juce::Time::getMillisecondCounter() - start >= scanTimeoutMs)
                    break;
            }
        }
        const std::scoped_lock guard(discoveryCache.mutex);
        if (effect)
            discoveryCache.missing.erase(lookup);
        else if (revision == discoveryCache.revision)
        {
            if (discoveryCache.missing.size() >= 256) discoveryCache.missing.clear();
            discoveryCache.missing.insert(lookup);
        }
    }
    if (!effect)
    {
        if (error.isEmpty() || !local)
            error = studio::trf("The plug-in {0} is missing or unsupported.", {slot.name});
        return {};
    }
    if (!udaw::plugin_host::configureStereoBuses(*effect, instrument, error))
        return {};
    if (!slot.sidechainSource.isNull())
    {
        const auto auxiliary = instrument ? std::nullopt : sidechainLayout(*effect);
        if (!auxiliary || !effect->setBusesLayout(*auxiliary))
        {
            error = "This plug-in has no supported external sidechain input.";
            return {};
        }
    }
    std::unique_ptr<juce::XmlElement> parameterState;
    const auto preserveParameters = preservesParameters(effect->getPluginDescription());
    bool restoreExchange = slot.vst3Preset && (!slot.savedState || slot.savedState->isEmpty());
    if (slot.savedState && slot.savedState->getSize() > 0)
    {
        const auto& saved = *slot.savedState;
        const auto wrapped = moved || preserveParameters
            ? juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())) : nullptr;
        if (wrapped)
            if (const auto* values = wrapped->getChildByName(parameterSnapshotTag))
                parameterState = std::make_unique<juce::XmlElement>(*values);
        if (moved && (!wrapped || !wrapped->hasTagName("VST3PluginState")))
        {
            // Never replace unreadable legacy bytes with a new default patch on save.
            if (migrateHelix && !validHelixState(saved))
            {
                error = studio::trf("Plug-in {0} failed during initialization.", {slot.name});
                return {};
            }
            // JUCE's VST3 component reads the processor's own state payload.
            juce::XmlElement state("VST3PluginState");
            state.createNewChildElement("IComponent")->addTextElement(saved.toBase64Encoding());
            juce::MemoryBlock converted;
            juce::AudioProcessor::copyXmlToBinary(state, converted);
            effect->setStateInformation(converted.getData(), static_cast<int>(converted.getSize()));
        }
        else if (slot.vst3Preset && slot.vst3ClassId.isNotEmpty() &&
                 !udaw::project::hasNativePluginPayload(saved, true) &&
                 presetClassId(*slot.vst3Preset) == slot.vst3ClassId &&
                 udaw::project::hasVst3ComponentPayload(*slot.vst3Preset))
            restoreExchange = true;
        else effect->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    }
    if (restoreExchange)
    {
        Vst3PresetAccess preset;
        preset.restore = slot.vst3Preset.get();
        effect->getExtensions(preset);
        if (!preset.restored)
        {
            error = "Could not restore the VST3 preset for " + slot.name + ".";
            return {};
        }
        if (preserveParameters && !parameterState) parameterState = readPresetParameters(*slot.vst3Preset);
    }
    auto runtime = std::shared_ptr<PluginRuntime>(new PluginRuntime(std::move(effect), offline, instrument));
    runtime->prepare(rate);
    runtime->restoreVst3Parameters(parameterState.get());
    if (!offline && runtime->cabinetLoader)
    {
        if (slot.savedState) runtime->rememberCabinetResponse(*slot.savedState);
        else if (slot.vst3Preset) runtime->rememberCabinetResponse(runtime->captureState());
    }
    if (!runtime->canProcess())
    {
        error = "This plug-in exceeds the maximum supported delay of " + juce::String(maxChainLatency) + " samples.";
        return {};
    }
    error.clear();
    return runtime;
}
catch (...)
{
    error = studio::trf("Plug-in {0} failed during initialization.", {slot.name});
    return {};
}

bool PluginRuntime::cloneTrackPlugins(Track& track, double rate)
{
    const auto clone = [rate](PluginSlot& slot, bool instrument) {
        if (!slot.live) return true;
        slot.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
        juce::String error;
        slot.live = load(slot, rate, false, error, instrument);
        return slot.live != nullptr;
    };
    bool allLoaded = true;
    for (auto& slot : track.plugins)
        allLoaded &= clone(slot, false);
    if (track.instrument)
        allLoaded &= clone(*track.instrument, true);
    return allLoaded;
}

bool PluginRuntime::setSidechainSource(PluginSlot& slot, const juce::Uuid& source, double rate, juce::String& error,
                                       studio::SidechainTap tap)
{
    if (slot.sidechainSource == source && slot.sidechainTap == tap) return true;
    if (!slot.live || (!source.isNull() && !slot.live->supportsSidechain()))
    {
        error = "This plug-in has no supported external sidechain input.";
        return false;
    }
    auto updated = slot;
    updated.sidechainSource = source;
    updated.sidechainTap = tap;
    if (slot.sidechainSource.isNull() != source.isNull())
    {
        updated.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
        updated.live = load(updated, rate, false, error);
        if (!updated.live) return false;
    }
    slot = std::move(updated);
    return true;
}

std::shared_ptr<PluginRuntime> PluginRuntime::cloneForOffline(const PluginSlot& slot, double rate, juce::String& error, bool instrument)
try
{
    auto copy = slot;
    copy.description = slot.live->description().createXml()->toString();
    copy.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
    return load(copy, rate, true, error, instrument);
}
catch (...)
{
    // Preparation runs before export and analysis workers own the request.
    error = studio::trf("Could not capture plug-in state for {0}.", {slot.name});
    return {};
}

namespace
{
struct DeferredControlRecord
{
    explicit DeferredControlRecord(const juce::MidiMessage& message)
    {
        midi.addEvent(message, 0);
        payloadOffset = (*midi.begin()).data - midi.data.begin();
    }

    juce::MidiBuffer midi;
    std::ptrdiff_t payloadOffset = 0;
};

const DeferredControlRecord& deferredControlRecord(bool program = false)
{
    // Build both record layouts up front when the host reserves the queue.
    static const DeferredControlRecord controlRecord{juce::MidiMessage::controllerEvent(1, 0, 0)};
    static const DeferredControlRecord programRecord{juce::MidiMessage::programChange(1, 0)};
    return program ? programRecord : controlRecord;
}
}

size_t PluginRuntime::deferredControlBufferBytes()
{
    return maxDeferredControls * static_cast<size_t>(deferredControlRecord().midi.data.size());
}

PluginRuntime::PluginRuntime(std::unique_ptr<juce::AudioPluginInstance> plugin, bool offline, bool instrument)
    : instance(std::move(plugin)), builtIn(instance->getPluginDescription().pluginFormatName == "uDAW"),
      preservesVst3Parameters(preservesParameters(instance->getPluginDescription())),
      helixInstrument(instrument && isHelixVst3(instance->getPluginDescription())),
      reflectionTail([&] {
          const auto description = instance->getPluginDescription();
          if (description.pluginFormatName != "VST3" || description.manufacturerName != "uDAW" ||
              description.name != "uDAW Reflection Sequencer")
              return ReflectionTail::none;
          return description.version.compareNatural(reflectionTempoTailVersion) >= 0
              ? ReflectionTail::tempoScaled : ReflectionTail::fixed;
      }()),
      auxiliaryAvailable(sidechainLayout(*instance).has_value()),
      auxiliaryChannels(std::clamp(instance->getTotalNumInputChannels() - instance->getMainBusNumInputChannels(), 0, 2)),
      pedalboard(instance->getPluginDescription().name == "uDAW Guitar Pedalboard" || isSoundMeadow(instance->getPluginDescription())),
      orderedPedalboardControl([&] {
          const auto description = instance->getPluginDescription();
          return isSoundMeadow(description) && description.version.compareNatural(studio::GuitarPedalboard::orderedControlVersion) >= 0;
      }()),
      echoChamber(instance->getPluginDescription().name == "uDAW Echo Chamber"),
      tempoDelay([&] {
          const auto description = instance->getPluginDescription();
          return description.pluginFormatName == "VST3" && description.manufacturerName == "uDAW" &&
                 description.name == "uDAW Stereo Tempo Delay";
      }()),
      legacyDelayTail(tempoDelay && instance->getPluginDescription().version.compareNatural("1.1.0") < 0),
      tempoDelayControls([&] {
          std::array<juce::HostedAudioProcessorParameter*, 4> controls {};
          if (tempoDelay)
              for (int i = 0; i < instance->getParameters().size(); ++i)
                  if (auto* parameter = instance->getHostedParameter(i))
                      for (size_t index = 0; index < controls.size(); ++index)
                          if (parameter->getParameterID() == tempoDelayParameterIds[index]) controls[index] = parameter;
          return controls;
      }()),
      scenePlayback([&]() -> juce::HostedAudioProcessorParameter* {
          if (!instrument) return nullptr;
          const auto description = instance->getPluginDescription();
          if (description.pluginFormatName != "VST3" || description.manufacturerName != "uDAW" ||
              (description.name != "uDAW Day in Tokyo" && description.name != "uDAW Spirit of Kyoto" &&
               description.name != "uDAW Reinisfjara")) return nullptr;
          for (int i = 0; i < instance->getParameters().size(); ++i)
              if (auto* parameter = instance->getHostedParameter(i); parameter && parameter->getParameterID() == scenePlaybackParameterId)
                  return parameter;
          return nullptr;
      }()), retainsMissedControls(instrument)
{
    // Only these exact implementations serialize a fixed list of atomic
    // parameters (and, for Modular Mono, atomic steps and patch entries).
    // A subclass can add opaque state, so do not opt in by name or base type.
    const auto& type = typeid(*instance);
    const auto installed = instance->getPluginDescription();
    loopAwareEffect = !instrument && installed.pluginFormatName == "VST3" && installed.manufacturerName == "uDAW" &&
                      (installed.name == "uDAW Tape Gesture" || installed.name == "uDAW Beat Repeat");
    cabinetLoader = installed.pluginFormatName == "VST3" && installed.manufacturerName == "uDAW" &&
                    installed.name == "uDAW Cabinet IR Loader";
    concurrentStateRead = type == typeid(studio::StockEffect) || type == typeid(studio::StockInstrument) ||
        type == typeid(studio::ModularSynth) ||
        type == typeid(studio::ProgramBank) || type == typeid(studio::AmpHead) ||
        type == typeid(studio::MixingEffect) || type == typeid(studio::ProductionEffect) ||
        type == typeid(studio::CreativeEffect) || type == typeid(studio::LiveLoopEffect);
    const auto prefixBytes = orderedPedalboardControl ? 8192 : 4096;
    if (retainsMissedControls)
        controlsDuringContention.ensureStorageAllocated(static_cast<int>(deferredControlBufferBytes()));
    const auto midiBytes = prefixBytes + (retainsMissedControls ? deferredControlBufferBytes() : 0);
    midi.ensureSize(midiBytes);
    if (helixInstrument) helixNotes.ensureSize(midiBytes);
    instance->setPlayHead(this);
    instance->setNonRealtime(offline);
    instance->addListener(this);
}

PluginRuntime::~PluginRuntime()
{
    instance->removeListener(this);
    instance->setPlayHead(nullptr);
    if (preparedRate > 0)
        instance->releaseResources();
}

void PluginRuntime::prepare(double rate)
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    if (preparedRate == rate)
        return;
    if (preparedRate > 0)
        instance->releaseResources();
    instance->setRateAndBufferSizeDetails(rate, blockSize);
    instance->prepareToPlay(rate, blockSize);
    const int outputs = instance->getTotalNumOutputChannels();
    if (retainsMissedControls && outputs > 2)
        instrumentOutputs.setSize(outputs, blockSize);
    else
        instrumentOutputs.setSize(0, 0);
    parameters.clear();
    for (int i = 0; i < instance->getParameters().size(); ++i)
        if (auto* parameter = instance->getHostedParameter(i); parameter && parameter->isAutomatable())
        {
            auto id = parameter->getParameterID();
            if (helixInstrument) id = helixProjectParameterId(id);
            if (id.isNotEmpty() && id.length() <= 160)
                parameters.push_back({id, parameter->getName(128), parameter, parameter->isDiscrete() ? parameter->getNumSteps() : 0});
        }
    std::stable_sort(parameters.begin(), parameters.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    parameters.erase(std::unique(parameters.begin(), parameters.end(), [](const auto& a, const auto& b) { return a.id == b.id; }),
                     parameters.end());
    previousValues.resize(parameters.size());
    latency.store(std::max(0, instance->getLatencySamples()), std::memory_order_relaxed);
    preparedRate = rate;
    const auto seconds = instance->getTailLengthSeconds();
    const auto limit = allowsExtendedTail() || tempoDelay ? 240.0 : 30.0;
    tail.store(std::isfinite(seconds) ? std::clamp(seconds, 0.0, limit) : limit);
}

void PluginRuntime::refreshTail()
{
    if (quarantined() || !needsTailRefresh()) return;
    const juce::ScopedTryLock lock(instance->getCallbackLock());
    if (!lock.isLocked() || !tailPending.exchange(false, std::memory_order_relaxed)) return;
    const auto seconds = instance->getTailLengthSeconds();
    const auto limit = allowsExtendedTail() || tempoDelay ? 240.0 : 30.0;
    tail.store(std::isfinite(seconds) ? std::clamp(seconds, 0.0, limit) : limit, std::memory_order_relaxed);
}

void PluginRuntime::reset()
{
    if (quarantined()) return;
    const juce::ScopedLock lock(instance->getCallbackLock());
    appliedResetGeneration = resetGeneration.fetch_add(1, std::memory_order_relaxed) + 1;
    instance->reset();
    needsPanic = true;
}

bool PluginRuntime::canChaseMidi() const noexcept
{
    const juce::ScopedTryLock lock(instance->getCallbackLock());
    return lock.isLocked() && !instance->isSuspended();
}

void PluginRuntime::quarantine(float* left, float* right, int frames) noexcept
{
    std::fill_n(left, frames, 0.f);
    std::fill_n(right, frames, 0.f);
    lastProcessedOutput = lastFallbackOutput = {};
    if (!processingFailed.exchange(true, std::memory_order_relaxed))
        reportFailure.store(true, std::memory_order_relaxed);
}

void PluginRuntime::process(float* left, float* right, int frames, int64_t sample, double rate, TempoMap timing,
                            juce::MidiBuffer* notes, std::span<const PluginAutomation> automation,
                            const float* sideLeft, const float* sideRight, bool transportPlaying, bool delayMidiRecovery,
                            bool useMidiBufferAsScratch, std::span<const studio::HostMacroParameterOffset> macroOffsets,
                            juce::Optional<juce::AudioPlayHead::LoopPoints> loopPoints)
try
{
    // A failed insert passes dry audio on subsequent blocks. Instruments start silent.
    if (frames <= 0 || quarantined()) return;
    const juce::ScopedTryLock lock(instance->getCallbackLock());
    const auto pendingReset = resetGeneration.load(std::memory_order_relaxed);
    // Discard events from before the discontinuity, even when the instance is
    // still locked. Queue new events for replay after the reset.
    if (deferredNoteGeneration != pendingReset)
    {
        deferredNoteGeneration = pendingReset;
        deferredNoteCount = 0;
        deferredNoteOverflow = false;
        controlsDuringContention.clearQuick();
        deliveredSustain.fill(0);
    }
    const auto fadeLength = std::clamp(static_cast<int>(rate * 0.002), 1, 128);
    // The lock may become available after Mixer checked it. Keep the pending panic
    // until the timeline chase can accompany it on a playable block.
    // A suspended instrument can retain voices. Replay releases and pedal changes
    // through the same bounded queue as a callback-lock miss.
    if (!lock.isLocked() || delayMidiRecovery || instance->isSuspended())
    {
        skippedBlocks.fetch_add(1, std::memory_order_relaxed);
        if (!std::exchange(processingInterrupted, true))
        {
            fadeOutRemaining = hasProcessedOutput ? fadeLength : 0;
            fadeInRemaining = 0;
        }
        for (int i = 0; i < frames && fadeOutRemaining > 0; ++i)
        {
            const auto wet = static_cast<float>(fadeOutRemaining--) / fadeLength;
            left[i] = std::lerp(left[i], lastProcessedOutput[0], wet);
            right[i] = std::lerp(right[i], lastProcessedOutput[1], wet);
        }
        lastFallbackOutput = {left[frames - 1], right[frames - 1]};
        if (notes != nullptr && (retainsMissedControls || !deferredNoteOverflow))
            for (const auto event : *notes)
            {
                if (event.numBytes > 3) continue;
                const auto program = event.numBytes == 2 && (event.data[0] & 0xf0) == 0xc0;
                const auto control = event.numBytes == 3 && ((event.data[0] & 0xf0) == 0xb0 || (event.data[0] & 0xf0) == 0xe0);
                if (retainsMissedControls && (program || control))
                {
                    // A complete sample-zero record preserves order without repeatedly scanning the queue.
                    const auto& record = deferredControlRecord(program);
                    const auto size = controlsDuringContention.size();
                    if (static_cast<size_t>(size + record.midi.data.size()) <= deferredControlBufferBytes())
                    {
                        controlsDuringContention.addArray(record.midi.data);
                        std::copy_n(event.data, event.numBytes, controlsDuringContention.getRawDataPointer() + size + record.payloadOffset);
                    }
                }
                if (deferredNoteOverflow) continue;
                if (deferredNoteCount == notesDuringContention.size())
                {
                    deferredNoteCount = 0;
                    deferredNoteOverflow = true;
                    if (!retainsMissedControls) break;
                    continue;
                }
                auto& deferred = notesDuringContention[deferredNoteCount++];
                std::copy_n(event.data, event.numBytes, deferred.bytes.begin());
                deferred.size = event.numBytes;
            }
        return;
    }
    if (preparedRate != rate || !canProcess())
        return;
    if (appliedResetGeneration != pendingReset)
    {
        instance->reset();
        needsPanic = true;
        appliedResetGeneration = pendingReset;
    }

    if (touchArmed.load(std::memory_order_relaxed))
        touchClock.store(transportPlaying ? sample + frames : -1, std::memory_order_relaxed);
    const auto touching = touchIndex.load(std::memory_order_acquire);
    const auto local = timing.atTime((sample + 0.5) / rate);
    size_t values = 0;
    const juce::ScopeGuard restore{[&] {
        // Never let a second plug-in exception escape during stack unwinding.
        try
        {
            for (size_t i = 0; i < values; ++i)
                previousValues[i].control->setValue(previousValues[i].value);
        }
        catch (...) { quarantine(left, right, frames); }
        if (values != 0 && concurrentStateRead) automationEpoch.fetch_add(1, std::memory_order_release);
    }};
    const auto apply = [&](const juce::String& id, std::optional<float> automated, float offset) {
        const auto* parameter = findAutomationParameter(id);
        if (!parameter || values == previousValues.size()) return;
        const auto prior = parameter->control->getValue();
        // Touch replaces the read envelope during the gesture. Host offsets still act on that value.
        if (touching >= 0 && parameter->control->getParameterIndex() == touching)
            automated = touchValue.load(std::memory_order_relaxed);
        const auto value = studio::AutomationValueRange{0, 1, 0, parameter->steps}.compose(prior, automated, offset);
        if (value == prior) return;
        // An odd epoch brackets transient host overrides through restoration.
        if (values == 0 && concurrentStateRead)
        {
            automationEpoch.fetch_add(1, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
        }
        previousValues[values++] = {parameter->control, prior};
        parameter->control->setValue(value);
    };
    const auto active = [](const PluginAutomation& lane) { return lane.enabled && !lane.points.empty(); };
    for (const auto& lane : automation)
    {
        if (!active(lane)) continue;
        const auto item = std::lower_bound(macroOffsets.begin(), macroOffsets.end(), lane.id,
            [](const auto& mapping, const juce::String& id) { return *mapping.parameter < id; });
        const auto offset = item != macroOffsets.end() && *item->parameter == lane.id ? item->amount : 0.f;
        apply(lane.id, lane.valueAt((sample + 0.5) / rate), offset);
    }
    for (const auto& mapping : macroOffsets)
        if (mapping.amount != 0 && std::none_of(automation.begin(), automation.end(), [&](const PluginAutomation& lane) {
                return active(lane) && lane.id == *mapping.parameter;
            })) apply(*mapping.parameter, std::nullopt, mapping.amount);
    const auto beats = timing.quarterAtTime(sample / rate);
    position.setTimeInSamples(sample);
    position.setTimeInSeconds(sample / rate);
    position.setBpm(local.bpmAt(beats - local.quarter));
    position.setPpqPosition(beats);
    position.setPpqPositionOfLastBarStart(timing.quarterAtBar(std::floor(timing.barAtQuarter(beats) + 1.0e-9)));
    position.setTimeSignature(TimeSignature {local.meter.numerator, local.meter.denominator});
    position.setIsPlaying(transportPlaying);
    position.setIsLooping(loopPoints.hasValue());
    position.setLoopPoints(loopPoints);
    float* data[] {left, right, auxiliary[0].data(), auxiliary[1].data()};
    if (auxiliaryChannels != 0)
    {
        if (frames > blockSize) return;
        if (!sideLeft || !sideRight)
            for (int channel = 0; channel < auxiliaryChannels; ++channel)
                juce::FloatVectorOperations::clear(auxiliary[static_cast<size_t>(channel)].data(), frames);
        else if (auxiliaryChannels == 1)
            for (int i = 0; i < frames; ++i) auxiliary[0][static_cast<size_t>(i)] = 0.5f * (sideLeft[i] + sideRight[i]);
        else
        {
            juce::FloatVectorOperations::copy(auxiliary[0].data(), sideLeft, frames);
            juce::FloatVectorOperations::copy(auxiliary[1].data(), sideRight, frames);
        }
    }
    juce::AudioBuffer<float> audio(data, 2 + auxiliaryChannels, frames);
    midi.clear();
    const auto addPedalControl = [&](int controller, int value) {
        if (orderedPedalboardControl)
        {
            const auto bytes = studio::GuitarPedalboard::orderedControlMessage(controller, value);
            midi.addEvent(bytes.data(), static_cast<int>(bytes.size()), 0);
        }
        else
            midi.addEvent(juce::MidiMessage::controllerEvent(1, controller, value), 0);
    };
    const auto expression = pedalboardExpression.exchange(-1, std::memory_order_relaxed);
    if (expression >= 0)
        addPedalControl(studio::GuitarPedalboard::expressionController, expression);
    bool hasCommand = false;
    {
        // JUCE translates VST3 CCs into controller parameter queues. Keep older plug-ins on one command per block.
        const auto pending = pedalboardCommandQueue.read(orderedPedalboardControl ? static_cast<int>(pedalboardCommands.size()) : 1);
        hasCommand = pending.blockSize1 != 0;
        pending.forEach([&](int index) {
            const auto command = pedalboardCommands[static_cast<size_t>(index)];
            addPedalControl(command >> 8, command & 127);
        });
    }
    const auto lostNotes = notes != nullptr && std::exchange(deferredNoteOverflow, false);
    const auto panic = notes != nullptr && (std::exchange(needsPanic, false) || lostNotes);
    const auto processMidi = [&](juce::MidiBuffer& input) {
        if (retainsMissedControls)
            for (const auto event : input)
                if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0xb0)
                {
                    auto& sustain = deliveredSustain[event.data[0] & 0xf];
                    if (event.data[1] == 64) sustain = event.data[2];
                    if (event.data[1] == 121) sustain = 0;
                }
        if (helixInstrument && transportPlaying && !input.isEmpty() && !timing.changes.empty() &&
            (local.slope != 0 || timing.nextChange(sample / rate) < (sample + frames) / rate))
            return studio::processTempoSyncedNotes(*instance, audio, input, helixNotes, position, timing, sample, rate);
        if (const int channels = instrumentOutputs.getNumChannels(); channels > 2)
        {
            // Reuse the prepared storage for partial blocks. The track receives
            // the main stereo pair only, without summing unassigned drum buses.
            if (frames > blockSize) return;
            instrumentOutputs.setSize(channels, frames, false, false, true);
            instrumentOutputs.clear();
            instance->processBlock(instrumentOutputs, input);
            for (int ch = 0; ch < 2; ++ch)
                audio.copyFrom(ch, 0, instrumentOutputs, ch, 0, frames);
            return;
        }
        instance->processBlock(audio, input);
    };
    if (notes != nullptr && (panic || deferredNoteCount != 0 || expression >= 0 || hasCommand))
    {
        if (panic)
            for (int channel = 1; channel <= 16; ++channel)
            {
                midi.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), 0);
                midi.addEvent(juce::MidiMessage::allSoundOff(channel), 0);
                midi.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
            }
        if (lostNotes)
            for (int channel = 1; channel <= 16; ++channel)
                if (const auto value = deliveredSustain[static_cast<size_t>(channel - 1)]; value != 0)
                    midi.addEvent(juce::MidiMessage::controllerEvent(channel, 64, value), 0);
        for (size_t i = 0; i < deferredNoteCount; ++i)
            midi.addEvent(notesDuringContention[i].bytes.data(), notesDuringContention[i].size, 0);
        deferredNoteCount = 0;
        if (lostNotes)
            midi.data.addArray(controlsDuringContention);
        controlsDuringContention.clearQuick();
        if (notes->getFirstEventTime() >= 0 && notes->getLastEventTime() < frames)
        {
            if (useMidiBufferAsScratch)
            {
                // The Mixer discards instrument MIDI output and preallocates room for the sample-zero prefix.
                notes->data.insertArray(0, midi.data.begin(), midi.data.size());
                processMidi(*notes);
            }
            else
            {
                midi.data.addArray(notes->data);
                processMidi(midi);
            }
        }
        else
        {
            midi.addEvents(*notes, 0, frames, 0);
            processMidi(midi);
        }
    }
    else
        processMidi(notes != nullptr ? *notes : midi);
    // Validate before any fades, cached fallback samples or downstream sends.
    for (int i = 0; i < frames; ++i)
        if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
        {
            std::fill_n(left, frames, 0.f);
            std::fill_n(right, frames, 0.f);
            invalidAudio.store(true, std::memory_order_relaxed);
            requestReset();
            break;
        }
    // VST3s can receive the parameter from the host in processBlock after the UI has already polled the tail.
    if (!builtIn)
    {
        const auto currentGeneration = generation.load(std::memory_order_relaxed);
        if (std::exchange(lastProcessedGeneration, currentGeneration) != currentGeneration)
            tailPending.store(true, std::memory_order_relaxed);
    }
    if (std::exchange(processingInterrupted, false)) fadeInRemaining = fadeLength;
    for (int i = 0; i < frames && fadeInRemaining > 0; ++i)
    {
        const auto wet = 1.0f - static_cast<float>(--fadeInRemaining) / fadeLength;
        left[i] = std::lerp(lastFallbackOutput[0], left[i], wet);
        right[i] = std::lerp(lastFallbackOutput[1], right[i], wet);
    }
    lastProcessedOutput = {left[frames - 1], right[frames - 1]};
    hasProcessedOutput = true;
}
catch (...)
{
    quarantine(left, right, frames);
}

std::vector<PluginRuntime::Parameter> PluginRuntime::automatableParameters() const
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    std::vector<Parameter> result;
    result.reserve(parameters.size());
    for (const auto& parameter : parameters)
        result.push_back({parameter.id, parameter.name.isNotEmpty() ? parameter.name : parameter.id, parameter.control->getValue()});
    return result;
}

std::vector<PluginRuntime::ParameterDetails> PluginRuntime::describeParameters(size_t limit) const
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    std::vector<ParameterDetails> result;
    const auto count = std::min(parameters.size(), limit);
    result.reserve(count);
    // Automation lookup stays sorted by ID. The compact stock limiter follows
    // the native editor's parameter order so resizing preserves traversal.
    if (builtIn && count == 2 && parameters.size() == 2 &&
        parameters[0].id == "release" && parameters[1].id == "threshold")
    {
        result.push_back(describeParameter(parameters[1]));
        result.push_back(describeParameter(parameters[0]));
    }
    else
        for (size_t i = 0; i < count; ++i) result.push_back(describeParameter(parameters[i]));
    return result;
}

const PluginRuntime::RuntimeParameter* PluginRuntime::findAutomationParameter(const juce::String& id) const
{
    const auto& canonical = helixInstrument ? helixProjectParameterId(id) : id;
    const auto found = std::lower_bound(parameters.begin(), parameters.end(), canonical,
        [](const auto& field, const auto& key) { return field.id < key; });
    return found != parameters.end() && found->id == canonical ? &*found : nullptr;
}

bool PluginRuntime::hasAutomationParameter(const juce::String& id) const
{
    return findAutomationParameter(id) != nullptr;
}

std::optional<PluginRuntime::ParameterDetails> PluginRuntime::describeAutomationParameter(const juce::String& id) const
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    if (const auto* parameter = findAutomationParameter(id)) return describeParameter(*parameter);
    return {};
}

PluginRuntime::ParameterDetails PluginRuntime::describeParameter(const RuntimeParameter& parameter)
{
    const auto* control = parameter.control;
    const auto value = control->getValue();
    return {{parameter.id, parameter.name.isNotEmpty() ? parameter.name : parameter.id, value},
            control->getText(value, 48).substring(0, 48), control->getLabel().substring(0, 24),
            control->getDefaultValue(), parameter.steps};
}

bool PluginRuntime::isReferenceMonitor() const
{
    return dynamic_cast<const studio::ReferenceEffect*>(instance.get()) != nullptr;
}

std::optional<bool> PluginRuntime::referenceListening() const
{
    if (const auto* reference = dynamic_cast<const studio::ReferenceEffect*>(instance.get()))
    {
        const auto state = reference->monitorState();
        if (state.loaded) return state.listening;
    }
    return std::nullopt;
}

void PluginRuntime::processReferenceMonitor(float* left, float* right, int frames, double outputRate, bool allowReference)
{
    const juce::ScopedTryLock lock(instance->getCallbackLock());
    if (!lock.isLocked()) return;
    if (auto* reference = dynamic_cast<studio::ReferenceEffect*>(instance.get()))
    {
        const auto generation = resetGeneration.load(std::memory_order_relaxed);
        if (appliedResetGeneration != generation)
        {
            reference->reset();
            appliedResetGeneration = generation;
        }
        reference->processMonitor(left, right, frames, outputRate, allowReference);
    }
}

bool PluginRuntime::setPatchParameter(const juce::String& idOrName, float normalized)
{
    if (!std::isfinite(normalized) || normalized < 0.f || normalized > 1.f) return false;
    const juce::ScopedLock lock(instance->getCallbackLock());
    const auto* found = findAutomationParameter(idOrName);
    if (!found)
    {
        const auto nameMatches = [&](const auto& parameter) { return parameter.name.equalsIgnoreCase(idOrName); };
        const auto match = std::find_if(parameters.begin(), parameters.end(), nameMatches);
        if (match == parameters.end() || std::find_if(std::next(match), parameters.end(), nameMatches) != parameters.end()) return false;
        found = &*match;
    }
    if (found->steps > 1) normalized = std::round(normalized * (found->steps - 1)) / (found->steps - 1);
    found->control->setValueNotifyingHost(normalized);
    return true;
}

void PluginRuntime::audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index)
{
    touchedParameter.store(index, std::memory_order_relaxed);
    beginTouchWrite(index);
}

std::optional<PluginRuntime::Parameter> PluginRuntime::takeParameterTouch()
{
    const auto index = touchedParameter.exchange(-1, std::memory_order_relaxed);
    if (index < 0) return {};
    const juce::ScopedLock lock(instance->getCallbackLock());
    const auto parameter = std::find_if(parameters.begin(), parameters.end(),
        [&](const auto& entry) { return entry.control->getParameterIndex() == index; });
    if (parameter == parameters.end()) return {};
    return Parameter{parameter->id, parameter->name.isNotEmpty() ? parameter->name : parameter->id, parameter->control->getValue()};
}

void PluginRuntime::rememberCabinetResponse(const juce::MemoryBlock& saved)
{
    if (!cabinetLoader) return;
    response.reset();
    if (saved.isEmpty() || saved.getSize() > maxPresetBytes) return;
    juce::MemoryBlock component;
    if (const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize())))
    {
        const auto* child = xml->getChildByName("IComponent");
        if (!child) return;
        const auto encoded = child->getAllSubText();
        // JUCE's base64 envelope begins with a decimal allocation length.
        const auto size = encoded.upToFirstOccurrenceOf(".", false, false);
        if (size.isEmpty() || size.length() > 7 || !size.containsOnly("0123456789") ||
            size.getIntValue() > static_cast<int>(maxPresetBytes) || !component.fromBase64Encoding(encoded)) return;
    }
    // Older projects store the unwrapped CabinetIR v1 payload. VST3 can append
    // private host metadata after the two channels of sample data.
    juce::MemoryInputStream data(component.isEmpty() ? saved : component, false);
    if (data.readInt() != 1 || !data.setPosition(sizeof(juce::int32) + 2 * sizeof(float))) return;
    auto preview = std::make_shared<CabinetResponse>();
    preview->name = data.readString().substring(0, 180);
    if (data.getNumBytesRemaining() < 16) return;
    const auto rate = data.readDouble();
    const auto channels = data.readInt(), frames = data.readInt();
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || channels < 1 || channels > 2 ||
        frames <= 0 || frames > juce::roundToInt(rate * studio::CabinetIR::maxSeconds) ||
        data.getNumBytesRemaining() < static_cast<int64_t>(channels) * frames * 4) return;
    for (int side = 0; side < channels; ++side)
        for (int frame = 0; frame < frames; ++frame)
        {
            const auto sample = std::abs(data.readFloat());
            if (!std::isfinite(sample) || sample > 16) return;
            auto& peak = preview->peaks[static_cast<size_t>(frame) * preview->peaks.size() / frames];
            peak = std::max(peak, sample);
        }
    if (*std::max_element(preview->peaks.begin(), preview->peaks.end()) > 1.e-7f)
        response = std::move(preview);
}

PluginRuntime::ProjectState PluginRuntime::captureProjectState(bool includePreset) const
{
    ProjectState result;
    if (concurrentStateRead)
    {
        // Read fresh state without excluding audio. If automation overlaps the
        // read, discard the temporary values and take one synchronized snapshot.
        const auto epoch = automationEpoch.load(std::memory_order_acquire);
        if ((epoch & 1u) == 0)
        {
            result.changes = changes();
            instance->getStateInformation(result.state);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (epoch == automationEpoch.load(std::memory_order_relaxed) && result.changes == changes()) return result;
            result.state.reset();
        }
    }
    CapturedParameters values;
    {
        const juce::ScopedLock lock(instance->getCallbackLock());
        result.changes = changes();
        values = captureVst3Parameters();
        instance->getStateInformation(result.state);
        if (includePreset && !builtIn)
        {
            Vst3PresetAccess preset;
            instance->getExtensions(preset);
            result.preset = std::move(preset.captured);
        }
    }
    if (auto parametersAtCapture = encodeVst3Parameters(values))
    {
        if (!result.preset.isEmpty()) writePresetParameters(result.preset, *parametersAtCapture);
        if (const auto xml = juce::AudioProcessor::getXmlFromBinary(result.state.getData(), static_cast<int>(result.state.getSize()));
            xml && xml->hasTagName("VST3PluginState"))
        {
            xml->addChildElement(parametersAtCapture.release());
            juce::AudioProcessor::copyXmlToBinary(*xml, result.state);
        }
    }
    return result;
}

juce::MemoryBlock PluginRuntime::captureState() const
{
    return captureProjectState(false).state;
}

void PluginRuntime::restorePreviewState(const juce::MemoryBlock& state, uint64_t previousChanges)
{
    const juce::ScopedLock lock(instance->getCallbackLock());
    if (captureState() != state)
    {
        instance->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        if (preservesVst3Parameters)
            if (const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize())))
                restoreVst3Parameters(xml->getChildByName(parameterSnapshotTag));
    }
    generation.store(previousChanges, std::memory_order_relaxed);
}

juce::MemoryBlock PluginRuntime::captureVst3Preset() const
{
    if (builtIn) return {};
    Vst3PresetAccess preset;
    CapturedParameters values;
    {
        const juce::ScopedLock lock(instance->getCallbackLock());
        values = captureVst3Parameters();
        instance->getExtensions(preset);
    }
    if (const auto snapshot = encodeVst3Parameters(values)) writePresetParameters(preset.captured, *snapshot);
    return std::move(preset.captured);
}

PluginRuntime::CapturedParameters PluginRuntime::captureVst3Parameters() const
{
    if (!preservesVst3Parameters || parameters.empty()) return {};
    CapturedParameters values;
    values.reserve(parameters.size());
    for (const auto& parameter : parameters) values.emplace_back(parameter.id, parameter.control->getValue());
    return values;
}

std::unique_ptr<juce::XmlElement> PluginRuntime::encodeVst3Parameters(const CapturedParameters& values)
{
    if (values.empty()) return {};
    // The plug-in's opaque state can lag behind current host parameter values.
    auto snapshot = std::make_unique<juce::XmlElement>(parameterSnapshotTag);
    for (const auto& [id, value] : values)
    {
        if (!std::isfinite(value) || value < 0 || value > 1) continue;
        auto* entry = snapshot->createNewChildElement("Parameter");
        entry->setAttribute("id", id);
        entry->setAttribute("value", juce::String(value, 17));
    }
    return snapshot;
}

void PluginRuntime::restoreVst3Parameters(const juce::XmlElement* snapshot)
{
    if (!preservesVst3Parameters || !snapshot || !snapshot->hasTagName(parameterSnapshotTag)) return;
    for (const auto* entry : snapshot->getChildIterator())
    {
        if (!entry->hasTagName("Parameter")) continue;
        const auto* found = findAutomationParameter(entry->getStringAttribute("id"));
        if (!found) continue;
        const auto text = entry->getStringAttribute("value");
        if (text.isEmpty() || text.length() > 19 || !text.containsOnly("0123456789.") ||
            text.indexOfChar('.') != text.lastIndexOfChar('.') || text == ".") continue;
        const auto value = text.getDoubleValue();
        if (value < 0 || value > 1) continue;
        found->control->setValueNotifyingHost(static_cast<float>(value));
    }
}

juce::String PluginRuntime::presetClassId(const juce::MemoryBlock& preset)
{
    constexpr auto idLength = 32;
    if (preset.getSize() < 48 || std::memcmp(preset.getData(), "VST3", 4) != 0)
        return {};
    const auto* id = static_cast<const char*>(preset.getData()) + 8;
    const auto text = juce::String::fromUTF8(id, idLength);
    return text.length() == idLength && text.containsOnly("0123456789abcdefABCDEF") ? text.toUpperCase() : juce::String{};
}

uint64_t PluginRuntime::changes() const { return generation.load(std::memory_order_relaxed); }
bool PluginRuntime::queuePedalboardExpression(float normalized)
{
    if (!pedalboard || !instance->acceptsMidi() || !std::isfinite(normalized)) return false;
    pedalboardExpression.store(juce::roundToInt(127 * std::clamp(normalized, 0.0f, 1.0f)), std::memory_order_relaxed);
    return true;
}

bool PluginRuntime::queuePedalboardCommand(int controller, int value)
{
    if (!pedalboard || !instance->acceptsMidi() || !juce::isPositiveAndBelow(controller, 128) ||
        !juce::isPositiveAndBelow(value, 128)) return false;
    const auto slot = pedalboardCommandQueue.write(1);
    if (slot.blockSize1 == 0) return false;
    pedalboardCommands[static_cast<size_t>(slot.startIndex1)] = controller << 8 | value;
    return true;
}

bool PluginRuntime::toggleEchoChamberFreeze()
{
    if (!echoChamber) return false;
    const auto id = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("motion", false));
    const auto motion = std::find_if(parameters.begin(), parameters.end(), [&](const auto& parameter) {
        return parameter.id == id || (parameter.name == "Room motion" && parameter.steps == 3);
    });
    if (motion == parameters.end()) return false;
    auto& control = *motion->control;
    control.beginChangeGesture();
    control.setValueNotifyingHost(control.getValue() > 0.75f ? 0.5f : 1.0f);
    control.endChangeGesture();
    return true;
}
bool PluginRuntime::toggleLiveLoop()
{
    if (auto* loop = dynamic_cast<studio::LiveLoopEffect*>(instance.get()))
    {
        loop->toggleCapture();
        return true;
    }
    return false;
}
double PluginRuntime::reflectionTailBound() const
{
    if (reflectionTail == ReflectionTail::fixed)
        return tail.load(std::memory_order_relaxed);
    const auto seconds = instance->getTailLengthSeconds();
    return std::isfinite(seconds) ? std::clamp(seconds, 0.0, 240.0) : 240.0;
}

double PluginRuntime::scaleReflectionTail(double bound, double tempo)
{
    if (bound <= 0 || tempo <= 0) return bound;
    // The VST3 declares its tempo-dependent bound at 30 BPM.
    return std::max(0.0, bound - 0.05) * 30 / std::clamp(tempo, 30.0, 400.0) + 0.05;
}

double PluginRuntime::reflectionTailSeconds(const TempoMap& timing, double begin, double inputTail) const
{
    const auto bound = reflectionTailBound();
    if (reflectionTail == ReflectionTail::fixed || bound <= 0) return bound;
    return scaleReflectionTail(bound, timing.minimumBpm(begin, begin + inputTail + bound));
}

double PluginRuntime::tailSeconds(double tempo) const
{
    if (legacyDelayTail)
        return tail.load(std::memory_order_relaxed) > 0 ? 200.0 : 0.0;
    if (reflectionTail == ReflectionTail::fixed) return reflectionTailBound();
    if (reflectionTail == ReflectionTail::tempoScaled) return scaleReflectionTail(reflectionTailBound(), tempo);
    if (pedalboard || (builtIn && (dynamic_cast<const studio::MixingEffect*>(instance.get()) ||
                    dynamic_cast<const studio::GuitarPedalboard*>(instance.get()) ||
                    dynamic_cast<const studio::BloomReverb*>(instance.get()) ||
                    dynamic_cast<const studio::StockInstrument*>(instance.get()) ||
                    dynamic_cast<const studio::ProgramBank*>(instance.get()) ||
                    dynamic_cast<const studio::ModularSynth*>(instance.get()))))
        return instance->getTailLengthSeconds();
    if (builtIn && tempo > 0)
        if (const auto* creative = dynamic_cast<const studio::CreativeEffect*>(instance.get()); creative && creative->isTempoDelay())
            return creative->tailAtTempo(tempo);
    return tail.load(std::memory_order_relaxed);
}

double PluginRuntime::tempoDelayTailSeconds(std::span<const PluginAutomation> automation, bool realtime) const
{
    const auto base = tailSeconds();
    if (automation.empty()) return base;
    bool tailIsAutomated = false;
    const auto limits = [&](size_t index) {
        const auto& id = tempoDelayParameterIds[index];
        const auto lane = std::find_if(automation.begin(), automation.end(), [&](const auto& candidate) {
            return candidate.enabled && !candidate.points.empty() && candidate.id == id;
        });
        if (lane != automation.end())
        {
            tailIsAutomated = true;
            // Bound the callback's work for dense envelopes. Offline exports use their actual extrema.
            if (realtime && lane->points.size() > 64) return std::pair{0.0f, 1.0f};
            const auto [low, high] = std::minmax_element(lane->points.begin(), lane->points.end(),
                [](const auto& a, const auto& b) { return a.value < b.value; });
            return std::pair{low->value, high->value};
        }
        const auto* parameter = tempoDelayControls[index];
        if (!parameter) return std::pair{0.0f, 1.0f};
        const auto value = parameter->getValue();
        return std::pair{value, value};
    };
    const auto wet = limits(wetMix).second;
    const auto division = limits(syncDivision);
    const auto freeTime = limits(freeTimeMs).second;
    const auto feedback = limits(repeatFeedback).second;
    if (!tailIsAutomated || wet <= 0) return base;

    using Effect = studio::CreativeEffect;
    constexpr auto lastDivision = static_cast<int>(Effect::delayDivisions.size()) - 1;
    const juce::NormalisableRange<float> timeRange{Effect::minDelayMs, Effect::maxDelayMs, 1, Effect::delaySkew};
    const auto low = juce::roundToInt(std::clamp(division.first, 0.0f, 1.0f) * lastDivision);
    const auto high = juce::roundToInt(std::clamp(division.second, 0.0f, 1.0f) * lastDivision);
    const auto timeMs = timeRange.snapToLegalValue(timeRange.convertFrom0to1(freeTime));
    double spacing = 0;
    for (int mode = low; mode <= high; ++mode)
        spacing = std::max(spacing, Effect::delaySpacing(static_cast<size_t>(mode), timeMs, 30.0));
    return std::max(base, Effect::delayDecay(spacing, std::round(feedback * Effect::maxFeedbackPercent) / 100.0));
}
int PluginRuntime::latencySamples() const { return latency.load(std::memory_order_relaxed); }
bool PluginRuntime::canProcess() const { return latencySamples() <= maxChainLatency; }

int PluginRuntime::chainLatency(const Track& track)
{
    const auto delay = [](const std::shared_ptr<PluginRuntime>& runtime) {
        return runtime ? std::min(runtime->latencySamples(), maxChainLatency + 1) : 0;
    };
    auto samples = track.instrument && !track.instrument->bypassed ? delay(track.instrument->live) : 0;
    for (const auto& slot : track.plugins)
        if (!slot.bypassed && slot.live)
            samples += delay(slot.live);
    return samples;
}

void PluginRuntime::EditorDeleter::operator()(juce::AudioProcessorEditor* editor) const noexcept
{
    editor->getAudioProcessor()->editorBeingDeleted(editor);
    delete editor;
}

void PluginRuntime::supplyEditorTempo(double bpm)
{
    const auto plugin = description();
    if (!isSoundMeadow(plugin) ||
        plugin.version.compareNatural("1.0.4") < 0 || !std::isfinite(bpm)) return;
    const juce::ScopedLock lock(instance->getCallbackLock());
    position.setBpm(bpm);
    juce::AudioBuffer<float> context(std::max(instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()), 0);
    juce::MidiBuffer events;
    instance->processBlock(context, events);
}

PluginRuntime::EditorPtr PluginRuntime::createEditor(juce::String* error) try
{
    if (auto* editor = instance->getActiveEditor())
    {
        if (auto* parent = editor->getTopLevelComponent())
            parent->toFront(true);
        return {};
    }
    if (instance->hasEditor())
    {
        if (auto editor = EditorPtr(instance->createEditorIfNeeded()))
        {
            if (builtIn)
            {
                const auto details = description();
                studio::addPluginAbout(*editor, {details.name, juce::JUCEApplication::getInstance()->getApplicationVersion(),
                                                  "uDAW", studio::tr("Built-in"), details.isInstrument});
            }
            return editor;
        }
        if (error) *error = studio::tr("Could not open the plug-in editor.");
        return {};
    }
    return EditorPtr(new juce::GenericAudioProcessorEditor(*instance));
}
catch (...)
{
    if (error) *error = studio::tr("Could not open the plug-in editor.");
    return {};
}

juce::Optional<juce::AudioPlayHead::PositionInfo> PluginRuntime::getPosition() const { return position; }
void PluginRuntime::audioProcessorParameterChanged(juce::AudioProcessor* processor, int index, float value)
{
    if (writeTouchValue(index, value)) return;
    if (builtIn)
        tail.store(processor->getTailLengthSeconds(), std::memory_order_relaxed);
    else
        tailPending.store(true, std::memory_order_relaxed);
    generation.fetch_add(1, std::memory_order_relaxed);
}

void PluginRuntime::audioProcessorChanged(juce::AudioProcessor* processor, const ChangeDetails& details)
{
    if (details.latencyChanged)
        latency.store(std::max(0, processor->getLatencySamples()), std::memory_order_relaxed);
    if (builtIn && details.nonParameterStateChanged)
        tail.store(processor->getTailLengthSeconds(), std::memory_order_relaxed);
    else if (details.nonParameterStateChanged || details.programChanged)
        tailPending.store(true, std::memory_order_relaxed);
    if (details.latencyChanged || details.nonParameterStateChanged || details.programChanged)
        generation.fetch_add(1, std::memory_order_relaxed);
}
