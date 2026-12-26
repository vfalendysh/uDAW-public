#pragma once

#include "DrumDesign.h"
#include "BandDesign.h"
#include "EditLock.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <bitset>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

struct MidiNote
{
    double beat = 0, length = 0.25;
    int key = 60, velocity = 100, channel = 1;
    int chance = 100, chanceGroup = 0;
    bool processed = false;
    bool operator==(const MidiNote&) const = default;
};

inline bool playsMidiNote(const MidiNote& note, uint32_t repeat)
{
    if (note.chance >= 100) return true;
    uint32_t hash = (repeat + 1u) * 0x9e3779b9u +
        static_cast<uint32_t>(note.chanceGroup + 1) * 0x85ebca6bu + static_cast<uint32_t>(note.key);
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    return hash % 100 < static_cast<uint32_t>(note.chance);
}

struct MidiControl
{
    double beat = 0;
    int status = 0xb0, first = 64, second = 0;
    bool isBankSelect() const { return (status & 0xf0) == 0xb0 && (first == 0 || first == 32); }
    bool isProgramChange() const { return (status & 0xf0) == 0xc0; }
    static bool accepts(const juce::MidiMessage&);
    static MidiControl fromMessage(const juce::MidiMessage&, double beat);
    juce::MidiMessage message(double timestamp = 0) const;
    bool isSustainRelease() const { return (status & 0xf0) == 0xb0 && first == 64 && second < 64; }
    bool operator==(const MidiControl&) const = default;
};

struct MidiPattern
{
    static constexpr double minimumLength = 1.0 / 960, maximumLength = 18000;
    static constexpr size_t maxEvents = 32768;
    double beats = 4;
    std::vector<MidiNote> notes;
    std::vector<MidiControl> controls;

    bool valid() const;
    std::bitset<16> sustainedChannelsAt(double end) const;
    bool operator==(const MidiPattern&) const = default;
    static MidiPattern fromMessages(const juce::MidiMessageSequence&, double unitsPerBeat, double minimumBeats);
    struct OutputNote { int channel, key, velocity; double on, off; };
    using EmitNote = std::function<void(OutputNote)>;
    using PlaceNote = std::function<void(const MidiNote&, double on, double off, double boundary, const EmitNote&)>;
    void addMessages(juce::MidiMessageSequence& output, const std::function<double(double)>& tickAt, double totalBeats,
                     const PlaceNote& placeNote = {}, int chanceRepeatOffset = 0) const;
};

// Reconstructs the MIDI controller state at a transport or take boundary.
class MidiControllerChase
{
public:
    MidiControllerChase();
    void clear();
    void add(MidiControl);
    void clearProgramBanks() { programBanks = {}; }
    void rememberProgramBank(MidiControl);
    std::span<const MidiControl> collect();
    void prependTo(juce::MidiBuffer&);
    size_t maxBufferBytes() const { return (parameterCapacity + latest.size() + 2 * channelCount) * controlRecord.bytes.size(); }

private:
    static constexpr size_t pitchWheel = 128, programChange = 129, perChannel = programChange + 1;
    static constexpr size_t channelCount = 16, prefixCount = 5;
    static constexpr size_t channelHistory = MidiPattern::maxEvents / channelCount;
    static constexpr size_t parameterCapacity = MidiPattern::maxEvents + channelCount * prefixCount;
    struct Event
    {
        MidiControl control;
        size_t order = 0;
    };
    struct ParameterHistory
    {
        std::vector<Event> recent;
        std::array<Event, prefixCount> prefix {};
    };
    static bool earlier(const Event&, const Event&);
    void addOverflowParameter(Event);
    std::vector<Event> latest;
    std::array<std::array<Event, 2>, channelCount> programBanks {};
    std::vector<Event> parameters;
    std::vector<ParameterHistory> overflowHistory;
    bool parameterOverflow = false;
    std::vector<const Event*> pending;
    std::vector<MidiControl> result;
    struct Record
    {
        explicit Record(const juce::MidiMessage&);
        std::vector<juce::uint8> bytes;
        size_t payload = 0;
    };
    Record controlRecord{juce::MidiMessage::controllerEvent(1, 1, 0)};
    Record programRecord{juce::MidiMessage::programChange(1, 0)};
    std::vector<juce::uint8> batch;
    size_t nextOrder = 0;
};

struct CompSource
{
    juce::Uuid id;
    int lane = 0;
    double offset = 0;
    bool operator==(const CompSource&) const = default;
};

inline bool sameDrumSteps(const std::shared_ptr<const DrumSteps>& a, const std::shared_ptr<const DrumSteps>& b)
{
    return a == b || (a && b && *a == *b);
}

struct MidiClip
{
    juce::Uuid id {}, track {juce::Uuid::null()};
    juce::String name {"MIDI Pattern"};
    double beat = 0, length = 4;
    std::shared_ptr<const MidiPattern> pattern;
    bool muted = false;
    int transpose = 0;
    std::optional<DrummerRegion> drummer;
    std::shared_ptr<const DrumSteps> steps;
    int chanceRepeatOffset = 0;
    juce::Uuid clipGroup {juce::Uuid::null()};
    EditLock editLock = EditLock::none;
    int takeLane = 0;
    juce::Uuid patternLink {juce::Uuid::null()};
    std::optional<BandDesign> band;
    bool starred = false;
    std::optional<CompSource> compSource;
    juce::Uuid launcherSource {juce::Uuid::null()};

    double end() const { return beat + length; }
    bool operator==(const MidiClip& other) const
    {
        return id == other.id && track == other.track && name == other.name &&
            beat == other.beat && length == other.length && muted == other.muted && transpose == other.transpose &&
            drummer == other.drummer && chanceRepeatOffset == other.chanceRepeatOffset && clipGroup == other.clipGroup &&
            editLock == other.editLock && takeLane == other.takeLane && patternLink == other.patternLink && band == other.band &&
            starred == other.starred && compSource == other.compSource && launcherSource == other.launcherSource &&
            sameDrumSteps(steps, other.steps) &&
            (pattern == other.pattern || (pattern && other.pattern && *pattern == *other.pattern));
    }
};

inline double quarterNotesPerBar(int numerator, int denominator) { return 4.0 * numerator / denominator; }

std::optional<MidiClip> sliceMidiClip(const MidiClip&, double begin, double end, double destination, bool retainId,
                                     bool expandRepeats = false);
MidiPattern patternFromSteps(const DrumSteps&);
