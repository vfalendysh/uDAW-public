#include "TimelineControls.h"
#include "SoundLibrary.h"
#include "LibraryHandoff.h"
#include "AudioFileFormats.h"
#include "FactoryTrackPatches.h"
#include "MultisamplePatch.h"
#include "VocalChopPatch.h"
#include "GuitarPatches.h"
#include "PluginHost.h"
#include "../Inserts/BuiltIn/ModularSynth.h"
#include "../Inserts/BuiltIn/StockInstruments.h"
#include "../Shared/Ui/UiLanguage.h"
#include <regex>
#include <set>

namespace studio
{
LibraryPreferences LibraryPreferences::read(const juce::File& file)
{
    LibraryPreferences prefs;
    if (!file.existsAsFile() || file.getSize() > 2 * 1024 * 1024) return prefs;
    const auto parsed = juce::JSON::parse(file);
    const auto* data = parsed.getDynamicObject();
    if (!data) return prefs;
    const auto entries = [&](const char* key, juce::StringArray& strings, int maximum) {
        if (const auto* items = data->getProperty(key).getArray())
            for (const auto& item : *items)
            {
                if (strings.size() >= maximum) break;
                if (item.isString() && item.toString().length() <= 2048) strings.addIfNotAlreadyThere(item.toString());
            }
    };
    entries("folders", prefs.folders, 64);
    entries("favourites", prefs.favourites, 4096);
    return prefs;
}

bool LibraryPreferences::write(const juce::File& file) const
{
    if (!file.getParentDirectory().createDirectory().wasOk()) return false;
    juce::var data(new juce::DynamicObject);
    const auto encode = [](const juce::StringArray& strings) {
        juce::Array<juce::var> result;
        for (const auto& value : strings) result.add(value);
        return juce::var(result);
    };
    data.getDynamicObject()->setProperty("folders", encode(folders));
    data.getDynamicObject()->setProperty("favourites", encode(favourites));
    juce::TemporaryFile temporary(file);
    return temporary.getFile().replaceWithText(juce::JSON::toString(data)) && temporary.overwriteTargetFileWithTemporary();
}

std::vector<LibrarySound> scanLoopLibrary(const juce::StringArray& folders)
{
    // Native audition tempos in the stable RhythmStyles::library order.
    constexpr std::array tempos {
        104, 118, 108, 82, 136,             // Original five styles
        116, 128, 176, 118, 144, 160, 96,   // Classic Rock through Grunge
        120, 136, 76, 114, 132,             // Pop
        124, 92, 84, 108, 112, 120, 116,    // Funk and soul
        112, 104, 66, 152, 104, 112,        // Blues and country
        116, 184, 152, 68, 116,             // Jazz
        76, 92, 156, 70, 100,               // Reggae and ska
        124, 104, 104, 112, 108, 108,       // Bossa Nova through Afro-Cuban 6/8
        90, 76, 140, 142, 84,               // Hip-hop and R&B
        124, 132, 132, 172, 128, 80,        // Electronic
        88, 110, 112                       // Waltz, Five-Beat and Seven-Beat Groove
    };
    static_assert(tempos.size() == RhythmStyles::library.size());
    std::vector<LibrarySound> found;
    for (auto kind : {LibrarySound::Kind::audio, LibrarySound::Kind::midi})
        for (int style = 0; style < RhythmStyles::count; ++style)
            found.push_back({kind, juce::String(RhythmStyles::at(style).name) + " Drums",
                "Studio Drums", {}, {}, style, tempos[static_cast<size_t>(style)]});

    static const std::regex speed(R"((?:^|[^0-9])([0-9]{2,3})[ _-]*bpm(?:[^A-Za-z]|$))", std::regex::icase);
    static const std::regex musicalKey(R"((?:^|[^A-Za-z0-9])([A-Ga-g](?:#|b)?m?)(?:[^A-Za-z0-9]|$))");
    std::set<juce::String> seen;
    int inspected = 0;
    for (const auto& folder : folders)
    {
        if (!juce::File::isAbsolutePath(folder) || inspected >= 40000 || found.size() >= 8000) continue;
        const juce::File root(folder);
        if (!root.isDirectory()) continue;
        for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", juce::File::findFiles,
                                                               juce::File::FollowSymlinks::no))
        {
            if (++inspected > 40000 || found.size() >= 8000) break;
            const auto file = entry.getFile();
            const bool midi = file.hasFileExtension("mid;midi");
            if ((!midi && !AudioFileFormats::canImport(file)) || !seen.insert(file.getFullPathName().toLowerCase()).second)
                continue;
            LibrarySound sound {midi ? LibrarySound::Kind::midi : LibrarySound::Kind::audio,
                file.getFileNameWithoutExtension(), root.getFileName(), {}, file};
            const auto filename = sound.name.toStdString();
            std::smatch match;
            if (std::regex_search(filename, match, speed))
            {
                const auto value = juce::String(match[1].str()).getIntValue();
                if (value >= 30 && value <= 300) sound.bpm = value;
            }
            sound.taggedKey = taggedLibraryKey(sound.name);
            if (sound.taggedKey)
            {
                sound.key = libraryKeyName(*sound.taggedKey).upToFirstOccurrenceOf(" ", false, false);
                if (sound.taggedKey->scale == 1) sound.key += "m";
            }
            else if (std::regex_search(filename, match, musicalKey))
            {
                sound.key = juce::String(match[1].str());
                sound.key = sound.key.substring(0, 1).toUpperCase() + sound.key.substring(1);
            }
            found.push_back(std::move(sound));
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const LibrarySound& a, const LibrarySound& b) {
        return a.builtIn() == b.builtIn() ? a.name.compareNatural(b.name) < 0 : a.builtIn();
    });
    return found;
}

namespace
{
Track builtInTrackPatch(int preset)
{
    Track result;
    result.isMidi = preset < 10;
    if (preset >= 0 && preset < static_cast<int>(SynthSettings::presets.size()))
    {
        result.name = SynthSettings::presets[static_cast<size_t>(preset)];
        result.synth = SynthSettings::preset(preset);
        result.badge = TrackBadge::synth;
    }
    else if (preset == 6 || preset == 7)
    {
        result.drumKit = preset == 7;
        result.name = result.drumKit ? "Studio Drum Kit" : "Studio Keys";
        result.badge = result.drumKit ? TrackBadge::drums : TrackBadge::piano;
    }
    else
    {
        result.name = preset == 11 ? "Vocal Space" : "Vocal Presence";
        result.badge = TrackBadge::microphone;
        result.mix.eq = preset == 11 ? 0.8f : 2.8f;
        result.mix.compression = preset == 11 ? 0.34f : 0.58f;
        result.mix.reverb = preset == 11 ? 0.42f : 0.13f;
    }
    return result;
}

TrackPatchType savedPatchType(const juce::DynamicObject& manifest, const juce::DynamicObject& track)
{
    const auto& mixOnly = manifest.getProperty("patchMixOnly");
    if (mixOnly.isBool() && static_cast<bool>(mixOnly)) return TrackPatchType::mixAndFx;
    if (!track.hasProperty("midiInput")) return TrackPatchType::audio;
    if (track.hasProperty("synth")) return TrackPatchType::synth;
    if (track.hasProperty("sampler")) return TrackPatchType::sampler;
    if (const auto* drums = track.getProperty("drummer").getDynamicObject(); drums && static_cast<bool>(drums->getProperty("kit")))
        return TrackPatchType::drums;
    if (const auto* instrument = track.getProperty("instrument").getDynamicObject())
        if (const auto xml = juce::parseXML(instrument->getProperty("description").toString()))
        {
            juce::PluginDescription plugin;
            if (plugin.loadFromXml(*xml) && (plugin.fileOrIdentifier == ModularSynth::identifier ||
                                             plugin.fileOrIdentifier == StockInstrument::ids[1]))
                return TrackPatchType::synth;
        }
    return TrackPatchType::midi;
}

void appendSavedPatches(std::vector<TrackPatchEntry>& found, const juce::File& folder, const juce::String& group,
                        const juce::Array<juce::PluginDescription>* enabled)
{
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*.udawpatch", juce::File::findFiles, juce::File::FollowSymlinks::no))
    {
        const auto file = entry.getFile();
        if (found.size() >= 2048) break;
        if (file.getSize() > 16 * 1024 * 1024) continue;
        const auto manifest = juce::JSON::parse(file);
        const auto* data = manifest.getDynamicObject();
        const auto* tracks = data ? data->getProperty("tracks").getArray() : nullptr;
        const auto* track = tracks && tracks->size() == 1 ? tracks->getReference(0).getDynamicObject() : nullptr;
        if (!track) continue;
        if (enabled)
        {
            const auto available = [&](const juce::var& item, bool instrument) {
                const auto* plugin = item.getDynamicObject();
                return plugin && PluginRuntime::patchPluginAvailable(plugin->getProperty("description").toString(),
                    plugin->getProperty("vst3ClassId").toString(), instrument, *enabled);
            };
            if (track->hasProperty("instrument") && !available(track->getProperty("instrument"), true)) continue;
            if (const auto* plugins = track->getProperty("plugins").getArray(); plugins &&
                !std::all_of(plugins->begin(), plugins->end(), [&](const auto& item) { return available(item, false); }))
                continue;
        }
        found.push_back({track->getProperty("name").toString(), group, {}, file, savedPatchType(*data, *track)});
    }
}
}

Track buildFactoryTrackPatch(int preset)
{
    if (preset == 12) return buildMultisamplePatch();
    if (preset == 13) return buildVocalChopPatch();
    if (preset >= studioTrackPatchBase) return buildStudioTrackPatch(preset);
    return preset >= guitarPatchPresetBase ? builtInGuitarPatch(preset, false) : builtInTrackPatch(preset);
}

bool trackPatchPluginsAvailable(const Track& patch, const juce::Array<juce::PluginDescription>& enabled)
{
    const auto available = [&](const PluginSlot& slot, bool instrument) {
        return PluginRuntime::patchPluginAvailable(slot.description, slot.vst3ClassId, instrument, enabled);
    };
    return (!patch.instrument || available(*patch.instrument, true)) &&
           std::all_of(patch.plugins.begin(), patch.plugins.end(), [&](const auto& slot) { return available(slot, false); });
}

std::vector<TrackPatchEntry> scanTrackPatches(const juce::File& folder, const juce::File& previous,
                                            const juce::Array<juce::PluginDescription>* enabled)
{
    std::vector<TrackPatchEntry> found;
    for (const auto preset : {0, 1, 2, 3, 4, 5, 6, 7, 10, 11})
    {
        const auto patch = builtInTrackPatch(preset);
        if (enabled && !trackPatchPluginsAvailable(patch, *enabled)) continue;
        const auto type = patch.synth ? TrackPatchType::synth : patch.drumKit ? TrackPatchType::drums
                          : patch.isMidi ? TrackPatchType::midi : TrackPatchType::audio;
        const auto group = preset >= 10 ? "Vocal"
                         : patch.drumKit ? "Drums" : patch.synth ? "Synth" : "Keys";
        found.push_back({tr(patch.name), tr(group), {}, {}, type, preset});
    }
    // Keep sample generation out of catalog scans. Build the bank on first use.
    if (!enabled || trackPatchPluginsAvailable(buildMultisamplePatch(), *enabled))
        found.push_back({tr("Glass Mallets"), tr("Sampler"), tr("Nine tuned bars with a falling filter envelope and chorus."), {},
                         TrackPatchType::sampler, 12});
    found.push_back({tr("Vowel Steps"), tr("Sampler"), tr("Three pitched vowel rows on pads 36 to 47."), {},
                     TrackPatchType::sampler, 13});
    for (size_t i = 0; i < guitarPatches.size(); ++i)
        if (!enabled || guitarPatchAvailable(guitarPatchPresetBase + static_cast<int>(i), *enabled))
            found.push_back({tr(guitarPatches[i].name), tr(guitarPatches[i].bass ? "Bass" : "Guitar"), tr(guitarPatches[i].description), {},
                         TrackPatchType::audio, guitarPatchPresetBase + static_cast<int>(i)});
    const auto firstStudio = found.size();
    appendStudioTrackPatches(found);
    if (enabled)
        found.erase(std::remove_if(found.begin() + firstStudio, found.end(), [&](const auto& entry) {
            return !trackPatchPluginsAvailable(buildStudioTrackPatch(entry.preset), *enabled);
        }), found.end());
    const auto appendFolder = [&](const juce::File& directory)
    {
        if (!directory.isDirectory()) return;
        appendSavedPatches(found, directory, tr("Ungrouped"), enabled);
        for (const auto& entry : juce::RangedDirectoryIterator(directory, false, "*", juce::File::findDirectories, juce::File::FollowSymlinks::no))
        {
            const auto group = entry.getFile();
            if (found.size() >= 2048) break;
            appendSavedPatches(found, group, group.getFileName(), enabled);
        }
    };
    appendFolder(folder);
    if (previous != folder) appendFolder(previous);
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.builtIn() == b.builtIn() ? a.name.compareNatural(b.name) < 0 : a.builtIn();
    });
    return found;
}

MidiPattern makeDrumLoop(int style, int bars, TimeSignature meter)
{
    const auto length = meter.quartersPerBar();
    MidiPattern result;
    result.beats = bars * length;
    for (int bar = 0; bar < bars; ++bar)
    {
        DrummerRegion design;
        design.style = style;
        if (style >= RhythmStyles::legacyCount) design.grooveVariation = RhythmStyles::main;
        design.pulses = meter.numerator;
        design.unit = meter.denominator;
        design.variation = bar;
        design.fill = bars > 1 && bar + 1 == bars;
        for (auto hit : Drummer::renderRegion(design).notes)
        {
            hit.beat += bar * length;
            result.notes.push_back(hit);
        }
    }
    return result;
}
}
