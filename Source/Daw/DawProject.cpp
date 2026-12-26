#include "DawProject.h"
#include "AudioFileFormats.h"
#include "Mixer.h"
#include "PluginHost.h"
#include <miniz.h>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <map>
#include <numeric>
#include <tuple>

namespace
{
using Xml = juce::XmlElement;
using String = juce::String;
constexpr int maxXmlBytes = 16 * 1024 * 1024;
constexpr size_t maxClips = 4096, maxTracks = 64, maxPoints = 4096;
constexpr size_t maxTempoChanges = 128, maxEnvelopePoints = 1024;
constexpr double epsilon = 1.0e-7;

struct ImportError { String message; };

void warn(juce::StringArray& warnings, const String& message)
{
    if (!warnings.contains(message))
        warnings.add(message);
}

String attribute(const Xml* xml, const char* name, const String& fallback = {})
{
    return xml ? xml->getStringAttribute(name, fallback) : fallback;
}

bool flag(const Xml* xml, const char* name, bool fallback = false)
{
    const auto value = attribute(xml, name);
    return value.isEmpty() ? fallback : value == "true" || value == "1";
}

bool midiControllerLane(const Xml& xml)
{
    if (!xml.hasTagName("Points")) return false;
    const auto expression = attribute(xml.getChildByName("Target"), "expression");
    return expression == "channelController" || expression == "pitchBend";
}

double number(const Xml* xml, const char* name, double fallback = 0)
{
    const auto text = attribute(xml, name).trim();
    const auto* first = text.toRawUTF8();
    const auto* end = first + text.getNumBytesAsUTF8();
    if (first != end && *first == '+') ++first;
    double value = 0;
    const auto result = std::from_chars(first, end, value);
    return result.ec == std::errc{} && result.ptr == end && std::isfinite(value) ? value : fallback;
}

enum class Unit { beats, seconds };

Unit unit(const Xml* xml, const char* name, Unit fallback)
{
    const auto value = attribute(xml, name);
    if (value == "seconds") return Unit::seconds;
    if (value == "beats") return Unit::beats;
    return fallback;
}

String classId(String text)
{
    text = text.removeCharacters("{}-").toUpperCase();
    return text.length() == 32 && text.containsOnly("0123456789ABCDEF") ? text : String{};
}

bool embeddedPath(const String& path)
{
    if (path.isEmpty() || path.containsAnyOf(":\\") || path.startsWithChar('/'))
        return false;
    const auto parts = juce::StringArray::fromTokens(path, "/", "");
    return std::none_of(parts.begin(), parts.end(), [](const String& part) {
        return part.isEmpty() || part == "." || part == "..";
    });
}

constexpr std::array metadataTags {
    std::pair{SongField::title, "Title"}, std::pair{SongField::artist, "Artist"},
    std::pair{SongField::album, "Album"}, std::pair{SongField::year, "Year"},
    std::pair{SongField::genre, "Genre"}, std::pair{SongField::comments, "Comment"}
};

float mixValue(const Xml* source, const char* key, bool pan, double fallback)
{
    auto value = number(source, key, fallback);
    const auto units = attribute(source, "unit");
    if (pan)
    {
        if (units == "percent") value /= 100;
        return static_cast<float>(std::clamp(2 * value - 1, -1.0, 1.0));
    }
    if (units == "decibel") value = std::pow(10.0, value / 20.0);
    if (units == "percent") value /= 100;
    return static_cast<float>(std::clamp(value, 0.0, 2.0));
}

class Archive
{
    struct Entry { mz_uint index; mz_uint64 size; };

public:
    explicit Archive(const juce::File& archiveFile) : file(archiveFile), input(open(archiveFile))
    {
        zip.m_pIO_opaque = input.get();
        zip.m_pRead = [](void* context, mz_uint64 offset, void* data, size_t size) -> size_t {
            auto& stream = *static_cast<juce::FileInputStream*>(context);
            if (offset > static_cast<mz_uint64>(stream.getTotalLength()) ||
                size > static_cast<size_t>(std::numeric_limits<int>::max()) ||
                !stream.setPosition(static_cast<juce::int64>(offset)))
                return 0;
            return static_cast<size_t>(stream.read(data, static_cast<int>(size)));
        };
        if (!mz_zip_reader_init(&zip, static_cast<mz_uint64>(input->getTotalLength()), MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
            throw ImportError{"Could not read the DAWproject ZIP archive."};
        bool opened = false;
        const juce::ScopeGuard cleanup{[&] { if (!opened) mz_zip_reader_end(&zip); }};
        for (mz_uint index = 0; index < mz_zip_reader_get_num_files(&zip); ++index)
        {
            mz_zip_archive_file_stat entry {};
            const auto nameSize = mz_zip_reader_get_filename(&zip, index, nullptr, 0);
            if (!mz_zip_reader_file_stat(&zip, index, &entry) || nameSize <= 1)
                throw ImportError{"The DAWproject ZIP directory is invalid."};
            std::vector<char> name(nameSize);
            mz_zip_reader_get_filename(&zip, index, name.data(), nameSize);
            const auto path = String::fromUTF8(name.data(), static_cast<int>(nameSize) - 1).replaceCharacter('\\', '/');
            const auto symbolicLink = (entry.m_external_attr >> 28) == 0xa;
            if (embeddedPath(path) && !symbolicLink && !entry.m_is_directory &&
                !entries.emplace(path, Entry{index, entry.m_uncomp_size}).second)
                throw ImportError{"The DAWproject archive contains duplicate file paths."};
        }
        if (entries.empty())
            throw ImportError{"Could not read the DAWproject ZIP archive."};
        opened = true;
    }

    ~Archive() { mz_zip_reader_end(&zip); }

    const Entry* find(const String& path) const
    {
        const auto it = entries.find(path);
        return it == entries.end() ? nullptr : &it->second;
    }

    juce::MemoryBlock read(const String& path, int64_t maxBytes) const
    {
        const auto* entry = find(path);
        if (!entry || entry->size == 0 || entry->size > static_cast<mz_uint64>(maxBytes))
            return {};
        juce::MemoryBlock bytes(static_cast<size_t>(entry->size));
        if (!mz_zip_reader_extract_to_mem(&zip, entry->index, bytes.getData(), bytes.getSize(), 0))
            return {};
        return bytes;
    }

    std::unique_ptr<Xml> xml(const String& path, bool required) const
    {
        if (!required && !find(path)) return {};
        const auto bytes = read(path, maxXmlBytes);
        const auto content = bytes.toString();
        if (content.isEmpty() || content.containsIgnoreCase("<!DOCTYPE") || content.containsIgnoreCase("<!ENTITY"))
            throw ImportError{"Invalid DAWproject XML: " + path};
        int depth = 0;
        const auto* cursor = content.toRawUTF8();
        while (*cursor)
        {
            if (*cursor++ != '<') continue;
            if (std::strncmp(cursor, "!--", 3) == 0 || std::strncmp(cursor, "![CDATA[", 8) == 0)
            {
                const auto* end = std::strstr(cursor, cursor[1] == '-' ? "-->" : "]]>");
                if (!end) throw ImportError{"Invalid DAWproject XML: " + path};
                cursor = end + 3;
                continue;
            }
            const auto closing = *cursor == '/';
            const auto instruction = *cursor == '?';
            char quote = 0;
            const char* end = cursor;
            for (; *end; ++end)
            {
                if (quote != 0)
                {
                    if (*end == quote) quote = 0;
                }
                else if (*end == '>' || *end == '<') break;
                else if (*end == '"' || *end == '\'') quote = *end;
            }
            if (*end != '>' || end == cursor) throw ImportError{"Invalid DAWproject XML: " + path};
            if (closing) --depth;
            else if (!instruction && end[-1] != '/') ++depth;
            if (depth < 0 || depth > 64)
                throw ImportError{"The DAWproject XML exceeds the supported nesting depth."};
            cursor = end + 1;
        }
        auto result = juce::parseXML(content);
        if (!result || depth != 0)
            throw ImportError{"Invalid DAWproject XML: " + path};
        return result;
    }

    bool extract(const String& path, const juce::File& destination, int64_t maxBytes) const
    {
        const auto* entry = find(path);
        if (!entry || entry->size == 0 || entry->size > static_cast<mz_uint64>(maxBytes))
            return false;
        juce::FileOutputStream output(destination, 0);
        if (!output.openedOk()) return false;
        struct ExtractState { juce::FileOutputStream& output; mz_uint64 size; } state{output, entry->size};
        const auto write = [](void* context, mz_uint64 offset, const void* data, size_t bytes) -> size_t {
            auto& state = *static_cast<ExtractState*>(context);
            if (offset > state.size || bytes > state.size - offset) return 0;
            return state.output.write(data, bytes) ? bytes : 0;
        };
        if (!mz_zip_reader_extract_to_callback(&zip, entry->index, write, &state, 0))
            return false;
        output.flush();
        return output.getStatus().wasOk() && static_cast<mz_uint64>(destination.getSize()) == entry->size;
    }

    const juce::File file;

private:
    static std::unique_ptr<juce::FileInputStream> open(const juce::File& file)
    {
        constexpr auto endRecordSize = 22;
        constexpr auto tailSize = 65535 + endRecordSize;
        constexpr auto maximumDirectorySize = 16 * 1024 * 1024;
        auto input = file.createInputStream();
        if (!input || input->getTotalLength() < endRecordSize || input->getTotalLength() > 0xffffffffLL)
            throw ImportError{"Could not read the DAWproject ZIP archive."};
        const auto length = input->getTotalLength();
        const auto first = std::max<int64_t>(0, length - tailSize);
        input->setPosition(first);
        std::vector<unsigned char> tail(static_cast<size_t>(length - first));
        if (input->read(tail.data(), static_cast<int>(tail.size())) != static_cast<int>(tail.size()))
            throw ImportError{"Could not read the DAWproject ZIP archive."};
        for (int i = static_cast<int>(tail.size()) - endRecordSize; i >= 0; --i)
        {
            const auto* record = tail.data() + i;
            if (juce::ByteOrder::littleEndianInt(record) != 0x06054b50) continue;
            const auto directory = static_cast<int64_t>(juce::ByteOrder::littleEndianInt(record + 16));
            const auto size = static_cast<int64_t>(juce::ByteOrder::littleEndianInt(record + 12));
            const auto comment = juce::ByteOrder::littleEndianShort(record + 20);
            if (directory <= 0 || length - directory > maximumDirectorySize || directory + size != first + i ||
                first + i + endRecordSize + comment != length || juce::ByteOrder::littleEndianInt(record + 4) != 0)
                break;
            input->setPosition(0);
            return input;
        }
        throw ImportError{"The DAWproject ZIP directory is invalid or exceeds the supported size."};
    }

    std::unique_ptr<juce::FileInputStream> input;
    mutable mz_zip_archive zip {};
    std::map<String, Entry> entries;
};

struct Span
{
    double start, end, playStart;
};

// Splits repeated source ranges into contiguous, editable pieces, with timeline windows applied after trimming.
template<typename Callback>
void segments(double start, double end, double sourceStart, double loopStart, double loopEnd,
              bool loops, double first, double last, Callback callback)
{
    if (end <= first || start >= last || start >= end) return;
    const auto interval = loopEnd - loopStart;
    if (loops && sourceStart >= loopEnd)
        sourceStart = loopStart + std::fmod(sourceStart - loopStart, interval);
    if (loops && first > start + std::max(0.0, loopEnd - sourceStart))
    {
        const auto initial = std::max(0.0, loopEnd - sourceStart);
        start += initial + std::floor((first - start - initial) / interval) * interval;
        sourceStart = loopStart;
    }
    while (start < end - epsilon && start < last - epsilon)
    {
        const auto next = loops ? std::min(end, start + loopEnd - sourceStart) : end;
        if (next > first + epsilon)
        {
            const auto clipped = std::max(start, first);
            callback(Span{clipped, std::min(next, last), sourceStart + clipped - start});
        }
        if (next <= start + epsilon) break;
        start = next;
        sourceStart = loopStart;
    }
}

class Reader
{
public:
    using AudioReader = std::function<String(const juce::File&, int64_t&, AudioSource&, const std::function<void(double)>&)>;

    Reader(const juce::File& file, PreparedProject& result, AudioReader read, int64_t budget, const ProjectLoadProgress& callback)
        : archive(file), output(result), project(result.arrangement), warnings(result.info.exchangeWarnings),
          readAudio(std::move(read)), available(budget), progress(callback) {}

    void load()
    {
        const auto root = archive.xml("project.xml", true);
        if (!root->hasTagName("Project") || !attribute(root.get(), "version").startsWith("1."))
            throw ImportError{"This DAWproject version is not supported."};
        output.info.title = archive.file.getFileNameWithoutExtension().substring(0, 160);
        if (const auto metadata = archive.xml("metadata.xml", false))
        {
            if (!metadata->hasTagName("MetaData"))
                throw ImportError{"The DAWproject metadata is invalid."};
            for (const auto& [field, tag] : metadataTags)
                output.metadata.set(field, metadata->getChildElementAllSubText(tag, {}));
        }
        const auto* arrangement = root->getChildByName("Arrangement");
        readTiming(root->getChildByName("Transport"), arrangement);
        if (arrangement)
            indexTimeline(*arrangement);
        if (const auto* structure = root->getChildByName("Structure"))
            for (const auto* track : structure->getChildIterator())
                if (track->hasTagName("Track") || track->hasTagName("Channel")) addTrack(*track, juce::Uuid::null());
        connectTracks();
        if (arrangement)
        {
            if (const auto* lanes = arrangement->getChildByName("Lanes"))
                readLane(*lanes, {}, Unit::beats);
            if (const auto* markers = arrangement->getChildByName("Markers"))
                readMarkers(*markers, unit(arrangement->getChildByName("Lanes"), "timeUnit", Unit::beats));
        }
        if (const auto* scenes = root->getChildByName("Scenes"); scenes && scenes->getFirstChildElement())
            warn(warnings, "Launcher scenes were skipped.");
        std::stable_sort(project.markers.begin(), project.markers.end(),
            [](const auto& a, const auto& b) { return a.time < b.time; });
    }

private:
    struct Destinations { int audio = -1, midi = -1; };
    struct ChannelRoute { int track; String destination; juce::Uuid parent; const Xml* sends; };
    struct AutomationTarget { int track, splitTrack; size_t field; String unit; };

    double shift(double anchor, Unit measure, double offset) const
    {
        if (measure == Unit::seconds) return anchor + offset;
        const auto timing = project.timing();
        return timing.timeAtQuarter(timing.quarterAtTime(anchor) + offset);
    }

    double distance(double anchor, Unit measure, double time) const
    {
        return measure == Unit::seconds ? time - anchor
            : project.timing().quarterAtTime(time) - project.timing().quarterAtTime(anchor);
    }

    void readTiming(const Xml* transport, const Xml* arrangement)
    {
        const auto* tempo = transport ? transport->getChildByName("Tempo") : nullptr;
        const auto* meter = transport ? transport->getChildByName("TimeSignature") : nullptr;
        const auto readMeter = [](const Xml* node) {
            return TimeSignature{static_cast<int>(std::clamp(number(node, "numerator", 4), 0.0, 100.0)),
                                 static_cast<int>(std::clamp(number(node, "denominator", 4), 0.0, 100.0))};
        };
        const auto initialTempo = number(tempo, "value", 120);
        project.bpm = std::clamp(initialTempo, 30.0, 300.0);
        const auto initialMeter = readMeter(meter);
        if (initialMeter.isValid()) project.signature = initialMeter;
        if (initialTempo != project.bpm || !initialMeter.isValid())
            warn(warnings, "Some tempo or time signatures exceeded uDAW’s supported values.");
        if (!arrangement) return;

        struct Event { const Xml* point; double time; Unit measure; bool tempo; };
        struct TempoPoint { int bar; double bpm; bool ramps; };
        std::vector<TempoPoint> tempoPoints;
        std::vector<Event> events;
        for (const auto* lane : arrangement->getChildIterator())
        {
            const auto isTempo = lane->hasTagName("TempoAutomation");
            if (!isTempo && !lane->hasTagName("TimeSignatureAutomation")) continue;
            const auto measure = unit(lane, "timeUnit", Unit::beats);
            for (const auto* point : lane->getChildIterator())
            {
                if (!point->hasTagName(isTempo ? "RealPoint" : "TimeSignaturePoint")) continue;
                const auto time = number(point, "time", -1);
                if (time >= 0 && time <= (measure == Unit::seconds ? Session::maxTime : Session::maxTime * 5))
                    events.push_back({point, time, measure, isTempo});
                if (events.size() > maxTempoChanges * 4)
                    throw ImportError{"The DAWproject tempo map is too large."};
            }
        }

        while (!events.empty())
        {
            const auto timing = project.timing();
            const auto quarter = [&](const Event& event) {
                return event.measure == Unit::beats ? event.time : timing.quarterAtTime(event.time);
            };
            const auto it = std::min_element(events.begin(), events.end(),
                [&](const Event& a, const Event& b) { return quarter(a) < quarter(b); });
            const auto event = *it;
            const auto bar = timing.barAtQuarter(quarter(event));
            const int targetBar = std::max(1, juce::roundToInt(bar));
            if (std::abs(bar - targetBar) > 0.001)
                warn(warnings, "Tempo or meter changes between bar lines were moved to the nearest bar.");
            events.erase(it);
            const auto bpm = number(event.point, "value", project.bpm);
            const auto signature = readMeter(event.point);
            if ((event.tempo && (bpm < 30 || bpm > 300)) || (!event.tempo && !signature.isValid()))
            {
                warn(warnings, "Some tempo or time signatures exceeded uDAW’s supported values.");
                continue;
            }
            const auto ramp = event.tempo && attribute(event.point, "interpolation") == "linear";
            if (event.tempo)
            {
                if (ramp && event.measure == Unit::seconds)
                    warn(warnings, "Tempo ramps expressed in seconds were converted to bar-based tempo steps.");
                tempoPoints.push_back({targetBar, bpm, ramp && event.measure == Unit::beats});
            }
            if (targetBar == 1)
            {
                if (event.tempo) project.bpm = bpm;
                else project.signature = signature;
                continue;
            }
            if (timing.timeAtBar(targetBar) >= Session::maxTime)
            {
                warn(warnings, "Some tempo or meter changes exceeded uDAW’s timeline.");
                continue;
            }
            const auto previous = timing.atBar(targetBar - 0.5);
            auto at = std::lower_bound(project.tempoChanges.begin(), project.tempoChanges.end(), targetBar,
                [](const TempoChange& change, int target) { return change.bar < target; });
            if (at == project.tempoChanges.end() || at->bar != targetBar)
            {
                if (project.tempoChanges.size() >= maxTempoChanges - 1)
                    throw ImportError{"The DAWproject tempo map is too large."};
                at = project.tempoChanges.insert(at, {targetBar, previous.bpm, previous.meter});
            }
            if (event.tempo)
            {
                at->bpm = bpm;
                at->overrides.inheritTempo = false;
            }
            else
            {
                at->meter = signature;
                at->overrides.inheritMeter = false;
            }
        }
        for (size_t i = 1; i < tempoPoints.size(); ++i)
        {
            const auto& start = tempoPoints[i - 1];
            const auto& end = tempoPoints[i];
            if (!start.ramps || end.bar <= start.bar) continue;
            const auto hasBar = [&](int bar) {
                return std::any_of(project.tempoChanges.begin(), project.tempoChanges.end(),
                    [bar](const TempoChange& change) { return change.bar == bar; });
            };
            if (!hasBar(end.bar)) continue;
            if (start.bar == 1 && !hasBar(1))
                project.tempoChanges.insert(project.tempoChanges.begin(), {1, start.bpm, project.signature});
            const auto timing = project.timing();
            const auto first = timing.quarterAtBar(start.bar);
            const auto last = timing.quarterAtBar(end.bar);
            const auto valueAt = [&](int bar) {
                return std::lerp(start.bpm, end.bpm, (timing.quarterAtBar(bar) - first) / (last - first));
            };
            for (size_t c = 0; c + 1 < project.tempoChanges.size(); ++c)
            {
                auto& change = project.tempoChanges[c];
                if (change.bar < start.bar || change.bar >= end.bar) continue;
                change.bpm = valueAt(change.bar);
                change.overrides.endBpm = valueAt(project.tempoChanges[c + 1].bar);
            }
        }
        while (!project.tempoChanges.empty() && project.timing().timeAtBar(project.tempoChanges.back().bar) >= Session::maxTime)
        {
            project.tempoChanges.pop_back();
            if (!project.tempoChanges.empty()) project.tempoChanges.back().overrides.endBpm = 0;
            warn(warnings, "Some tempo or meter changes exceeded uDAW’s timeline.");
        }
    }

    void indexTimeline(const Xml& node)
    {
        const auto id = attribute(&node, "id");
        if (id.isNotEmpty() && !timeline.emplace(id, &node).second)
            throw ImportError{"The DAWproject arrangement contains duplicate identifiers."};
        for (const auto* child : node.getChildIterator())
            indexTimeline(*child);
    }

    int appendTrack(Track track)
    {
        if (project.tracks.size() >= maxTracks)
            throw ImportError{"This DAWproject exceeds uDAW’s 64-track limit."};
        track.colourIndex = static_cast<int>(project.tracks.size());
        project.tracks.push_back(std::move(track));
        return static_cast<int>(project.tracks.size()) - 1;
    }

    void readChannel(const Xml* channel, Track& track)
    {
        if (!channel) return;
        track.mix.gain = mixValue(channel->getChildByName("Volume"), "value", false, 1);
        track.mix.pan = mixValue(channel->getChildByName("Pan"), "value", true, 0.5);
        track.mix.solo = flag(channel, "solo");
        track.mix.muted = flag(channel->getChildByName("Mute"), "value");
        if (const auto* devices = channel->getChildByName("Devices"))
            for (const auto* device : devices->getChildIterator())
            {
                const auto name = attribute(device, "deviceName", device->getTagName()).substring(0, 160);
                const auto role = attribute(device, "deviceRole");
                if (!device->hasTagName("Vst3Plugin") || (role != "audioFX" && role != "instrument" && role != "analyzer"))
                {
                    warn(warnings, "Unsupported built-in effects or plug-in formats were skipped.");
                    continue;
                }
                const auto instrument = role == "instrument";
                if ((instrument && (!track.isMidi || track.instrument.has_value())) ||
                    (!instrument && track.plugins.size() >= PluginRuntime::maxSlots))
                {
                    warn(warnings, "Some plug-ins exceeded the available insert or instrument slots.");
                    continue;
                }
                PluginSlot slot;
                slot.name = name;
                slot.bypassed = !flag(device->getChildByName("Enabled"), "value", true);
                slot.vst3Vendor = attribute(device, "deviceVendor").substring(0, 160);
                slot.vst3ClassId = classId(attribute(device, "deviceID"));
                if (const auto* state = device->getChildByName("State"))
                {
                    auto preset = flag(state, "external") ? juce::MemoryBlock{}
                        : archive.read(attribute(state, "path").replaceCharacter('\\', '/'), PluginRuntime::maxPresetBytes);
                    const auto id = PluginRuntime::presetClassId(preset);
                    if (slot.vst3ClassId.isEmpty()) slot.vst3ClassId = id;
                    if (id.isNotEmpty() && id == slot.vst3ClassId && preset.getSize() <= static_cast<size_t>(presetBudget))
                    {
                        presetBudget -= static_cast<int64_t>(preset.getSize());
                        slot.vst3Preset = std::make_shared<juce::MemoryBlock>(std::move(preset));
                    }
                    else
                        warn(warnings, "Some VST3 presets were unavailable, incompatible, or too large.");
                }
                if (slot.vst3ClassId.isEmpty())
                {
                    warn(warnings, "Some VST3 plug-ins had no usable class identifier and were skipped.");
                    continue;
                }
                if (instrument) track.instrument = std::move(slot);
                else track.plugins.push_back(std::move(slot));
                warn(warnings, "VST3 slots were retained unloaded. Use Load on a slot to activate an installed plug-in.");
            }
    }

    void addTrack(const Xml& xml, const juce::Uuid& parent)
    {
        const auto* channel = xml.hasTagName("Channel") ? &xml : xml.getChildByName("Channel");
        const auto role = attribute(channel, "role");
        const auto trackId = attribute(&xml, "id");
        const auto channelId = attribute(channel, "id");
        const auto destination = attribute(channel, "destination");
        const auto* sends = channel ? channel->getChildByName("Sends") : nullptr;
        const auto types = juce::StringArray::fromTokens(attribute(&xml, "contentType"), " \t\r\n", "");
        const auto master = role == "master";
        const auto group = xml.getChildByName("Track") != nullptr || role == "submix" || role == "effect";
        const auto notes = !master && !group && types.contains("notes");
        const auto audio = !master && !group && types.contains("audio");
        auto childParent = parent;
        Track track;
        track.name = attribute(&xml, "name", attribute(channel, "name", master ? "Master" : "Track")).trim().substring(0, 80);
        if (track.name.isEmpty()) track.name = master ? "Master" : "Track";
        track.isMidi = notes;
        track.isGroup = group;
        readChannel(channel, track);
        if (role == "effect")
            warn(warnings, "Auxiliary return channels were imported as group tracks.");
        int index = -1;
        Destinations target;
        if (master)
        {
            if (sends && sends->getFirstChildElement()) warn(warnings, "Auxiliary sends were skipped.");
            if (masterSeen) throw ImportError{"The DAWproject has more than one master channel."};
            masterSeen = true;
            project.master = std::move(track);
        }
        else
        {
            index = appendTrack(track);
            if (notes) target.midi = index;
            else if (!group) target.audio = index;
            if (group) childParent = track.id;
            if (notes && audio)
            {
                track.name = track.name.substring(0, 72) + " (Audio)";
                track.id = juce::Uuid{};
                track.isMidi = false;
                track.instrument.reset();
                target.audio = appendTrack(std::move(track));
                routes.push_back({target.audio, destination, parent, sends});
                warn(warnings, "Tracks containing both audio and notes were split into separate uDAW tracks.");
            }
            routes.push_back({index, destination, parent, sends});
        }
        if (trackId.isNotEmpty() && !tracks.emplace(trackId, target).second)
            throw ImportError{"The DAWproject contains duplicate track identifiers."};
        if (channelId.isNotEmpty() && !channels.emplace(channelId, index).second)
            throw ImportError{"The DAWproject contains duplicate channel identifiers."};
        if (channel)
        {
            constexpr std::array<const char*, 2> names {"Volume", "Pan"};
            for (size_t i = 0; i < names.size(); ++i)
                if (const auto* parameter = channel->getChildByName(names[i]))
                    if (const auto id = attribute(parameter, "id"); id.isNotEmpty())
                        automation.emplace(id, AutomationTarget{index, notes && audio ? target.audio : -1,
                                                               i, attribute(parameter, "unit")});
        }
        for (const auto* child : xml.getChildIterator())
            if (child->hasTagName("Track"))
                addTrack(*child, childParent);
    }

    void connectTracks()
    {
        for (const auto& route : routes)
        {
            auto& track = project.tracks[static_cast<size_t>(route.track)];
            if (route.destination.isEmpty()) track.outputGroup = route.parent;
            else if (const auto dest = channels.find(route.destination); dest != channels.end())
            {
                if (dest->second == -1) continue;
                const auto& group = project.tracks[static_cast<size_t>(dest->second)];
                if (group.isGroup && track.id != group.id) track.outputGroup = group.id;
                else warn(warnings, "Some channel routing was redirected to the master.");
            }
            else warn(warnings, "Some channel routing was redirected to the master.");
            if (track.isGroup && !track.outputGroup.isNull())
            {
                track.outputGroup = juce::Uuid::null();
                warn(warnings, "Nested submixes were routed directly to the master.");
            }
        }
        for (const auto& route : routes)
        {
            if (!route.sends) continue;
            auto& track = project.tracks[static_cast<size_t>(route.track)];
            size_t slot = 0;
            for (const auto* send : route.sends->getChildWithTagNameIterator("Send"))
            {
                const auto target = channels.find(attribute(send, "destination"));
                const auto* volume = send->getChildByName("Volume");
                const auto type = attribute(send, "type", "post");
                const auto* pan = send->getChildByName("Pan");
                if (track.isGroup || slot == BusSend::maxSlots || (type != "pre" && type != "post") || !volume ||
                    target == channels.end() || target->second < 0 ||
                    !project.tracks[static_cast<size_t>(target->second)].isGroup ||
                    (pan && mixValue(pan, "value", true, 0.5) != 0))
                {
                    warn(warnings, "Auxiliary sends were skipped.");
                    continue;
                }
                const auto bus = project.tracks[static_cast<size_t>(target->second)].id;
                if (std::any_of(track.sends.begin(), track.sends.end(), [&](const BusSend& other) { return other.bus == bus; }))
                {
                    warn(warnings, "Auxiliary sends were skipped.");
                    continue;
                }
                const auto gain = flag(send->getChildByName("Enable"), "value", true) ? mixValue(volume, "value", false, 1) : 0.0f;
                if (gain > 1)
                    warn(warnings, "Some send levels were limited to 100%.");
                track.sends[slot++] = {bus, std::min(1.0f, gain), type == "pre" ? BusSend::Point::preFader : BusSend::Point::postPan};
            }
        }
    }

    void readMarkers(const Xml& lane, Unit inherited)
    {
        const auto measure = unit(&lane, "timeUnit", inherited);
        for (const auto* marker : lane.getChildWithTagNameIterator("Marker"))
        {
            const auto time = shift(0, measure, number(marker, "time", -1));
            if (time < 0 || time > Session::maxTime || project.markers.size() >= 256)
            {
                warn(warnings, "Some markers exceeded uDAW’s timeline or marker limit.");
                continue;
            }
            auto name = attribute(marker, "name", "Marker").trim().substring(0, 96);
            project.markers.push_back({name.isEmpty() ? String("Marker") : name, time, {}});
        }
    }

    void readAutomation(const Xml& lane, Unit inherited)
    {
        const auto target = automation.find(attribute(lane.getChildByName("Target"), "parameter"));
        if (target == automation.end())
        {
            warn(warnings, "Automation other than track volume and pan was skipped.");
            return;
        }
        const auto measure = unit(&lane, "timeUnit", inherited);
        const auto& [index, splitTrack, field, units] = target->second;
        auto& track = index < 0 ? project.master : project.tracks[static_cast<size_t>(index)];
        auto& envelope = track.automation[field];
        bool linear = false, hold = false;
        for (const auto* point : lane.getChildWithTagNameIterator("RealPoint"))
        {
            const auto time = shift(0, measure, number(point, "time", -1));
            if (time < 0 || time > Session::maxTime || envelope.size() >= maxEnvelopePoints)
            {
                warn(warnings, "Some automation points exceeded uDAW’s timeline or automation limit.");
                continue;
            }
            Xml value("Value");
            value.setAttribute("unit", attribute(&lane, "unit", units));
            value.setAttribute("value", attribute(point, "value"));
            envelope.push_back({time, mixValue(&value, "value", field == 1, field == 1 ? 0.5 : 1)});
            if (attribute(point, "interpolation") == "hold") hold = true;
            else linear = true;
        }
        if (linear && hold)
            warn(warnings, "Mixed automation interpolation was converted to linear.");
        track.automationLanes[field].shape = hold && !linear ? AutomationShape::stepped : AutomationShape::linear;
        std::stable_sort(envelope.begin(), envelope.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
        envelope.erase(std::unique(envelope.begin(), envelope.end(),
            [](const auto& a, const auto& b) { return std::abs(a.time - b.time) < epsilon; }), envelope.end());
        if (field == static_cast<size_t>(AutomationParameter::gain)) track.preserveAbsoluteGainAutomation();
        if (splitTrack >= 0)
        {
            auto& split = project.tracks[static_cast<size_t>(splitTrack)];
            split.automation[field] = envelope;
            split.automationLanes[field] = track.automationLanes[field];
            if (field == static_cast<size_t>(AutomationParameter::gain)) split.preserveAbsoluteGainAutomation();
        }
    }

    Destinations laneTrack(const Xml& lane, Destinations inherited) const
    {
        const auto id = attribute(&lane, "track");
        if (id.isEmpty()) return inherited;
        const auto match = tracks.find(id);
        return match == tracks.end() ? Destinations{} : match->second;
    }

    void readLane(const Xml& lane, Destinations destination, Unit inherited)
    {
        const auto measure = unit(&lane, "timeUnit", inherited);
        destination = laneTrack(lane, destination);
        for (const auto* node : lane.getChildIterator())
        {
            if (node->hasTagName("Lanes") || node->hasTagName("Clips"))
                readLane(*node, destination, measure);
            else if (node->hasTagName("Clip"))
                readClip(*node, laneTrack(*node, destination), measure, 0, {0, Session::maxTime}, false, {}, 0);
            else if (node->hasTagName("Markers") || node->hasTagName("markers"))
                readMarkers(*node, measure);
            else if (node->hasTagName("Points"))
            {
                if (midiControllerLane(*node))
                {
                    const auto owner = laneTrack(*node, destination);
                    const auto pointsUnit = unit(node, "timeUnit", measure);
                    double end = 0;
                    for (const auto* point : node->getChildWithTagNameIterator("RealPoint"))
                        end = std::max(end, number(point, "time"));
                    if (end <= 36000)
                        readMidi(*node, owner.midi, pointsUnit, 0,
                            {0, std::min(Session::maxTime, shift(0, pointsUnit, end) + 0.01)}, false, "MIDI Controls");
                }
                else readAutomation(*node, measure);
            }
            else
                warn(warnings, "Unsupported arrangement data was skipped.");
        }
    }

    void readClip(const Xml& clip, Destinations destination, Unit measure, double origin, TimeRange window,
                  bool muted, const String& parentName, int depth);
    void readContent(const Xml& node, Destinations destination, Unit measure, double anchor,
                     TimeRange window, bool muted, const String& name, int depth);
    void readMidi(const Xml& notes, int track, Unit measure, double anchor, TimeRange window, bool muted, const String& name);
    void readAudioClip(const Xml& audio, const Xml* warps, int track, Unit measure,
                       double anchor, TimeRange window, bool muted, const String& name);
    std::shared_ptr<const AudioSource> audioSource(const Xml& audio);

    Archive archive;
    PreparedProject& output;
    Arrangement& project;
    juce::StringArray& warnings;
    AudioReader readAudio;
    int64_t available, presetBudget = 8 * 1024 * 1024;
    ProjectLoadProgress progress;
    bool masterSeen = false;
    size_t clipVisits = 0;
    std::map<String, const Xml*> timeline;
    std::map<String, int> channels;
    std::map<String, Destinations> tracks;
    std::map<String, AutomationTarget> automation;
    std::vector<ChannelRoute> routes;
    std::map<String, std::shared_ptr<const AudioSource>> sources;
};

void Reader::readClip(const Xml& clip, Destinations destination, Unit measure, double origin, TimeRange window,
                      bool muted, const String& parentName, int depth)
{
    if (depth > 16) throw ImportError{"The DAWproject contains circular or deeply nested clips."};
    if (++clipVisits > maxClips * 4) throw ImportError{"The DAWproject contains too many clip sections."};
    const auto reference = attribute(&clip, "reference");
    const auto alias = timeline.find(reference);
    const auto* child = reference.isEmpty() ? clip.getFirstChildElement()
                                           : alias != timeline.end() ? alias->second : nullptr;
    if (!child)
    {
        if (reference.isNotEmpty()) warn(warnings, "Broken clip references were skipped.");
        return;
    }
    const auto offset = number(&clip, "time");
    if (std::abs(offset) > 36000) return;
    const auto start = shift(origin, measure, offset);
    const auto contentUnit = unit(&clip, "contentTimeUnit", measure);
    const auto play = std::clamp(number(&clip, "playStart"), -36000.0, 36000.0);
    const auto stop = number(&clip, "playStop", std::numeric_limits<double>::infinity());
    const auto loopStart = number(&clip, "loopStart");
    const auto loopEnd = number(&clip, "loopEnd");
    const auto loops = clip.hasAttribute("loopEnd") && loopEnd > loopStart + epsilon &&
                       std::abs(loopStart) <= 36000 && std::abs(loopEnd) <= 36000;
    const auto duration = number(&clip, "duration", -1);
    auto end = duration >= 0 ? shift(start, measure, std::min(duration, 36000.0)) : window.end;
    if (std::isfinite(stop) && !loops)
        end = std::min(end, shift(start, contentUnit, std::clamp(stop - play, -36000.0, 36000.0)));
    if (duration < 0 && !std::isfinite(stop) && !loops)
    {
        if (child->hasTagName("Audio"))
            end = std::min(end, start + number(child, "duration") - play);
        else if (child->hasTagName("Notes"))
        {
            auto noteEnd = play;
            for (const auto* note : child->getChildWithTagNameIterator("Note"))
                noteEnd = std::max(noteEnd, number(note, "time") + number(note, "duration"));
            end = std::min(end, shift(start, contentUnit, std::clamp(noteEnd - play, 0.0, 36000.0)));
        }
    }
    if (!std::isfinite(start) || !std::isfinite(end) || end <= window.start || start >= window.end || start >= end)
        return;
    const auto name = attribute(&clip, "name", parentName).replaceCharacters("\r\n\t", "   ").trim().substring(0, 120);
    muted |= !flag(&clip, "enable", true);
    const auto contentLength = distance(start, contentUnit, end);
    if (loops && contentLength > loopEnd - play + epsilon)
        warn(warnings, "Repeated clips were expanded into editable content.");
    const auto beginInUnits = distance(start, contentUnit, window.start);
    const auto endInUnits = distance(start, contentUnit, window.end);
    size_t iterations = 0;
    const auto firstImported = project.clips.size();
    segments(0, contentLength, play, loopStart, loopEnd, loops, beginInUnits, endInUnits,
        [&](Span span) {
            if (++iterations > maxClips)
                throw ImportError{"The DAWproject contains too many clip repetitions."};
            const auto position = shift(start, contentUnit, span.start);
            const auto anchor = shift(position, contentUnit, -span.playStart);
            const auto clippedStart = std::max(window.start, position);
            const auto clippedEnd = std::min(window.end, shift(start, contentUnit, span.end));
            if (clippedEnd > clippedStart + epsilon)
                readContent(*child, destination, contentUnit, anchor, {clippedStart, clippedEnd}, muted, name, depth + 1);
        });
    const auto fadeUnit = unit(&clip, "fadeTimeUnit", measure);
    const auto fadeIn = shift(start, fadeUnit, std::clamp(number(&clip, "fadeInTime"), 0.0, 36000.0)) - start;
    const auto fadeOut = end - shift(end, fadeUnit, -std::clamp(number(&clip, "fadeOutTime"), 0.0, 36000.0));
    const auto applyFade = [&](double fade, double elapsed, double& duration, double& offset) {
        if (fade <= elapsed + epsilon) return;
        if (duration > 0)
        {
            warn(warnings, "Overlapping nested fades were approximated.");
            if (duration - offset >= fade - elapsed) return;
        }
        duration = fade;
        offset = elapsed;
    };
    for (size_t i = firstImported; i < project.clips.size(); ++i)
    {
        auto& item = project.clips[i];
        applyFade(fadeIn, std::max(0.0, item.start - start), item.fadeIn, item.fadeInOffset);
        applyFade(fadeOut, std::max(0.0, end - item.end()), item.fadeOut, item.fadeOutOffset);
    }
}

void Reader::readContent(const Xml& node, Destinations destination, Unit inherited, double anchor,
                         TimeRange window, bool muted, const String& name, int depth)
{
    const auto measure = unit(&node, "timeUnit", inherited);
    destination = laneTrack(node, destination);
    if (node.hasTagName("Notes") || midiControllerLane(node) ||
        (node.hasTagName("Lanes") && node.getFirstChildElement() &&
         std::all_of(node.getChildIterator().begin(), node.getChildIterator().end(), [](const Xml* child) {
             return child->hasTagName("Notes") || midiControllerLane(*child);
         })))
        readMidi(node, destination.midi, measure, anchor, window, muted, name);
    else if (node.hasTagName("Audio") || (node.hasTagName("Warps") && node.getChildByName("Audio")))
    {
        const auto warped = node.hasTagName("Warps");
        readAudioClip(warped ? *node.getChildByName("Audio") : node, warped ? &node : nullptr,
                      destination.audio, measure, anchor, window, muted, name);
    }
    else if (node.hasTagName("Lanes") || node.hasTagName("Clips"))
    {
        if (depth > 16) throw ImportError{"The DAWproject contains circular or deeply nested clips."};
        for (const auto* child : node.getChildIterator())
        {
            if (child->hasTagName("Clip"))
                readClip(*child, destination, measure, anchor, window, muted, name, depth);
            else
                readContent(*child, destination, measure, anchor, window, muted, name, depth + 1);
        }
    }
    else
        warn(warnings, "Unsupported clip content was skipped.");
}

void Reader::readMidi(const Xml& content, int track, Unit measure, double anchor, TimeRange window, bool muted, const String& name)
{
    if (track < 0)
    {
        warn(warnings, "Notes without a compatible MIDI track were skipped.");
        return;
    }
    if (project.midiClips.size() >= maxClips) throw ImportError{"The DAWproject contains too many MIDI clips."};
    auto pattern = std::make_shared<MidiPattern>();
    const auto timing = project.timing();
    const auto firstBeat = timing.quarterAtTime(window.start);
    const auto lastBeat = timing.quarterAtTime(window.end);
    pattern->beats = lastBeat - firstBeat;
    if (pattern->beats < MidiPattern::minimumLength) return;
    const auto addNotes = [&](const Xml& notes, Unit notesUnit) {
        for (const auto* note : notes.getChildWithTagNameIterator("Note"))
        {
            if (pattern->notes.size() + pattern->controls.size() >= MidiPattern::maxEvents)
                throw ImportError{"A DAWproject MIDI clip contains too many notes."};
            if (note->getFirstChildElement())
                warn(warnings, "Per-note expression was skipped.");
            const auto event = number(note, "time");
            const auto length = number(note, "duration");
            if (std::abs(event) > 36000 || length <= 0 || length > 36000) continue;
            const auto start = std::max(window.start, shift(anchor, notesUnit, event));
            const auto end = std::min(window.end, shift(anchor, notesUnit, event + length));
            if (end <= start) continue;
            const auto beat = std::max(0.0, timing.quarterAtTime(start) - firstBeat);
            const auto duration = std::min(pattern->beats - beat, timing.quarterAtTime(end) - timing.quarterAtTime(start));
            if (duration < MidiPattern::minimumLength) continue;
            const auto key = static_cast<int>(std::clamp(number(note, "key", 60), 0.0, 127.0));
            const auto channel = static_cast<int>(std::clamp(number(note, "channel"), 0.0, 15.0)) + 1;
            const auto velocity = std::max(1, juce::roundToInt(std::clamp(number(note, "vel", 0.8), 0.0, 1.0) * 127));
            pattern->notes.push_back({beat, duration, key, velocity, channel});
        }
    };
    const auto addControls = [&](const Xml& lane, Unit laneUnit) {
        const auto* target = lane.getChildByName("Target");
        const auto pitch = attribute(target, "expression") == "pitchBend";
        const auto channel = static_cast<int>(std::clamp(number(target, "channel"), 0.0, 15.0));
        const auto cc = static_cast<int>(std::clamp(number(target, "controller"), 0.0, 127.0));
        const auto percent = attribute(&lane, "unit") == "percent";
        std::optional<MidiControl> previous;
        for (const auto* point : lane.getChildWithTagNameIterator("RealPoint"))
        {
            if (pattern->notes.size() + pattern->controls.size() >= MidiPattern::maxEvents)
                throw ImportError{"A DAWproject MIDI clip contains too many controller events."};
            const auto offset = number(point, "time");
            if (std::abs(offset) > 36000) continue;
            const auto time = shift(anchor, laneUnit, offset);
            if (time > window.end + epsilon) continue;
            const auto value = std::clamp(number(point, "value") / (percent ? 100.0 : 1.0), 0.0, 1.0);
            const auto sample = juce::roundToInt(value * (pitch ? 16383 : 127));
            MidiControl event{std::clamp(timing.quarterAtTime(time) - firstBeat, 0.0, pattern->beats),
                (pitch ? 0xe0 : 0xb0) | channel, pitch ? sample & 127 : cc, pitch ? sample >> 7 : sample};
            if (attribute(point, "interpolation") == "linear")
                warn(warnings, "MIDI controller ramps were imported as discrete events.");
            if (time < window.start)
            {
                previous = event;
                continue;
            }
            if (previous && event.beat > epsilon) pattern->controls.push_back(*previous);
            previous.reset();
            if (window.end - time > epsilon || event.isSustainRelease()) pattern->controls.push_back(event);
        }
        if (previous) pattern->controls.push_back(*previous);
    };
    if (content.hasTagName("Lanes"))
    {
        for (const auto* child : content.getChildIterator())
        {
            const auto childUnit = unit(child, "timeUnit", measure);
            if (child->hasTagName("Notes")) addNotes(*child, childUnit);
            else addControls(*child, childUnit);
        }
    }
    else if (content.hasTagName("Notes")) addNotes(content, measure);
    else addControls(content, measure);
    std::stable_sort(pattern->notes.begin(), pattern->notes.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    std::stable_sort(pattern->controls.begin(), pattern->controls.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    if (!pattern->valid())
        throw ImportError{"A DAWproject MIDI clip exceeds uDAW’s supported length."};
    MidiClip clip;
    clip.track = project.tracks[static_cast<size_t>(track)].id;
    clip.name = name.isEmpty() ? String("MIDI Clip") : name;
    clip.beat = firstBeat;
    clip.length = pattern->beats;
    clip.pattern = std::move(pattern);
    clip.muted = muted;
    project.midiClips.push_back(std::move(clip));
}

std::shared_ptr<const AudioSource> Reader::audioSource(const Xml& audio)
{
    const auto* reference = audio.getChildByName("File");
    const auto path = attribute(reference, "path").replaceCharacter('\\', '/');
    const auto external = flag(reference, "external");
    if (path.isEmpty()) throw ImportError{"A DAWproject audio clip has no media path."};
    const auto key = (external ? "external:" : "embedded:") + path;
    if (const auto it = sources.find(key); it != sources.end()) return it->second;
    auto source = std::make_shared<AudioSource>();
    const auto basename = path.fromLastOccurrenceOf("/", false, false);
    source->name = basename.substring(0, 120);
    const auto extension = "." + basename.fromLastOccurrenceOf(".", false, false).substring(0, 12);
    const auto callback = [this](double fraction) { if (progress) progress(ProjectLoadPhase::audio, fraction); };
    callback(0);
    String error;
    if (external)
    {
        if (path.startsWith("//") || path.contains("://"))
            throw ImportError{"Network media references are unsupported: " + path};
        const auto file = juce::File::isAbsolutePath(path) ? juce::File(path) : archive.file.getSiblingFile(path);
        error = readAudio(file, available, *source, callback);
    }
    else
    {
        const juce::TemporaryFile temporary(extension);
        if (!embeddedPath(path) || !archive.extract(path, temporary.getFile(), 1LL << 30))
            throw ImportError{"Missing or unreadable DAWproject audio: " + path};
        error = readAudio(temporary.getFile(), available, *source, callback);
    }
    if (error.isNotEmpty())
        throw ImportError{"Could not import DAWproject audio " + path + ". " + error};
    source->backingFile = {};
    source->backingSize = 0;
    source->backingModified = {};
    sources.emplace(key, source);
    return source;
}

void Reader::readAudioClip(const Xml& audio, const Xml* warps, int track, Unit measure,
                           double anchor, TimeRange window, bool muted, const String& name)
{
    if (track < 0)
    {
        warn(warnings, "Audio without a compatible audio track was skipped.");
        return;
    }
    auto source = audioSource(audio);
    std::vector<std::pair<double, double>> points;
    if (warps)
    {
        if (unit(warps, "contentTimeUnit", Unit::seconds) != Unit::seconds)
        {
            warn(warnings, "Audio warps whose source used beats were skipped.");
            return;
        }
        for (const auto* warp : warps->getChildWithTagNameIterator("Warp"))
        {
            if (points.size() >= maxPoints) throw ImportError{"The DAWproject contains too many audio warp points."};
            const auto t = number(warp, "time");
            const auto sourceTime = number(warp, "contentTime");
            if (std::abs(t) <= 36000 && std::abs(sourceTime) <= 36000)
                points.emplace_back(t, sourceTime);
        }
        std::sort(points.begin(), points.end());
    }
    const auto place = [&](TimeRange span, double in, double out, bool stretched) {
        auto start = span.start;
        auto end = span.end;
        if (out <= in + epsilon || end <= start + epsilon) return;
        if (in < 0) start += -in * span.length() / (out - in);
        if (out > source->duration()) end -= (out - source->duration()) * span.length() / (out - in);
        in = std::max(0.0, in);
        out = std::min(source->duration(), out);
        if (out <= in + epsilon || end <= start + epsilon) return;
        if (project.clips.size() >= maxClips) throw ImportError{"The DAWproject contains too many audio clips."};
        Clip clip;
        clip.source = source;
        clip.track = track;
        clip.name = name;
        clip.start = start;
        clip.in = in;
        clip.out = std::min(out, in + Session::maxTime - start);
        clip.muted = muted;
        if (stretched && std::abs(clip.duration() - (end - start)) > 0.5 / source->rate)
        {
            if (auto error = Session::renderStretchedClip(clip, end - start, available); error.isNotEmpty())
            {
                warn(warnings, "Some audio warp sections were skipped because they could not be stretched.");
                return;
            }
            if (clip.source != source)
            {
                available -= static_cast<int64_t>(clip.source->samples.getNumSamples()) * clip.source->samples.getNumChannels() * sizeof(float);
                warn(warnings, "Audio warp edits were rendered into editable audio clips.");
            }
        }
        project.clips.push_back(std::move(clip));
    };
    if (points.size() < 2)
    {
        const auto start = measure == Unit::seconds ? window.start - anchor : distance(anchor, measure, window.start) * 60 / project.timing().bpmAtTime(window.start);
        if (measure != Unit::seconds && !warps)
            warn(warnings, "Unwarped audio offsets expressed in beats were approximated using the local tempo.");
        place(window, start, start + window.length(), false);
        return;
    }
    const auto first = distance(anchor, measure, window.start);
    const auto last = distance(anchor, measure, window.end);
    const auto timing = project.timing();
    const auto quarterAtAnchor = timing.quarterAtTime(anchor);
    std::vector<double> tempoBoundaries;
    if (measure == Unit::beats)
        for (const auto& change : timing.changes)
        {
            const auto beat = timing.quarterAtBar(change.bar) - quarterAtAnchor;
            if (beat > first && beat < last) tempoBoundaries.push_back(beat);
        }
    for (size_t i = 1; i < points.size(); ++i)
    {
        const auto [a, sourceA] = points[i - 1];
        const auto [b, sourceB] = points[i];
        const auto begin = i == 1 ? first : std::max(a, first);
        const auto end = i == points.size() - 1 ? last : std::min(b, last);
        if (end <= begin || b <= a || sourceB <= sourceA) continue;
        const auto rate = (sourceB - sourceA) / (b - a);
        const auto placeSection = [&](const auto& self, double from, double to) -> void {
            const auto fromTime = std::max(window.start, shift(anchor, measure, from));
            const auto toTime = std::min(window.end, shift(anchor, measure, to));
            const auto middle = std::midpoint(from, to);
            // Limit drift within a ramp while keeping the source mapping continuous.
            if (measure == Unit::beats && toTime - fromTime > 0.1 &&
                std::abs(shift(anchor, measure, middle) - std::midpoint(fromTime, toTime)) > 0.002)
            {
                self(self, from, middle);
                self(self, middle, to);
                return;
            }
            place({fromTime, toTime}, sourceA + (from - a) * rate, sourceA + (to - a) * rate, true);
        };
        auto from = begin;
        for (auto change = std::upper_bound(tempoBoundaries.begin(), tempoBoundaries.end(), begin + epsilon);
             change != tempoBoundaries.end() && *change < end - epsilon; ++change)
        {
            placeSection(placeSection, from, *change);
            from = *change;
        }
        placeSection(placeSection, from, end);
    }
}
}

juce::String Session::prepareDawProject(const juce::File& file, PreparedProject& output, const ProjectLoadProgress& progress) try
{
    if (progress) progress(ProjectLoadPhase::manifest, -1);
    PreparedProject prepared;
    Reader(file, prepared, readAudio, memoryLimit, progress).load();
    output = std::move(prepared);
    return {};
}
catch (const ImportError& error)
{
    return error.message;
}
catch (const std::exception&)
{
    return "Could not read the DAWproject file.";
}

namespace
{
void setMeter(Xml& xml, TimeSignature meter)
{
    xml.setAttribute("numerator", meter.numerator);
    xml.setAttribute("denominator", meter.denominator);
}

Xml& parameter(Xml& parent, const char* tag, const String& id, const char* units, double value)
{
    auto& node = *parent.createNewChildElement(tag);
    node.setAttribute("id", id);
    node.setAttribute("unit", units);
    node.setAttribute("value", value);
    return node;
}

void addZipXml(juce::ZipFile::Builder& archive, const Xml& xml, const char* path)
{
    const auto content = xml.toString();
    if (content.getNumBytesAsUTF8() > maxXmlBytes)
        throw ImportError{"The project exceeds the supported DAWproject XML size."};
    archive.addEntry(new juce::MemoryInputStream(content.toRawUTF8(), content.getNumBytesAsUTF8(), true),
                     6, path, juce::Time::getCurrentTime());
}

bool writeAudioAsset(const Clip& clip, const juce::File& destination, bool bakeGain)
{
    auto stream = std::make_unique<juce::FileOutputStream>(destination, 0);
    if (!stream->openedOk()) return false;
    auto* fileStream = stream.get();
    std::unique_ptr<juce::OutputStream> output(std::move(stream));
    auto writer = juce::WavAudioFormat().createWriterFor(output, juce::AudioFormatWriterOptions{}
        .withSampleRate(clip.source->rate).withBitsPerSample(32)
        .withNumChannels(clip.source->channels())
        .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!writer) return false;
    const auto frames = clip.source->frameCount();
    constexpr int blockSize = 65536;
    juce::AudioBuffer<float> block(clip.source->channels(), blockSize);
    for (int start = 0; start < frames;)
    {
        const auto count = std::min(blockSize, frames - start);
        if (!clip.source->readSamples(block, 0, start, count)) return false;
        if (bakeGain) block.applyGain(0, count, clip.gain * (clip.invertedPolarity ? -1.0f : 1.0f));
        if (!writer->writeFromAudioSampleBuffer(block, 0, count)) return false;
        start += count;
    }
    return AudioFileFormats::finishWav(writer, *fileStream, frames);
}

class Writer
{
public:
    Writer(const dawProject::Export& source, juce::StringArray& report) : request(source), project(source.project), warnings(report)
    {
    }

    String write(const juce::File& file)
    {
        Xml root("Project");
        root.setAttribute("version", "1.0");
        auto* app = root.createNewChildElement("Application");
        app->setAttribute("name", "uDAW");
        app->setAttribute("version", UDAW_VERSION);
        auto* transport = root.createNewChildElement("Transport");
        parameter(*transport, "Tempo", "tempo", "bpm", project.bpm);
        auto* meter = transport->createNewChildElement("TimeSignature");
        meter->setAttribute("id", "meter");
        setMeter(*meter, project.signature);
        auto* structure = root.createNewChildElement("Structure");
        auto* arrangement = root.createNewChildElement("Arrangement");
        auto* lanes = arrangement->createNewChildElement("Lanes");
        lanes->setAttribute("timeUnit", "beats");
        for (size_t i = 0; i < project.tracks.size(); ++i)
            ids.emplace(project.tracks[i].id, "track" + String(i + 1));
        writeTrack(*structure, *lanes, project.master, -1, "master");
        for (size_t i = 0; i < project.tracks.size(); ++i)
        {
            const auto& track = project.tracks[i];
            writeTrack(*structure, *lanes, track, static_cast<int>(i), ids.at(track.id));
        }
        if (!project.markers.empty())
        {
            auto* markers = arrangement->createNewChildElement("Markers");
            markers->setAttribute("timeUnit", "seconds");
            for (const auto& marker : project.markers)
            {
                const auto add = [&](double time, const String& name) {
                    auto* point = markers->createNewChildElement("Marker");
                    point->setAttribute("time", time);
                    point->setAttribute("name", name);
                };
                add(marker.time, marker.name);
                if (marker.end)
                {
                    add(*marker.end, marker.name + " (End)");
                    warn(warnings, "Song sections were exported as start and end markers.");
                }
            }
        }
        writeTiming(*arrangement);
        if (!project.chords.empty()) warn(warnings, "The uDAW chord lane was skipped.");
        if (project.range.valid()) warn(warnings, "The uDAW project range was skipped.");
        Xml metadata("MetaData");
        for (const auto& [field, tag] : metadataTags)
        {
            const auto& value = request.metadata[field];
            if (value.isNotEmpty()) metadata.createNewChildElement(tag)->addTextElement(value);
            else if (field == SongField::title && request.title.isNotEmpty())
                metadata.createNewChildElement(tag)->addTextElement(request.title);
        }
        if (request.metadata[SongField::track].isNotEmpty() || request.metadata[SongField::version].isNotEmpty())
            warn(warnings, "Song track number and version have no DAWproject metadata field.");
        addZipXml(archive, root, "project.xml");
        addZipXml(archive, metadata, "metadata.xml");
        juce::TemporaryFile temporary(file);
        {
            juce::FileOutputStream out(temporary.getFile(), 0);
            if (!out.openedOk() || !archive.writeToStream(out, nullptr))
                return "Could not write the DAWproject archive.";
            out.flush();
            if (out.getStatus().failed() || temporary.getFile().getSize() != out.getPosition())
                return "Could not finish the DAWproject archive.";
        }
        return temporary.overwriteTargetFileWithTemporary() ? String{} : String("Could not replace the DAWproject file.");
    }

private:
    static Xml& points(Xml& parent, const char* tag, const char* timeUnit, const String& target, const char* units = nullptr)
    {
        auto& result = *parent.createNewChildElement(tag);
        result.setAttribute("timeUnit", timeUnit);
        if (units) result.setAttribute("unit", units);
        result.createNewChildElement("Target")->setAttribute("parameter", target);
        return result;
    }

    static void putPoint(Xml& lane, double time, double value, bool hold)
    {
        auto* point = lane.createNewChildElement("RealPoint");
        point->setAttribute("time", time);
        point->setAttribute("value", value);
        point->setAttribute("interpolation", hold ? "hold" : "linear");
    }

    void writeTiming(Xml& arrangement)
    {
        if (project.tempoChanges.empty()) return;
        const auto timing = project.timing();
        auto& tempo = points(arrangement, "TempoAutomation", "beats", "tempo", "bpm");
        auto& meter = points(arrangement, "TimeSignatureAutomation", "beats", "meter");
        const auto meterPoint = [&](double beat, TimeSignature signature) {
            auto* point = meter.createNewChildElement("TimeSignaturePoint");
            point->setAttribute("time", beat);
            setMeter(*point, signature);
        };
        putPoint(tempo, 0, project.bpm, true);
        meterPoint(0, project.signature);
        for (const auto& change : project.tempoChanges)
        {
            const auto beat = timing.quarterAtBar(change.bar);
            const auto section = timing.atBar(change.bar);
            putPoint(tempo, beat, section.bpm, std::abs(section.slope) <= epsilon);
            meterPoint(beat, section.meter);
            if (std::abs(section.slope) > epsilon && section.following < project.tempoChanges.size())
            {
                const auto nextBeat = timing.quarterAtBar(project.tempoChanges[section.following].bar);
                // End the ramp just before the next section, whose start can have a separate step.
                putPoint(tempo, nextBeat - 0.000001, section.bpmAt(nextBeat - beat), true);
            }
            const auto& overrides = section.overrides;
            if (overrides.key.root >= 0 || overrides.swing != 50 || overrides.transpose != 0 ||
                overrides.clickSubdivision != 1 || overrides.clickAccents != 1)
                warn(warnings, "Section key, swing, transpose and metronome overrides were skipped.");
        }
    }

    void writeDevice(Xml& devices, const PluginSlot& slot, bool instrument, bool active)
    {
        if (PluginRuntime::isStockPlugin(slot))
        {
            warn(warnings, "uDAW built-in effects and sends were skipped.");
            return;
        }
        if (slot.vst3ClassId.isEmpty())
        {
            warn(warnings, "Some unloaded uDAW plug-ins had no DAWproject identity. Load the plug-in before exporting its preset.");
            return;
        }
        auto* device = devices.createNewChildElement("Vst3Plugin");
        device->setAttribute("deviceID", slot.vst3ClassId);
        device->setAttribute("deviceName", slot.name);
        if (slot.vst3Vendor.isNotEmpty()) device->setAttribute("deviceVendor", slot.vst3Vendor);
        device->setAttribute("deviceRole", instrument ? "instrument" : "audioFX");
        device->createNewChildElement("Enabled")->setAttribute("value", active && !slot.bypassed ? "true" : "false");
        if (slot.vst3Preset && slot.vst3Preset->getSize() <= PluginRuntime::maxPresetBytes)
        {
            const auto path = "plugins/" + String(++presets) + ".vstpreset";
            const auto& data = *slot.vst3Preset;
            archive.addEntry(new juce::MemoryInputStream(data.getData(), data.getSize(), false),
                             6, path, juce::Time::getCurrentTime());
            device->createNewChildElement("State")->setAttribute("path", path);
        }
        else
            warn(warnings, "Some VST3 plug-in presets were unavailable or too large.");
    }

    void writeTrack(Xml& structure, Xml& lanes, const Track& track, int index, const String& id)
    {
        auto* xml = structure.createNewChildElement("Track");
        xml->setAttribute("id", id);
        xml->setAttribute("name", track.name);
        xml->setAttribute("contentType", track.isGroup ? "tracks audio" : track.isMidi ? "notes" : "audio");
        auto* channel = xml->createNewChildElement("Channel");
        channel->setAttribute("id", id + "_channel");
        channel->setAttribute("role", index < 0 ? "master" : track.isGroup ? "submix" : "regular");
        channel->setAttribute("audioChannels", 2);
        channel->setAttribute("solo", track.mix.solo ? "true" : "false");
        if (index >= 0)
        {
            const auto group = ids.find(track.outputGroup);
            channel->setAttribute("destination", group == ids.end() ? String("master_channel") : group->second + "_channel");
        }
        if (track.instrument || !track.plugins.empty())
        {
            auto* devices = channel->createNewChildElement("Devices");
            if (track.instrument) writeDevice(*devices, *track.instrument, true, true);
            for (const auto& slot : track.plugins)
                writeDevice(*devices, slot, false, track.mix.effectsEnabled);
        }
        channel->createNewChildElement("Mute")->setAttribute("value", track.mix.muted ? "true" : "false");
        parameter(*channel, "Pan", id + "_pan", "normalized", 0.5 + track.mix.pan * 0.5);
        Xml* sends = nullptr;
        for (size_t slot = 0; slot < track.sends.size(); ++slot)
        {
            const auto& send = track.sends[slot];
            const auto target = ids.find(send.bus);
            if (target == ids.end()) continue;
            if (!sends) sends = channel->createNewChildElement("Sends");
            auto* item = sends->createNewChildElement("Send");
            item->setAttribute("type", send.point == BusSend::Point::preFader ? "pre" : "post");
            if (send.point == BusSend::Point::postFader)
                warn(warnings, "Post-fader sends without pan were exported as post-pan sends.");
            item->setAttribute("destination", target->second + "_channel");
            item->createNewChildElement("Enable")->setAttribute("value", track.mix.effectsEnabled ? "true" : "false");
            parameter(*item, "Volume", id + "_send_" + String(static_cast<int>(slot)), "linear", send.gain);
        }
        parameter(*channel, "Volume", id + "_volume", "linear", track.mix.gain);
        if (track.mix.eq != 0 || track.mix.reverb != 0 || track.mix.compression != 0 ||
            track.mix.graphicEq != GraphicEq{} || track.mix.dynamics != DynamicsSettings{} ||
            track.mix.sharedDelaySend != 0 || track.mix.sharedReverbSend != 0 || track.guitarRig)
            warn(warnings, "uDAW built-in effects and sends were skipped.");
        if (track.synth || track.sampleInstrument || track.drumKit)
            warn(warnings, "uDAW instruments were skipped. Their MIDI remains editable.");
        if (!track.dynamicsKey.isNull())
            warn(warnings, "Dynamics sidechain sources were skipped.");
        if (std::any_of(track.plugins.begin(), track.plugins.end(), [](const auto& slot) { return !slot.sidechainSource.isNull(); }))
            warn(warnings, "External plug-in sidechain sources were skipped.");
        if ((track.instrument && !track.instrument->automation.empty()) ||
            std::any_of(track.plugins.begin(), track.plugins.end(), [](const auto& slot) { return !slot.automation.empty(); }))
            warn(warnings, "Plug-in parameter curves were skipped.");
        if (track.cueSends != CueSends{})
            warn(warnings, "Headphone cue sends were skipped.");
        if (track.frozen)
            warn(warnings, "Frozen playback and take-lane organization were skipped.");
        auto* lane = lanes.createNewChildElement("Lanes");
        lane->setAttribute("track", id);
        lane->setAttribute("timeUnit", track.isMidi ? "beats" : "seconds");
        if (index >= 0 && !track.isGroup)
        {
            auto* clips = lane->createNewChildElement("Clips");
            if (track.isMidi)
            {
                for (const auto& clip : project.midiClips)
                    if (clip.track == track.id)
                    {
                        if (clip.takeLane == 0) writeMidi(*clips, clip, track);
                        else warn(warnings, "Frozen playback and take-lane organization were skipped.");
                    }
            }
            else
            {
                for (const auto& clip : project.clips)
                    if (clip.track == index && clip.lane == 0) writeAudio(*clips, clip);
                    else if (clip.track == index) warn(warnings, "Frozen playback and take-lane organization were skipped.");
            }
        }
        for (size_t field = 0; field < track.automation.size(); ++field)
        {
            const auto& envelope = track.automation[field];
            if (envelope.empty()) continue;
            if (field > 1 || track.automationLanes[field].bypassed)
            {
                warn(warnings, "Bypassed or unsupported automation lanes were skipped.");
                continue;
            }
            auto& automation = points(*lane, "Points", "seconds", id + (field == 0 ? "_volume" : "_pan"),
                                      field == 0 ? "linear" : "normalized");
            const auto shape = track.automationLanes[field].shape;
            if (shape == AutomationShape::smooth) warn(warnings, "Smooth automation was exported as linear.");
            for (const auto& point : envelope)
                putPoint(automation, point.time, field == 0 ? point.value * track.mix.gain / track.mix.gainAutomationReference
                                                           : 0.5 + point.value * 0.5,
                         shape == AutomationShape::stepped);
        }
    }

    void writeAudio(Xml& parent, const Clip& clip)
    {
        if (!clip.source || clip.duration() <= 0) return;
        if (clip.offlineFx) warn(warnings, "Offline FX takes were exported as rendered audio.");
        if (clip.compound) warn(warnings, "Compound clips were exported as rendered audio.");
        if (!clip.gainEnvelope.empty())
        {
            auto rendered = clip;
            const auto error = Session::bakeClipGainEnvelope(rendered, 1LL << 30, project.timing());
            if (error.isNotEmpty()) throw ImportError{error};
            warn(warnings, "Clip gain envelopes were rendered for export.");
            writeAudio(parent, rendered);
            return;
        }
        if (clip.loop && clip.loop->followsTempo())
        {
            auto rendered = clip;
            const auto error = Session::bakeAudioLoop(rendered, 1LL << 30, project.timing());
            if (error.isNotEmpty()) throw ImportError{error};
            warn(warnings, "Tempo-following audio loops were rendered for export.");
            writeAudio(parent, rendered);
            return;
        }
        const auto bake = clip.gain != 1 || clip.invertedPolarity;
        const auto key = std::tuple{clip.source->id, clip.gain, clip.invertedPolarity};
        auto it = assets.find(key);
        if (it == assets.end())
        {
            auto temporary = std::make_unique<juce::TemporaryFile>(".wav");
            if (!writeAudioAsset(clip, temporary->getFile(), bake))
                throw ImportError{"Could not write the audio for " + clip.displayName() + "."};
            const auto length = temporary->getFile().getSize();
            if (length <= 0 || length > (1LL << 30) || totalAudioBytes + length > (3LL << 30))
                throw ImportError{"The audio exceeds the supported DAWproject archive size."};
            totalAudioBytes += length;
            const auto basename = juce::File::createLegalFileName(clip.source->name.upToLastOccurrenceOf(".", false, false)).substring(0, 76);
            const auto path = "audio/" + String(assets.size() + 1) + "-" + (basename.isEmpty() ? "Audio" : basename) + ".wav";
            archive.addFile(temporary->getFile(), 0, path);
            media.push_back(std::move(temporary));
            it = assets.emplace(key, path).first;
        }
        if (bake) warn(warnings, "Clip gain and polarity were printed into the exported audio.");
        if (clip.fadeInShape != FadeShape::linear || clip.fadeOutShape != FadeShape::linear ||
            clip.fadeInOffset > 0 || clip.fadeOutOffset > 0)
            warn(warnings, "Custom or partial fades were exported as linear fades.");
        auto* xml = parent.createNewChildElement("Clip");
        xml->setAttribute("name", clip.displayName());
        xml->setAttribute("time", clip.start);
        xml->setAttribute("duration", clip.duration());
        xml->setAttribute("contentTimeUnit", "seconds");
        if (clip.loop)
        {
            xml->setAttribute("playStart", clip.sourceTime(0));
            xml->setAttribute("loopStart", clip.loop->begin);
            xml->setAttribute("loopEnd", clip.loop->end);
        }
        else
        {
            xml->setAttribute("playStart", clip.in);
            xml->setAttribute("playStop", clip.out);
        }
        xml->setAttribute("enable", clip.muted ? "false" : "true");
        xml->setAttribute("fadeTimeUnit", "seconds");
        if (clip.fadeIn > 0) xml->setAttribute("fadeInTime", clip.fadeIn);
        if (clip.fadeOut > 0) xml->setAttribute("fadeOutTime", clip.fadeOut);
        auto* audio = xml->createNewChildElement("Audio");
        audio->setAttribute("duration", clip.source->duration());
        audio->setAttribute("sampleRate", juce::roundToInt(clip.source->rate));
        audio->setAttribute("channels", clip.source->channels());
        audio->createNewChildElement("File")->setAttribute("path", it->second);
    }

    void writeMidi(Xml& parent, const MidiClip& clip, const Track& track)
    {
        if (!clip.pattern) return;
        if (!clip.patternLink.isNull()) warn(warnings, "Linked MIDI copies were exported as independent patterns.");
        const auto expanded = sliceMidiClip(clip, clip.beat, clip.end(), clip.beat, true, true);
        if (!expanded)
            throw ImportError{"Could not expand the MIDI notes in " + clip.name + "."};
        if (clip.drummer || clip.steps)
            warn(warnings, "Generated patterns were exported as editable MIDI notes.");
        auto* xml = parent.createNewChildElement("Clip");
        xml->setAttribute("name", clip.name);
        xml->setAttribute("time", clip.beat);
        xml->setAttribute("duration", clip.length);
        xml->setAttribute("contentTimeUnit", "beats");
        xml->setAttribute("enable", clip.muted ? "false" : "true");
        const auto& controls = expanded->pattern->controls;
        auto* musical = controls.empty() ? xml : xml->createNewChildElement("Lanes");
        auto* notes = musical->createNewChildElement("Notes");
        const auto timing = project.timing();
        for (const auto& note : expanded->pattern->notes)
        {
            const auto key = transposedMidiKey(clip, track, timing, clip.beat + note.beat, note.key);
            if (!juce::isPositiveAndBelow(key, 128))
                continue;
            auto* entry = notes->createNewChildElement("Note");
            entry->setAttribute("time", note.beat);
            entry->setAttribute("duration", note.length);
            entry->setAttribute("key", key);
            entry->setAttribute("channel", note.channel - 1);
            entry->setAttribute("vel", note.velocity / 127.0);
        }
        std::map<std::pair<int, int>, Xml*> controllerLanes;
        for (const auto& control : controls)
        {
            if (control.isProgramChange())
            {
                warn(warnings, "MIDI program changes were skipped. Export a Standard MIDI File to preserve them.");
                continue;
            }
            const auto bend = (control.status & 0xf0) == 0xe0;
            const auto key = std::pair{control.status, bend ? 0 : control.first};
            auto& lane = controllerLanes[key];
            if (lane == nullptr)
            {
                lane = musical->createNewChildElement("Points");
                lane->setAttribute("unit", "normalized");
                auto* target = lane->createNewChildElement("Target");
                target->setAttribute("expression", bend ? "pitchBend" : "channelController");
                target->setAttribute("channel", control.status & 15);
                if (!bend) target->setAttribute("controller", control.first);
            }
            putPoint(*lane, control.beat, bend ? ((control.second << 7) | control.first) / 16383.0
                                               : control.second / 127.0, true);
        }
    }

    const dawProject::Export& request;
    const Arrangement& project;
    juce::StringArray& warnings;
    std::map<juce::Uuid, String> ids;
    std::map<std::tuple<juce::Uuid, float, bool>, String> assets;
    std::vector<std::unique_ptr<juce::TemporaryFile>> media;
    juce::ZipFile::Builder archive;
    int64_t totalAudioBytes = 0;
    int presets = 0;
};
}

dawProject::Export dawProject::prepareExport(const Session& session, String title)
{
    Export result{session.arrangement(), session.projectSongMetadata(), std::move(title)};
    const auto forSlot = [](PluginSlot& slot) {
        if (slot.live)
        {
            auto preset = slot.live->captureVst3Preset();
            const auto capturedId = PluginRuntime::presetClassId(preset);
            if (capturedId.isNotEmpty()) slot.vst3ClassId = capturedId;
            const auto vendor = slot.live->description().manufacturerName;
            if (vendor.isNotEmpty()) slot.vst3Vendor = vendor;
            slot.vst3Preset.reset();
            if (capturedId.isNotEmpty() && preset.getSize() <= PluginRuntime::maxPresetBytes)
                slot.vst3Preset = std::make_shared<juce::MemoryBlock>(std::move(preset));
            slot.live.reset();
        }
        slot.savedState.reset();
    };
    const auto forTrack = [&](Track& track) {
        for (auto& slot : track.plugins) forSlot(slot);
        if (track.instrument) forSlot(*track.instrument);
    };
    forTrack(result.project.master);
    for (auto& track : result.project.tracks) forTrack(track);
    return result;
}

String dawProject::write(const Export& request, const juce::File& file, juce::StringArray& warnings) try
{
    if (!file.hasFileExtension(extension) || !file.getParentDirectory().isDirectory())
        return "Choose a destination with the .dawproject extension.";
    return Writer(request, warnings).write(file);
}
catch (const ImportError& error)
{
    return error.message;
}
catch (const std::exception&)
{
    return "Could not export the DAWproject file.";
}

#if defined(UDAW_ENABLE_TESTS)
int runDawProjectTest(const juce::File& fixture, const juce::File& destination)
{
    const juce::TemporaryFile exchange(".dawproject");
    const auto exportFile = destination == juce::File{} ? exchange.getFile() : destination;
    const auto fail = [](int code, const String& detail = {}) {
        if (detail.isNotEmpty()) std::fprintf(stderr, "%s\n", detail.toRawUTF8());
        return code;
    };
    if (fixture != juce::File{})
    {
        PreparedProject imported;
        if (const auto error = Session::prepareDawProject(fixture, imported); error.isNotEmpty()) return fail(211, error);
        if (imported.arrangement.clips.empty() && imported.arrangement.midiClips.empty()) return 212;
        auto session = std::make_unique<Session>();
        if (const auto error = session->installProject(std::move(imported), true); error.isNotEmpty()) return fail(213, error);
        juce::StringArray warnings;
        if (const auto error = dawProject::write(dawProject::prepareExport(*session, fixture.getFileNameWithoutExtension()),
                                                 exportFile, warnings); error.isNotEmpty())
            return fail(214, error);
        PreparedProject reopened;
        const auto error = Session::prepareDawProject(exportFile, reopened);
        return error.isEmpty() ? 0 : fail(215, error);
    }
    const juce::TemporaryFile sourceFile(".dawproject"), nativeFolder(".udaw-test");
    const juce::ScopeGuard cleanup{[&] { nativeFolder.getFile().deleteRecursively(); }};
    const auto wav = std::make_shared<AudioSource>();
    wav->name = "Fixture.wav";
    wav->rate = 48000;
    wav->samples.setSize(1, 48000);
    for (int i = 0; i < 48000; ++i) wav->samples.setSample(0, i, static_cast<float>(i % 47) / 100);
    Clip asset;
    asset.source = wav;
    const juce::TemporaryFile media(".wav");
    if (!writeAudioAsset(asset, media.getFile(), false)) return 216;
    constexpr auto vstId = "00112233445566778899AABBCCDDEEFF";
    const auto writeFixture = [&](const juce::File& output, bool hasAudio) {
        constexpr char presetBytes[] = "VST3____00112233445566778899AABBCCDDEEFF________";
        constexpr auto xml = R"xml(<Project version="1.0">
<Application name="Independent fixture" version="1"/>
<Transport><Tempo id="bpm" unit="bpm" value="120"/><TimeSignature id="sig" numerator="4" denominator="4"/></Transport>
<Structure>
  <Track id="m" name="Master" contentType="audio"><Channel id="mc" role="master">
    <Volume id="mv" unit="linear" value="1"/><Pan id="mp" unit="normalized" value="0.5"/>
  </Channel></Track>
  <Track id="g" name="Bus" contentType="tracks audio"><Channel id="gc" role="submix" destination="mc">
    <Volume unit="decibel" value="-6"/></Channel></Track>
  <Track id="a" name="Guitar" contentType="audio"><Channel id="ac" destination="gc" role="regular">
    <Devices><Vst3Plugin deviceID="00112233445566778899AABBCCDDEEFF" deviceName="Unavailable FX" deviceRole="audioFX">
      <Enabled value="false"/><State path="plugins/FX.vstpreset"/></Vst3Plugin></Devices>
    <Mute value="true"/><Pan id="ap" unit="normalized" value="0.25"/>
    <Sends><Send destination="gc" type="post"><Volume unit="linear" value="0.25"/></Send></Sends>
  </Channel></Track>
  <Track id="n" name="Keys" contentType="notes"><Channel id="nc" role="regular" destination="mc"/></Track>
</Structure>
<Arrangement><Lanes timeUnit="beats">
  <Lanes track="m">
    <Points timeUnit="seconds" unit="linear"><Target parameter="mv"/><RealPoint time="0" value="1"/>
      <RealPoint time="4" value="0.25"/></Points>
    <Points timeUnit="seconds" unit="normalized"><Target parameter="mp"/><RealPoint time="0" value="0.5" interpolation="hold"/>
      <RealPoint time="2" value="1" interpolation="hold"/></Points>
  </Lanes>
  <Lanes track="a"><Clips><Clip name="Take A" time="4" duration="1.5"><Clips>
    <Clip time="0" duration="1.5" contentTimeUnit="seconds" playStart="0.125" fadeTimeUnit="seconds" fadeInTime="0.02">
      <Audio channels="1" sampleRate="48000" duration="1"><File path="audio/take.wav"/></Audio>
    </Clip></Clips></Clip></Clips>
    <Points timeUnit="seconds" unit="normalized"><Target parameter="ap"/><RealPoint time="0" value="0.25" interpolation="hold"/>
      <RealPoint time="4" value="0.75" interpolation="hold"/></Points>
  </Lanes>
  <Lanes track="n"><Clips><Clip name="Lead" time="8" duration="3" loopStart="0" loopEnd="2" playStart="0">
    <Lanes><Notes id="phrase"><Note time="0" duration="0.5" key="64" channel="1" vel="0.5"/></Notes>
      <Points unit="normalized"><Target expression="channelController" channel="1" controller="64"/>
        <RealPoint time="0" value="1" interpolation="hold"/><RealPoint time="0.75" value="0" interpolation="hold"/>
      </Points></Lanes>
  </Clip><Clip name="Alias" time="12" duration="2" reference="phrase"/></Clips></Lanes>
</Lanes><Markers timeUnit="beats"><Marker name="Intro" time="0"/><Marker name="Chorus" time="8"/></Markers>
<TempoAutomation timeUnit="beats" unit="bpm"><Target parameter="bpm"/>
  <RealPoint time="0" value="120" interpolation="hold"/><RealPoint time="4" value="120" interpolation="linear"/>
  <RealPoint time="8" value="90" interpolation="hold"/></TempoAutomation>
<TimeSignatureAutomation timeUnit="beats"><Target parameter="sig"/><TimeSignaturePoint time="8" numerator="3" denominator="4"/></TimeSignatureAutomation>
</Arrangement></Project>)xml";
        juce::ZipFile::Builder archive;
        const auto stamp = juce::Time::getCurrentTime();
        archive.addEntry(new juce::MemoryInputStream(xml, std::strlen(xml), false), 6, "project.xml", stamp);
        const auto metadata = juce::parseXML("<MetaData><Title>Fixture</Title><Artist>Artist</Artist><Year>2026</Year></MetaData>");
        addZipXml(archive, *metadata, "metadata.xml");
        archive.addEntry(new juce::MemoryInputStream(presetBytes, sizeof(presetBytes) - 1, true), 6, "plugins/FX.vstpreset", stamp);
        if (hasAudio) archive.addFile(media.getFile(), 0, "audio/take.wav");
        auto out = output.createOutputStream();
        return out && archive.writeToStream(*out, nullptr);
    };
    if (!writeFixture(sourceFile.getFile(), true)) return 217;
    PreparedProject imported;
    if (const auto error = Session::prepareDawProject(sourceFile.getFile(), imported); error.isNotEmpty()) return fail(218, error);
    {
        juce::MemoryBlock archiveBytes, mediaBytes;
        if (!sourceFile.getFile().loadFileAsData(archiveBytes) || !media.getFile().loadFileAsData(mediaBytes)) return 242;
        auto* begin = static_cast<unsigned char*>(archiveBytes.getData());
        const auto* wave = static_cast<const unsigned char*>(mediaBytes.getData());
        const auto end = begin + archiveBytes.getSize();
        const auto audio = std::search(begin, end, wave, wave + mediaBytes.getSize());
        if (audio == end || mediaBytes.getSize() < 256) return 242;
        audio[255] ^= 1;
        const juce::TemporaryFile damaged(".dawproject");
        PreparedProject rejected;
        if (!damaged.getFile().replaceWithData(archiveBytes.getData(), archiveBytes.getSize()) ||
            Session::prepareDawProject(damaged.getFile(), rejected).isEmpty())
            return 242;
    }
    const auto& original = imported.arrangement;
    if (original.master.automation[0] != Envelope{{0, 1}, {4, 0.25f}} ||
        original.master.automation[1] != Envelope{{0, 0}, {2, 1}} ||
        original.master.automationLanes[1].shape != AutomationShape::stepped ||
        original.tracks.size() != 3 || !original.tracks[0].isGroup || !original.tracks[1].mix.muted ||
        original.tracks[1].mix.pan != -0.5f || original.tracks[1].automation[1].size() != 2 ||
        original.tracks[1].outputGroup != original.tracks[0].id || original.tracks[1].plugins.size() != 1 ||
        original.tracks[1].sends[0] != BusSend{original.tracks[0].id, 0.25f} ||
        original.tracks[1].plugins[0].vst3ClassId != vstId || !original.tracks[1].plugins[0].vst3Preset ||
        !original.tracks[1].plugins[0].bypassed || original.clips.size() != 1 ||
        original.clips[0].displayName() != "Take A" || std::abs(original.clips[0].start - 2.0) > epsilon ||
        std::abs(original.clips[0].in - 0.125) > epsilon || std::abs(original.clips[0].fadeIn - 0.02) > epsilon ||
        original.clips[0].source->samples.getNumSamples() != 48000 || original.midiClips.size() != 3 ||
        original.midiClips.front().pattern->controls.size() != 2 ||
        original.midiClips.back().pattern->notes.size() != 1 || original.midiClips.back().pattern->notes[0].channel != 2 ||
        original.markers.size() != 2 || original.timing().atBar(3).meter.numerator != 3 ||
        std::abs(original.timing().bpmAtTime(original.timing().timeAtQuarter(6)) - 105) > epsilon ||
        imported.metadata[SongField::title] != "Fixture")
        return 219;
    const auto expectedClip = original.clips[0];
    const auto expectedMaster = original.master;
    {
        Arrangement render;
        render.master = expectedMaster;
        render.tracks.emplace_back();
        render.clips.push_back(expectedClip);
        render.clips.front().track = 0;
        render.clips.front().fadeIn = 0;
        auto mixer = std::make_unique<Mixer>(48000, render.tracks.size());
        float left = 0, right = 0;
        float* outputs[]{&left, &right};
        const auto frame = 96010;
        mixer->render(render, outputs, 2, 1, frame);
        const auto expectedGain = 1.0 - 0.75 * frame / 192000.0;
        if (std::abs(left) > 1e-6f || std::abs(right - 0.41 * expectedGain) > 1e-5f)
            return fail(228, "Master volume and pan automation did not reach the mix.");
    }
    const auto native = nativeFolder.getFile().getChildFile("Project.udaw");
    auto session = std::make_unique<Session>();
    if (session->installProject(std::move(imported), true).isNotEmpty()) return 220;
    if (const auto error = session->saveProject(native); error.isNotEmpty()) return fail(221, error);
    if (const auto error = session->openProject(native, nullptr, {}, true); error.isNotEmpty()) return fail(222, error);
    auto request = dawProject::prepareExport(*session, "Fallback title");
    if (request.project.master.automation != expectedMaster.automation ||
        request.project.master.automationLanes != expectedMaster.automationLanes)
        return fail(229, "Master automation did not survive a native project save and reopen.");
    auto& clip = request.project.clips[0];
    clip.gain = 0.5f;
    clip.invertedPolarity = true;
    juce::StringArray warnings;
    if (const auto error = dawProject::write(request, exportFile, warnings); error.isNotEmpty()) return fail(223, error);
    PreparedProject roundTrip;
    if (const auto error = Session::prepareDawProject(exportFile, roundTrip); error.isNotEmpty()) return fail(224, error);
    const auto& result = roundTrip.arrangement;
    if (result.clips.size() != 1 || result.midiClips.size() != 3 || result.tracks.size() != 3 ||
        result.tracks[1].sends[0] != BusSend{result.tracks[0].id, 0.25f} ||
        result.tracks[1].plugins.size() != 1 || !result.tracks[1].plugins[0].vst3Preset ||
        *result.tracks[1].plugins[0].vst3Preset != *request.project.tracks[1].plugins[0].vst3Preset ||
        std::abs(result.clips[0].in - expectedClip.in) > epsilon ||
        std::abs(result.clips[0].duration() - expectedClip.duration()) > epsilon ||
        std::abs(result.clips[0].source->samples.getSample(0, 10) + 0.05f) > 1e-5f ||
        std::abs(result.timing().timeAtBar(3) - request.project.timing().timeAtBar(3)) > 1e-5 ||
        result.tracks[1].automation[1] != request.project.tracks[1].automation[1] ||
        result.master.automation != expectedMaster.automation || result.master.automationLanes != expectedMaster.automationLanes ||
        result.midiClips.front().pattern->controls != request.project.midiClips.front().pattern->controls)
        return 225;
    const juce::TemporaryFile missing(".dawproject");
    if (!writeFixture(missing.getFile(), false)) return 226;
    const auto failure = Session::prepareDawProject(missing.getFile(), roundTrip);
    if (!failure.contains("audio/take.wav") || roundTrip.arrangement.clips.size() != 1) return 227;

    const juce::TemporaryFile warpMedia(".wav"), hybrid(".dawproject");
    wav->samples.setSize(1, 4 * 48000);
    wav->samples.clear();
    for (int i = 96000; i < 98400; ++i)
        wav->samples.setSample(0, i, 0.6f * std::sin(static_cast<float>(i) * juce::MathConstants<float>::pi / 40.0f));
    if (!writeAudioAsset(asset, warpMedia.getFile(), false)) return 230;
    {
        const auto xml = juce::parseXML(R"xml(<Project version="1.0">
<Transport><Tempo id="bpm" unit="bpm" value="120"/><TimeSignature numerator="4" denominator="4"/></Transport>
<Structure><Track id="hybrid" name="Hybrid" contentType="audio notes"><Channel id="hc" role="regular">
  <Volume id="hv" unit="linear" value="1"/><Pan id="hp" unit="normalized" value="0.5"/>
</Channel></Track></Structure>
<Arrangement><Lanes timeUnit="beats"><Lanes track="hybrid">
  <Clips><Clip time="0" duration="8" contentTimeUnit="beats" name="Warped">
    <Warps timeUnit="beats" contentTimeUnit="seconds"><Audio channels="1" sampleRate="48000" duration="4"><File path="audio/warp.wav"/></Audio>
      <Warp time="0" contentTime="0"/><Warp time="8" contentTime="4"/>
    </Warps>
  </Clip><Clip time="0" duration="1"><Notes><Note time="0" duration="0.5" key="64" channel="1" vel="0.5"/></Notes></Clip></Clips>
  <Points unit="linear"><Target parameter="hv"/><RealPoint time="0" value="1"/><RealPoint time="4" value="0.5"/></Points>
  <Points unit="normalized"><Target parameter="hp"/><RealPoint time="0" value="0.5" interpolation="hold"/>
    <RealPoint time="4" value="0.25" interpolation="hold"/></Points>
</Lanes></Lanes><TempoAutomation timeUnit="beats" unit="bpm"><Target parameter="bpm"/>
  <RealPoint time="0" value="120" interpolation="hold"/><RealPoint time="4" value="60" interpolation="hold"/>
</TempoAutomation></Arrangement></Project>)xml");
        if (!xml) return 230;
        juce::ZipFile::Builder archive;
        addZipXml(archive, *xml, "project.xml");
        archive.addFile(warpMedia.getFile(), 0, "audio/warp.wav");
        auto stream = hybrid.getFile().createOutputStream();
        if (!stream || !archive.writeToStream(*stream, nullptr)) return 230;
    }
    PreparedProject hybridProject;
    if (const auto error = Session::prepareDawProject(hybrid.getFile(), hybridProject); error.isNotEmpty()) return fail(231, error);
    const auto& mixed = hybridProject.arrangement;
    if (mixed.tracks.size() != 2 || !mixed.tracks[0].isMidi || mixed.tracks[1].isMidi ||
        mixed.tracks[0].automation[0] != Envelope{{0, 1}, {2, 0.5f}} ||
        mixed.tracks[0].automation[1] != Envelope{{0, 0}, {2, -0.5f}} ||
        mixed.tracks[0].automation != mixed.tracks[1].automation ||
        mixed.tracks[0].automationLanes != mixed.tracks[1].automationLanes || mixed.midiClips.size() != 1)
        return fail(232, "The split audio and MIDI tracks did not retain matching gain and pan automation.");
    if (mixed.clips.size() != 2 || mixed.clips[0].track != 1 || mixed.clips[1].track != 1 ||
        std::abs(mixed.clips[0].end() - 2) > epsilon || std::abs(mixed.clips[1].start - 2) > epsilon ||
        std::abs(mixed.clips[1].end() - 6) > epsilon ||
        mixed.clips[0].source->samples.getMagnitude(0, 96000) != 0 ||
        mixed.clips[1].source->samples.getMagnitude(0, 2400) < 0.1f)
        return fail(233, "The warped transient did not line up with the tempo change.");
    {
        const juce::TemporaryFile nested(".dawproject");
        const auto xml = juce::parseXML(R"xml(<Project version="1.0">
<Application name="Nested submix test" version="1"/>
<Transport><Tempo id="bpm" unit="bpm" value="120"/><TimeSignature numerator="4" denominator="4"/></Transport>
<Structure>
  <Track id="outer" name="Outer" contentType="tracks"><Channel id="outerc" role="submix"/>
    <Track id="inner" name="Inner" contentType="tracks"><Channel id="innerc" role="submix" destination="outerc"/>
      <Track id="keys" name="Keys" contentType="notes"><Channel id="keysc" role="regular" destination="innerc"/></Track>
    </Track>
  </Track>
</Structure>
<Arrangement><Lanes timeUnit="beats"><Clips track="keys"><Clip time="0" duration="4" contentTimeUnit="beats">
  <Notes><Note time="0" duration="1" channel="0" key="60" vel="0.8"/></Notes>
</Clip></Clips></Lanes></Arrangement>
</Project>)xml");
        if (!xml) return 234;
        {
            juce::ZipFile::Builder archive;
            addZipXml(archive, *xml, "project.xml");
            auto output = nested.getFile().createOutputStream();
            if (!output || !archive.writeToStream(*output, nullptr)) return 234;
        }
        PreparedProject nestedProject;
        if (const auto error = Session::prepareDawProject(nested.getFile(), nestedProject); error.isNotEmpty())
            return fail(234, error);
        const auto& tracks = nestedProject.arrangement.tracks;
        if (tracks.size() != 3 || !tracks[1].isGroup || !tracks[1].outputGroup.isNull() ||
            tracks[2].outputGroup != tracks[1].id || nestedProject.info.exchangeWarnings.isEmpty())
            return fail(234, "Nested group routing was not normalized.");
        const auto nestedNative = native.getSiblingFile("Nested.udaw");
        if (const auto error = session->installProject(std::move(nestedProject), true); error.isNotEmpty()) return fail(234, error);
        if (const auto error = session->saveProject(nestedNative); error.isNotEmpty()) return fail(234, error);
        if (const auto error = session->openProject(nestedNative, nullptr, {}, true); error.isNotEmpty()) return fail(234, error);

        auto reset = dawProject::prepareExport(*session, "Timing reset and transpose");
        reset.project.tempoChanges = {{2, 90, {3, 4}}, TempoChange::inherited(3)};
        auto& midi = reset.project.midiClips.front();
        auto pattern = std::make_shared<MidiPattern>(*midi.pattern);
        pattern->notes.push_back({1, 0.5, 120});
        midi.transpose = 12;
        midi.pattern = std::move(pattern);
        const juce::TemporaryFile resetFile(".dawproject");
        if (const auto error = dawProject::write(reset, resetFile.getFile(), warnings); error.isNotEmpty()) return fail(235, error);
        PreparedProject resetProject;
        if (const auto error = Session::prepareDawProject(resetFile.getFile(), resetProject); error.isNotEmpty()) return fail(235, error);
        const auto timing = resetProject.arrangement.timing();
        if (timing.atBar(2).bpm != 90 || timing.atBar(2).meter != TimeSignature{3, 4} ||
            timing.atBar(3).bpm != 120 || timing.atBar(3).meter != TimeSignature{4, 4})
            return fail(235, "Returning to the project tempo and meter did not survive export.");
        const auto& midiResult = resetProject.arrangement.midiClips;
        if (midiResult.size() != 1 || midiResult.front().pattern->notes.size() != 1 ||
            midiResult.front().pattern->notes.front().key != 72)
            return fail(236, "An out-of-range transposed note was exported.");
    }
    return 0;
}
#endif
