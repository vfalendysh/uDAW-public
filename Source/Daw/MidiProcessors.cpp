#include "MidiProcessors.h"
#include "TempoMap.h"
#include "MidiMelody.h"

namespace studio
{
namespace
{
using NoteProcessor = MidiProcessorNote (*)(MidiProcessorTime, MidiProcessorNote, const juce::String& state);

struct Processor
{
    const char* type;
    NoteProcessor note;
    double maximumDelay = 0;
};

MidiProcessorNote passthrough(MidiProcessorTime, MidiProcessorNote note, const juce::String&) { return note; }

MidiProcessorNote quantize(MidiProcessorTime time, MidiProcessorNote note, const juce::String& state)
{
    if (!time.timing) return note;
    constexpr std::array steps{1, 2, 3, 4, 6, 8};
    constexpr auto& divisions = MidiProcessorSlot::divisions;
    static_assert(steps.size() == divisions.size());
    const auto found = std::find(divisions.begin(), divisions.end(), state);
    if (found == divisions.end()) return note;
    const auto perQuarter = steps[static_cast<size_t>(found - divisions.begin())];
    const auto at = note.delay == 0 ? time.quarter : time.timing->midiQuarterAtTime(time.seconds + note.delay);
    // Restart the grid on each downbeat, including bars ending in a partial quarter.
    const auto bar = std::floor(time.timing->barAtQuarter(at) + 1.e-9);
    const auto start = time.timing->quarterAtBar(bar);
    const auto next = start + std::ceil((at - start) * perQuarter - 1.e-9) / perQuarter;
    const auto target = std::min(next, time.timing->quarterAtBar(bar + 1));
    note.delay = std::max(note.delay, time.timing->midiTimeAtQuarter(target) - time.seconds);
    return note;
}

#if defined(UDAW_ENABLE_TESTS)
constexpr double testDelay = 0.01;

MidiProcessorNote transposeAndDelay(MidiProcessorTime, MidiProcessorNote note, const juce::String&)
{
    note.key = std::min(note.key + 12, 127);
    note.delay += testDelay;
    return note;
}
#endif

constexpr std::array processors{
    Processor{MidiProcessorSlot::passthrough, passthrough},
    Processor{melody::type, passthrough, 2.0}, // Four gated sixteenths at 30 BPM.
    Processor{MidiProcessorSlot::quantize, quantize, 2.0}, // One quarter at the minimum 30 BPM.
   #if defined(UDAW_ENABLE_TESTS)
    Processor{MidiProcessorSlot::testTransform, transposeAndDelay, testDelay},
   #endif
};

const Processor* processorFor(const juce::String& type)
{
    const auto item = std::find_if(processors.begin(), processors.end(), [&](const auto& processor) {
        return type == processor.type;
    });
    return item == processors.end() ? nullptr : &*item;
}

const Processor* activeProcessor(const MidiProcessorSlot& slot)
{
    return slot.bypassed ? nullptr : processorFor(slot.type);
}
}

bool MidiProcessorSlot::known(const juce::String& type) { return processorFor(type) != nullptr; }

bool MidiProcessorSettings::valid() const
{
    if (slots.size() > maxSlots || (tap != Tap::raw && tap != Tap::processed)) return false;
    for (auto slot = slots.begin(); slot != slots.end(); ++slot)
        if (slot->id.isNull() || slot->type.isEmpty() || slot->type.length() > 96 || slot->state.length() > 4096 ||
            std::any_of(slots.begin(), slot, [&](const auto& earlier) { return earlier.id == slot->id; }))
            return false;
    return true;
}

bool MidiProcessorSettings::mapsNotes() const
{
    return std::any_of(slots.begin(), slots.end(), [](const auto& slot) {
        const auto* processor = activeProcessor(slot);
        return processor && processor->note != passthrough;
    });
}

double MidiProcessorSettings::maximumDelay() const
{
    double delay = 0;
    for (const auto& slot : slots)
        if (const auto* processor = activeProcessor(slot)) delay += processor->maximumDelay;
    return delay;
}

static MidiProcessorNote applySlots(std::span<const MidiProcessorSlot> slots, MidiProcessorTime time, MidiProcessorNote note)
{
    for (const auto& slot : slots)
        if (const auto* processor = activeProcessor(slot))
        {
            auto result = processor->note(time, note, slot.state);
            result.channel = note.channel;
            result.key = std::clamp(result.key, 0, 127);
            result.velocity = std::clamp(result.velocity, 1, 127);
            result.delay = std::clamp(result.delay, note.delay, note.delay + processor->maximumDelay);
            note = result;
        }
    if (time.scaleLock) note.key = time.scaleLock->nearestMidiPitch(note.key);
    return note;
}

MidiProcessorNote processMidiNote(const MidiProcessorSettings& settings, MidiProcessorTime time, MidiProcessorNote note)
{
    return applySlots(settings.slots, time, note);
}

const MidiProcessorSlot* melody::active(const MidiProcessorSettings& settings)
{
    for (const auto& slot : settings.slots)
        if (!slot.bypassed && slot.type == type && slot.state.length() == 1 &&
            slot.state[0] >= '1' && slot.state[0] < '1' + seedCount) return &slot;
    return nullptr;
}

melody::Phrase melody::generate(const MidiProcessorSettings& settings, const MidiProcessorSlot& slot,
                                MidiProcessorTime time, MidiProcessorNote input)
{
    // Process the trigger before expansion and every generated note after it.
    // A fixed phrase per trigger bounds work regardless of input duration.
    const auto& map = *time.timing;
    const std::span<const MidiProcessorSlot> slots{settings.slots};
    const auto index = static_cast<size_t>(&slot - slots.data());
    auto before = time;
    before.scaleLock.reset();
    const auto root = applySlots(slots.first(index), before, input);
    const auto start = map.midiQuarterAtTime(time.seconds + root.delay);
    Phrase result;
    constexpr std::array intervals{0, 2, 4, 7, 9, 12};
    // Restart from the patch seed, never from the audio callback or play count.
    auto random = static_cast<uint32_t>(slot.state[0] - '0');
    int previous = -1;
    for (size_t i = 0; i < result.size(); ++i)
    {
        random = 1664525u * random + 1013904223u;
        auto degree = i == 0 ? 0 : static_cast<int>((random >> 16) % intervals.size());
        if (degree == previous) degree = (degree + 1) % static_cast<int>(intervals.size());
        previous = degree;
        const auto offset = intervals[static_cast<size_t>(degree)];
        auto voice = root;
        voice.key += root.key <= 115 ? offset : -offset;
        const auto beat = start + i * 0.25;
        voice.delay = std::max(0.0, map.midiTimeAtQuarter(beat) - time.seconds);
        auto at = time;
        if (at.scaleLock) at.scaleLock = map.keyAtQuarter(beat);
        voice = applySlots(slots.subspan(index + 1), at, voice);
        const auto on = map.midiQuarterAtTime(time.seconds + voice.delay);
        result[i] = {voice, map.midiTimeAtQuarter(on + 0.1875) - (time.seconds + voice.delay)};
    }
    return result;
}

std::optional<LiveMidiEvent> LiveMidiProcessor::process(const MidiProcessorSettings& settings, MidiProcessorTime time,
                                                      const juce::MidiMessage& message)
{
    const auto channel = static_cast<size_t>(message.getChannel() - 1);
    if (!message.isNoteOnOrOff())
    {
        if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (auto& source : notes[channel]) source.depth = 0;
            output[channel].fill({});
        }
        return LiveMidiEvent{message};
    }
    const auto key = static_cast<size_t>(message.getNoteNumber());
    auto& routed = notes[channel][key];
    if (!message.isNoteOn())
    {
        if (routed.depth == 0)
            return output[channel][key].references == 0 && !time.scaleLock && !settings.mapsNotes()
                ? std::optional{LiveMidiEvent{message}} : std::nullopt;
        if (--routed.depth > 0) return {};
        auto& destination = output[channel][static_cast<size_t>(routed.note.key)];
        if (--destination.references > 0) return {};
        auto off = message;
        off.setNoteNumber(routed.note.key);
        return LiveMidiEvent{off, destination.delay};
    }
    if (routed.depth > 0)
    {
        if (routed.managed)
        {
            routed.depth = std::min(routed.depth + 1, 255u);
            return {};
        }
        // Keep the immediate retrigger behavior of an unprocessed key.
        return output[channel][key].references == 1 ? std::optional{LiveMidiEvent{message}} : std::nullopt;
    }
    const auto result = processMidiNote(settings, time, {message.getChannel(), message.getNoteNumber(), message.getVelocity()});
    const auto managed = time.scaleLock.has_value() || settings.mapsNotes();
    routed = {result, 1, managed};
    auto& destination = output[channel][static_cast<size_t>(routed.note.key)];
    if (destination.references++ != 0) return {};
    destination.delay = routed.note.delay;
    auto on = juce::MidiMessage::noteOn(routed.note.channel, routed.note.key,
                                      static_cast<juce::uint8>(routed.note.velocity));
    on.setTimeStamp(message.getTimeStamp());
    return LiveMidiEvent{on, destination.delay};
}

void LiveMidiProcessor::clear()
{
    for (auto& channel : notes) for (auto& note : channel) note.depth = 0;
    for (auto& channel : output) channel.fill({});
}
}
