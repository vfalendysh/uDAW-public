#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <optional>
#include <vector>

namespace studio::atlas
{
// Parameter order is also the on-disk version 1 patch order.
enum Control : size_t
{
    ampAttack, ampDecay, ampSustain, ampRelease, lfoRate, drive, echo, output,
    oscillators, filters = oscillators + 4 * 6, matrix = filters + 2 * 5,
    arpOrder = matrix + 4 * 3, division, octaves, gate, delayTime, feedback, total
};
enum OscillatorControl : size_t { bank, scan, tune, fine, level, route };
enum FilterControl : size_t { mode, cutoff, resonance, pan, gain };
enum MatrixControl : size_t { source, destination, depth };
constexpr size_t osc(size_t index) { return oscillators + 6 * index; }
constexpr size_t filter(size_t index) { return filters + 5 * index; }
constexpr size_t slot(size_t index) { return matrix + 3 * index; }

using Patch = std::array<float, total>;
struct Preset { const char* name; size_t group; Patch sound; };
inline constexpr std::array groups {"Keys", "Pads", "Bass", "Leads", "Sequences"};
const std::vector<Preset>& presets();
float wave(int table, float position, float phase, int tier);

class Engine
{
public:
    void prepare(double sampleRate);
    void reset();
    void begin(const Patch&, const juce::AudioPlayHead::PositionInfo&, int frames);
    void receive(const juce::MidiMessage&);
    void render(float* left, float* right, int start, int end);
    int currentStep() const { return playingNote.load(std::memory_order_relaxed); }

private:
    struct Key { float velocity = 0; bool pressed = false; };
    struct Channel
    {
        std::array<Key, 128> keys {};
        bool pedal = false;
        float bend = 0, wheel = 0, pressure = 0;
    };
    struct Filter
    {
        float z1 = 0, z2 = 0, g = 0, k = 0;
        float process(float input, int kind);
    };
    struct Oscillator
    {
        float phase = 0, step = 0, position = 0;
        std::array<float, 3> send {};
        int tier = 0;
    };
    struct Voice
    {
        juce::ADSR envelope;
        std::array<Oscillator, 4> waves;
        std::array<Filter, 2> paths;
        float velocity = 0, amplitude = 0;
        std::array<float, 2> balance {};
        int note = -1, channel = 0, tick = 0;
        uint64_t age = 0;
        bool releasing = false;
    };
    void start(int channel, int note, float velocity);
    void stop(int channel, int note);
    void stopStep();
    void advanceStep();
    void rebuildGates();
    void updateVoice(Voice&, float envelope, float lfo);
    void sample(Voice&, float& left, float& right, float lfo);
    void effects(float& left, float& right);
    void clearDelay();

    Patch sound {};
    std::array<Voice, 12> voices;
    std::array<Channel, 16> channels {};
    uint64_t serial = 0;
    double rate = 48000, lfoPhase = 0, beat = 0, beatsPerSample = 0;
    double nextBeat = 0, gateEnd = 0;
    std::optional<int64_t> expected;
    int keyCount = 0, step = 0, stepChannel = -1, stepKey = -1;
    std::atomic<int> playingNote {-1};
    bool playing = false, firstBlock = true;
    float smooth = 1;
    juce::SmoothedValue<float> outputLevel, saturation, wet, delayFrames, echoFeedback;
    std::vector<std::array<float, 2>> delay;
    int cursor = 0, history = 0;
};
}
