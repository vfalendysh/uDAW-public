#include "Session.h"
#include "ClipAutomation.h"
#include "AutoPiano.h"
#include "EditLockChecks.h"
#include "MidiTakeComp.h"
#include "MidiPlayback.h"
#include "Mixer.h"
#include "PluginHost.h"
#include <set>

namespace
{
void orderMidiRetriggers(juce::MidiMessageSequence& sequence)
{
    struct NoteSlot
    {
        int channelKey;
        juce::MidiMessage* destination;
        juce::MidiMessage message;
    };
    std::vector<NoteSlot> slots;
    std::vector<juce::MidiMessage> ordered;
    for (int first = 0; first < sequence.getNumEvents();)
    {
        const auto tick = juce::roundToInt(sequence.getEventTime(first));
        auto last = first + 1;
        while (last < sequence.getNumEvents() && juce::roundToInt(sequence.getEventTime(last)) == tick)
            ++last;
        slots.clear();
        bool hasProgram = false;
        if (last - first > 1)
            for (auto i = first; i < last; ++i)
            {
                auto& message = sequence.getEventPointer(i)->message;
                hasProgram |= message.isProgramChange();
                if (message.isNoteOnOrOff())
                    slots.push_back({message.getChannel() * 128 + message.getNoteNumber(), &message, message});
            }
        std::stable_sort(slots.begin(), slots.end(), [](const NoteSlot& left, const NoteSlot& right) {
            return left.channelKey < right.channelKey;
        });
        for (auto group = slots.begin(); group != slots.end();)
        {
            const auto next = std::find_if(std::next(group), slots.end(), [&](const NoteSlot& slot) {
                return slot.channelKey != group->channelKey;
            });
            // Only rearrange same-key note slots. Controls retain their order and positions within the tick.
            auto target = group;
            for (const auto on : {false, true})
                for (auto source = group; source != next; ++source)
                    if (source->message.isNoteOn() == on)
                    {
                        auto& event = *target++->destination;
                        event = source->message.withTimeStamp(event.getTimeStamp());
                    }
            group = next;
        }
        if (hasProgram && !slots.empty())
        {
            // Stable across clips and rounding collisions. Keep bank selects and programs in source order.
            ordered.clear();
            for (const auto on : {false, true})
                for (auto i = first; i < last; ++i)
                {
                    const auto& event = sequence.getEventPointer(i)->message;
                    if (event.isNoteOn() == on) ordered.push_back(event);
                }
            for (auto i = first; i < last; ++i)
            {
                auto& event = sequence.getEventPointer(i)->message;
                event = ordered[static_cast<size_t>(i - first)].withTimeStamp(event.getTimeStamp());
            }
        }
        first = last;
    }
}

auto findClip(Arrangement& project, const juce::Uuid& id)
{
    return std::find_if(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) { return clip.id == id; });
}

juce::String validateGeneratedRange(const Arrangement& project, const juce::Uuid& track, double first, double last,
                                    bool replace, size_t additions)
{
    if (std::any_of(project.tracks.begin(), project.tracks.end(), [&](const auto& row) {
            return row.id == track && row.editLock != EditLock::none;
        })) return studio::unlockPositionMessage;
    size_t replacements = 0;
    for (const auto& clip : project.midiClips)
        if (clip.track == track && clip.takeLane == 0 && clip.beat < last - 1e-8 && clip.end() > first + 1e-8)
        {
            if (studio::lockedClip(project, clip)) return studio::unlockPositionMessage;
            if (!replace)
                return "This range already has MIDI clips. Enable Replace or choose an empty range.";
            if (clip.beat < first - 1e-8 || clip.end() > last + 1e-8)
                return "Choose a range that contains each MIDI clip you want to replace.";
            ++replacements;
        }
    if (project.timing().timeAtQuarter(last) > Session::maxTime || project.midiClips.size() - replacements + additions > 4096)
        return "The generated part would exceed the project limits.";
    return {};
}

void mergeGeneratedClips(Arrangement& project, const juce::Uuid& track, double first, double last, bool replace,
                         std::vector<MidiClip>& clips)
{
    if (replace)
        std::erase_if(project.midiClips, [&](const MidiClip& clip) {
            return clip.track == track && clip.takeLane == 0 && clip.beat < last - 1e-8 && clip.end() > first + 1e-8;
        });
    project.midiClips.insert(project.midiClips.end(), std::make_move_iterator(clips.begin()), std::make_move_iterator(clips.end()));
}
}

void Session::loadSavedMidiInstruments(Arrangement& project, double rate)
{
    for (auto& track : project.tracks)
        loadSavedMidiInstrument(track, rate);
}

void Session::loadSavedMidiInstrument(Track& track, double rate)
{
    if (track.instrument && !track.instrument->live)
    {
        auto& slot = *track.instrument;
        const auto xml = juce::parseXML(slot.description);
        juce::PluginDescription description;
        if (xml != nullptr && description.loadFromXml(*xml) &&
            (PluginRuntime::isExternalFormat(description) ||
             (description.pluginFormatName == "uDAW" && description.fileOrIdentifier == "udaw.pulse-grid")))
        {
            juce::String error;
            slot.live = PluginRuntime::load(slot, rate, false, error, true, false);
        }
    }
}

bool Session::setMidiInstrument(const juce::Uuid& id, std::optional<PluginSlot> instrument)
{
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
    if (!takes.empty() || track == state.tracks.end() || !track->isMidi || track->instrument == instrument ||
        (instrument && !validPluginAutomation(instrument->automation)))
        return false;
    checkpoint();
    if (track->instrument && track->instrument->live)
        track->instrument->live->reset();
    track->instrument = std::move(instrument);
    if (track->instrument)
    {
        track->synth.reset();
        track->sampleInstrument.reset();
        track->drumKit = false;
    }
    mixer->reset();
    return true;
}

bool Session::putMidiClip(MidiClip clip, std::optional<juce::Uuid> copiedFrom)
{
    return editMidiClips({std::move(clip)}, {}, {}, copiedFrom);
}

bool Session::addMuseMidi(MidiPattern notes, double beat, uint64_t expectedRevision)
{
    if (!notes.valid() || notes.notes.empty() || !std::isfinite(beat) || beat < 0) return false;
    auto pattern = std::make_shared<const MidiPattern>(std::move(notes));
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || state.tracks.size() >= 64 || state.midiClips.size() >= 4096 ||
        beat + pattern->beats > state.timing().quarterAtTime(maxTime)) return false;
    Track track;
    track.name = "Muse Harmony";
    track.isMidi = true;
    track.badge = TrackBadge::piano;
    track.colourIndex = static_cast<int>(state.tracks.size());
    MidiClip clip {juce::Uuid{}, track.id, track.name, beat, pattern->beats, std::move(pattern)};
    state.tracks.reserve(state.tracks.size() + 1);
    state.midiClips.reserve(state.midiClips.size() + 1);
    checkpoint();
    state.tracks.push_back(std::move(track));
    state.midiClips.push_back(std::move(clip));
    resetMixer();
    return true;
}

std::optional<juce::Uuid> Session::compMidiTake(const juce::Uuid& id, TimeRange range)
{
    const std::scoped_lock guard(mutex);
    const auto clip = findClip(state, id);
    if (!takes.empty() || clip == state.midiClips.end() || clip->takeLane == 0 || studio::lockedClip(state, *clip)) return {};
    auto comp = studio::midiComp(state, *clip, range);
    if (!comp) return {};
    const auto result = comp->back().id;
    checkpoint();
    state.midiClips = std::move(*comp);
    auditionTrack = -1;
    mixer->setAudition(-1, 0);
    mixer->resetMidi();
    resetPlugins();
    return result;
}

bool Session::editMidiClips(std::vector<MidiClip> replacements, const std::vector<juce::Uuid>& removed,
                            std::optional<uint64_t> expectedRevision, std::optional<juce::Uuid> copiedFrom)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || (expectedRevision && *expectedRevision != state.revision) ||
        (replacements.empty() && removed.empty()))
        return false;
    std::set<juce::Uuid> touched;
    for (const auto& id : removed)
        if (const auto clip = findClip(state, id); clip == state.midiClips.end() || studio::lockedClip(state, *clip) || !touched.insert(id).second)
            return false;
    const auto maximum = state.timing().quarterAtTime(maxTime);
    size_t additions = 0;
    std::vector<studio::ClipAutomationTransfer> transfers;
    struct LinkedEdit
    {
        std::shared_ptr<const MidiPattern> pattern;
        std::shared_ptr<const DrumSteps> steps;
    };
    std::map<juce::Uuid, LinkedEdit> linkEdits;
    for (const auto& clip : replacements)
    {
        if (!clip.pattern || !clip.pattern->valid() || !std::isfinite(clip.beat) || !std::isfinite(clip.length) ||
            clip.beat < 0 || clip.length <= 0 || clip.end() > maximum || clip.name.trim().isEmpty() ||
            clip.name.length() > 120 || clip.transpose < -24 || clip.transpose > 24 || clip.chanceRepeatOffset < 0 || clip.id.isNull() ||
            clip.takeLane < 0 || clip.takeLane > Clip::maxTakeLane ||
            (clip.drummer && !clip.drummer->valid()) || (clip.steps && !clip.steps->valid()) || (clip.drummer && clip.steps) ||
            (clip.band && (!clip.band->valid() || clip.steps || clip.drummer || !clip.patternLink.isNull())) ||
            !touched.insert(clip.id).second || std::none_of(state.tracks.begin(), state.tracks.end(),
                [&](const Track& track) { return track.isMidi && track.id == clip.track; }))
            return false;
        const auto previous = findClip(state, clip.id);
        if (previous == state.midiClips.end())
        {
            if (studio::lockedClip(state, clip) || !clip.patternLink.isNull()) return false;
            if (followClipAutomation && copiedFrom)
                if (const auto source = findClip(state, *copiedFrom); source != state.midiClips.end())
                    transfers.push_back(studio::midiAutomationTransfer(*source, clip, true));
            ++additions;
        }
        else
        {
            const auto position = studio::changesPlacement(*previous, clip);
            if (studio::lockedClip(state, *previous, position) || (position && studio::lockedClip(state, clip))) return false;
            if (followClipAutomation && position)
                transfers.push_back(studio::midiAutomationTransfer(*previous, clip));
            if (!clip.patternLink.isNull())
            {
                if (previous->patternLink != clip.patternLink || clip.drummer) return false;
                if (*previous->pattern != *clip.pattern || !sameDrumSteps(previous->steps, clip.steps))
                {
                    const auto [linked, fresh] = linkEdits.try_emplace(clip.patternLink, LinkedEdit{clip.pattern, clip.steps});
                    if (!fresh && (*linked->second.pattern != *clip.pattern ||
                                   !sameDrumSteps(linked->second.steps, clip.steps))) return false;
                }
            }
        }
    }
    if (!linkEdits.empty())
        for (const auto& clip : state.midiClips)
            if (linkEdits.contains(clip.patternLink) && studio::lockedClip(state, clip, false)) return false;
    const auto count = state.midiClips.size() - removed.size() + additions;
    if (count > 4096)
        return false;
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return false;
    state.midiClips.reserve(count);
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    if (!removed.empty())
        std::erase_if(state.midiClips, [&](const auto& clip) { return std::find(removed.begin(), removed.end(), clip.id) != removed.end(); });
    for (auto& clip : replacements)
    {
        const auto previous = findClip(state, clip.id);
        if (previous == state.midiClips.end()) state.midiClips.push_back(std::move(clip));
        else
        {
            clip.editLock = previous->editLock;
            *previous = std::move(clip);
        }
    }
    if (!linkEdits.empty())
        for (auto& clip : state.midiClips)
            if (const auto linked = linkEdits.find(clip.patternLink); linked != linkEdits.end())
            {
                clip.pattern = linked->second.pattern;
                clip.steps = linked->second.steps;
            }
    mixer->resetMidi();
    resetPlugins();
    return true;
}

bool Session::setFollowSectionTranspose(const juce::Uuid& id, bool follow)
{
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (!takes.empty() || track == state.tracks.end() || !track->isMidi || track->followSectionTranspose == follow)
        return false;
    checkpoint();
    track->followSectionTranspose = follow;
    mixer->resetMidi();
    resetPlugins();
    return true;
}

bool Session::joinNextMidiClip(const juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    const auto first = findClip(state, id);
    if (!takes.empty() || first == state.midiClips.end())
        return false;
    auto next = state.midiClips.end();
    for (auto other = state.midiClips.begin(); other != state.midiClips.end(); ++other)
        if (other->track == first->track && other->takeLane == first->takeLane && other->id != id && other->beat >= first->end() - 1e-8 &&
            (next == state.midiClips.end() || other->beat < next->beat))
            next = other;
    if (next == state.midiClips.end() || next->muted != first->muted || next->transpose != first->transpose ||
        studio::lockedClip(state, *first) || studio::lockedClip(state, *next))
        return false;
    auto left = sliceMidiClip(*first, first->beat, first->end(), first->beat, true, true);
    auto right = sliceMidiClip(*next, next->beat, next->end(), next->beat, true, true);
    if (!left || !right)
        return false;
    auto pattern = std::make_shared<MidiPattern>(*left->pattern);
    const auto offset = next->beat - first->beat;
    left->length = pattern->beats = next->end() - first->beat;
    if (pattern->notes.size() + pattern->controls.size() + right->pattern->notes.size() +
        right->pattern->controls.size() > MidiPattern::maxEvents)
        return false;
    for (auto note : right->pattern->notes)
    {
        note.beat += offset;
        pattern->notes.push_back(note);
    }
    for (auto control : right->pattern->controls)
    {
        control.beat += offset;
        pattern->controls.push_back(control);
    }
    if (!pattern->valid())
        return false;
    checkpoint();
    left->pattern = std::move(pattern);
    *first = std::move(*left);
    state.midiClips.erase(next);
    mixer->resetMidi();
    resetPlugins();
    return true;
}

std::optional<juce::Uuid> Session::splitMidiClip(const juce::Uuid& id, double time)
{
    if (!std::isfinite(time))
        return {};
    const std::scoped_lock guard(mutex);
    const auto clip = findClip(state, id);
    const auto beat = state.timing().quarterAtTime(time);
    if (!takes.empty() || clip == state.midiClips.end() || state.midiClips.size() >= 4096 || studio::lockedClip(state, *clip) ||
        beat - clip->beat < MidiPattern::minimumLength || clip->end() - beat < MidiPattern::minimumLength)
        return {};
    auto left = sliceMidiClip(*clip, clip->beat, beat, clip->beat, true);
    auto right = sliceMidiClip(*clip, beat, clip->end(), beat, false);
    if (!left || !right)
        return {};
    const auto rightId = right->id;
    checkpoint();
    *clip = std::move(*left);
    state.midiClips.insert(std::next(clip), std::move(*right));
    mixer->resetMidi();
    resetPlugins();
    return rightId;
}

bool Session::removeMidiClip(const juce::Uuid& id)
{
    return editMidiClips({}, {id});
}

bool Session::separateMidiRepeats(const juce::Uuid& id)
{
    const std::scoped_lock guard(mutex);
    const auto clip = findClip(state, id);
    if (!takes.empty() || clip == state.midiClips.end() || studio::lockedClip(state, *clip) || clip->length <= clip->pattern->beats)
        return false;
    const auto copies = static_cast<size_t>(std::ceil(clip->length / clip->pattern->beats)) - 1;
    if (copies > 4096 - state.midiClips.size() ||
        copies > static_cast<size_t>(std::numeric_limits<int>::max() - clip->chanceRepeatOffset))
        return false;
    const auto original = *clip;
    const auto hasChanceNotes = std::any_of(original.pattern->notes.begin(), original.pattern->notes.end(),
        [](const MidiNote& note) { return note.chance < 100; });
    checkpoint();
    clip->length = original.pattern->beats;
    clip->patternLink = juce::Uuid::null();
    for (size_t i = 1; i <= copies; ++i)
    {
        auto next = original;
        const auto offset = i * original.pattern->beats;
        if (offset >= original.length)
            break;
        next.id = juce::Uuid();
        next.patternLink = juce::Uuid::null();
        next.beat += offset;
        next.length = std::min(original.pattern->beats, original.length - offset);
        if (original.steps || hasChanceNotes)
            next.chanceRepeatOffset += static_cast<int>(i);
        state.midiClips.push_back(std::move(next));
    }
    mixer->resetMidi();
    resetPlugins();
    return true;
}

juce::String Session::installDrumPatterns(const juce::Uuid& id, const DrummerOptions& options, std::vector<MidiClip> clips,
                                          uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
    if (state.revision != expectedRevision || !takes.empty() || track == state.tracks.end() || !track->isMidi)
        return "The project changed while preparing the drum part.";
    if (!options.valid() || clips.empty())
        return "Choose a valid range for the drum part.";
    if (!options.builtInKit && !track->drumKit && (!track->instrument || !track->instrument->live))
        return "Choose the built-in kit or load a drum instrument.";
    const auto first = state.timing().quarterAtBar(options.firstBar);
    const auto last = state.timing().quarterAtBar(options.firstBar + options.bars);
    if (const auto error = validateGeneratedRange(state, id, first, last, options.replace, clips.size()); error.isNotEmpty())
        return error;
    checkpoint();
    mergeGeneratedClips(state, id, first, last, options.replace, clips);
    track->drummerFollow = options.followMix;
    track->drummerStyle = options.style;
    if (options.builtInKit)
    {
        if (track->instrument && track->instrument->live)
            track->instrument->live->reset();
        track->instrument.reset();
        track->synth.reset();
        track->sampleInstrument.reset();
        track->drumKit = true;
        if (track->badge == TrackBadge::piano || track->badge == TrackBadge::initial)
            track->badge = TrackBadge::drums;
    }
    mixer->resetMidi();
    resetPlugins();
    return {};
}

juce::String Session::createBass(const juce::Uuid& id, const AutoBassOptions& options)
{
    if (!options.valid() || (!options.useChords && id == options.harmony) || id == options.groove)
        return "Choose another instrument track as the harmony source.";
    const auto project = arrangement();
    const auto first = project.timing().quarterAtBar(options.firstBar);
    const auto last = project.timing().quarterAtBar(options.firstBar + options.bars);
    if (const auto error = validateGeneratedRange(project, id, first, last, options.replace, 0); error.isNotEmpty())
        return error;
    auto clips = generateBass(project, id, options);
    if (clips.empty())
        return "No playable MIDI notes were found in the selected harmony range.";
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
    if (!takes.empty() || state.revision != project.revision || track == state.tracks.end() || !track->isMidi)
        return "The project changed before the bass part could be added.";
    if (const auto error = validateGeneratedRange(state, id, first, last, options.replace, clips.size()); error.isNotEmpty())
        return error;
    checkpoint();
    mergeGeneratedClips(state, id, first, last, options.replace, clips);
    if (options.warmBassSound)
    {
        if (track->instrument && track->instrument->live) track->instrument->live->reset();
        track->instrument.reset();
        track->drumKit = false;
        track->sampleInstrument.reset();
        track->synth = SynthSettings::preset(0);
        if (track->badge == TrackBadge::piano || track->badge == TrackBadge::initial)
            track->badge = TrackBadge::bassGuitar;
    }
    mixer->resetMidi();
    resetPlugins();
    return {};
}

juce::String Session::createPiano(const juce::Uuid& id, const AutoPianoOptions& options)
{
    if (!options.valid()) return "Choose a valid piano performance range.";
    const auto project = arrangement();
    const auto timing = project.timing();
    const auto first = timing.quarterAtBar(options.firstBar);
    const auto last = timing.quarterAtBar(options.firstBar + options.bars);
    if (const auto error = validateGeneratedRange(project, id, first, last, options.replace, 1); error.isNotEmpty())
        return error;
    auto generated = generatePiano(project, id, options);
    if (!generated) return "The Chord Track has no playable chords in this range.";
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
    if (!takes.empty() || state.revision != project.revision || track == state.tracks.end() || !track->isMidi || track->drumKit)
        return "Choose an editable instrument track for Auto Piano.";
    std::vector<MidiClip> clips;
    clips.push_back(std::move(*generated));
    checkpoint();
    mergeGeneratedClips(state, id, first, last, options.replace, clips);
    mixer->resetMidi();
    resetPlugins();
    return {};
}

juce::String Session::regenerateBandRegion(const juce::Uuid& id, const BandDesign& design, uint64_t revision)
{
    auto project = arrangement();
    auto region = findClip(project, id);
    if (project.revision != revision || region == project.midiClips.end() || !region->band ||
        region->band->player != design.player || !design.valid())
        return "The backing part changed before it could be regenerated.";
    const auto timing = project.timing();
    const auto first = juce::roundToInt(timing.barAtQuarter(region->beat));
    const auto last = juce::roundToInt(timing.barAtQuarter(region->end()));
    if (first < 1 || last <= first || std::abs(timing.quarterAtBar(first) - region->beat) > 1e-7 ||
        std::abs(timing.quarterAtBar(last) - region->end()) > 1e-7)
        return "Place the backing region on whole bars before regenerating.";

    MidiClip replacement = *region;
    if (design.player == BandDesign::Player::bass)
    {
        AutoBassOptions options;
        options.firstBar = first;
        options.bars = last - first;
        options.useChords = design.harmony.isNull();
        options.harmony = design.harmony;
        options.groove = design.rhythm;
        options.style = design.style;
        options.feel = design.feel;
        options.complexity = design.complexity;
        options.intensity = design.intensity;
        options.fills = design.fills;
        options.variation = design.variation;
        const auto clips = generateBass(project, region->track, options);
        if (clips.empty()) return "No playable notes were found for this backing region.";
        auto pattern = std::make_shared<MidiPattern>();
        pattern->beats = region->length;
        for (const auto& clip : clips)
            for (auto note : clip.pattern->notes)
            {
                if (pattern->notes.size() >= MidiPattern::maxEvents)
                    return "The backing region has too many notes.";
                note.beat += clip.beat - region->beat;
                pattern->notes.push_back(note);
            }
        replacement.pattern = std::move(pattern);
    }
    else
    {
        AutoPianoOptions options {first, last - first, design.style, design.intensity, design.complexity};
        options.feel = design.feel;
        options.fills = design.fills;
        options.rhythm = design.rhythm;
        const auto generated = generatePiano(project, region->track, options);
        if (!generated) return "No playable notes were found for this backing region.";
        replacement.pattern = generated->pattern;
    }
    replacement.band = design;
    if (replacement != *region && !editMidiClips({std::move(replacement)}, {}, revision))
        return "The backing part changed before it could be regenerated.";
    return {};
}

juce::String Session::replaceChordRange(TimeRange range, std::vector<ChordEvent> chords, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision)
        return "The project changed after the audio was analysed.";
    if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) ||
        range.start < 0 || range.end > maxTime || chords.empty())
        return "Choose a valid range containing detected chords.";
    constexpr auto epsilon = 1.0e-7;
    const auto timing = state.timing();
    const auto begin = timing.quarterAtTime(range.start);
    const auto end = timing.quarterAtTime(range.end);
    for (size_t i = 0; i < chords.size(); ++i)
        if (!chords[i].valid() || chords[i].beat < begin - epsilon || chords[i].beat >= end - epsilon ||
            (i > 0 && chords[i].beat <= chords[i - 1].beat + epsilon))
            return "The detected chord positions are invalid.";
    const auto lower = [&](double beat) {
        return std::lower_bound(state.chords.begin(), state.chords.end(), beat - epsilon,
            [](const ChordEvent& chord, double at) { return chord.beat < at; });
    };
    const auto first = lower(begin);
    const auto last = lower(end);
    std::vector<ChordEvent> updated(state.chords.begin(), first);
    updated.insert(updated.end(), chords.begin(), chords.end());
    if (range.end < maxTime && (last == state.chords.end() || last->beat > end + epsilon))
    {
        auto resume = last == state.chords.begin() ? ChordEvent{end, 0, ChordEvent::noChord} : *std::prev(last);
        resume.beat = end;
        if (resume.root != updated.back().root || resume.quality != updated.back().quality)
            updated.push_back(resume);
    }
    updated.insert(updated.end(), last, state.chords.end());
    if (updated.size() > 1024) return "The Chord Track limit was reached. Analyse a shorter range.";
    if (updated != state.chords)
    {
        checkpoint();
        state.chords = std::move(updated);
    }
    return {};
}

bool Session::setChord(ChordEvent chord)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !chord.valid() || state.timing().timeAtQuarter(chord.beat) >= maxTime)
        return false;
    auto position = std::lower_bound(state.chords.begin(), state.chords.end(), chord.beat,
        [](const ChordEvent& entry, double beat) { return entry.beat < beat - 1e-8; });
    const auto exists = position != state.chords.end() && std::abs(position->beat - chord.beat) < 1e-8;
    if ((exists && *position == chord) || (!exists && state.chords.size() >= 1024))
        return false;
    checkpoint();
    if (exists)
        *position = chord;
    else
        state.chords.insert(position, chord);
    return true;
}

bool Session::removeChord(double beat)
{
    const std::scoped_lock guard(mutex);
    const auto position = std::find_if(state.chords.begin(), state.chords.end(),
                                       [&](const ChordEvent& chord) { return std::abs(chord.beat - beat) < 1e-8; });
    if (!takes.empty() || position == state.chords.end())
        return false;
    checkpoint();
    state.chords.erase(position);
    return true;
}

juce::String Session::importMidi(const juce::File& file, double time)
{
    const auto bytes = file.getSize();
    auto stream = file.createInputStream();
    juce::MidiFile midi;
    if (bytes <= 0 || bytes > 8 * 1024 * 1024 || !stream || !midi.readFrom(*stream) || midi.getTimeFormat() <= 0)
        return "Choose a Standard MIDI File with ticks-per-quarter-note timing.";
    std::vector<std::pair<juce::String, MidiPattern>> parts;
    for (int i = 0; i < midi.getNumTracks(); ++i)
    {
        auto sequence = *midi.getTrack(i);
        sequence.updateMatchedPairs();
        auto pattern = MidiPattern::fromMessages(sequence, midi.getTimeFormat(), sequence.getEndTime() / midi.getTimeFormat());
        if (pattern.notes.empty() && pattern.controls.empty())
            continue;
        if (!pattern.valid())
            return "The MIDI file exceeds the supported pattern length or event limits.";
        juce::String name;
        for (int j = 0; j < sequence.getNumEvents() && name.isEmpty(); ++j)
            if (const auto& event = sequence.getEventPointer(j)->message; event.isTrackNameEvent())
                name = event.getTextFromTextMetaEvent().trim().substring(0, 120);
        parts.emplace_back(name.isEmpty() ? file.getFileNameWithoutExtension().substring(0, 120) : name, std::move(pattern));
    }
    if (parts.empty())
        return "The MIDI file contains no playable notes, controllers or program changes.";
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || parts.size() + state.tracks.size() > 64 || parts.size() + state.midiClips.size() > 4096)
        return "The project cannot accept these MIDI tracks right now.";
    const auto start = state.timing().quarterAtTime(time);
    if (!std::isfinite(start) || start < 0 || std::any_of(parts.begin(), parts.end(), [&](const auto& part) {
            return start + part.second.beats > state.timing().quarterAtTime(maxTime);
        }))
        return "The MIDI file would exceed the timeline.";
    checkpoint();
    for (auto& [name, notes] : parts)
    {
        Track track;
        track.name = name;
        track.isMidi = true;
        track.badge = TrackBadge::piano;
        track.colourIndex = static_cast<int>(state.tracks.size());
        const auto length = notes.beats;
        auto pattern = std::make_shared<const MidiPattern>(std::move(notes));
        state.midiClips.push_back({juce::Uuid{}, track.id, name, start, length, std::move(pattern)});
        state.tracks.push_back(std::move(track));
    }
    resetMixer();
    return {};
}

juce::String Session::readMidiLoop(const juce::File& file, MidiPattern& result)
{
    auto stream = file.createInputStream();
    juce::MidiFile midi;
    if (file.getSize() <= 0 || file.getSize() > 8 * 1024 * 1024 || !stream || !midi.readFrom(*stream) || midi.getTimeFormat() <= 0)
        return "Choose a Standard MIDI File with ticks-per-quarter-note timing.";
    juce::MidiMessageSequence combined;
    for (int i = 0; i < midi.getNumTracks(); ++i)
        combined.addSequence(*midi.getTrack(i), 0);
    combined.updateMatchedPairs();
    result = MidiPattern::fromMessages(combined, midi.getTimeFormat(), combined.getEndTime() / midi.getTimeFormat());
    return result.valid() && !result.notes.empty() ? juce::String{} : juce::String("This MIDI loop has no playable notes.");
}

bool Session::placeLoopPattern(const juce::String& name, MidiPattern pattern, double at, std::optional<juce::Uuid> target,
                               bool drums, uint64_t revision, juce::Uuid& clipId, std::optional<DrumSteps> design)
{
    const std::scoped_lock lock(mutex);
    const auto use = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& track) {
        return target && track.id == *target && track.isMidi && (!drums || track.drumKit);
    });
    const bool addTrack = use == state.tracks.end();
    const auto timing = state.timing();
    const auto beat = timing.quarterAtTime(at);
    if (!takes.empty() || state.revision != revision || state.midiClips.size() >= 4096 ||
        (addTrack && state.tracks.size() >= 64) || (!addTrack && use->editLock != EditLock::none) ||
        !pattern.valid() || (design && !design->valid()) || !std::isfinite(at) || at < 0 ||
        beat + pattern.beats > timing.quarterAtTime(maxTime))
        return false;
    auto rendered = std::make_shared<MidiPattern>(std::move(pattern));
    Track track;
    track.isMidi = true;
    track.drumKit = drums;
    track.name = name.substring(0, 120);
    track.badge = drums ? TrackBadge::drums : TrackBadge::piano;
    track.colourIndex = static_cast<int>(state.tracks.size());
    const auto id = addTrack ? track.id : use->id;
    checkpoint();
    if (addTrack) state.tracks.push_back(std::move(track));
    clipId = juce::Uuid();
    state.midiClips.push_back({clipId, id, name.substring(0, 120), beat, rendered->beats, std::move(rendered),
                              false, 0, {}, design ? std::make_shared<const DrumSteps>(std::move(*design)) : nullptr});
    if (addTrack) resetMixer();
    else { mixer->resetMidi(); resetPlugins(); }
    return true;
}

juce::String Session::exportMidi(const juce::File& file, std::optional<juce::Uuid> clip,
                                std::optional<juce::Uuid> selectedTrack, TimeRange range) const
{
    if ((range.start != 0 || range.end != 0) &&
        (clip || !range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) || range.start < 0 || range.end > maxTime))
        return "Choose a valid MIDI export range.";
    const auto project = arrangement();
    const auto map = project.timing();
    auto firstBeat = map.midiQuarterAtTime(range.start);
    auto endBeat = range.valid() ? map.midiQuarterAtTime(range.end) : 0.0;
    std::vector<const MidiClip*> orderedClips;
    orderedClips.reserve(project.midiClips.size());
    for (const auto& part : project.midiClips)
    {
        if (selectedTrack && part.track != *selectedTrack) continue;
        if (clip ? part.id != *clip : part.muted || part.takeLane != 0) continue;
        orderedClips.push_back(&part);
        if (clip) firstBeat = part.beat;
        if (!range.valid()) endBeat = std::max(endBeat, part.end());
    }
    juce::MidiFile midi;
    constexpr int ticks = 960;
    midi.setTicksPerQuarterNote(ticks);
    juce::MidiMessageSequence timing;
    const auto firstQuarter = map.swingQuarter(firstBeat);
    const auto lastQuarter = map.swingQuarter(endBeat);
    for (auto beat = firstQuarter; beat < lastQuarter;)
    {
        const auto local = map.atQuarter(beat);
        const auto finish = local.following < map.changes.size()
            ? std::min(lastQuarter, map.quarterAtBar(map.changes[local.following].bar)) : lastQuarter;
        if (finish <= beat) break;
        const auto tickAt = [&](double position) { return std::round((position - firstQuarter) * ticks); };
        timing.addEvent(juce::MidiMessage::timeSignatureMetaEvent(local.meter.numerator, local.meter.denominator), tickAt(beat));
        while (beat < finish)
        {
            const auto next = local.slope == 0 ? finish : std::min(finish, beat + 0.25);
            const auto millis = local.slope == 0 ? 60000000.0 / local.bpm
                : 1.0e6 * (map.timeAtQuarter(next) - map.timeAtQuarter(beat)) / (next - beat);
            timing.addEvent(juce::MidiMessage::tempoMetaEvent(juce::roundToInt(millis)), tickAt(beat));
            beat = next;
        }
    }
    midi.addTrack(timing);
    std::stable_sort(orderedClips.begin(), orderedClips.end(), [](const MidiClip* left, const MidiClip* right) {
        return left->beat < right->beat;
    });
    for (const auto& track : project.tracks)
    {
        if (!track.isMidi || (selectedTrack && *selectedTrack != track.id))
            continue;
        juce::MidiMessageSequence sequence;
        auto trackEnd = 0.0;
        for (const auto* part : orderedClips)
        {
            if (part->track != track.id)
                continue;
            auto exported = *part;
            if (range.valid())
            {
                const auto begin = std::max(part->beat, firstBeat);
                const auto end = std::min(part->end(), endBeat);
                if (end - begin < MidiPattern::minimumLength)
                    continue;
                auto trimmed = sliceMidiClip(*part, begin, end, begin - firstBeat, true);
                if (!trimmed)
                    return "The selected MIDI range is too complex to export.";
                exported = std::move(*trimmed);
            }
            if (std::ceil(exported.length / exported.pattern->beats) *
                (exported.pattern->notes.size() * 2 + exported.pattern->controls.size()) + sequence.getNumEvents() > 200000)
                return "The MIDI arrangement has too many repeated events to export.";
            const auto sourceBeat = range.valid() ? exported.beat + firstBeat : part->beat;
            const auto tickAt = [&](double relative) { return (map.swingQuarter(sourceBeat + relative) - firstQuarter) * ticks; };
            exported.pattern->addMessages(sequence, tickAt, exported.length,
                [&](const MidiNote& note, double on, double off, double boundary, const MidiPattern::EmitNote& emit) {
                    studio::visitMidiNotes(track, *part, map, note, sourceBeat + on, sourceBeat + off, sourceBeat + boundary,
                        [&](const auto& placed) {
                            emit({placed.voice.channel, placed.voice.key, placed.voice.velocity,
                                  placed.on - sourceBeat, placed.off - sourceBeat});
                        });
                }, exported.chanceRepeatOffset);
            trackEnd = std::max(trackEnd, tickAt(exported.length));
            if (sequence.getNumEvents() > 200000)
                return "The MIDI arrangement has too many repeated events to export.";
        }
        if (sequence.getNumEvents() > 0)
        {
            orderMidiRetriggers(sequence);
            sequence.addEvent(juce::MidiMessage::textMetaEvent(3, track.name));
            const auto endTick = range.valid() ? (lastQuarter - firstQuarter) * ticks : trackEnd;
            sequence.addEvent(juce::MidiMessage::endOfTrack(), std::max(endTick, sequence.getEndTime()));
            midi.addTrack(sequence);
        }
    }
    if (midi.getNumTracks() <= 1)
        return "There are no MIDI notes, controllers or program changes to export.";
    juce::TemporaryFile temporary(file);
    auto stream = temporary.getFile().createOutputStream();
    if (!stream || !midi.writeTo(*stream, 1))
        return "Could not write the MIDI file.";
    stream->flush();
    if (stream->getStatus().failed()) return "Could not write the MIDI file.";
    stream.reset();
    return temporary.overwriteTargetFileWithTemporary() ? juce::String{} : "Could not replace the MIDI file.";
}

void Session::setMidiMonitorTracks(std::set<juce::Uuid> newTracks, juce::Uuid selected)
{
    const std::scoped_lock guard(mutex);
    for (size_t i = 0; i < state.tracks.size(); ++i)
        if (midiMonitorTracks.contains(state.tracks[i].id) && !newTracks.contains(state.tracks[i].id))
            mixer->releaseLiveMidi(i);
    midiMonitorTracks = std::move(newTracks);
    if (recentMidiTrack != selected)
    {
        recentMidi.clear();
        recentMidiTrack = selected;
    }
}

namespace
{
constexpr double recentMidiSeconds = 30.0;
constexpr size_t recentMidiLimit = 4096;
double midiClock() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }
}

void Session::rememberMidi(const juce::MidiMessage& message, double delay)
{
    if (!takes.empty()) return;
    const auto now = midiClock();
    const auto transport = frame / rate;
    const auto running = playing.load(std::memory_order_relaxed);
    if (!recentMidi.empty())
    {
        const auto& last = recentMidi.back();
        const auto elapsed = now - last.time;
        const auto movement = transport - recentMidiTransport;
        if (elapsed > recentMidiSeconds || running != recentMidiWasPlaying || movement < -0.001 ||
            (running ? std::abs(movement - elapsed) > 1.0 : movement > 0.001))
            recentMidi.clear();
    }
    const auto seconds = running || recentMidi.empty() ? transport :
        recentMidi.back().seconds - recentMidi.back().delay + now - recentMidi.back().time;
    while (!recentMidi.empty() && (now - recentMidi.front().time >= recentMidiSeconds || recentMidi.size() >= recentMidiLimit))
        recentMidi.pop_front();
    recentMidi.push_back({message, now, seconds + delay, delay});
    recentMidiTransport = transport;
    recentMidiWasPlaying = running;
}

bool Session::canCaptureRecentMidi() const
{
    const std::scoped_lock guard(mutex);
    const auto cutoff = midiClock() - recentMidiSeconds;
    return takes.empty() && !recentMidiTrack.isNull() && state.midiClips.size() < 4096 &&
        std::any_of(recentMidi.begin(), recentMidi.end(), [cutoff](const auto& event) {
            return event.time >= cutoff && event.message.isNoteOn();
        });
}

std::optional<juce::Uuid> Session::captureRecentMidi()
{
    std::vector<RecentMidiEvent> notes;
    bool processed = false;
    juce::Uuid track = juce::Uuid::null();
    uint64_t revision = 0;
    double bpm = 0;
    TimeSignature meter;
    std::vector<TempoChange> changes;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || recentMidi.empty() || recentMidiTrack.isNull() || state.midiClips.size() >= 4096)
            return {};
        const auto cutoff = midiClock() - recentMidiSeconds;
        for (const auto& event : recentMidi)
            if (event.time >= cutoff) notes.push_back(event);
        if (notes.empty()) return {};
        track = recentMidiTrack;
        const auto source = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == track; });
        if (source == state.tracks.end()) return {};
        processed = source->midiProcessors.tap == studio::MidiProcessorSettings::Tap::processed;
        revision = state.revision;
        bpm = state.bpm;
        meter = state.signature;
        changes = state.tempoChanges;
    }
    const auto lastArrival = notes.back().time;
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.seconds < b.seconds; });
    const TempoMap timing {bpm, meter, changes};
    const auto origin = timing.midiQuarterAtTime(notes.front().seconds);
    juce::MidiMessageSequence sequence;
    for (const auto& event : notes)
        if (event.seconds < maxTime)
            sequence.addEvent(event.message.withTimeStamp(timing.midiQuarterAtTime(event.seconds) - origin));
    sequence.updateMatchedPairs();
    auto pattern = MidiPattern::fromMessages(sequence, 1, 0.25);
    if (processed)
        for (auto& note : pattern.notes) note.processed = true;
    if (pattern.notes.empty() || !pattern.valid() || origin + pattern.beats > timing.midiQuarterAtTime(maxTime))
        return {};
    MidiClip clip {juce::Uuid{}, track, "Captured MIDI", origin, pattern.beats,
                   std::make_shared<const MidiPattern>(std::move(pattern))};
    const auto id = clip.id;
    const std::scoped_lock guard(mutex);
    if (state.revision != revision || !takes.empty() || recentMidiTrack != track || state.midiClips.size() >= 4096 ||
        std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& item) {
            return item.id == track && item.isMidi && item.editLock == EditLock::none;
        }))
        return {};
    state.midiClips.reserve(state.midiClips.size() + 1);
    checkpoint();
    state.midiClips.push_back(std::move(clip));
    while (!recentMidi.empty() && recentMidi.front().time <= lastArrival) recentMidi.pop_front();
    return id;
}

void Session::receiveMidi(const juce::String& device, const juce::MidiMessage& message)
{
    if (!message.isNoteOnOrOff() && !MidiControl::accepts(message))
        return;
    const std::scoped_lock guard(mutex);
    for (size_t index = 0; index < state.tracks.size(); ++index)
    {
        const auto& track = state.tracks[index];
        if (!track.isMidi || (!device.isEmpty() && track.midiInput != device))
            continue;
        routeInstrumentMidi(index, message, midiMonitorTracks.contains(track.id));
    }
}

void Session::previewMidi(const juce::Uuid& id, const juce::MidiMessage& message)
{
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
    if (track != state.tracks.end() && track->isMidi)
        mixer->enqueueMidi(static_cast<int>(track - state.tracks.begin()), message);
}

void Session::previewPianoRollMidi(const juce::Uuid& id, const juce::MidiMessage& message, bool drumGrid)
{
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (track != state.tracks.end() && track->isMidi)
        routeInstrumentMidi(static_cast<size_t>(track - state.tracks.begin()), message, true, false, drumGrid);
}

void Session::playInstrumentPad(const juce::Uuid& id, const juce::MidiMessage& message)
{
    receiveMidiForTrack(id, message);
}

void Session::receiveMidiForTrack(const juce::Uuid& id, const juce::MidiMessage& message)
{
    if (!message.isNoteOnOrOff() && !MidiControl::accepts(message)) return;
    const std::scoped_lock lock(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (track != state.tracks.end() && track->isMidi)
        routeInstrumentMidi(static_cast<size_t>(track - state.tracks.begin()), message, true);
}

namespace
{
template <class Clock>
std::optional<double> captureFrame(const Clock& midiCaptureClock, int64_t end, double rate, const juce::MidiMessage& message)
{
    auto at = static_cast<double>(end);
    if (midiCaptureClock && message.getTimeStamp() > 0)
    {
        const auto elapsed = message.getTimeStamp() - midiCaptureClock->seconds;
        // Hardware input is translated to the same host clock as the audio callback.
        if (std::abs(elapsed) < 1)
        {
            const auto estimate = midiCaptureClock->frame + std::llround(elapsed * rate);
            if (estimate < -std::llround(0.002 * rate)) return {};
            at = static_cast<double>(std::clamp<int64_t>(estimate, 0, end));
        }
    }
    return at;
}
}

void Session::routeInstrumentMidi(size_t index, const juce::MidiMessage& message, bool monitor, bool captureInput, bool drumGrid)
{
    const auto& track = state.tracks[index];
    const auto processed = track.midiProcessors.tap == studio::MidiProcessorSettings::Tap::processed;
    const auto end = backingOffset - captureStart;
    const auto capturePosition = capturing ? captureFrame(midiCaptureClock, end, rate, message) : std::nullopt;
    const auto capture = [&](const juce::MidiMessage& event, double delay) {
        if (track.id == recentMidiTrack) rememberMidi(event, delay);
        recordMidiEvent(static_cast<int>(index), event, delay);
    };
    // Admit a whole generated phrase before capturing its trigger. Never accept
    // only the note-ons when there is no room to schedule their releases.
    if (monitor)
    {
        size_t needed = 1;
        if (message.isNoteOn() && studio::melody::active(track.midiProcessors))
            needed = 2 * std::tuple_size_v<studio::melody::Phrase>;
        if (!mixer->acceptsLiveMidi(index, message, needed)) return;
    }
    if (captureInput && !processed) capture(message, 0);
    if (monitor || (captureInput && processed))
    {
        // Grid the timestamped input, not the next callback. Monitoring can only
        // wait for the part of that delay which is still in the future.
        const auto age = capturePosition ? end - *capturePosition : 0.0;
        const auto seconds = (frame - age) / rate;
        const auto map = state.timing();
        studio::MidiProcessorTime time{seconds, map.midiQuarterAtTime(seconds), {}, &map, age};
        if (!track.drumKit && !drumGrid && track.midiScaleLock == studio::ScaleLockMode::editingAndLive)
            time.scaleLock = map.keyAtTime(seconds);
        if (message.isNoteOnOrOff())
            if (const auto* generator = studio::melody::active(track.midiProcessors))
            {
                if (message.isNoteOff()) return; // A one-shot schedules its own releases.
                const auto phrase = studio::melody::generate(track.midiProcessors, *generator, time,
                    {message.getChannel(), message.getNoteNumber(), message.getVelocity()});
                const auto emit = [&](const juce::MidiMessage& event, double delay) {
                    if (monitor)
                        mixer->enqueueMidi(static_cast<int>(index), event, juce::roundToInt(std::max(0.0, delay * rate - age)));
                    if (captureInput && processed) capture(event.withTimeStamp(message.getTimeStamp()), delay);
                };
                for (const auto& [voice, length] : phrase)
                {
                    emit(juce::MidiMessage::noteOn(voice.channel, voice.key, static_cast<juce::uint8>(voice.velocity)), voice.delay);
                    emit(juce::MidiMessage::noteOff(voice.channel, voice.key), voice.delay + length);
                }
                return;
            }
        const auto event = mixer->processLiveMidi(index, track.midiProcessors, time, message, monitor);
        if (captureInput && processed && event) capture(event->message, event->delay);
    }
}

void Session::recordMidiEvent(int track, const juce::MidiMessage& message, double delay)
{
    if (!capturing || countInRemaining > 0 || requestedStop >= 0 || stopAfterCaptureRecovery) return;
    const auto position = captureFrame(midiCaptureClock, backingOffset - captureStart, rate, message);
    if (!position) return;
    const auto at = *position;
    for (auto& take : takes)
        if (take.route.midi && take.route.track == track)
        {
            if (take.events.size() >= MidiPattern::maxEvents)
                take.midiOverflow = true;
            else
            {
                const auto processed = state.tracks[static_cast<size_t>(track)].midiProcessors.tap ==
                    studio::MidiProcessorSettings::Tap::processed;
                if (processed)
                    take.events.push_back(message.withTimeStamp(at + std::round(delay * rate)));
                else
                {
                    const auto previous = take.events.empty() ? 0 : take.events.back().getTimeStamp();
                    take.events.push_back(message.withTimeStamp(std::max(previous, at)));
                }
            }
        }
}
