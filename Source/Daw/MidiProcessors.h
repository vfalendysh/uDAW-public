#pragma once

#include "../Shared/Dsp/MusicalKey.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <optional>
#include <vector>

struct TempoMap;

namespace studio
{
struct MidiProcessorSlot
{
    static constexpr auto quantize = "udaw.midi.live-quantize";
    static constexpr std::array divisions{"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
    static constexpr auto passthrough = "udaw.midi.passthrough";
   #if defined(UDAW_ENABLE_TESTS)
    static constexpr auto testTransform = "udaw.test.midi.transpose-delay";
   #endif

    juce::Uuid id;
    juce::String type = passthrough;
    juce::String state;
    bool bypassed = false;

    static bool known(const juce::String& type);

    bool operator==(const MidiProcessorSlot&) const = default;
};

struct MidiProcessorSettings
{
    static constexpr size_t maxSlots = 8;
    enum class Tap { raw, processed };

    std::vector<MidiProcessorSlot> slots;
    Tap tap = Tap::raw;

    bool valid() const;
    bool mapsNotes() const;
    double maximumDelay() const;

    bool operator==(const MidiProcessorSettings&) const = default;
};

struct MidiProcessorNote
{
    int channel = 1, key = 60, velocity = 100;
    double delay = 0;

    bool operator==(const MidiProcessorNote&) const = default;
};

struct MidiProcessorTime
{
    double seconds = 0, quarter = 0;
    std::optional<MusicalKey> scaleLock;
    const TempoMap* timing = nullptr; // Borrowed only for the duration of the transform.
    double elapsedFrames = 0;
};

// Evaluate only at note-on. A note-off must reuse the pitch, channel and delay
// chosen for its own note, even after the current project position has changed.
// Controllers and pitch wheel pass unchanged. Delay is in seconds on both paths.
MidiProcessorNote processMidiNote(const MidiProcessorSettings&, MidiProcessorTime, MidiProcessorNote);

struct LiveMidiEvent
{
    juce::MidiMessage message;
    double delay = 0;
};

class LiveMidiProcessor
{
public:
    std::optional<LiveMidiEvent> process(const MidiProcessorSettings&, MidiProcessorTime, const juce::MidiMessage&);
    void clear();

private:
    struct RoutedNote { MidiProcessorNote note; unsigned depth = 0; bool managed = false; };
    struct OutputKey { unsigned references = 0; double delay = 0; };
    std::array<std::array<RoutedNote, 128>, 16> notes;
    std::array<std::array<OutputKey, 128>, 16> output;
};
}
