#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

struct AudioSource;

struct MissingSampleMedia
{
    juce::Uuid id = juce::Uuid::null();
    juce::String name, asset;
    juce::File external;
    double duration = 0;
    bool operator==(const MissingSampleMedia&) const = default;
};

struct SamplerMedia
{
    std::shared_ptr<const AudioSource> source;
    double in = 0, out = 0;
    std::optional<MissingSampleMedia> missing;

    double duration() const;
    juce::String name() const;
    bool valid() const;
    bool operator==(const SamplerMedia&) const = default;
};

struct SamplerZone : SamplerMedia
{
    int root = 60, low = 0, high = 127;
    bool valid() const;
    bool operator==(const SamplerZone&) const = default;
};

struct SamplerEnvelope
{
    int attackMs = 5, releaseMs = 5;
    int filterStartHz = 20000, filterEndHz = 20000, filterDecayMs = 0;
    bool valid() const;
    bool operator==(const SamplerEnvelope&) const = default;
};

struct SamplerKeyboardMap
{
    static constexpr int version = 1, maxZones = 128;
    std::vector<SamplerZone> zones;
    SamplerEnvelope envelope;
    bool operator==(const SamplerKeyboardMap&) const = default;
    const SamplerZone* zoneForNote(int note) const;
    bool valid() const;
};

struct SamplerPad
{
    std::optional<SamplerMedia> media;
    float gainDb = 0, pan = 0, tune = 0, velocity = 1;
    int choke = 0;
    bool reverse = false;

    static constexpr int chokeGroups = 16;
    bool valid() const;
    bool operator==(const SamplerPad&) const = default;
};

struct SamplerPadBank
{
    static constexpr int version = 1, banks = 4, bankSize = 16, size = banks * bankSize, firstNote = 36;
    std::array<SamplerPad, size> pads;
    const SamplerPad* forNote(int note) const;
    double longestVoiceSeconds() const;
    bool valid() const;
    bool operator==(const SamplerPadBank&) const = default;
};

struct SampleInstrument
{
    std::shared_ptr<const AudioSource> source;
    double in = 0, out = 0;
    int root = 60, slices = 0;
    int grainMs = 0, grainSpeed = 35, grainPosition = 0;
    std::shared_ptr<const SamplerKeyboardMap> keyboard;
    std::shared_ptr<const SamplerPadBank> padBank;
    bool valid() const;
    bool operator==(const SampleInstrument&) const = default;
};

struct GuitarRig
{
    enum Pedal { drive, compressor, chorus, delay, pedalCount };
    static constexpr std::array pedalNames {"Drive", "Compressor", "Chorus", "Delay"};
    static constexpr std::array amps {"Clean combo", "Crunch stack", "High gain", "Bass head"};
    static constexpr std::array cabinets {"Open back", "Closed back", "Bass cabinet", "Direct"};
    static constexpr std::array microphones {"Dynamic", "Ribbon", "Condenser"};
    int amp = 0, cabinet = 0, microphone = 0, pedals = 0;
    float gain = 0.35f, tone = 0.5f, level = 0.5f;
    std::array<int, pedalCount> order {drive, compressor, chorus, delay};
    std::array<float, pedalCount> amounts {0.4f, 0.4f, 0.35f, 0.3f};

    static GuitarRig preset(int index)
    {
        GuitarRig value;
        value.amp = index;
        value.cabinet = index == 3 ? 2 : index == 0 ? 0 : 1;
        value.microphone = index == 3 ? 1 : 0;
        value.gain = index == 0 ? 0.25f : index == 3 ? 0.3f : 0.52f;
        value.pedals = index == 0 ? (1 << chorus) : index == 3 ? (1 << compressor) : (1 << drive);
        return value;
    }
    bool valid() const
    {
        const auto normalized = [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; };
        if (!juce::isPositiveAndBelow(amp, static_cast<int>(amps.size())) ||
            !juce::isPositiveAndBelow(cabinet, static_cast<int>(cabinets.size())) ||
            !juce::isPositiveAndBelow(microphone, static_cast<int>(microphones.size())) ||
            !juce::isPositiveAndBelow(pedals, 1 << pedalCount) ||
            !normalized(gain) || !normalized(tone) || !normalized(level) ||
            !std::all_of(amounts.begin(), amounts.end(), normalized))
            return false;
        int mask = 0;
        for (const auto pedal : order)
        {
            if (!juce::isPositiveAndBelow(pedal, pedalCount) || (mask & (1 << pedal)) != 0) return false;
            mask |= 1 << pedal;
        }
        return true;
    }
    bool operator==(const GuitarRig&) const = default;
};

struct PatchMacros
{
    static constexpr std::array names {"Brightness", "Motion", "Ambience", "Punch"};
    using Values = std::array<float, names.size()>;
    Values values {0.5f, 0.5f, 0.5f, 0.5f};
    std::array<Values, 4> corners {{
        {0.18f, 0.15f, 0.20f, 0.45f}, {0.84f, 0.35f, 0.22f, 0.70f},
        {0.28f, 0.68f, 0.82f, 0.36f}, {0.85f, 0.82f, 0.78f, 0.55f}
    }};
    float x = 0.5f, y = 0.5f;

    void morph(float across, float up)
    {
        x = std::clamp(across, 0.0f, 1.0f);
        y = std::clamp(up, 0.0f, 1.0f);
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = juce::jmap(y, juce::jmap(x, corners[0][i], corners[1][i]),
                                      juce::jmap(x, corners[2][i], corners[3][i]));
    }
    bool valid() const
    {
        const auto normalized = [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; };
        return normalized(x) && normalized(y) && std::all_of(values.begin(), values.end(), normalized) &&
            std::all_of(corners.begin(), corners.end(), [&](const Values& corner) {
                return std::all_of(corner.begin(), corner.end(), normalized);
            });
    }
    bool operator==(const PatchMacros&) const = default;
};
