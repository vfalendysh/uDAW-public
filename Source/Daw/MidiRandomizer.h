#pragma once
#include "MidiPattern.h"
#include "TempoMap.h"
#include <atomic>

struct Arrangement;
struct AudioSource;
class PluginRuntime;

namespace studio::randomizer
{
struct Settings
{
    MusicalKey key {0, 0};
    int bars = 4, seed = 1, density = 55, syncopation = 35, variation = 40, octave = 4;
};

struct PreviewKey
{
    MidiPattern pattern;
    double rate = 0;
    uint64_t revision = 0, instrumentChanges = 0;
    std::weak_ptr<PluginRuntime> instrument;

    bool operator==(const PreviewKey&) const;
};

class PreviewCache
{
public:
    std::shared_ptr<const AudioSource> find(const PreviewKey&) const;
    void store(PreviewKey, std::shared_ptr<const AudioSource>);

private:
    static constexpr int maxBytes = 32 * 1024 * 1024;
    PreviewKey key;
    std::shared_ptr<const AudioSource> audio;
};

using BarLengths = std::array<double, 8>;
BarLengths barLengths(TempoMap, int firstBar);
MidiPattern compose(const Settings&, const BarLengths&);
std::shared_ptr<const AudioSource> render(Arrangement, double start, double sampleRate, const std::atomic<bool>& cancel);
}
