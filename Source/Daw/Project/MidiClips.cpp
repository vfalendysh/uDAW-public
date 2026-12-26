#include "ProjectInternal.h"
#include <algorithm>
#include <set>

namespace udaw::project
{
bool readEditLock(const juce::DynamicObject& data, EditLock& lock, int revision)
{
    if (revision < editLockVersion || !data.hasProperty("editLock")) return true;
    const auto& value = data.getProperty("editLock");
    const auto mode = static_cast<int>(value);
    if (!value.isInt() || mode < 0 || mode > static_cast<int>(EditLock::all)) return false;
    lock = static_cast<EditLock>(mode);
    return true;
}

void encodeTakeMetadata(juce::DynamicObject& row, bool starred, const std::optional<CompSource>& source)
{
    if (starred) row.setProperty("starred", true);
    if (source)
        row.setProperty("compSource", object({{"id", source->id.toString()}, {"lane", source->lane}, {"offset", source->offset}}));
}

bool readTakeMetadata(const juce::DynamicObject& row, int revision, bool& starred, std::optional<CompSource>& source)
{
    if (revision < takeManagementVersion) return true;
    if (row.hasProperty("starred"))
    {
        const auto& value = row.getProperty("starred");
        if (!value.isBool()) return false;
        starred = static_cast<bool>(value);
    }
    if (row.hasProperty("compSource"))
    {
        const auto* data = row.getProperty("compSource").getDynamicObject();
        if (!data) return false;
        const auto& id = data->getProperty("id");
        const auto& lane = data->getProperty("lane");
        CompSource origin{juce::Uuid(id.toString()), static_cast<int>(lane), 0};
        if (!id.isString() || origin.id.isNull() || id.toString() != origin.id.toString() ||
            !lane.isInt() || origin.lane < 1 || origin.lane > Clip::maxTakeLane ||
            !readNumber(*data, "offset", origin.offset)) return false;
        source = origin;
    }
    return true;
}

juce::var encodeMidiClip(const MidiClip& clip)
{
    juce::Array<juce::var> notes, controls;
    for (const auto& note : clip.pattern->notes)
    {
        juce::Array<juce::var> data {note.beat, note.length, note.key, note.velocity, note.channel};
        if (note.chance != 100 || note.chanceGroup != 0)
        {
            data.add(note.chance);
            data.add(note.chanceGroup);
        }
        notes.add(std::move(data));
    }
    for (const auto& control : clip.pattern->controls)
        controls.add(juce::Array<juce::var> {control.beat, control.status, control.first, control.second});
    auto result = object({{"id", clip.id.toString()}, {"track", clip.track.toString()}, {"name", clip.name},
                   {"beat", clip.beat}, {"length", clip.length}, {"patternBeats", clip.pattern->beats},
                   {"muted", clip.muted}, {"notes", notes}, {"controls", controls}});
    juce::Array<juce::var> processed;
    for (size_t i = 0; i < clip.pattern->notes.size(); ++i)
        if (clip.pattern->notes[i].processed) processed.add(static_cast<int>(i));
    if (!processed.isEmpty()) result.getDynamicObject()->setProperty("processedNotes", processed);
    if (clip.transpose != 0)
        result.getDynamicObject()->setProperty("transpose", clip.transpose);
    if (!clip.clipGroup.isNull())
        result.getDynamicObject()->setProperty("clipGroup", clip.clipGroup.toString());
    if (clip.editLock != EditLock::none)
        result.getDynamicObject()->setProperty("editLock", static_cast<int>(clip.editLock));
    if (clip.takeLane > 0) result.getDynamicObject()->setProperty("takeLane", clip.takeLane);
    encodeTakeMetadata(*result.getDynamicObject(), clip.starred, clip.compSource);
    if (!clip.patternLink.isNull()) result.getDynamicObject()->setProperty("patternLink", clip.patternLink.toString());
    if (!clip.launcherSource.isNull()) result.getDynamicObject()->setProperty("launcherSource", clip.launcherSource.toString());
    if (clip.chanceRepeatOffset != 0)
        result.getDynamicObject()->setProperty("chanceRepeatOffset", clip.chanceRepeatOffset);
    if (clip.band)
    {
        const auto& part = *clip.band;
        result.getDynamicObject()->setProperty("band", object({
            {"controls", encodeNumbers(std::array{static_cast<int>(part.player), part.style, part.variation,
                part.feel, part.complexity, part.intensity, part.fills})},
            {"harmony", part.harmony.toString()}, {"rhythm", part.rhythm.toString()}
        }));
    }
    if (clip.drummer)
    {
        const auto& d = *clip.drummer;
        result.getDynamicObject()->setProperty("drummerDesign", encodeNumbers(std::array{
            d.style, d.intensity, d.complexity, d.kit, d.accents, d.energy, d.pulses, d.unit, d.variation, d.fill ? 1 : 0}));
        if (d.grooveVariation >= 0)
            result.getDynamicObject()->setProperty("grooveVariation", d.grooveVariation);
        if (!d.rhythm.isNull())
        {
            juce::Array<juce::var> ticks;
            for (const auto tick : d.attacks) ticks.add(tick);
            result.getDynamicObject()->setProperty("drumRhythm", object({{"track", d.rhythm.toString()}, {"ticks", ticks}}));
        }
    }
    if (clip.steps)
        result.getDynamicObject()->setProperty("stepDesign", encodeDrumSteps(*clip.steps));
    return result;
}

bool decodeMidiClips(const juce::DynamicObject& root, Arrangement& state, int revision)
{
    if (!root.hasProperty("midiClips"))
        return true;
    const auto* rows = root.getProperty("midiClips").getArray();
    if (rows == nullptr || rows->size() > 4096)
        return false;
    std::set<juce::Uuid> identities;
    struct LinkedPattern
    {
        std::shared_ptr<const MidiPattern> notes;
        std::shared_ptr<const DrumSteps> steps;
    };
    std::map<juce::Uuid, LinkedPattern> linkedPatterns;
    const auto number = [](const juce::var& value) { return value.isInt() || value.isDouble() || value.isInt64(); };
    for (const auto& value : *rows)
    {
        const auto* row = value.getDynamicObject();
        if (!row)
            return false;
        MidiClip clip;
        if (row->hasProperty("launcherSource"))
        {
            const auto& field = row->getProperty("launcherSource");
            const auto text = field.toString();
            clip.launcherSource = juce::Uuid(text);
            if (!field.isString() || clip.launcherSource.isNull() || clip.launcherSource.toString() != text)
                return false;
        }
        MidiPattern pattern;
        clip.id = juce::Uuid(row->getProperty("id").toString());
        clip.track = juce::Uuid(row->getProperty("track").toString());
        clip.name = row->getProperty("name").toString();
        if (!readEditLock(*row, clip.editLock, revision) || !readTakeMetadata(*row, revision, clip.starred, clip.compSource)) return false;
        if (revision >= midiTakeVersion && row->hasProperty("takeLane"))
        {
            const auto& lane = row->getProperty("takeLane");
            clip.takeLane = static_cast<int>(lane);
            if (!lane.isInt() || clip.takeLane < 0 || clip.takeLane > Clip::maxTakeLane) return false;
        }
        if (revision >= clipGroupsVersion && row->hasProperty("clipGroup"))
        {
            const auto& group = row->getProperty("clipGroup");
            clip.clipGroup = juce::Uuid(group.toString());
            if (!group.isString() || clip.clipGroup.isNull() || clip.clipGroup.toString() != group.toString())
                return false;
        }
        const auto& muted = row->getProperty("muted");
        const auto* notes = row->getProperty("notes").getArray();
        const auto* controls = row->getProperty("controls").getArray();
        if (clip.id.isNull()) return false;
        if (!identities.insert(clip.id).second)
        {
            // Older builds restored a main-lane pattern with its former ID even
            // when the active copy had moved to another track or take lane.
            const auto* alternatives = root.getProperty("trackAlternatives").getArray();
            const auto previous = std::find_if(state.midiClips.begin(), state.midiClips.end(),
                [&](const MidiClip& item) { return item.id == clip.id; });
            if (previous == state.midiClips.end() || (previous->track == clip.track && previous->takeLane == clip.takeLane))
                return false;
            const auto isAlternative = [&](const MidiClip& item) {
                return item.takeLane == 0 && alternatives && std::any_of(alternatives->begin(), alternatives->end(),
                    [&](const juce::var& entry) { return entry.getProperty("track", {}).toString() == item.track.toString(); });
            };
            auto* restored = isAlternative(clip) ? &clip : isAlternative(*previous) ? &*previous : nullptr;
            if (!restored) return false;
            do { restored->id = juce::Uuid(); } while (!identities.insert(restored->id).second);
        }
        if (clip.name.trim().isEmpty() || clip.name.length() > 120 ||
            !muted.isBool() || notes == nullptr || controls == nullptr ||
            static_cast<size_t>(notes->size() + controls->size()) > MidiPattern::maxEvents ||
            !readNumber(*row, "beat", clip.beat) || clip.beat < 0 ||
            !readNumber(*row, "length", clip.length) || clip.length <= 0 ||
            clip.end() > state.timing().quarterAtTime(Session::maxTime) ||
            !readNumber(*row, "patternBeats", pattern.beats) ||
            std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& track) { return track.isMidi && track.id == clip.track; }))
            return false;
        for (const auto& entry : *notes)
        {
            const auto* fields = entry.getArray();
            if (fields == nullptr || (fields->size() != 5 && (revision < soundDesignVersion || fields->size() != 7)) ||
                !number((*fields)[0]) || !number((*fields)[1]) ||
                !(*fields)[2].isInt() || !(*fields)[3].isInt() || !(*fields)[4].isInt())
                return false;
            pattern.notes.push_back({static_cast<double>((*fields)[0]), static_cast<double>((*fields)[1]),
                                     static_cast<int>((*fields)[2]), static_cast<int>((*fields)[3]), static_cast<int>((*fields)[4])});
            if (fields->size() == 7)
            {
                if (!(*fields)[5].isInt() || !(*fields)[6].isInt()) return false;
                pattern.notes.back().chance = static_cast<int>((*fields)[5]);
                pattern.notes.back().chanceGroup = static_cast<int>((*fields)[6]);
            }
        }
        for (const auto& entry : *controls)
        {
            const auto* fields = entry.getArray();
            if (fields == nullptr || fields->size() != 4 || !number((*fields)[0]) ||
                !(*fields)[1].isInt() || !(*fields)[2].isInt() || !(*fields)[3].isInt())
                return false;
            pattern.controls.push_back({static_cast<double>((*fields)[0]), static_cast<int>((*fields)[1]),
                                        static_cast<int>((*fields)[2]), static_cast<int>((*fields)[3])});
        }
        if (row->hasProperty("processedNotes"))
        {
            const auto* processed = row->getProperty("processedNotes").getArray();
            if (!processed || processed->size() > notes->size()) return false;
            for (const auto& index : *processed)
            {
                if (!index.isInt() || !juce::isPositiveAndBelow(static_cast<int>(index), notes->size())) return false;
                auto& note = pattern.notes[static_cast<size_t>(static_cast<int>(index))];
                if (note.processed) return false;
                note.processed = true;
            }
        }
        if (!pattern.valid())
            return false;
        if (revision >= regionSettingsVersion && row->hasProperty("transpose"))
        {
            const auto& shift = row->getProperty("transpose");
            if (!shift.isInt() || static_cast<int>(shift) < -24 || static_cast<int>(shift) > 24)
                return false;
            clip.transpose = static_cast<int>(shift);
        }
        if (revision >= masterAutomationAndMidiChanceVersion && row->hasProperty("chanceRepeatOffset"))
        {
            const auto& offset = row->getProperty("chanceRepeatOffset");
            if (!offset.isInt() || static_cast<int>(offset) < 0)
                return false;
            clip.chanceRepeatOffset = static_cast<int>(offset);
        }
        if (revision >= soundDesignVersion && row->hasProperty("drummerDesign"))
        {
            std::array<int, 10> values {};
            if (!decodeNumbers(row->getProperty("drummerDesign"), values) || !juce::isPositiveAndBelow(values[9], 2))
                return false;
            clip.drummer = DrummerRegion{values[0], values[1], values[2], values[3], values[4], values[5],
                                         values[6], values[7], values[8], values[9] != 0};
            if (revision >= rhythmStylesVersion && row->hasProperty("grooveVariation"))
            {
                const auto& variant = row->getProperty("grooveVariation");
                if (!variant.isInt() || static_cast<int>(variant) < 0) return false;
                clip.drummer->grooveVariation = static_cast<int>(variant);
                if (revision < extendedRhythmVariationVersion &&
                    clip.drummer->grooveVariation >= RhythmStyles::alternateVariation) return false;
            }
            if (revision >= bandDesignVersion && row->hasProperty("drumRhythm"))
            {
                const auto* rhythm = row->getProperty("drumRhythm").getDynamicObject();
                if (!rhythm) return false;
                const auto track = rhythm->getProperty("track").toString();
                const auto* ticks = rhythm->getProperty("ticks").getArray();
                clip.drummer->rhythm = juce::Uuid(track);
                if (clip.drummer->rhythm.isNull() || clip.drummer->rhythm.toString() != track || !ticks || ticks->size() > 128)
                    return false;
                for (const auto& tick : *ticks)
                {
                    if (!tick.isInt()) return false;
                    clip.drummer->attacks.push_back(static_cast<int>(tick));
                }
            }
            if (!clip.drummer->valid()) return false;
        }
        if (revision >= soundDesignVersion && row->hasProperty("stepDesign"))
        {
            if (clip.drummer) return false;
            clip.steps = decodeDrumSteps(row->getProperty("stepDesign"));
            if (!clip.steps) return false;
        }
        if (revision >= bandDesignVersion && row->hasProperty("band"))
        {
            const auto* design = row->getProperty("band").getDynamicObject();
            std::array<int, 7> values {};
            if (!design || clip.drummer || clip.steps || !decodeNumbers(design->getProperty("controls"), values))
                return false;
            const auto harmony = design->getProperty("harmony").toString();
            const auto rhythm = design->getProperty("rhythm").toString();
            clip.band = BandDesign{static_cast<BandDesign::Player>(values[0]), values[1], values[2], values[3], values[4],
                                  values[5], values[6], juce::Uuid(harmony), juce::Uuid(rhythm)};
            if (!clip.band->valid() || clip.band->harmony.toString() != harmony || clip.band->rhythm.toString() != rhythm)
                return false;
        }
        if (revision >= linkedPatternVersion && row->hasProperty("patternLink"))
        {
            const auto& key = row->getProperty("patternLink");
            clip.patternLink = juce::Uuid(key.toString());
            if (!key.isString() || clip.patternLink.isNull() || clip.patternLink.toString() != key.toString() ||
                clip.drummer || clip.band)
                return false;
            const auto entry = linkedPatterns.find(clip.patternLink);
            if (entry != linkedPatterns.end())
            {
                const auto& linked = entry->second;
                if (*linked.notes != pattern || !sameDrumSteps(linked.steps, clip.steps)) return false;
                clip.pattern = linked.notes;
                clip.steps = linked.steps;
            }
            else
            {
                clip.pattern = std::make_shared<const MidiPattern>(std::move(pattern));
                linkedPatterns.emplace(clip.patternLink, LinkedPattern{clip.pattern, clip.steps});
            }
        }
        else clip.pattern = std::make_shared<const MidiPattern>(std::move(pattern));
        clip.muted = static_cast<bool>(muted);
        state.midiClips.push_back(std::move(clip));
    }
    return true;
}
}
