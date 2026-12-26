#pragma once

#include "../../Shared/Ui/AudioToolView.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "PedalboardPatchBrowser.h"
#include "PedalboardDescriptions.h"
#include "PedalboardLibrary.h"
#include "PedalboardPerformancePanel.h"
#include "PedalboardVoice.h"
#include "../../Shared/Dsp/PitchTuner.h"
#include "../../Shared/Ui/SettingsPanel.h"
#include "../../Shared/Ui/PedalFootswitch.h"
#include "../../Shared/Ui/PluginPresetPanel.h"
#include "../../Shared/Ui/PedalSliderSwitch.h"
#include "../../Shared/UserWorkspace.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>

namespace studio
{
class GuitarPedalboard : public juce::AudioPluginInstance, private juce::AsyncUpdater
{
public:
    static constexpr auto identifier = "udaw.guitar-pedalboard";
    static constexpr std::array names {"Tuner", "Noise Gate", "Touch Overdrive", "Asymmetric Drive",
                                       "Distortion", "Digital Delay", "Reverb", "EQ", "Metal Distortion", "Fuzz",
                                       "Overdrive", "High-Gain Fuzz", "Chorus", "Tremolo", "Flanger", "Interval Harmony", "Guitar Synth",
                                       "Compressor", "Wah", "Phaser", "Boost", "Octave / Drop", "Volume Swell",
                                       "Rotary Speaker", "Pulse Vibe", "Clear Glass Drive", "Daybreak Drive", "Gilded Drive",
                                       "Mid Hump Drive", "Orange Edge Distortion", "Gravel Shear", "Split", "Mixer",
                                       "Chord Hold", "Acoustic Simulator", "Stereo Detune", "Harmonic Tremolo",
                                       "Pitch Vibrato", "Rhythm Slicer", "Feedback Sustain", "Octave Mixer",
                                       "Sustain Fuzz", "Tape Heads", "Bucket Echo", "Filter Matrix", "Diode Drive", "Deep Chorus",
                                       "Bass DI", "Chainsaw Distortion", "Stereo Dimension", "Touch Echo", "Dual Digital Delay",
                                       "Overtone Shaper", "Turbo Distortion", "Blend Drive", "Crunch / Lead",
                                       "Warp Delay", "Glitch Delay", "Key Harmony", "Keyed Gate", "Bass Chorus",
                                       "Bass Limiter", "Bass Synth", "Expression Pitch", "Octave Fuzz",
                                       "Resonant Distortion", "Compact Reverb", "Parametric EQ", "Ring Modulator",
                                       "Lo-Fi", "Looper", "Scale Harmony", "Pitch Echo", "Bias Fuzz", "Octave Organ",
                                       "Graphic EQ", "Tri Chorus", "Dual Pitch",
                                       "Vintage Fuzz", "Twin British Drive", "Spectrum Drive", "Open Drive", "Vintage Boost",
                                       "Envelope Filter", "FET Compressor", "Optical Tremolo", "Glassforge Drive",
                                       "Rail Sweep Flanger", "Lowline Drive", "Centerline Boost", "Relay Drive", "Twin Cabinet",
                                       "Tailguard Gate", "Clearpath Gate", "Ironwood Preamp", "Squarefold Synth",
                                        "Cabinet Spin", "Breakwater Reverb", "Ivory Lift", "Violet Sweep", "Blue Relay",
                                        "Amber Sustain", "Midnight Motion", "Aqua Chorus", "Parallel Drive", "Crimson Overdrive",
                                        "Gold Cascade", "Radio Cut", "Hush Gate", "Contour Compressor", "Granite Distortion",
                                        "Tide Bass Chorus", "Prism Flanger", "Cascade Phaser", "Signal Delay", "Glimmer Reverb",
                                        "Envelope Tremolo"};
    static_assert(names.size() == static_cast<size_t>(PedalType::envelopeTremolo) + 1);
    static constexpr size_t pedalCount = names.size();
    static_assert([] {
        for (size_t index = 0; index < names.size(); ++index)
        {
            const auto info = describePedal(static_cast<PedalType>(index));
            if (*info.sound == '\0' || *info.inspiration == '\0') return false;
        }
        return true;
    }());
    static constexpr size_t slotCount = 12;
    static constexpr size_t boardCellCount = 2 * slotCount;
    static constexpr int emptySlot = -1;
    using Chain = std::array<int, slotCount>;
    struct Slot
    {
        int type = emptySlot, bank = emptySlot;
        uint32_t generation = 0;
        bool operator==(const Slot&) const = default;
    };
    using Board = std::array<Slot, boardCellCount>;
    struct Routing
    {
        size_t split = slotCount, mix = slotCount;
        bool isSplit() const { return split < slotCount; }
        bool isCompact(size_t cell) const
        {
            const auto column = cell % slotCount;
            return isSplit() && column > split && column < mix;
        }
        bool hasMixer() const { return mix < slotCount; }
    };
    static Routing routing(const Board& current)
    {
        Routing result;
        for (size_t i = 0; i < slotCount; ++i)
        {
            if (current[i].type == static_cast<int>(PedalType::split)) result.split = i;
            if (current[i].type == static_cast<int>(PedalType::routeMix)) result.mix = i;
        }
        return result;
    }
    using Parameter = juce::RangedAudioParameter;
    using PitchQuality = PedalboardPitch::Quality;
    struct Pedal
    {
        juce::AudioParameterBool* on = nullptr;
        std::vector<Parameter*> knobs;
        juce::AudioParameterChoice* sync = nullptr;
    };
    static constexpr int sceneCount = 8;
    static constexpr size_t expressionCount = 4;
    // Heel and toe are normalized positions of the assigned control.
    struct Expression
    {
        int bank = emptySlot, knob = 0;
        float heel = 0, toe = 1;
        bool operator==(const Expression&) const = default;
    };
    using Expressions = std::array<Expression, expressionCount>;
    enum Controller { expressionController = 11, sceneController = 69, tapController = 80, looperController = 81,
                      looperStopController = 82, feedbackController = 83 };
    static constexpr auto orderedControlVersion = "1.0.11";
    static constexpr std::array<juce::uint8, 6> controlPrefix {0xf0, 0x7d, 'u', 'D', 'A', 'W'};

    static auto orderedControlMessage(int controller, int value)
    {
        std::array<juce::uint8, controlPrefix.size() + 3> bytes {};
        std::copy(controlPrefix.begin(), controlPrefix.end(), bytes.begin());
        bytes[controlPrefix.size()] = static_cast<juce::uint8>(controller);
        bytes[controlPrefix.size() + 1] = static_cast<juce::uint8>(value);
        bytes.back() = 0xf7;
        return bytes;
    }

    explicit GuitarPedalboard(bool useMeasuredDriveVoicings = false)
        : AudioPluginInstance(BusesProperties{}.withInput("Input", juce::AudioChannelSet::stereo(), true)
                                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          measuredDriveVoicings(useMeasuredDriveVoicings)
    {
        for (size_t i = 0; i < legacyPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        add(0, "reference", "Reference pitch", 436, 445, 440, "Hz", 1);
        addChoice(0, "tuning", "Tuning", {"Chromatic", "Guitar", "Bass"});
        add(0, "flat", "Flat tuning", 0, 6, 0, "", 1);
        addChoice(0, "display", "Display", {"Cent", "Stream"});
        add(1, "threshold", "Threshold", -70, -15, -48, "dB");
        add(1, "decay", "Decay", 5, 800, 130, "ms");
        addChoice(1, "mode", "Mode", {"Reduction", "Mute"});
        for (size_t pedal = 2; pedal <= 4; ++pedal)
        {
            add(pedal, "level", "Level", 0, 100, 50, "%");
            add(pedal, "tone", "Tone", 0, 100, 50, "%");
            add(pedal, "drive", pedal == 4 ? "Distortion" : pedal == 2 ? "Gain" : "Drive", 0, 100, 35, "%");
        }
        add(5, "level", "Effect Level", 0, 100, 30, "%");
        add(5, "feedback", "Feedback", 0, 90, 28, "%");
        add(5, "time", "Delay Time", 20, 1600, 330, "ms", 1);
        addChoice(5, "mode", "Mode", {"Digital", "Analog", "Tape", "Modulated", "Reverse", "Stereo", "Warm"});
        add(6, "level", "Effect Level", 0, 100, 27, "%");
        add(6, "tone", "Tone", 0, 100, 54, "%");
        add(6, "time", "Time", 0, 100, 48, "%");
        addChoice(6, "mode", "Mode", {"Room", "Hall", "Plate", "Spring", "Modulated", "Dynamic", "Shimmer", "Delay + Reverb"});
        legacyParameterCount = getParameters().size();
        for (size_t i = legacyPedals; i < versionThreePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto output = [&](size_t pedal, float initial = 0) { add(pedal, "level", "Level", -24, 9, initial, "dB"); };
        const auto eq = [&](size_t pedal) {
            add(pedal, "bass", "Bass", -15, 15, 0, "dB");
            add(pedal, "mid", "Mid", -15, 15, 0, "dB");
            add(pedal, "treble", "Treble", -15, 15, 0, "dB");
        };
        output(7);
        eq(7);
        output(8, -9);
        add(8, "drive", "Drive", 0, 42, 25, "dB");
        eq(8);
        add(8, "frequency", "Mid frequency", 180, 3100, 850, "Hz", 1);
        for (size_t i = 9; i <= 11; ++i)
        {
            output(i, -6);
            add(i, "drive", "Drive", 0, 36, i == 10 ? 12.0f : 22.0f, "dB");
            add(i, "tone", "Tone", 0, 100, 50, "%");
            if (i == 11) add(i, "octave", "Octave", 0, 100, 45, "%");
        }
        for (size_t i = 12; i <= 14; ++i)
        {
            add(i, "rate", "Rate", 0.05f, 12, i == 13 ? 3.9f : 0.7f, "Hz", 0.01f);
            add(i, "depth", "Depth", 0, 100, 55, "%");
            add(i, "mix", "Mix", 0, 100, i == 13 ? 100.0f : 40.0f, "%");
            if (i == 14) add(i, "feedback", "Feedback", 0, 90, 35, "%");
        }
        addChoice(15, "interval", "Harmony interval", {"Octave below", "Fifth below", "Fourth below", "Minor third above",
                                                        "Major third above", "Fourth above", "Fifth above", "Octave above"});
        add(15, "mix", "Mix", 0, 100, 40, "%");
        add(16, "mix", "Mix", 0, 100, 70, "%");
        addChoice(16, "wave", "Waveform", {"Sine", "Triangle", "Pulse"});
        addChoice(16, "octave", "Octave", {"Octave below", "Unison", "Octave above"});
        add(16, "filter", "Filter cutoff", 100, 6800, 1300, "Hz", 1);
        originalParameterCount = getParameters().size();
        for (size_t i = 0; i < legacySlotCount; ++i) addCopy(i);
        versionThreeParameterCount = getParameters().size();
        pedals[compressorPedal].on = parameter<juce::AudioParameterBool>(
            id(compressorPedal, "on"), tr("Compressor") + " " + tr("Enabled"), false);
        output(compressorPedal);
        add(compressorPedal, "sustain", "Sustain", 0, 100, 55, "%");
        add(compressorPedal, "attack", "Attack", 1, 35, 8, "ms");
        add(compressorPedal, "tone", "Tone", 0, 100, 50, "%");
        addChoice(compressorPedal, "mode", "Mode", {"Squash", "Parallel", "Snap Comp", "Optical"});
        versionFourParameterCount = getParameters().size();
        for (size_t i = versionFourPedals; i < versionFivePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto wah = static_cast<size_t>(PedalType::wah);
        add(wah, "position", "Position", 0, 100, 45, "%");
        add(wah, "sensitivity", "Sensitivity", 0, 100, 55, "%");
        add(wah, "resonance", "Resonance", 0, 100, 40, "%");
        add(wah, "mix", "Mix", 0, 100, 85, "%");
        addChoice(wah, "mode", "Mode", {"Manual", "Auto up", "Auto down"});
        const auto phaser = static_cast<size_t>(PedalType::phaser);
        add(phaser, "rate", "Rate", 0.05f, 9, 0.58f, "Hz", 0.01f);
        add(phaser, "depth", "Depth", 0, 100, 70, "%");
        add(phaser, "feedback", "Feedback", 0, 75, 25, "%");
        add(phaser, "mix", "Mix", 0, 100, 90, "%");
        addChoice(phaser, "stages", "Stages", {"4", "6", "8", "12"});
        const auto boost = static_cast<size_t>(PedalType::booster);
        add(boost, "level", "Level", -12, 24, 6, "dB");
        add(boost, "tone", "Tone", 0, 100, 50, "%");
        addChoice(boost, "mode", "Mode", {"Clean", "Treble", "Warm"});
        add(polyPitchPedal, "semitones", "Semitones", -12, 12, -2, "st", 1);
        add(polyPitchPedal, "mix", "Mix", 0, 100, 100, "%");
        output(polyPitchPedal);
        addChoice(polyPitchPedal, "mode", "Mode", {"Transpose", "Octave below", "Octave above"});
        const auto swell = static_cast<size_t>(PedalType::swell);
        add(swell, "level", "Level", -60, 9, 0, "dB");
        add(swell, "attack", "Attack", 10, 2000, 220, "ms", 1);
        add(swell, "decay", "Decay", 30, 2500, 180, "ms", 1);
        add(swell, "sensitivity", "Sensitivity", 0, 100, 56, "%");
        addChoice(swell, "mode", "Mode", {"Auto swell", "Manual volume"});
        const auto rotary = static_cast<size_t>(PedalType::rotary);
        add(rotary, "rate", "Rate", 50, 150, 100, "%", 1);
        add(rotary, "depth", "Depth", 0, 100, 80, "%");
        add(rotary, "mix", "Mix", 0, 100, 88, "%");
        add(rotary, "balance", "Horn / drum", 0, 100, 50, "%");
        addChoice(rotary, "mode", "Speed", {"Slow", "Fast"});
        const auto vibe = static_cast<size_t>(PedalType::vibe);
        add(vibe, "rate", "Rate", 0.05f, 9, 1.25f, "Hz", 0.01f);
        add(vibe, "depth", "Depth", 0, 100, 82, "%");
        add(vibe, "mix", "Mix", 0, 100, 95, "%");
        addChoice(vibe, "mode", "Mode", {"Chorus", "Vibrato"});
        versionFiveParameterCount = getParameters().size();
        for (size_t i = versionFivePedals; i < versionSixPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto transparent = static_cast<size_t>(PedalType::transparentDrive);
        output(transparent, -4);
        add(transparent, "drive", "Drive", 0, 29, 11, "dB");
        add(transparent, "bass", "Bass", -18, 0, -2, "dB");
        add(transparent, "treble", "Treble", -18, 0, -2, "dB");
        addChoice(transparent, "clipping", "Clipping", {"Open", "Symmetric", "Asymmetric"});
        const auto american = static_cast<size_t>(PedalType::americanDrive);
        output(american, -4);
        add(american, "drive", "Drive", 0, 28, 11, "dB");
        add(american, "bass", "Bass", -12, 12, 1, "dB");
        add(american, "treble", "Treble", -12, 12, 1.5f, "dB");
        add(american, "saturation", "Saturation", 0, 100, 38, "%");
        const auto gold = static_cast<size_t>(PedalType::goldDrive);
        output(gold, -1);
        add(gold, "gain", "Gain", 0, 100, 36, "%");
        add(gold, "treble", "Treble", -12, 12, 0, "dB");

        const auto mids = static_cast<size_t>(PedalType::midDrive);
        output(mids, -4);
        add(mids, "drive", "Drive", 0, 34, 17, "dB");
        add(mids, "tone", "Tone", 0, 100, 50, "%");
        const auto distortion = static_cast<size_t>(PedalType::hardClip);
        output(distortion, -6);
        add(distortion, "drive", "Distortion", 0, 42, 23, "dB");
        add(distortion, "tone", "Tone", 0, 100, 42, "%");
        const auto filtered = static_cast<size_t>(PedalType::filteredClip);
        output(filtered, -6);
        add(filtered, "drive", "Distortion", 0, 45, 23, "dB");
        add(filtered, "filter", "Filter", 0, 100, 46, "%");
        versionSixParameterCount = getParameters().size();
        pedals[splitPedal].on = parameter<juce::AudioParameterBool>(id(splitPedal, "on"), tr("Split enabled"), true);
        addChoice(splitPedal, "mode", "Split mode", {"Parallel", "Left / Right"});
        pedals[mixPedal].on = parameter<juce::AudioParameterBool>(id(mixPedal, "on"), tr("Mixer enabled"), true);
        add(mixPedal, "a-level", "Level A", -60, 12, 0, "dB");
        add(mixPedal, "b-level", "Level B", -60, 12, 0, "dB");
        pedals[mixPedal].knobs.push_back(parameter<juce::AudioParameterBool>(id(mixPedal, "a-mute"), tr("Mute A"), false));
        pedals[mixPedal].knobs.push_back(parameter<juce::AudioParameterBool>(id(mixPedal, "b-mute"), tr("Mute B"), false));
        for (size_t i = legacySlotCount; i < legacyCopyCount; ++i) addCopy(i);
        versionSevenParameterCount = getParameters().size();
        for (size_t i = versionSevenPedals; i < versionEightPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        add(holdPedal, "level", "Hold level", 0, 100, 55, "%");
        add(holdPedal, "release", "Release", 30, 2000, 350, "ms", 1);
        addChoice(holdPedal, "mode", "Hold mode", {"Latch", "Momentary"});
        const auto acoustic = static_cast<size_t>(PedalType::acousticSim);
        add(acoustic, "body", "Body", 0, 100, 58, "%");
        add(acoustic, "brightness", "Brightness", 0, 100, 64, "%");
        add(acoustic, "mix", "Mix", 0, 100, 100, "%");
        output(acoustic);
        addChoice(acoustic, "body-type", "Body type", {"Small body", "Jumbo", "Piezo"});
        const auto detune = static_cast<size_t>(PedalType::stereoDetune);
        add(detune, "detune", "Detune", 1, 30, 9, "cents");
        add(detune, "mix", "Mix", 0, 100, 35, "%");
        add(detune, "delay", "Delay Time", 2, 30, 8, "ms");
        add(detune, "width", "Width", 0, 100, 100, "%");
        versionEightParameterCount = getParameters().size();
        for (size_t i = versionEightPedals; i < versionNinePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto harmonic = static_cast<size_t>(PedalType::harmonicTremolo);
        add(harmonic, "rate", "Rate", 0.15f, 12, 2.4f, "Hz", 0.01f);
        add(harmonic, "depth", "Depth", 0, 100, 75, "%");
        add(harmonic, "crossover", "Crossover", 220, 1600, 620, "Hz", 1);
        addChoice(harmonic, "shape", "Waveform", {"Sine", "Square"});
        const auto vibrato = static_cast<size_t>(PedalType::pitchVibrato);
        add(vibrato, "rate", "Rate", 0.1f, 10, 4.2f, "Hz", 0.01f);
        add(vibrato, "depth", "Depth", 0, 8, 2.3f, "ms");
        add(vibrato, "mix", "Mix", 0, 100, 100, "%");
        add(slicerPedal, "subdivision", "Steps per beat", 1, 8, 4, "", 1);
        add(slicerPedal, "duty", "Pulse length", 10, 95, 54, "%");
        add(slicerPedal, "depth", "Depth", 0, 100, 85, "%");
        add(slicerPedal, "tempo", "Stopped tempo", 30, 300, 120, "BPM", 1);
        addChoice(slicerPedal, "pattern", "Pattern", {"Even", "Skip", "Syncopated", "Burst"});
        const auto feedback = static_cast<size_t>(PedalType::feedback);
        add(feedback, "level", "Feedback level", 0, 100, 65, "%");
        add(feedback, "onset", "Onset", 35, 1400, 340, "ms", 1);
        add(feedback, "threshold", "Threshold", -64, -18, -48, "dB");
        addChoice(feedback, "harmonic", "Harmonic", {"Fundamental", "Octave above", "Third harmonic"});
        add(octavePedal, "dry", "Dry", 0, 100, 58, "%");
        add(octavePedal, "lower", "Octave below", 0, 100, 45, "%");
        add(octavePedal, "upper", "Octave above", 0, 100, 38, "%");
        output(octavePedal, -1);
        versionNineParameterCount = getParameters().size();
        for (size_t i = versionNinePedals; i < versionTenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto sustain = static_cast<size_t>(PedalType::sustainFuzz);
        output(sustain, -8);
        add(sustain, "sustain", "Sustain", 0, 38, 25, "dB");
        add(sustain, "tone", "Tone", 0, 100, 48, "%");
        addChoice(sustain, "voice", "Voice", {"Vintage", "Dark", "Op-amp"});
        const auto tape = static_cast<size_t>(PedalType::tapeHeads);
        add(tape, "mix", "Echo level", 0, 100, 38, "%");
        add(tape, "feedback", "Feedback", 0, 76, 32, "%");
        add(tape, "speed", "Head 1 time", 55, 460, 173, "ms", 1);
        add(tape, "wear", "Tape wear", 0, 100, 33, "%");
        addChoice(tape, "heads", "Playback heads", {"1", "2", "3", "1+2", "1+3", "2+3", "1+2+3"}, 4);
        addChoice(tape, "spring", "Spring", {"Dry", "Spring"});
        const auto bucket = static_cast<size_t>(PedalType::bucketEcho);
        add(bucket, "mix", "Echo level", 0, 100, 33, "%");
        add(bucket, "feedback", "Feedback", 0, 82, 36, "%");
        add(bucket, "time", "Delay time", 35, 720, 310, "ms", 1);
        add(bucket, "depth", "Mod depth", 0, 100, 36, "%");
        addChoice(bucket, "mode", "Modulation", {"Chorus", "Vibrato"});
        const auto matrix = static_cast<size_t>(PedalType::filterMatrix);
        add(matrix, "mix", "Mix", 0, 100, 50, "%");
        add(matrix, "feedback", "Feedback", 0, 85, 61, "%");
        add(matrix, "position", "Filter position", 0, 100, 42, "%");
        add(matrix, "depth", "Sweep depth", 0, 100, 62, "%");
        addChoice(matrix, "mode", "Movement", {"Sweep", "Fixed"}, 1);
        const auto diode = static_cast<size_t>(PedalType::diodeDrive);
        output(diode, -5);
        add(diode, "drive", "Distortion", 0, 40, 24, "dB");
        const auto chorus = static_cast<size_t>(PedalType::deepChorus);
        add(chorus, "rate", "Rate", 0.13f, 8, 0.78f, "Hz", 0.01f);
        addChoice(chorus, "depth", "Depth", {"Shallow", "Deep"}, 1);
        versionTenParameterCount = getParameters().size();
        const auto bassDi = static_cast<size_t>(PedalType::bassDi);
        pedals[bassDi].on = parameter<juce::AudioParameterBool>(id(bassDi, "on"), tr(names[bassDi]) + " " + tr("Enabled"), false);
        output(bassDi, -1);
        add(bassDi, "drive", "Drive", 0, 32, 8, "dB");
        add(bassDi, "blend", "Blend", 0, 100, 42, "%");
        add(bassDi, "bass", "Bass", -12, 12, 2, "dB");
        add(bassDi, "mid", "Mid", -12, 12, 0, "dB");
        add(bassDi, "treble", "Treble", -12, 12, -2, "dB");
        versionElevenParameterCount = getParameters().size();
        for (size_t i = versionElevenPedals; i < versionThirteenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto chainsaw = static_cast<size_t>(PedalType::chainsaw);
        output(chainsaw, -9);
        add(chainsaw, "drive", "Distortion", 0, 42, 30, "dB");
        add(chainsaw, "low", "Low colour", -12, 16, 9, "dB");
        add(chainsaw, "high", "High colour", -12, 16, 12, "dB");
        addChoice(static_cast<size_t>(PedalType::dimension), "preset", "Dimension", {"1", "2", "3", "4"}, 1);
        const auto touch = static_cast<size_t>(PedalType::touchEcho);
        add(touch, "mix", "Echo level", 0, 100, 54, "%");
        add(touch, "time", "Trail time", 70, 630, 228, "ms", 1);
        add(touch, "feedback", "Feedback", 0, 80, 46, "%");
        add(touch, "dispersion", "Spread", 0, 100, 46, "%");
        const auto dual = static_cast<size_t>(PedalType::dualDigital);
        add(dual, "mix", "Echo level", 0, 100, 44, "%");
        add(dual, "feedback", "Feedback", 0, 78, 29, "%");
        add(dual, "time", "Delay time", 35, 940, 286, "ms", 1);
        add(dual, "offset", "Offset", -30, 500, 112, "ms", 1);
        add(dual, "rate", "Mod rate", 0.10f, 8, 0.60f, "Hz", 0.01f);
        add(dual, "cutoff", "High cut", 850, 15000, 6500, "Hz", 1);
        const auto overtone = static_cast<size_t>(PedalType::overtone);
        add(overtone, "mix", "Overtone level", 0, 100, 45, "%");
        add(overtone, "drive", "Drive", 0, 26, 9, "dB");
        addChoice(overtone, "harmonic", "Harmonics", {"Even", "Odd"});
        for (const auto type : {PedalType::turboDrive, PedalType::blendDrive, PedalType::crunchLead})
        {
            const auto pedal = static_cast<size_t>(type);
            output(pedal, -7);
            add(pedal, "drive", "Drive", 0, 40, type == PedalType::crunchLead ? 17 : 24, "dB");
            add(pedal, "tone", "Tone", 0, 100, 52, "%");
            if (type == PedalType::blendDrive) add(pedal, "blend", "OD / Dist blend", 0, 100, 50, "%");
            else if (type == PedalType::crunchLead) addChoice(pedal, "channel", "Channel", {"Crunch", "Lead"});
            else addChoice(pedal, "mode", "Voicing", {"Classic", "Turbo"});
        }
        const auto warp = static_cast<size_t>(PedalType::warpDelay);
        add(warp, "mix", "Echo level", 0, 100, 47, "%");
        add(warp, "feedback", "Feedback", 0, 68, 51, "%");
        add(warp, "time", "Delay time", 50, 860, 282, "ms", 1);
        const auto glitch = static_cast<size_t>(PedalType::glitchDelay);
        add(glitch, "mix", "Glitch mix", 0, 100, 56, "%");
        add(glitch, "repeats", "Repeats", 2, 8, 4, "", 1);
        add(glitch, "time", "Slice length", 14, 205, 56, "ms", 1);
        addChoice(glitch, "motion", "Stereo", {"Straight", "Alternate"});
        const auto key = static_cast<size_t>(PedalType::keyHarmony);
        add(key, "mix", "Harmony mix", 0, 100, 48, "%");
        addChoice(key, "key", "Key", {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"});
        addChoice(key, "scale", "Scale", {"Major", "Minor"});
        addChoice(key, "interval", "Interval", {"Third up", "Fifth up", "Third down"});
        add(key, "bend", "Bend", -24, 24, 12, "st", 1);
        addChoice(key, "mode", "Mode", {"Harmony", "Bend"});
        const auto gate = static_cast<size_t>(PedalType::keyedGate);
        add(gate, "threshold", "Threshold", -72, -14, -44, "dB");
        add(gate, "hold", "Hold", 10, 300, 64, "ms", 1);
        add(gate, "release", "Release", 14, 420, 85, "ms", 1);
        add(gate, "floor", "Closed level", -90, -6, -64, "dB");
        const auto bassChorus = static_cast<size_t>(PedalType::bassChorus);
        add(bassChorus, "mix", "Chorus level", 0, 100, 45, "%");
        add(bassChorus, "rate", "Rate", 0.10f, 9, 0.9f, "Hz", 0.01f);
        add(bassChorus, "depth", "Depth", 0, 100, 44, "%");
        add(bassChorus, "crossover", "Low cut", 65, 520, 180, "Hz", 1);
        const auto bassLimit = static_cast<size_t>(PedalType::bassLimit);
        add(bassLimit, "threshold", "Threshold", -42, -1, -19, "dB");
        add(bassLimit, "release", "Release", 20, 430, 105, "ms", 1);
        add(bassLimit, "enhance", "Enhance", 0, 100, 30, "%");
        output(bassLimit, 0);
        const auto bassSynth = static_cast<size_t>(PedalType::bassSynth);
        add(bassSynth, "mix", "Synth mix", 0, 100, 64, "%");
        addChoice(bassSynth, "wave", "Wave", {"Sine", "Saw", "Pulse"}, 1);
        addChoice(bassSynth, "octave", "Pitch", {"Unison", "-8ve"});
        add(bassSynth, "cutoff", "Cutoff", 90, 4100, 850, "Hz", 1);
        versionTwelveParameterCount = getParameters().size();
        for (size_t i = legacyCopyCount; i < copies.size(); ++i) addCopy(i);
        versionThirteenParameterCount = getParameters().size();

        add(bucket, "input", "Input level", -18, 18, 0, "dB");
        addChoice(static_cast<size_t>(PedalType::chorus), "voicing", "Voicing", {"Classic", "Wide", "Vibrato"});
        for (size_t i = versionThirteenPedals; i < versionFourteenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        add(expressionPedal, "position", "Treadle", 0, 100, 0, "%");
        addChoice(expressionPedal, "interval", "Heel to toe", {"-24 st", "-12 st", "-7 st", "+7 st", "+12 st", "+24 st"}, 4);
        add(expressionPedal, "mix", "Mix", 0, 100, 100, "%");
        output(octaveFuzzPedal, -6);
        add(octaveFuzzPedal, "tone", "Tone", 0, 100, 55, "%");
        add(octaveFuzzPedal, "mids", "Mids", -12, 12, 0, "dB");
        add(octaveFuzzPedal, "gain", "Gain", 0, 39, 23, "dB");
        pedals[octaveFuzzPedal].knobs.push_back(parameter<juce::AudioParameterBool>(
            id(octaveFuzzPedal, "octave"), tr("Octave up"), false));
        const auto resonant = static_cast<size_t>(PedalType::resonantDistortion);
        add(resonant, "drive", "Drive", 0, 42, 21, "dB");
        add(resonant, "resonance", "Resonance", 0, 100, 40, "%");
        add(resonant, "filter", "Filter", 0, 100, 35, "%");
        output(resonant, -6);
        const auto compactReverb = static_cast<size_t>(PedalType::compactReverb);
        add(compactReverb, "level", "Reverb level", 0, 100, 36, "%");
        addChoice(compactReverb, "mode", "Mode", {"Spring", "Hall", "Flanged"});
        versionFourteenParameterCount = getParameters().size();
        addVersionFifteen();
    }

    ~GuitarPedalboard() override { cancelPendingUpdate(); }

    static juce::PluginDescription description()
    {
        juce::PluginDescription result;
        result.name = "Guitar Pedalboard";
        result.descriptiveName = tr("Guitar Pedalboard");
        result.fileOrIdentifier = identifier;
        result.uniqueId = 100;
        result.manufacturerName = result.pluginFormatName = "uDAW";
        result.category = tr("Built-in");
        result.numInputChannels = result.numOutputChannels = 2;
        return result;
    }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(); }
    const juce::String getName() const override { return tr("Guitar Pedalboard"); }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto input = layout.getMainInputChannelSet();
        return (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo()) &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double sampleRate, int) override
    {
        pitchRate.store(sampleRate, std::memory_order_relaxed);
        for (size_t i = 0; i < voices.size(); ++i)
            voices[i].prepare(sampleRate, i < pedalCount ? static_cast<int>(i) : -1, measuredDriveVoicings);
        for (const auto quality : {PitchQuality::normal, PitchQuality::compact, PitchQuality::dense})
            pitchLatencies[static_cast<size_t>(quality)].store(voices[polyPitchPedal].pitchLatency(quality), std::memory_order_relaxed);
        fineLatency.store(voices[static_cast<size_t>(PedalType::blues)].fineLatency(), std::memory_order_relaxed);
        {
            const std::scoped_lock guard(looperPreparation);
            if (looperAllocated || hasLooper(layout())) allocateLooper(sampleRate);
            prepared = true;
        }
        for (auto& aligner : branchAlignment) aligner.prepare();
        for (auto& gain : branchGains) gain.reset(sampleRate, 0.006);
        updateLatency(layout());
        reset();
    }

    void releaseResources() override
    {
        const std::scoped_lock guard(looperPreparation);
        prepared = false;
    }
    void reset() override
    {
        for (auto& voice : voices) voice.reset();
        for (auto& trail : trails) trail.alive = false;
        crossover.reset();
        looper.halt();
        sounding.fill(false);
        feedbackPress.store(0, std::memory_order_relaxed);
        midiFeedback.store(false, std::memory_order_relaxed);
        for (auto& aligner : branchAlignment) aligner.reset();
        gainsReady = false;
        clearPitch.store(true, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        processBoard(audio, false, &midi);
    }

    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        midiFeedback.store(false, std::memory_order_relaxed);
        processBoard(audio, true);
    }

    bool enabled(size_t pedal) const { return pedals[pedal].on->get(); }

    void setFeedbackPressed(const Slot& slot, bool pressed)
    {
        if (pressed) feedbackPress.store(slot.generation, std::memory_order_relaxed);
        else
        {
            auto expected = slot.generation;
            feedbackPress.compare_exchange_strong(expected, 0, std::memory_order_relaxed);
        }
    }

    bool feedbackPressed(const Slot& slot) const
    {
        return feedbackPress.load(std::memory_order_relaxed) == slot.generation ||
               midiFeedback.load(std::memory_order_relaxed);
    }

    Board layout() const
    {
        const juce::SpinLock::ScopedLockType guard(boardMutex);
        return board;
    }

    Chain chain() const
    {
        Chain result;
        const auto current = layout();
        std::transform(current.begin(), current.begin() + slotCount, result.begin(), [](const Slot& slot) { return slot.type; });
        return result;
    }

    bool setPedal(size_t slot, int type)
    {
        if (slot >= boardCellCount || type < emptySlot || type >= static_cast<int>(pedalCount)) return false;
        auto requested = layout();
        if (isSinglePedal(type))
            for (size_t i = 0; i < boardCellCount; ++i)
                if (requested[i].type == type) return i == slot || movePedal(i, slot);
        const auto removesSplit = requested[slot].type == static_cast<int>(splitPedal);
        if (removesSplit &&
            !foldBranches(requested, routing(requested), slot + (type == emptySlot ? 0 : 1))) return false;
        if (type == emptySlot)
        {
            // Folding may already have filled the position of the old Split pedal.
            if (requested[slot].type == static_cast<int>(splitPedal) || !removesSplit)
                requested[slot] = {};
        }
        else
        {
            requested[slot] = {type, emptySlot, 0};
            return validRouting(requested) && publishNewPedal(requested, slot);
        }
        if (!validRouting(requested)) return false;
        publish(requested);
        return true;
    }

    bool movePedal(size_t from, size_t to)
    {
        if (from >= boardCellCount || to >= boardCellCount) return false;
        auto requested = layout();
        if (requested[from].type < 0) return false;
        std::swap(requested[from], requested[to]);
        if (!validRouting(requested)) return false;
        publish(requested);
        return true;
    }

    bool insertPedal(size_t slot, int type)
    {
        if (slot >= boardCellCount || !juce::isPositiveAndBelow(type, static_cast<int>(pedalCount))) return false;
        auto requested = layout();
        if (isSinglePedal(type))
            for (size_t i = 0; i < boardCellCount; ++i)
                if (requested[i].type == type) return insertMovedPedal(requested, i, slot);
        return shiftForInsertion(requested, slot, {type, emptySlot, 0}) && publishNewPedal(requested, slot);
    }

    bool insertMovedPedal(size_t from, size_t to)
    {
        return insertMovedPedal(layout(), from, to);
    }

    const Pedal& controls(const Slot& slot) const
    {
        const auto index = static_cast<size_t>(slot.bank);
        return index < pedalCount ? pedals[index] : copies[index - pedalCount];
    }

    float value(const Slot& slot, size_t knob) const
    {
        const auto* prototype = pedals[static_cast<size_t>(slot.type)].knobs[knob];
        return prototype->convertFrom0to1(controls(slot).knobs[knob]->getValue());
    }

    static PedalboardTiming timing(const Slot& slot)
    {
        return slot.type < 0 ? PedalboardTiming{} : PedalboardTiming::of(static_cast<PedalType>(slot.type));
    }

    bool fineDrives() const { return oversampleDrives.load(std::memory_order_relaxed); }
    void setFineDrives(bool enabled)
    {
        if (oversampleDrives.exchange(enabled, std::memory_order_relaxed) == enabled) return;
        updateLatency(layout());
        settingsChanged();
    }

    bool hasTrails() const { return keepTrails.load(std::memory_order_relaxed); }
    void setTrails(bool enabled)
    {
        if (keepTrails.exchange(enabled, std::memory_order_relaxed) != enabled) settingsChanged();
    }

    int scene() const { return activeScene.load(std::memory_order_relaxed); }
    void selectScene(int requested)
    {
        if (!juce::isPositiveAndBelow(requested, sceneCount)) return;
        {
            // Apply it here as well because a stopped host may not call the processor.
            const juce::ScopedLock lock(getCallbackLock());
            scenePosition->setValueNotifyingHost(scenePosition->convertTo0to1(static_cast<float>(requested)));
            if (switchScene(requested)) sceneSwitched = true;
        }
        handleUpdateNowIfNeeded();
    }

    void tapTempo()
    {
        if (const auto bpm = panelTap.tap(juce::Time::getMillisecondCounterHiRes() * 0.001); bpm > 0)
        {
            tempo->setValueNotifyingHost(tempo->convertTo0to1(static_cast<float>(bpm)));
            tempoSource->setValueNotifyingHost(1);
        }
    }

    double projectTempo() const { return lastHostTempo.load(std::memory_order_relaxed); }

    Expressions expressions() const
    {
        const juce::SpinLock::ScopedLockType guard(boardMutex);
        return assignments;
    }

    bool setExpression(const Slot& slot, size_t knob, std::optional<std::pair<float, float>> range)
    {
        {
            const juce::SpinLock::ScopedLockType guard(boardMutex);
            auto entry = std::find_if(assignments.begin(), assignments.end(), [&](const Expression& item) {
                return item.bank == slot.bank && item.knob == static_cast<int>(knob);
            });
            if (entry == assignments.end() && range)
                entry = std::find_if(assignments.begin(), assignments.end(), [](const Expression& item) { return item.bank < 0; });
            if (entry == assignments.end()) return false;
            *entry = range ? Expression{slot.bank, static_cast<int>(knob), range->first, range->second} : Expression{};
        }
        settingsChanged();
        return true;
    }

    // The last MIDI position wins until the panel slider or its automation moves.
    float expressionPosition() const
    {
        const auto external = remoteExpression.load(std::memory_order_relaxed);
        return external >= 0 ? external : expressionControl->get() * 0.01f;
    }

    juce::AudioParameterFloat *tempo = nullptr, *expressionControl = nullptr;
    juce::AudioParameterChoice *tempoSource = nullptr, *scenePosition = nullptr;

    PitchTuner::Snapshot snapshot() const
    {
        const juce::SpinLock::ScopedLockType guard(pitchMutex);
        return clearPitch.load(std::memory_order_relaxed) ? PitchTuner::Snapshot{} :
            pitch.snapshot(pitchRate.load(std::memory_order_relaxed));
    }

    float tapeHeadLevel(const Slot& slot, size_t head) const
    {
        return juce::isPositiveAndBelow(slot.bank, static_cast<int>(voices.size()))
            ? voices[static_cast<size_t>(slot.bank)].tapeHeadLevel(head) : 0.0f;
    }

    float trailLevel(const Slot& slot) const
    {
        return juce::isPositiveAndBelow(slot.bank, static_cast<int>(voices.size()))
            ? voices[static_cast<size_t>(slot.bank)].trailLevel() : 0.0f;
    }

    float treadlePosition(const Slot& slot) const { return voices[static_cast<size_t>(slot.bank)].treadlePosition(); }
    float echoInputLevel(const Slot& slot) const { return voices[static_cast<size_t>(slot.bank)].echoInputLevel(); }

    double getTailLengthSeconds() const override
    {
        double tail = 0;
        const auto current = layout();
        const auto route = routing(current);
        const auto quality = pitchQuality(pathPitchCounts(current, route).total());
        const auto value = [this, bpm = lastTempo.load(std::memory_order_relaxed)](const Slot& slot, size_t knob) {
            return timedValue(slot, knob, this->value(slot, knob), bpm);
        };
        for (const auto& slot : current)
        {
            if (slot.type < 0 || !controls(slot).on->get()) continue;
            if (slot.type == 5 && value(slot, 0) > 0)
                tail += value(slot, 2) / 1000.0 * (1 + std::log(0.001) / std::log(std::clamp(value(slot, 1) / 100.0, 0.001, 0.90)));
            if (slot.type == static_cast<int>(PedalType::signalDelay) && value(slot, 0) > 0)
            {
                const auto feedback = value(slot, 1) * (value(slot, 3) == 3.f ? .0034 : .01);
                tail += value(slot, 2) * .001 * (1 + std::log(0.001) / std::log(std::max(0.001, feedback)));
            }
            if (slot.type == 6 && value(slot, 0) > 0) tail += 3.0 + value(slot, 2) * 0.05;
            if (slot.type == static_cast<int>(PedalType::glimmerReverb) && value(slot, 0) > 0)
                tail += 5.5 + value(slot, 3) * .001;
            if (slot.type == static_cast<int>(PedalType::compactReverb) && value(slot, 0) > 0) tail += 5.5;
            if (slot.type == static_cast<int>(PedalType::breakwaterReverb) && value(slot, 0) > 0)
                tail += 5.5 + value(slot, 2) * 0.001;
            if (slot.type == static_cast<int>(PedalType::blueRelay) && value(slot, 0) > 0)
                tail += value(slot, 1) * 0.001 * (1 + std::log(0.001) / std::log(std::max(0.001, value(slot, 3) * 0.01))) +
                        (value(slot, 2) > 0 ? 4.0 : 0.0);
            if (slot.type == static_cast<int>(PedalType::amberSustain)) tail += 0.25;
            if (slot.type == static_cast<int>(PedalType::cabinetSpin) && value(slot, 1) > 0) tail += 0.007;
            if (slot.type == static_cast<int>(PedalType::squarefoldSynth)) tail += 0.25;
            const auto tape = slot.type == static_cast<int>(PedalType::tapeHeads);
            const auto spring = tape && value(slot, 5) > 0;
            if ((tape || slot.type == static_cast<int>(PedalType::bucketEcho)) && (value(slot, 0) > 0 || spring))
            {
                const auto delay = value(slot, 2) * 0.001;
                const auto longest = tape ? PedalboardClassics::headSpacing.back() : 1.0;
                tail += delay * longest *
                    (1 + std::log(0.001) / std::log(std::clamp(value(slot, 1) * 0.01, 0.001, 0.95)));
                if (spring) tail += delay + 0.075;
            }
            if (slot.type == static_cast<int>(PedalType::pitchEcho) && value(slot, 0) > 0)
                tail += (0.048 + value(slot, 3) * 0.001) * (1 + std::log(0.001) / std::log(std::clamp(value(slot, 2) * 0.01, 0.001, 0.95)));
            if (slot.type == 15 && value(slot, 1) > 0) tail += 0.05;
            if (slot.type == static_cast<int>(PedalType::touchEcho) && value(slot, 0) > 0) tail += 12;
            if (slot.type == static_cast<int>(PedalType::dualDigital) && value(slot, 0) > 0) tail += 12;
            if (slot.type == static_cast<int>(PedalType::warpDelay) && value(slot, 0) > 0) tail += 20;
            if (slot.type == static_cast<int>(PedalType::glitchDelay) && value(slot, 0) > 0)
                tail += value(slot, 1) * value(slot, 2) * 0.001;
            if (slot.type == static_cast<int>(PedalType::dimension)) tail += 0.030;
            if (slot.type == static_cast<int>(PedalType::bassChorus) && value(slot, 0) > 0)
                tail += 0.022 + value(slot, 2) * 0.000045;
            if (slot.type == static_cast<int>(PedalType::octaveOrgan) || slot.type == static_cast<int>(PedalType::dualPitch) ||
                slot.type == static_cast<int>(expressionPedal) ||
                (latencyPitch(slot.type) && (harmonyPedal(slot.type) ? value(slot, 0) > 0 :
                value(slot, 1) > 0 || (slot.type == static_cast<int>(octavePedal) && value(slot, 2) > 0))))
                tail += pitchLatency(quality) / pitchRate.load(std::memory_order_relaxed);
            if (slot.type == static_cast<int>(holdPedal) && value(slot, 0) > 0) tail += value(slot, 1) * 0.001;
            if (slot.type == static_cast<int>(PedalType::stereoDetune) && value(slot, 1) > 0)
                tail += (value(slot, 2) + 32) * 0.001;
        }
        return std::min(30.0, tail);
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(stateVersion);
        for (const auto* parameter : getParameters()) stream.writeFloat(parameter->getValue());
        for (const auto& slot : layout())
        {
            stream.writeInt(slot.type);
            stream.writeInt(slot.bank);
        }
        stream.writeInt((fineDrives() ? 1 : 0) | (hasTrails() ? 2 : 0));
        for (const auto& entry : expressions())
        {
            stream.writeInt(entry.bank);
            stream.writeInt(entry.knob);
            stream.writeFloat(entry.heel);
            stream.writeFloat(entry.toe);
        }
        const juce::SpinLock::ScopedLockType guard(sceneMutex);
        stream.writeInt(scene());
        int stored = 0;
        for (size_t i = 0; i < scenes.size(); ++i)
            if (sceneStored[i]) stored |= 1 << i;
        stream.writeInt(stored);
        for (size_t i = 0; i < scenes.size(); ++i)
            if (sceneStored[i])
                for (const auto setting : scenes[i]) stream.writeFloat(setting);
    }

    void setStateInformation(const void* data, int size) override
    {
        const juce::ScopedLock lock(getCallbackLock());
        restoreState(data, size, false);
    }

    enum class PatchLoad { apply, preview, revert, history };

    juce::MemoryBlock capturePatch()
    {
        const juce::ScopedLock lock(getCallbackLock());
        juce::MemoryBlock snapshot;
        getStateInformation(snapshot);
        return snapshot;
    }

    bool restoreHistoryState(const juce::MemoryBlock& state)
    {
        const juce::ScopedLock lock(getCallbackLock());
        return restoreState(state.getData(), static_cast<int>(state.getSize()), true, PatchLoad::history);
    }

    bool isLooperTransportParameter(int index) const { return index == looperTransportIndex; }

    bool finishPatchPreview(const juce::MemoryBlock& original, bool usePatch)
    {
        const juce::ScopedLock lock(getCallbackLock());
        if (!patchPreviewing.exchange(false)) return false;
        if (usePatch)
        {
            looper.clear();
            return true;
        }
        return restoreState(original.getData(), static_cast<int>(original.getSize()), true, PatchLoad::revert);
    }

    bool loadFactoryPatch(size_t styleIndex, size_t patchIndex, PatchLoad mode = PatchLoad::apply)
    {
        if (styleIndex >= pedalboardFactoryStyles.size()) return false;
        const auto& style = pedalboardFactoryStyles[styleIndex];
        if (patchIndex >= style.patches.size()) return false;
        const auto& patch = style.patches[patchIndex];
        Board next {};
        std::array<bool, pedalCount> used {};
        for (size_t i = 0; i < patch.pedals.size(); ++i)
        {
            const auto& entry = patch.pedals[i];
            if (entry.count < 0) break;
            const auto type = static_cast<size_t>(entry.type);
            if (type >= pedalCount || used[type] || static_cast<size_t>(entry.count) > pedals[type].knobs.size())
                return false;
            used[type] = true;
            next[i] = {static_cast<int>(type), static_cast<int>(type), 0};
        }
        const juce::ScopedLock lock(getCallbackLock());
        preparePatchLoad(mode);
        for (auto* parameter : getParameters())
            if (parameter->getValue() != parameter->getDefaultValue())
                parameter->setValueNotifyingHost(parameter->getDefaultValue());
        for (size_t i = 0; i < patch.pedals.size() && next[i].type >= 0; ++i)
        {
            auto& slot = next[i];
            slot.generation = ++nextGeneration;
            const auto& entry = patch.pedals[i];
            auto& knobs = pedals[static_cast<size_t>(slot.type)];
            knobs.on->setValueNotifyingHost(1.0f);
            for (int k = 0; k < entry.count; ++k)
            {
                const auto index = static_cast<size_t>(k);
                auto& parameter = *knobs.knobs[index];
                parameter.setValueNotifyingHost(parameter.convertTo0to1(entry.settings[index]));
            }
        }
        {
            const juce::SpinLock::ScopedLockType guard(sceneMutex);
            sceneStored = {};
            activeScene.store(0, std::memory_order_relaxed);
        }
        {
            const juce::SpinLock::ScopedLockType guard(boardMutex);
            assignments = {};
        }
        publish(next);
        return true;
    }

    juce::String savePatch(const juce::File& file)
    {
        if (!file.hasFileExtension(patchExtension))
            return "Use the .udawpedalboard extension for pedalboard patches.";
        juce::MemoryBlock state;
        {
            const juce::ScopedLock lock(getCallbackLock());
            getStateInformation(state);
        }
        const juce::TemporaryFile temporary(file);
        auto stream = temporary.getFile().createOutputStream();
        if (!stream || !stream->writeString(patchTag) || !stream->writeInt(1) || !stream->write(state.getData(), state.getSize()))
            return "Could not save the pedalboard patch.";
        stream->flush();
        if (stream->getStatus().failed()) return "Could not save the pedalboard patch.";
        stream.reset();
        return temporary.overwriteTargetFileWithTemporary() ? juce::String{} : "Could not save the pedalboard patch.";
    }

    juce::String openPatch(const juce::File& file, PatchLoad mode = PatchLoad::apply)
    {
        if (!file.hasFileExtension(patchExtension))
            return "Use the .udawpedalboard extension for pedalboard patches.";
        const auto stream = file.createInputStream();
        if (!stream || stream->getTotalLength() > maxPatchBytes)
            return "Could not open the pedalboard patch.";
        if (stream->readString() != patchTag || stream->readInt() != 1)
            return "This pedalboard patch is invalid or uses an unsupported version.";
        juce::MemoryBlock state;
        const auto expected = stream->getNumBytesRemaining();
        if (expected <= 0 || stream->readIntoMemoryBlock(state, maxPatchBytes) != static_cast<size_t>(expected))
            return "Could not open the pedalboard patch.";
        const juce::ScopedLock lock(getCallbackLock());
        return restoreState(state.getData(), static_cast<int>(state.getSize()), true, mode) ? juce::String{}
            : "This pedalboard patch is invalid or uses an unsupported version.";
    }

    static constexpr auto patchExtension = ".udawpedalboard";
    PedalboardPatchScanner& patchScanner() { return savedPatchScanner; }
    PedalboardPatchBrowser::ViewState& patchBrowserState() { return browserState; }
    std::array<Pedal, pedalCount> pedals;

private:
    PedalboardPatchScanner savedPatchScanner;
    PedalboardPatchBrowser::ViewState browserState;
    static constexpr auto patchTag = "uDAW Pedalboard Patch";
    static constexpr int maxPatchBytes = 64 * 1024;

    void preparePatchLoad(PatchLoad mode)
    {
        if (mode == PatchLoad::preview) patchPreviewing.store(true);
        else if (mode == PatchLoad::apply) looper.clear();
    }

    bool restoreState(const void* data, int size, bool strict, PatchLoad mode = PatchLoad::apply)
    {
        const auto& parameters = getParameters();
        if (size < static_cast<int>(sizeof(int))) return false;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        const auto version = stream.readInt();
        const auto count = version == 1 ? legacyParameterCount : version == 2 ? originalParameterCount :
                           version == 3 ? versionThreeParameterCount : version == 4 ? versionFourParameterCount :
                           version == 5 ? versionFiveParameterCount : version == 6 ? versionSixParameterCount :
                           version == 7 ? versionSevenParameterCount : version == 8 ? versionEightParameterCount :
                           version == 9 ? versionNineParameterCount : version == 10 ? versionTenParameterCount :
                           version == 11 ? versionElevenParameterCount : version == 12 ? versionTwelveParameterCount :
                           version == 13 ? versionThirteenParameterCount :
                           version == 14 ? versionFourteenParameterCount : version == 15 ? versionFifteenParameterCount :
                           version == 16 ? versionSixteenParameterCount : version == 17 ? versionSeventeenParameterCount :
                           version == 18 ? versionEighteenParameterCount :
                           version == 19 ? versionNineteenParameterCount :
                           version == 20 ? versionTwentyParameterCount :
                           version == 21 ? versionTwentyOneParameterCount :
                           version == 22 ? versionTwentyTwoParameterCount :
                           version == 23 ? versionTwentyThreeParameterCount :
                           version == 24 ? versionTwentyFourParameterCount :
                           version == 25 ? versionTwentyFiveParameterCount : parameters.size();
        const auto cells = version >= 13 ? boardCellCount : version >= 7 ? 2 * legacySlotCount : legacySlotCount;
        const auto orderBytes = version == 2 ? static_cast<int>(sizeof(int64_t)) : version >= 3 ? static_cast<int>(cells * 2 * sizeof(int)) : 0;
        const auto boardBytes = static_cast<int>((count + 1) * sizeof(float)) + orderBytes;
        if (version < 1 || version > stateVersion || (version < 15 ? size != boardBytes : size < boardBytes)) return false;
        Performance performance;
        performance.scenes.fill(std::vector<float>(static_cast<size_t>(parameters.size())));
        if (version >= 15)
        {
            stream.setPosition(boardBytes);
            if (!readPerformance(stream, performance, count, version)) return false;
        }
        stream.setPosition(static_cast<int64_t>(count + 1) * sizeof(float));
        auto restored = defaultBoard();
        if (version > 1)
        {
            restored = {};
            const auto packed = version == 2 ? static_cast<uint64_t>(stream.readInt64()) : 0;
            const auto savedTypes = savedPedalCount(version);
            const auto savedCopies = static_cast<int>(version >= 13 ? copyCount : version >= 7 ? legacyCopyCount : legacySlotCount);
            std::array<bool, bankCount> inUse {};
            for (size_t i = 0; i < cells; ++i)
            {
                const auto type = version == 2 ? static_cast<int>((packed >> (5 * i)) & 31) - 1 : stream.readInt();
                auto bank = version == 2 ? type : stream.readInt();
                if (type == emptySlot && bank == emptySlot) continue;
                if (!juce::isPositiveAndBelow(type, savedTypes) || !juce::isPositiveAndBelow(bank, savedTypes + savedCopies))
                {
                    if (strict) return false;
                    continue;
                }
                // Older boards used smaller bank numbers for the same set of copy parameters.
                if (bank >= savedTypes) bank += static_cast<int>(pedalCount) - savedTypes;
                if ((bank < static_cast<int>(pedalCount) && bank != type) || (isSinglePedal(type) && bank != type) ||
                    inUse[static_cast<size_t>(bank)])
                {
                    if (strict) return false;
                    continue;
                }
                inUse[static_cast<size_t>(bank)] = true;
                const auto destination = version < 13 && i >= legacySlotCount ? slotCount + i - legacySlotCount : i;
                restored[destination] = {type, bank, 0};
            }
        }
        if (!validRouting(restored)) return false;
        if (strict)
        {
            stream.setPosition(sizeof(int));
            for (int i = 0; i < count; ++i)
            {
                const auto setting = stream.readFloat();
                if (!std::isfinite(setting) || setting < 0 || setting > 1) return false;
            }
        }
        preparePatchLoad(mode);
        for (auto& slot : restored)
            if (slot.type >= 0) slot.generation = ++nextGeneration;
        stream.setPosition(sizeof(int));
        for (int i = 0; i < parameters.size(); ++i)
        {
            auto* parameter = parameters[i];
            const auto setting = i < count ? stream.readFloat() : parameter->getDefaultValue();
            if (mode == PatchLoad::history && isLooperTransportParameter(i)) continue;
            if (std::isfinite(setting)) parameter->setValueNotifyingHost(std::clamp(setting, 0.0f, 1.0f));
        }
        if (version < 18)
            for (const auto& slot : restored)
            {
                if (slot.bank < static_cast<int>(pedalCount)) continue;
                if (slot.type != static_cast<int>(PedalType::wah) && !(version < 16 && slot.type == static_cast<int>(PedalType::phaser))) continue;
                auto* sweep = controls(slot).knobs[5];
                sweep->setValueNotifyingHost(0);
                for (auto& scene : performance.scenes) scene[static_cast<size_t>(sweep->getParameterIndex())] = 0;
            }
        if (version <= 13)
            for (const auto& slot : restored)
            {
                if (slot.bank < static_cast<int>(pedalCount)) continue;
                if (slot.type == static_cast<int>(PedalType::chorus) || slot.type == static_cast<int>(PedalType::bucketEcho))
                {
                    const auto& knobs = pedals[static_cast<size_t>(slot.type)].knobs;
                    controls(slot).knobs[knobs.size() - 1]->setValueNotifyingHost(knobs.back()->getDefaultValue());
                }
            }
        if (mode == PatchLoad::apply || mode == PatchLoad::preview) pedals[looperPedal].knobs[2]->setValueNotifyingHost(0);
        remoteExpression.store(-1, std::memory_order_relaxed);
        midiFeedback.store(false, std::memory_order_relaxed);
        oversampleDrives.store(performance.fine, std::memory_order_relaxed);
        keepTrails.store(performance.trails, std::memory_order_relaxed);
        {
            const juce::SpinLock::ScopedLockType guard(sceneMutex);
            activeScene.store(performance.scene, std::memory_order_relaxed);
            sceneStored = performance.stored;
            scenes.swap(performance.scenes);
        }
        {
            const juce::SpinLock::ScopedLockType guard(boardMutex);
            assignments = performance.assignments;
        }
        publish(restored);
        updateLatency(restored);
        return true;
    }

    struct RenderState;
    using Scenes = std::array<std::vector<float>, sceneCount>;
    struct Performance
    {
        // Boards saved before version 15 keep their original drive sound and bypass behaviour.
        bool fine = false, trails = false;
        Expressions assignments {};
        int scene = 0;
        std::array<bool, sceneCount> stored {};
        Scenes scenes;
    };

    bool readPerformance(juce::MemoryInputStream& stream, Performance& result, int savedCount, int version) const
    {
        if (stream.getNumBytesRemaining() < static_cast<int64_t>(sizeof(int) * (3 + 4 * expressionCount))) return false;
        const auto flags = stream.readInt();
        result.fine = (flags & 1) != 0;
        result.trails = (flags & 2) != 0;
        for (auto& entry : result.assignments)
        {
            entry.bank = stream.readInt();
            entry.knob = stream.readInt();
            entry.heel = stream.readFloat();
            entry.toe = stream.readFloat();
            if (entry.bank == emptySlot) continue;
            const auto savedTypes = savedPedalCount(version);
            if (!juce::isPositiveAndBelow(entry.bank, savedTypes + static_cast<int>(copyCount))) return false;
            if (entry.bank >= savedTypes) entry.bank += static_cast<int>(pedalCount) - savedTypes;
            if (!juce::isPositiveAndBelow(entry.bank, static_cast<int>(bankCount)) || !(entry.heel >= 0 && entry.heel <= 1) ||
                !(entry.toe >= 0 && entry.toe <= 1)) return false;
            const auto bank = static_cast<size_t>(entry.bank);
            const auto& controls = bank < pedalCount ? pedals[bank] : copies[bank - pedalCount];
            if (!juce::isPositiveAndBelow(entry.knob, static_cast<int>(controls.knobs.size()))) return false;
        }
        result.scene = stream.readInt();
        const auto stored = stream.readInt();
        if (!juce::isPositiveAndBelow(result.scene, sceneCount) || stored < 0 || stored >= 1 << sceneCount) return false;
        for (size_t i = 0; i < result.scenes.size(); ++i)
        {
            result.stored[i] = (stored & (1 << i)) != 0;
            if (!result.stored[i]) continue;
            if (stream.getNumBytesRemaining() < static_cast<int64_t>(savedCount) * sizeof(float)) return false;
            for (size_t k = 0; k < result.scenes[i].size(); ++k)
            {
                auto& setting = result.scenes[i][k];
                setting = k < static_cast<size_t>(savedCount) ? stream.readFloat() : getParameters()[static_cast<int>(k)]->getDefaultValue();
                if (!(setting >= 0 && setting <= 1)) return false;
            }
        }
        return stream.isExhausted();
    }

    void addVersionFifteen()
    {
        for (size_t i = versionFourteenPedals; i < versionFifteenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        constexpr auto eq = static_cast<size_t>(PedalType::parametricEq), ring = static_cast<size_t>(PedalType::ringMod),
                       crusher = static_cast<size_t>(PedalType::loFi), harmony = static_cast<size_t>(PedalType::scaleHarmony);
        add(eq, "level", "Level", -24, 12, 0, "dB");
        add(eq, "low", "Low", -15, 15, 0, "dB");
        add(eq, "mid", "Mid", -15, 15, 0, "dB");
        add(eq, "frequency", "Mid frequency", 120, 6000, 800, "Hz", 1);
        add(eq, "q", "Mid Q", 0.4f, 6, 1, "");
        add(eq, "high", "High", -15, 15, 0, "dB");
        add(ring, "mix", "Mix", 0, 100, 50, "%");
        add(ring, "frequency", "Frequency", 10, 2000, 220, "Hz", 1);
        add(ring, "rate", "Rate", 0.05f, 8, 0.4f, "Hz", 0.01f);
        add(ring, "depth", "Depth", 0, 100, 0, "%");
        add(ring, "tone", "Tone", 0, 100, 60, "%");
        add(ring, "level", "Level", -24, 9, 0, "dB");
        add(crusher, "mix", "Mix", 0, 100, 100, "%");
        add(crusher, "bits", "Bits", 3, 16, 8, "", 1);
        add(crusher, "rate", "Sample rate", 800, 24000, 9000, "Hz", 1);
        add(crusher, "tone", "Tone", 0, 100, 55, "%");
        add(crusher, "noise", "Noise", 0, 100, 10, "%");
        add(crusher, "level", "Level", -24, 9, -2, "dB");
        add(looperPedal, "level", "Loop level", 0, 100, 90, "%");
        add(looperPedal, "retain", "Overdub keep", 0, 100, 100, "%");
        addChoice(looperPedal, "transport", "Looper", {"Stop", "Record", "Play", "Overdub"});
        add(harmony, "mix", "Harmony mix", 0, 100, 48, "%");
        add(harmony, "level", "Level", -24, 9, 0, "dB");
        addChoice(harmony, "key", "Key", {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"});
        addChoice(harmony, "scale", "Scale", {"Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harmonic minor", "Melodic minor"});
        addChoice(harmony, "interval", "Interval", {"Octave down", "Sixth down", "Fifth down", "Fourth down", "Third down",
                                                    "Third up", "Fourth up", "Fifth up", "Sixth up", "Octave up"}, 5);
        addChoice(splitPedal, "bands", "Split bands", {"Full range", "Crossover"});
        add(splitPedal, "crossover", "Crossover", 80, 2000, 250, "Hz", 1);
        add(mixPedal, "a-pan", "Pan A", -100, 100, 0, "", 1);
        add(mixPedal, "b-pan", "Pan B", -100, 100, 0, "", 1);
        addChoice(mixPedal, "a-polarity", "Polarity A", {"Normal", "Inverted"});
        addChoice(mixPedal, "b-polarity", "Polarity B", {"Normal", "Inverted"});

        juce::StringArray divisions;
        for (const auto* name : PedalboardTiming::names) divisions.add(tr(name));
        const auto addSync = [&](size_t i) {
            if (PedalboardTiming::of(static_cast<PedalType>(i)).knob >= 0)
                pedals[i].sync = parameter<juce::AudioParameterChoice>(id(i, "sync"), tr(names[i]) + " " + tr("Tempo sync"), divisions, 0);
        };
        for (size_t i = 0; i < versionTwentyTwoPedals; ++i) addSync(i);
        for (size_t i = 0; i < copies.size(); ++i)
        {
            const auto number = juce::String(static_cast<int>(i + 1));
            copies[i].sync = parameter<juce::AudioParameterChoice>(juce::ParameterID{"copy-" + number + "-sync", 1},
                trf("Pedal copy {0}", {number}) + " " + tr("Tempo sync"), divisions, 0);
        }
        sceneParameterCount = getParameters().size();
        const auto boardId = [](const char* name) { return juce::ParameterID{juce::String("board-") + name, 1}; };
        tempoSource = parameter<juce::AudioParameterChoice>(boardId("tempo-source"), tr("Tempo source"),
                                                            juce::StringArray{tr("Project tempo"), tr("Tap tempo")}, 0);
        tempo = parameter<juce::AudioParameterFloat>(boardId("tempo"), tr("Tap tempo"), juce::NormalisableRange<float>{30, 300, 0.1f}, 120.0f,
                                                     juce::AudioParameterFloatAttributes{}.withLabel("BPM"));
        expressionControl = parameter<juce::AudioParameterFloat>(boardId("expression"), tr("Expression"),
            juce::NormalisableRange<float>{0, 100, 0.1f}, 0.0f, juce::AudioParameterFloatAttributes{}.withLabel("%"));
        juce::StringArray numbers;
        for (int i = 1; i <= sceneCount; ++i) numbers.add(juce::String(i));
        scenePosition = parameter<juce::AudioParameterChoice>(boardId("scene"), tr("Scene"), numbers, 0);
        versionFifteenParameterCount = getParameters().size();
        addVersionSixteen();
        versionSixteenParameterCount = getParameters().size();
        addVersionSeventeen();
        versionSeventeenParameterCount = getParameters().size();
        addVersionEighteen();
        versionEighteenParameterCount = getParameters().size();
        addVersionNineteen();
        versionNineteenParameterCount = getParameters().size();
        addVersionTwenty();
        versionTwentyParameterCount = getParameters().size();
        addVersionTwentyOne();
        versionTwentyOneParameterCount = getParameters().size();
        addVersionTwentyTwo();
        versionTwentyTwoParameterCount = getParameters().size();
        addVersionTwentyThree();
        for (size_t i = versionTwentyTwoPedals; i < versionTwentyThreePedals; ++i) addSync(i);
        versionTwentyThreeParameterCount = getParameters().size();
        addVersionTwentyFour();
        versionTwentyFourParameterCount = getParameters().size();
        addVersionTwentyFive();
        versionTwentyFiveParameterCount = getParameters().size();
        addVersionTwentySix();
        const auto total = static_cast<size_t>(getParameters().size());
        scenes.fill(std::vector<float>(total));
        changedParameters = std::vector<std::atomic<bool>>(total);
        looperTransportIndex = pedals[looperPedal].knobs[2]->getParameterIndex();
    }

    void addVersionSixteen()
    {
        for (size_t i = versionFifteenPedals; i < versionSixteenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto echo = static_cast<size_t>(PedalType::pitchEcho), fuzz = static_cast<size_t>(PedalType::biasFuzz);
        const auto organ = static_cast<size_t>(PedalType::octaveOrgan);
        add(echo, "mix", "Mix", 0, 100, 45, "%");
        add(echo, "shift", "Pitch shift", -12, 12, 7, "st", 0.1f);
        add(echo, "regen", "Feedback", 0, 95, 55, "%");
        add(echo, "delay", "Delay time", 15, 650, 150, "ms", 1);
        add(echo, "tone", "Tone", 500, 11000, 6500, "Hz", 1);
        add(fuzz, "drive", "Drive", 0, 42, 24, "dB");
        add(fuzz, "bias", "Bias", -100, 100, 0, "%");
        add(fuzz, "gate", "Gate", 0, 100, 2, "%");
        add(fuzz, "stability", "Stability", 0, 100, 80, "%");
        add(fuzz, "level", "Level", -36, 0, -10, "dB");
        add(organ, "dry", "Dry", 0, 100, 70, "%");
        add(organ, "sub2", "Two octaves below", 0, 100, 25, "%");
        add(organ, "sub1", "Octave below", 0, 100, 40, "%");
        add(organ, "up1", "Octave above", 0, 100, 35, "%");
        add(organ, "up2", "Two octaves above", 0, 100, 20, "%");
        add(organ, "attack", "Attack", 0, 450, 0, "ms", 1);
        addChoice(looperPedal, "playback", "Playback", {"Forward", "Reverse", "Half speed", "Reverse half speed"});
        addChoice(static_cast<size_t>(PedalType::phaser), "sweep", "Sweep", {"Smooth", "Step", "Rise", "Fall"});
    }

    void addVersionSeventeen()
    {
        for (size_t i = versionSixteenPedals; i < versionSeventeenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto eq = static_cast<size_t>(PedalType::graphicEq);
        constexpr std::array bands {"100 Hz", "200 Hz", "400 Hz", "800 Hz", "1.6 kHz", "3.2 kHz", "6.4 kHz"};
        constexpr std::array keys {"100", "200", "400", "800", "1600", "3200", "6400"};
        for (size_t i = 0; i < bands.size(); ++i) add(eq, keys[i], bands[i], -15, 15, 0, "dB");
        add(eq, "level", "Level", -15, 15, 0, "dB");
        for (size_t i = 0; i < copies.size(); ++i)
        {
            const auto number = juce::String(static_cast<int>(i + 1));
            for (int k = 7; k <= 8; ++k)
                copies[i].knobs.push_back(parameter<juce::AudioParameterFloat>(
                    juce::ParameterID{"copy-" + number + "-control-" + juce::String(k), 1},
                    trf("Pedal copy {0}", {number}) + " " + trf("Control {0}", {juce::String(k)}),
                    juce::NormalisableRange<float>{0.0f, 1.0f}, 0.5f));
        }
        const auto chorus = static_cast<size_t>(PedalType::triChorus);
        add(chorus, "rate", "Rate", 0.08f, 5, 0.75f, "Hz", 0.01f);
        add(chorus, "depth", "Depth", 0, 100, 52, "%");
        add(chorus, "width", "Width", 0, 100, 72, "%");
        add(chorus, "mix", "Mix", 0, 100, 45, "%");
        const auto pitch = static_cast<size_t>(PedalType::dualPitch);
        add(pitch, "dry", "Dry", 0, 100, 70, "%");
        add(pitch, "a-pitch", "Pitch A", -24, 24, -12, "st", 1);
        add(pitch, "a-level", "Level A", 0, 100, 45, "%");
        add(pitch, "b-pitch", "Pitch B", -24, 24, 7, "st", 1);
        add(pitch, "b-level", "Level B", 0, 100, 45, "%");
    }

    void addVersionEighteen()
    {
        for (size_t i = versionSeventeenPedals; i < versionEighteenPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);
        const auto fuzz = static_cast<size_t>(PedalType::vintageFuzz), twin = static_cast<size_t>(PedalType::twinDrive);
        const auto spectrum = static_cast<size_t>(PedalType::spectrumDrive), open = static_cast<size_t>(PedalType::openDrive);
        const auto boost = static_cast<size_t>(PedalType::vintageBoost), filter = static_cast<size_t>(PedalType::envelopeFilter);
        const auto comp = static_cast<size_t>(PedalType::fetComp), trem = static_cast<size_t>(PedalType::opticalTrem);
        add(fuzz, "level", "Level", -30, 6, -5, "dB");
        add(fuzz, "fuzz", "Fuzz", 0, 100, 60, "%");
        add(fuzz, "bias", "Bias", -100, 100, 0, "%");
        addChoice(fuzz, "voice", "Voicing", {"Round", "Three-stage", "Gated"});
        add(twin, "level", "Level", -24, 9, -1, "dB");
        add(twin, "a-drive", "Drive A", 0, 30, 12, "dB");
        add(twin, "b-drive", "Drive B", 0, 30, 10, "dB");
        add(twin, "tone", "Tone", 0, 100, 55, "%");
        addChoice(twin, "a-mode", "Channel A", {"Off", "Boost", "Overdrive", "Distortion"}, 2);
        addChoice(twin, "b-mode", "Channel B", {"Off", "Boost", "Overdrive", "Distortion"});
        add(spectrum, "level", "Level", -24, 9, -3, "dB");
        add(spectrum, "drive", "Drive", 0, 36, 16, "dB");
        add(spectrum, "spectrum", "Spectrum", 0, 100, 50, "%");
        addChoice(spectrum, "bass-cut", "Bass cut", {"Off", "On"});
        add(open, "level", "Level", -24, 9, -4, "dB");
        add(open, "drive", "Drive", 0, 36, 18, "dB");
        add(open, "tone", "Tone", 0, 100, 55, "%");
        addChoice(open, "peak", "Peak", {"Low peak", "High peak"});
        add(boost, "level", "Boost", 0, 24, 7, "dB");
        add(boost, "range", "Range", 0, 100, 50, "%");
        addChoice(boost, "voice", "Voicing", {"Treble", "FET preamp", "Full range"});
        add(filter, "sens", "Sensitivity", 0, 100, 62, "%");
        add(filter, "peak", "Peak", 0, 100, 52, "%");
        add(filter, "decay", "Decay", 20, 600, 140, "ms", 1);
        add(filter, "mix", "Mix", 0, 100, 100, "%");
        addChoice(filter, "filter", "Filter", {"Low pass", "Band pass", "High pass"});
        addChoice(filter, "sweep", "Sweep", {"Low up", "Low down", "High up", "High down"});
        add(comp, "input", "Input gain", 0, 36, 12, "dB");
        add(comp, "output", "Output gain", -30, 12, -5, "dB");
        add(comp, "attack", "Attack", 0.05f, 1, 0.35f, "ms", 0.01f);
        add(comp, "release", "Release", 45, 1000, 120, "ms", 1);
        add(comp, "mix", "Mix", 0, 100, 100, "%");
        addChoice(comp, "ratio", "Ratio", {"4:1", "8:1", "12:1", "20:1"});
        add(trem, "rate", "Rate", 0.15f, 12, 4, "Hz", 0.01f);
        add(trem, "depth", "Depth", 0, 100, 65, "%");
        add(trem, "bias", "Bias", 0, 100, 50, "%");
        addChoice(static_cast<size_t>(PedalType::wah), "voice", "Voicing", {"American", "British"});
    }

    void addVersionNineteen()
    {
        const auto pedal = static_cast<size_t>(PedalType::glassforgeDrive);
        pedals[pedal].on = parameter<juce::AudioParameterBool>(id(pedal, "on"), tr(names[pedal]) + " " + tr("Enabled"), false);
        add(pedal, "boost-drive", "Boost Drive", 0, 100, 23, "%");
        add(pedal, "boost-treble", "Boost Treble", -10, 10, 0, "dB");
        add(pedal, "amp-drive", "Amp Drive", 0, 30, 8, "dB");
        add(pedal, "amp-tone", "Amp Tone", 0, 100, 59, "%");
        addChoice(pedal, "boost-mode", "Boost Mode", {"Off", "Round", "Open"});
        addChoice(pedal, "amp-voice", "Amp Voice", {"Off", "Glass", "Bloom"}, 1);
    }

    void addVersionTwenty()
    {
        for (size_t i = versionNineteenPedals; i < versionTwentyPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto flanger = static_cast<size_t>(PedalType::railSweep);
        add(flanger, "manual", "Manual", 0.35f, 9, 2.6f, "ms", 0.01f);
        add(flanger, "width", "Width", 0, 100, 68, "%");
        add(flanger, "speed", "Speed", 0, 8, 0.37f, "Hz", 0.01f);
        add(flanger, "regen", "Regen", -85, 85, 48, "%");

        const auto bass = static_cast<size_t>(PedalType::lowlineDrive);
        add(bass, "level", "Level", -24, 9, -1, "dB");
        add(bass, "drive", "Drive", 0, 36, 19, "dB");
        add(bass, "blend", "Blend", 0, 100, 52, "%");
        add(bass, "bass", "Bass", -12, 12, 0, "dB");
        add(bass, "treble", "Treble", -12, 12, -2, "dB");
        add(bass, "split", "Clean lows", 70, 500, 160, "Hz", 1);

        const auto mid = static_cast<size_t>(PedalType::centerlineBoost);
        add(mid, "level", "Level", -12, 12, 0, "dB");
        add(mid, "mid-gain", "Mid gain", 0, 18, 6, "dB");
        add(mid, "frequency", "Frequency", 220, 2400, 780, "Hz", 1);
        addChoice(mid, "width", "Peak width", {"Wide", "Focused"});

        const auto relay = static_cast<size_t>(PedalType::relayDrive);
        add(relay, "level", "Level", -24, 9, -4, "dB");
        add(relay, "drive", "Drive", 0, 32, 14, "dB");
        add(relay, "tone", "Tone", 0, 100, 58, "%");
        add(relay, "boost", "Boost", 0, 18, 5, "dB");
        addChoice(relay, "clipping", "Clipping", {"Soft", "Open", "Asymmetric"});
        addChoice(relay, "order", "Signal order", {"Boost > Drive", "Drive > Boost"});

        const auto cab = static_cast<size_t>(PedalType::twinCabinet);
        add(cab, "level", "Level", -18, 9, 0, "dB");
        add(cab, "blend", "Cab blend", 0, 100, 50, "%");
        add(cab, "spread", "Stereo spread", 0, 100, 45, "%");
        addChoice(cab, "cab-a", "Cabinet A", {"Open 1x12", "Open 2x12", "Closed 4x12", "Bass 1x15"});
        addChoice(cab, "cab-b", "Cabinet B", {"Open 1x12", "Open 2x12", "Closed 4x12", "Bass 1x15"}, 2);
    }

    void addVersionTwentyOne()
    {
        for (size_t i = versionTwentyPedals; i < versionTwentyOnePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto tailguard = static_cast<size_t>(PedalType::tailguardGate);
        add(tailguard, "threshold", "Threshold", -78, -18, -49, "dB");
        add(tailguard, "range", "Closed level", -90, -12, -75, "dB");
        add(tailguard, "release", "Release", 30, 350, 105, "ms", 1);
        addChoice(tailguard, "response", "Response", {"Adaptive", "Tight"});

        const auto clearpath = static_cast<size_t>(PedalType::clearpathGate);
        add(clearpath, "threshold", "Threshold", -78, -18, -49, "dB");
        add(clearpath, "hold", "Hold", 0, 260, 30, "ms", 1);
        add(clearpath, "release", "Release", 4, 350, 30, "ms", 1);
        add(clearpath, "range", "Closed level", -90, -12, -48, "dB");
        addChoice(clearpath, "source", "Key source", {"Board input", "Local"});
        addChoice(clearpath, "mode", "Mode", {"Reduction", "Mute"});
    }

    void addVersionTwentyTwo()
    {
        for (size_t i = versionTwentyOnePedals; i < versionTwentyTwoPedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto preamp = static_cast<size_t>(PedalType::ironwoodPreamp);
        add(preamp, "level", "Level", -24, 9, -3, "dB");
        add(preamp, "gain", "Gain", 0, 36, 9, "dB");
        add(preamp, "bass", "Bass", -12, 12, 0, "dB");
        add(preamp, "mids", "Mids", -12, 12, 2, "dB");
        add(preamp, "treble", "Treble", -12, 12, 0, "dB");
        add(preamp, "boost", "Post boost", 0, 12, 0, "dB");

        const auto synth = static_cast<size_t>(PedalType::squarefoldSynth);
        add(synth, "level", "Level", -24, 9, -1, "dB");
        add(synth, "sub-two", "Two octaves down", 0, 100, 15, "%");
        add(synth, "sub-one", "Octave down", 0, 100, 45, "%");
        add(synth, "base", "Unison", 0, 100, 65, "%");
        add(synth, "up", "Octave up", 0, 100, 18, "%");
        add(synth, "filter", "Filter", 200, 6600, 1800, "Hz", 1);

        const auto spin = static_cast<size_t>(PedalType::cabinetSpin);
        add(spin, "rate", "Rate", 50, 160, 100, "%", 1);
        add(spin, "mix", "Mix", 0, 100, 90, "%");
        add(spin, "balance", "Horn / drum", 0, 100, 52, "%");
        add(spin, "distance", "Mic distance", 0, 100, 34, "%");
        add(spin, "drive", "Preamp drive", 0, 20, 3, "dB");
        addChoice(spin, "speed", "Speed", {"Slow", "Fast"});

        const auto space = static_cast<size_t>(PedalType::breakwaterReverb);
        add(space, "mix", "Reverb level", 0, 100, 25, "%");
        add(space, "decay", "Decay", 0, 100, 54, "%");
        add(space, "pre-delay", "Pre-delay", 0, 160, 19, "ms", 1);
        add(space, "low-cut", "Low cut", 0, 750, 110, "Hz", 1);
        add(space, "damping", "High damp", 0, 100, 36, "%");
        addChoice(space, "voice", "Space", {"Room", "Plate", "Spring"}, 1);
    }

    void addVersionTwentyThree()
    {
        for (size_t i = versionTwentyTwoPedals; i < versionTwentyThreePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto lift = static_cast<size_t>(PedalType::ivoryLift);
        add(lift, "bass", "Bass", -12, 12, 0, "dB");
        add(lift, "mid", "Mid", -12, 12, 0, "dB");
        add(lift, "treble", "Treble", -12, 12, 0, "dB");
        add(lift, "tight", "Tight", 0, 100, 25, "%");
        add(lift, "boost", "Boost", 0, 18, 6, "dB");
        addChoice(lift, "eq", "EQ", {"EQ", "Bypass"});

        const auto sweep = static_cast<size_t>(PedalType::violetSweep);
        add(sweep, "rate", "Rate", 0.05f, 8, 0.44f, "Hz", 0.01f);
        add(sweep, "depth", "Depth", 0, 100, 63, "%");
        add(sweep, "feedback", "Feedback", 0, 82, 25, "%");

        const auto echo = static_cast<size_t>(PedalType::blueRelay);
        add(echo, "mix", "Mix", 0, 100, 30, "%");
        add(echo, "time", "Time", 30, 1500, 335, "ms", 1);
        add(echo, "reverb", "Reverb", 0, 100, 40, "%");
        add(echo, "repeats", "Repeats", 0, 88, 35, "%");

        const auto amber = static_cast<size_t>(PedalType::amberSustain);
        add(amber, "level", "Level", -24, 9, -5, "dB");
        add(amber, "tone", "Tone", 0, 100, 50, "%");
        add(amber, "drive", "Drive", 0, 42, 23, "dB");
        add(amber, "overtone", "Overtone", 0, 100, 48, "%");

        const auto motion = static_cast<size_t>(PedalType::midnightMotion);
        add(motion, "rate", "Rate", 0.08f, 12, 0.85f, "Hz", 0.01f);
        add(motion, "depth", "Depth", 0, 100, 54, "%");
        add(motion, "lo-fi", "Lo-Fi", 0, 100, 12, "%");
        addChoice(motion, "mode", "Mode", {"Chorus", "Phaser", "Tremolo", "Vibrato", "Rotary", "Filter"});

        const auto chorus = static_cast<size_t>(PedalType::aquaChorus);
        add(chorus, "rate", "Rate", 0.07f, 7, 0.72f, "Hz", 0.01f);
        add(chorus, "depth", "Depth", 0, 100, 48, "%");
        add(chorus, "level", "Level", 0, 100, 43, "%");
        add(chorus, "low", "Low", -12, 12, -2, "dB");
        add(chorus, "high", "High", -12, 12, 2, "dB");

        const auto parallel = static_cast<size_t>(PedalType::parallelDrive);
        add(parallel, "level", "Level", -24, 9, -3, "dB");
        add(parallel, "drive", "Drive", 0, 34, 16, "dB");
        add(parallel, "tone", "Tone", 0, 100, 54, "%");
        add(parallel, "clean", "Clean", 0, 100, 40, "%");
    }

    void addVersionTwentyFour()
    {
        const auto drive = static_cast<size_t>(PedalType::crimsonOverdrive);
        auto& pedal = pedals[drive];
        pedal.on = parameter<juce::AudioParameterBool>(id(drive, "on"), tr(names[drive]) + " " + tr("Enabled"), false);
        add(drive, "bass", "Bass", -12, 12, 0, "dB");
        add(drive, "mid", "Mid", -12, 12, 0, "dB");
        add(drive, "treble", "Treble", -12, 12, 0, "dB");
        add(drive, "presence", "Presence", -10, 10, 0, "dB");
        add(drive, "level", "Level", -24, 9, -3, "dB");
        add(drive, "drive", "Drive", 0, 36, 14, "dB");
        addChoice(drive, "voice", "Voice", {"A", "B"});
        addChoice(drive, "boost-target", "Boost target", {"Level", "Drive"});
        pedal.knobs.push_back(parameter<juce::AudioParameterBool>(id(drive, "boost"), tr("Boost"), false));

        // Append the ninth copy control so the serialized indices of all older controls stay in place.
        for (size_t i = 0; i < copies.size(); ++i)
        {
            const auto number = juce::String(static_cast<int>(i + 1));
            copies[i].knobs.push_back(parameter<juce::AudioParameterFloat>(
                juce::ParameterID{"copy-" + number + "-control-9", 1},
                trf("Pedal copy {0}", {number}) + " " + trf("Control {0}", {"9"}),
                juce::NormalisableRange<float>{0.0f, 1.0f}, 0.0f));
        }
    }

    void addVersionTwentyFive()
    {
        for (size_t i = versionTwentyFourPedals; i < versionTwentyFivePedals; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto cascade = static_cast<size_t>(PedalType::goldCascade);
        add(cascade, "gain-a", "Gain A", 0, 27, 9, "dB");
        add(cascade, "tone-a", "Tone A", 0, 100, 58, "%");
        add(cascade, "gain-b", "Gain B", 0, 39, 16, "dB");
        add(cascade, "tone-b", "Tone B", 0, 100, 46, "%");
        add(cascade, "blend", "Blend", 0, 100, 45, "%");
        add(cascade, "level", "Level", -24, 9, -4, "dB");
        addChoice(cascade, "path", "Path", {"Blend", "Series"});
        addChoice(cascade, "bass", "Bass boost", {"Off", "On"});

        const auto radio = static_cast<size_t>(PedalType::radioCut);
        add(radio, "drive", "Drive", 0, 30, 5, "dB");
        add(radio, "low-cut", "Low cut", 80, 1000, 310, "Hz", 1, 280.0f);
        add(radio, "high-cut", "High cut", 1000, 10000, 4200, "Hz", 1, 3200.0f);
        add(radio, "level", "Level", -24, 12, 0, "dB");
        addChoice(radio, "mode", "Mode", {"Guitar", "Drums", "Mic"});
    }

    void addVersionTwentySix()
    {
        for (size_t i = versionTwentyFivePedals; i < pedalCount; ++i)
            pedals[i].on = parameter<juce::AudioParameterBool>(id(i, "on"), tr(names[i]) + " " + tr("Enabled"), false);

        const auto gate = static_cast<size_t>(PedalType::hushGate);
        add(gate, "sensitivity", "Sensitivity", -78, -16, -48, "dB");
        add(gate, "decay", "Decay", 14, 520, 130, "ms");

        const auto comp = static_cast<size_t>(PedalType::contourComp);
        add(comp, "level", "Level", -24, 9, 0, "dB");
        add(comp, "sustain", "Sustain", 0, 100, 55, "%");
        add(comp, "blend", "Blend", 0, 100, 68, "%");
        add(comp, "tone", "Tone", 0, 100, 50, "%");
        addChoice(comp, "pickup", "Pickup", {"Single coil", "Humbucker"});

        const auto distortion = static_cast<size_t>(PedalType::graniteDrive);
        add(distortion, "level", "Level", -24, 9, -8, "dB");
        add(distortion, "drive", "Drive", 0, 42, 23, "dB");
        add(distortion, "low", "Low", -12, 12, 2, "dB");
        add(distortion, "high", "High", -12, 12, 0, "dB");
        addChoice(distortion, "voicing", "Voicing", {"Ragged", "Focused"});

        const auto chorus = static_cast<size_t>(PedalType::tideChorus);
        add(chorus, "mix", "Mix", 0, 100, 55, "%");
        add(chorus, "rate", "Rate", .05f, 6, .57f, "Hz", .01f);
        add(chorus, "depth", "Depth", 0, 100, 61, "%");
        addChoice(chorus, "voices", "Voices", {"1", "2", "3", "4"}, 1);

        const auto flange = static_cast<size_t>(PedalType::prismFlange);
        add(flange, "rate", "Rate", .05f, 9, .4f, "Hz", .01f);
        add(flange, "depth", "Depth", 0, 100, 74, "%");
        add(flange, "regen", "Regen", 0, 90, 48, "%");
        add(flange, "level", "Mix", 0, 100, 47, "%");
        addChoice(flange, "shape", "Sweep", {"Smooth", "Rise", "Step", "Manual"});

        const auto phase = static_cast<size_t>(PedalType::cascadePhase);
        add(phase, "rate", "Rate", .05f, 9, .44f, "Hz", .01f);
        add(phase, "depth", "Depth", 0, 100, 67, "%");
        add(phase, "regen", "Regen", 0, 75, 34, "%");
        addChoice(phase, "shape", "Sweep", {"Classic", "Deep", "Rise", "Step"});

        const auto delay = static_cast<size_t>(PedalType::signalDelay);
        add(delay, "mix", "Mix", 0, 100, 27, "%");
        add(delay, "repeats", "Repeats", 0, 95, 30, "%");
        add(delay, "time", "Time", 18, 1500, 320, "ms", 1, 320);
        addChoice(delay, "mode", "Mode", {"Clean", "Vintage", "Ping-pong", "Slap"});
        juce::StringArray divisions;
        for (const auto* name : PedalboardTiming::names) divisions.add(tr(name));
        pedals[delay].sync = parameter<juce::AudioParameterChoice>(id(delay, "sync"),
            tr(names[delay]) + " " + tr("Tempo sync"), divisions, 0);

        const auto reverb = static_cast<size_t>(PedalType::glimmerReverb);
        add(reverb, "mix", "Mix", 0, 100, 30, "%");
        add(reverb, "decay", "Decay", 0, 100, 52, "%");
        add(reverb, "low-damp", "Low damp", 0, 100, 20, "%");
        add(reverb, "pre-delay", "Pre-delay", 0, 140, 20, "ms");
        add(reverb, "high-damp", "High damp", 0, 100, 35, "%");
        add(reverb, "shimmer", "Shimmer", 0, 100, 42, "%");
        addChoice(reverb, "space", "Space", {"Plate", "Room", "Spring"});
        addChoice(reverb, "mode", "Mode", {"Normal", "Modulated", "Shimmer"});

        const auto tremolo = static_cast<size_t>(PedalType::envelopeTremolo);
        add(tremolo, "rate", "Rate", .12f, 11, 3.1f, "Hz", .01f);
        add(tremolo, "depth", "Depth", 0, 100, 62, "%");
        add(tremolo, "response", "Response", 0, 100, 58, "%");
        addChoice(tremolo, "sweep", "Sweep", {"Faster", "Slower", "Deeper"});
    }

    void settingsChanged() { updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true)); }

    static bool hasLooper(const Board& current)
    {
        return std::any_of(current.begin(), current.end(), [](const Slot& slot) { return slot.type == static_cast<int>(looperPedal); });
    }
    void allocateLooper(double rate) { looper.allocate(rate); looperAllocated = true; }

    // Runs under the callback lock, from the audio thread or the editor. An unused scene starts as a copy of the current one.
    bool switchScene(int requested)
    {
        const juce::SpinLock::ScopedTryLockType guard(sceneMutex);
        if (!guard.isLocked()) return false;
        const auto previous = static_cast<size_t>(scene());
        const auto next = static_cast<size_t>(requested);
        if (previous == next) return false;
        const auto& parameters = getParameters();
        for (int i = 0; i < parameters.size(); ++i)
            if (i < sceneParameterCount || i >= versionFifteenParameterCount)
                scenes[previous][static_cast<size_t>(i)] = parameters[i]->getValue();
        sceneStored[previous] = true;
        activeScene.store(requested, std::memory_order_relaxed);
        if (!sceneStored[next])
        {
            std::copy(scenes[previous].begin(), scenes[previous].end(), scenes[next].begin());
            sceneStored[next] = true;
            return true;
        }
        for (int i = 0; i < parameters.size(); ++i)
            if ((i < sceneParameterCount || i >= versionFifteenParameterCount) && i != looperTransportIndex) setSilently(*parameters[i], scenes[next][static_cast<size_t>(i)]);
        return true;
    }

    // Parameter listeners run later on the message thread. The audio callback only stores the value.
    void setSilently(juce::AudioProcessorParameter& parameter, float value)
    {
        if (parameter.getValue() == value) return;
        parameter.setValue(value);
        changedParameters[static_cast<size_t>(parameter.getParameterIndex())].store(true, std::memory_order_relaxed);
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        for (size_t i = 0; i < changedParameters.size(); ++i)
            if (changedParameters[i].exchange(false, std::memory_order_relaxed))
            {
                auto* parameter = getParameters()[static_cast<int>(i)];
                parameter->sendValueChangedMessageToListeners(parameter->getValue());
            }
    }

    void pressLooper(bool stop)
    {
        if (patchPreviewing.load() || !hasLooper(renderedBoard)) return;
        auto& transport = *pedals[looperPedal].knobs[2];
        const auto current = juce::roundToInt(transport.convertFrom0to1(transport.getValue()));
        const auto next = stop ? PedalboardLooper::stopped : current == PedalboardLooper::stopped
            ? (looper.hasLoop() ? PedalboardLooper::playing : PedalboardLooper::recording)
            : current == PedalboardLooper::playing ? PedalboardLooper::overdubbing : PedalboardLooper::playing;
        setSilently(transport, transport.convertTo0to1(static_cast<float>(next)));
    }

    void requestScene(int requested)
    {
        setSilently(*scenePosition, scenePosition->convertTo0to1(static_cast<float>(requested)));
        if (switchScene(requested)) sceneSwitched = true;
    }

    static bool isOrderedControl(const juce::MidiMessageMetadata& event)
    {
        return event.numBytes == static_cast<int>(controlPrefix.size() + 3) &&
            event.data[event.numBytes - 1] == 0xf7 &&
            std::equal(controlPrefix.begin(), controlPrefix.end(), event.data) &&
            event.data[controlPrefix.size()] < 128 && event.data[controlPrefix.size() + 1] < 128;
    }

    static bool isPedalboardMidi(const juce::MidiMessageMetadata& event)
    {
        if (isOrderedControl(event)) return true;
        if (event.numBytes < 2) return false;
        const auto status = event.data[0] & 0xf0;
        if (status == 0xc0) return event.data[1] < sceneCount;
        if (status != 0xb0 || event.numBytes != 3) return false;
        const auto control = event.data[1];
        return control == expressionController || control == sceneController || control == tapController ||
               control == looperController || control == looperStopController || control == feedbackController;
    }

    void readMidi(const juce::MidiMessageMetadata& event)
    {
        if ((event.data[0] & 0xf0) == 0xc0)
        {
            requestScene(event.data[1]);
            return;
        }
        const auto index = isOrderedControl(event) ? controlPrefix.size() : 1;
        const auto value = static_cast<int>(event.data[index + 1]);
        switch (event.data[index])
        {
            case expressionController:
                remoteExpression.store(value / 127.0f, std::memory_order_relaxed);
                break;
            case sceneController:
                if (value < sceneCount) requestScene(value);
                else if (value == sceneCount) requestScene((scene() + 1) % sceneCount);
                else if (value == sceneCount + 1) requestScene((scene() + sceneCount - 1) % sceneCount);
                break;
            case tapController:
                if (value < 64) break;
                if (const auto bpm = footTap.tap(static_cast<double>(sampleClock + event.samplePosition) / pitchRate.load(std::memory_order_relaxed)); bpm > 0)
                {
                    setSilently(*tempo, tempo->convertTo0to1(static_cast<float>(bpm)));
                    setSilently(*tempoSource, 1);
                }
                break;
            case looperController: if (value >= 64) pressLooper(false); break;
            case looperStopController: if (value >= 64) pressLooper(true); break;
            case feedbackController: midiFeedback.store(value >= 64, std::memory_order_relaxed); break;
            default: break;
        }
    }

    float timedValue(const Slot& slot, size_t knob, float natural, double bpm) const
    {
        const auto timed = timing(slot);
        if (timed.knob != static_cast<int>(knob)) return natural;
        const auto division = controls(slot).sync->getIndex();
        if (division == 0) return natural;
        const auto range = pedals[static_cast<size_t>(slot.type)].knobs[knob]->getNormalisableRange();
        return timed.value(static_cast<size_t>(division), bpm, {range.start, range.end});
    }

    float liveValue(const Slot& slot, size_t knob, const RenderState& state) const
    {
        for (const auto& entry : renderedAssignments)
            if (entry.bank == slot.bank && entry.knob == static_cast<int>(knob))
                return pedals[static_cast<size_t>(slot.type)].knobs[knob]->convertFrom0to1(std::lerp(entry.heel, entry.toe, smoothExpression));
        return timedValue(slot, knob, value(slot, knob), state.clockTempo);
    }

    static bool leavesTrail(int type)
    {
        switch (static_cast<PedalType>(type))
        {
            case PedalType::delay: case PedalType::reverb: case PedalType::compactReverb: case PedalType::tapeHeads:
            case PedalType::bucketEcho: case PedalType::touchEcho: case PedalType::dualDigital: case PedalType::warpDelay:
            case PedalType::pitchEcho: case PedalType::breakwaterReverb: return true;
            case PedalType::blueRelay: case PedalType::signalDelay: case PedalType::glimmerReverb: return true;
            default: return false;
        }
    }

    // Feed silence to a switched-off echo until its repeats have died away.
    void renderTrail(const Slot& slot, juce::AudioBuffer<float>& audio, RenderState& state)
    {
        auto& voice = voiceFor(slot);
        auto& trail = trails[static_cast<size_t>(slot.bank)];
        if (!trail.alive) return;
        state.running[static_cast<size_t>(slot.bank)] = true;
        std::array pointers {trailScratch[0].data(), trailScratch[1].data()};
        for (int start = 0; start < audio.getNumSamples(); start += branchBlockSize)
        {
            juce::AudioBuffer<float> wet(pointers.data(), 2, std::min(branchBlockSize, audio.getNumSamples() - start));
            wet.clear();
            voice.process(static_cast<size_t>(slot.type), wet, trail.settings, state.quality);
            for (int channel = 0; channel < 2; ++channel)
                audio.addFrom(channel, start, wet, channel, 0, wet.getNumSamples());
            trail.quiet = wet.getMagnitude(0, wet.getNumSamples()) < 0.00001f ? trail.quiet + wet.getNumSamples() : 0;
        }
        trail.alive = trail.quiet < 1.8 * pitchRate.load(std::memory_order_relaxed);
    }

    static constexpr size_t legacyPedals = 7;
    static constexpr size_t versionThreePedals = 17;
    static constexpr size_t versionFourPedals = 18;
    static constexpr size_t versionFivePedals = 25;
    static constexpr size_t versionSixPedals = 31;
    static constexpr size_t versionSevenPedals = 33;
    static constexpr size_t versionEightPedals = 36;
    static constexpr size_t versionNinePedals = 41;
    static constexpr size_t versionTenPedals = 47;
    static constexpr size_t versionElevenPedals = 48;
    static constexpr size_t versionThirteenPedals = static_cast<size_t>(PedalType::expressionPitch);
    static constexpr size_t versionFourteenPedals = static_cast<size_t>(PedalType::parametricEq);
    static constexpr size_t looperPedal = static_cast<size_t>(PedalType::looper);
    static constexpr size_t versionFifteenPedals = static_cast<size_t>(PedalType::pitchEcho);
    static constexpr size_t versionSixteenPedals = static_cast<size_t>(PedalType::graphicEq);
    static constexpr size_t versionSeventeenPedals = static_cast<size_t>(PedalType::vintageFuzz);
    static constexpr size_t versionEighteenPedals = static_cast<size_t>(PedalType::glassforgeDrive);
    static constexpr size_t versionNineteenPedals = static_cast<size_t>(PedalType::railSweep);
    static constexpr size_t versionTwentyPedals = static_cast<size_t>(PedalType::tailguardGate);
    static constexpr size_t versionTwentyOnePedals = static_cast<size_t>(PedalType::ironwoodPreamp);
    static constexpr size_t versionTwentyTwoPedals = static_cast<size_t>(PedalType::ivoryLift);
    static constexpr size_t versionTwentyThreePedals = static_cast<size_t>(PedalType::crimsonOverdrive);
    static constexpr size_t versionTwentyFourPedals = static_cast<size_t>(PedalType::goldCascade);
    static constexpr size_t versionTwentyFivePedals = static_cast<size_t>(PedalType::hushGate);
    static constexpr int stateVersion = 26;

    static constexpr int savedPedalCount(int version)
    {
        return static_cast<int>(version <= 3 ? versionThreePedals : version == 4 ? versionFourPedals :
                                version == 5 ? versionFivePedals : version == 6 ? versionSixPedals :
                                version == 7 ? versionSevenPedals : version == 8 ? versionEightPedals :
                                version == 9 ? versionNinePedals : version == 10 ? versionTenPedals :
                                version == 11 ? versionElevenPedals : version <= 13 ? versionThirteenPedals :
                                version == 14 ? versionFourteenPedals : version == 15 ? versionFifteenPedals :
                                version == 16 ? versionSixteenPedals : version == 17 ? versionSeventeenPedals :
                                version == 18 ? versionEighteenPedals : version == 19 ? versionNineteenPedals :
                                version == 20 ? versionTwentyPedals : version == 21 ? versionTwentyOnePedals :
                                version == 22 ? versionTwentyTwoPedals : version == 23 ? versionTwentyThreePedals :
                                version == 24 ? versionTwentyFourPedals : version == 25 ? versionTwentyFivePedals : pedalCount);
    }
    static constexpr size_t expressionPedal = static_cast<size_t>(PedalType::expressionPitch);
    static constexpr size_t octaveFuzzPedal = static_cast<size_t>(PedalType::octaveFuzz);
    static constexpr size_t compressorPedal = static_cast<size_t>(PedalType::compressor);
    static constexpr size_t polyPitchPedal = static_cast<size_t>(PedalType::polyPitch);
    static constexpr size_t splitPedal = static_cast<size_t>(PedalType::split);
    static constexpr size_t mixPedal = static_cast<size_t>(PedalType::routeMix);
    static constexpr size_t holdPedal = static_cast<size_t>(PedalType::chordHold);
    static constexpr size_t slicerPedal = static_cast<size_t>(PedalType::slicer);
    static constexpr size_t octavePedal = static_cast<size_t>(PedalType::octaveMixer);
    static bool harmonyPedal(int type)
    {
        return type == static_cast<int>(PedalType::keyHarmony) || type == static_cast<int>(PedalType::scaleHarmony);
    }
    static bool latencyPitch(int type)
    {
        return harmonyPedal(type) || type == static_cast<int>(PedalType::octaveOrgan) ||
               type == static_cast<int>(PedalType::dualPitch) || type == static_cast<int>(polyPitchPedal) || type == static_cast<int>(octavePedal) ||
               type == static_cast<int>(expressionPedal);
    }
    static constexpr size_t legacySlotCount = 10, legacyCopyCount = legacySlotCount * 2 - 2;
    static constexpr size_t copyCount = boardCellCount - 2;
    static constexpr size_t bankCount = pedalCount + copyCount;
    std::array<Pedal, copyCount> copies;

    static Board defaultBoard()
    {
        Board result {};
        for (size_t i = 0; i < legacyPedals; ++i)
            result[i] = {static_cast<int>(i), static_cast<int>(i), 0};
        return result;
    }

    static bool isRoutingPedal(int type)
    {
        return type == static_cast<int>(splitPedal) || type == static_cast<int>(mixPedal);
    }

    static bool isSinglePedal(int type) { return isRoutingPedal(type) || type == static_cast<int>(looperPedal); }

    static bool validRouting(const Board& current)
    {
        const auto route = routing(current);
        if (route.isSplit() && route.mix <= route.split) return false;
        for (size_t i = slotCount; i < current.size(); ++i)
            if (current[i].type >= 0 && (!route.isCompact(i) || isRoutingPedal(current[i].type))) return false;
        return true;
    }

    static bool shiftForInsertion(Board& current, size_t slot, Slot incoming)
    {
        // Search only the destination row. Branch B must stay between Split and Mixer.
        const auto column = static_cast<int>(slot % slotCount);
        const auto row = slot - static_cast<size_t>(column);
        const auto tryGap = [&](int gapColumn) {
            if (!juce::isPositiveAndBelow(gapColumn, static_cast<int>(slotCount))) return false;
            const auto gap = row + static_cast<size_t>(gapColumn);
            if (current[gap].type != emptySlot) return false;
            auto candidate = current;
            if (gap > slot)
                std::rotate(candidate.begin() + slot, candidate.begin() + gap, candidate.begin() + gap + 1);
            if (gap < slot)
                std::rotate(candidate.begin() + gap, candidate.begin() + gap + 1, candidate.begin() + slot + 1);
            candidate[slot] = incoming;
            if (!validRouting(candidate)) return false;
            current = candidate;
            return true;
        };
        if (current[slot].type == emptySlot) return tryGap(column);
        for (int distance = 1; distance < static_cast<int>(slotCount); ++distance)
            if (tryGap(column + distance) || tryGap(column - distance)) return true;
        return false;
    }

    bool insertMovedPedal(Board requested, size_t from, size_t to)
    {
        if (from >= boardCellCount || to >= boardCellCount || requested[from].type == emptySlot) return false;
        if (from == to) return true;
        const auto moving = std::exchange(requested[from], Slot{});
        if (!shiftForInsertion(requested, to, moving)) return false;
        publish(requested);
        return true;
    }

    bool publishNewPedal(Board& requested, size_t slot)
    {
        // Keep existing pedal settings and automation attached to their original parameter banks.
        std::array<bool, bankCount> inUse {};
        for (const auto& entry : requested)
            if (entry.bank >= 0) inUse[static_cast<size_t>(entry.bank)] = true;
        const auto type = requested[slot].type;
        auto index = static_cast<size_t>(type);
        if (inUse[index])
        {
            const auto free = std::find(inUse.begin() + pedalCount, inUse.end(), false);
            if (free == inUse.end()) return false;
            index = static_cast<size_t>(free - inUse.begin());
        }
        const auto entry = Slot{type, static_cast<int>(index), ++nextGeneration};
        auto& bank = controls(entry);
        const auto& prototype = pedals[static_cast<size_t>(type)];
        for (size_t i = 0; i < prototype.knobs.size(); ++i)
            bank.knobs[i]->setValueNotifyingHost(prototype.knobs[i]->getDefaultValue());
        if (bank.sync) bank.sync->setValueNotifyingHost(0);
        bank.on->setValueNotifyingHost(type == 0 || type == static_cast<int>(holdPedal) ? 0.0f : 1.0f);
        requested[slot] = entry;
        {
            // A new pedal starts with the same settings in every scene.
            const juce::SpinLock::ScopedLockType guard(sceneMutex);
            const auto share = [this](const juce::AudioProcessorParameter& parameter) {
                for (auto& stored : scenes) stored[static_cast<size_t>(parameter.getParameterIndex())] = parameter.getValue();
            };
            share(*bank.on);
            for (const auto* knob : bank.knobs) share(*knob);
            if (bank.sync) share(*bank.sync);
        }
        {
            const juce::SpinLock::ScopedLockType guard(boardMutex);
            for (auto& assignment : assignments)
                if (assignment.bank == entry.bank) assignment = {};
        }
        publish(requested);
        return true;
    }

    static bool foldBranches(Board& current, Routing route, size_t start)
    {
        const auto begin = route.split + 1;
        if (std::none_of(current.begin() + slotCount + begin, current.begin() + slotCount + route.mix,
                         [](const Slot& slot) { return slot.type >= 0; })) return true;
        std::array<Slot, boardCellCount> serial;
        size_t count = 0;
        for (size_t i = begin; i < route.mix; ++i)
            for (const auto offset : {size_t{0}, slotCount})
                if (current[i + offset].type >= 0) serial[count++] = current[i + offset];
        if (count > route.mix - start) return false;
        current[route.split] = {};
        std::fill(current.begin() + begin, current.begin() + route.mix, Slot{});
        std::fill(current.begin() + slotCount + begin, current.begin() + slotCount + route.mix, Slot{});
        std::copy_n(serial.begin(), count, current.begin() + start);
        return true;
    }

    void publish(Board requested)
    {
        {
            const std::scoped_lock preparation(looperPreparation);
            if (prepared && !looperAllocated && hasLooper(requested))
                allocateLooper(pitchRate.load(std::memory_order_relaxed));
            const juce::SpinLock::ScopedLockType guard(boardMutex);
            if (board == requested) return;
            board = requested;
            for (auto& assignment : assignments)
                if (std::none_of(board.begin(), board.end(), [&](const Slot& slot) { return slot.bank == assignment.bank; }))
                    assignment = {};
        }
        updateLatency(requested);
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }

    struct PitchCounts
    {
        int serial = 0, a = 0, b = 0;
        int total() const { return serial + std::max(a, b); }
    };

    static PitchCounts pathPitchCounts(const Board& current, Routing route)
    {
        PitchCounts result;
        for (size_t i = 0; i < current.size(); ++i)
        {
            if (!latencyPitch(current[i].type)) continue;
            if (!route.isCompact(i)) ++result.serial;
            else if (i < slotCount) ++result.a;
            else ++result.b;
        }
        return result;
    }

    static constexpr int latencyBudget = 16384;

    int pitchLatency(PitchQuality quality) const
    {
        return pitchLatencies[static_cast<size_t>(quality)].load(std::memory_order_relaxed);
    }

    PitchQuality pitchQuality(int count) const
    {
        // Preserve the original windows unless the longest route needs more of the host latency budget.
        if (count * pitchLatency(PitchQuality::normal) <= latencyBudget) return PitchQuality::normal;
        if (count * pitchLatency(PitchQuality::compact) <= latencyBudget) return PitchQuality::compact;
        return PitchQuality::dense;
    }

    PitchCounts pathDriveCounts(const Board& current, Routing route) const
    {
        PitchCounts result;
        if (!fineDrives()) return result;
        for (size_t i = 0; i < current.size(); ++i)
        {
            if (current[i].type < 0 || !PedalboardVoice::isDrive(static_cast<PedalType>(current[i].type))) continue;
            ++(!route.isCompact(i) ? result.serial : i < slotCount ? result.a : result.b);
        }
        return result;
    }

    struct PathLatency { int a = 0, b = 0, total = 0; };
    PathLatency pathLatency(const Board& current, Routing route) const
    {
        const auto shifts = pathPitchCounts(current, route);
        const auto drives = pathDriveCounts(current, route);
        const auto shift = pitchLatency(pitchQuality(shifts.total())), drive = fineLatency.load(std::memory_order_relaxed);
        PathLatency result {shifts.a * shift + drives.a * drive, shifts.b * shift + drives.b * drive, 0};
        result.total = shifts.serial * shift + drives.serial * drive + std::max(result.a, result.b);
        return result;
    }

    void updateLatency(const Board& current) { setLatencySamples(pathLatency(current, routing(current)).total); }

    void beginBlock(juce::AudioBuffer<float>& audio)
    {
        if (getTotalNumInputChannels() == 1)
            audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
        const juce::SpinLock::ScopedTryLockType guard(boardMutex);
        if (guard.isLocked()) renderedAssignments = assignments;
        if (guard.isLocked() && renderedBoard != board)
        {
            renderedBoard = board;
            for (auto& aligner : branchAlignment) aligner.reset();
        }
    }

    PedalboardVoice& voiceFor(const Slot& slot)
    {
        const auto bank = static_cast<size_t>(slot.bank);
        auto& voice = voices[bank];
        if (renderedGeneration[bank] != slot.generation)
        {
            voice.reset();
            trails[bank].alive = false;
            renderedGeneration[bank] = slot.generation;
        }
        return voice;
    }

    class BranchDelay
    {
    public:
        void prepare() { for (auto& channel : history) channel.resize(latencyBudget + 64 * boardCellCount); }
        void reset() { cursor = filled = 0; }
        void process(juce::AudioBuffer<float>& buffer, int delay)
        {
            const auto capacity = static_cast<int>(history.front().size());
            if (capacity == 0) return;
            auto* left = buffer.getWritePointer(0);
            auto* right = buffer.getWritePointer(1);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                auto read = cursor - delay;
                if (read < 0) read += capacity;
                const auto dryL = left[i], dryR = right[i];
                if (delay > 0)
                {
                    left[i] = filled >= delay ? history[0][static_cast<size_t>(read)] : 0.0f;
                    right[i] = filled >= delay ? history[1][static_cast<size_t>(read)] : 0.0f;
                }
                history[0][static_cast<size_t>(cursor)] = dryL;
                history[1][static_cast<size_t>(cursor)] = dryR;
                if (++cursor == capacity) cursor = 0;
                filled = std::min(capacity, filled + 1);
            }
        }

    private:
        std::array<std::vector<float>, 2> history;
        int cursor = 0, filled = 0;
    };

    struct RenderState
    {
        bool bypass;
        PitchQuality quality;
        bool tuning = false;
        std::array<bool, bankCount> running {};
        std::optional<double> quarter;
        std::optional<float> expression;
        double tempo = 120, clockTempo = 120;
        int blockOffset = 0;
        bool fine = false, followsProject = false;
        std::span<const float> clean;
    };

    static bool hasGateKey(PedalType type) { return type == PedalType::keyedGate || type == PedalType::clearpathGate; }

    void captureGateKey(const juce::AudioBuffer<float>& audio, RenderState& state)
    {
        const auto frames = audio.getNumSamples();
        const auto* left = audio.getReadPointer(0);
        const auto* right = audio.getReadPointer(1);
        for (int i = 0; i < frames; ++i)
            cleanPeak[static_cast<size_t>(i)] = std::max(std::abs(left[i]), std::abs(right[i]));
        state.clean = std::span<const float>(cleanPeak.data(), static_cast<size_t>(frames));
    }

    void capturePitch(const juce::AudioBuffer<float>& audio)
    {
        const juce::SpinLock::ScopedTryLockType guard(pitchMutex);
        if (!guard.isLocked()) return;
        if (clearPitch.exchange(false, std::memory_order_relaxed)) pitch.clear();
        const auto frames = audio.getNumSamples();
        const auto channel = audio.getMagnitude(1, 0, frames) > audio.getMagnitude(0, 0, frames) ? 1 : 0;
        pitch.append(audio.getReadPointer(channel), frames);
    }

    float mixerLevel(const Slot& mixer, size_t path, const RenderState& state) const
    {
        if (mixer.type < 0 || !controls(mixer).on->get()) return 1;
        const auto polarity = value(mixer, 6 + path) > 0 ? -1.0f : 1.0f;
        return value(mixer, 2 + path) > 0.5f ? 0.0f : polarity * juce::Decibels::decibelsToGain(liveValue(mixer, path, state));
    }

    // Balance keeps both channels at full level in the centre.
    std::array<float, 2> mixerBalance(const Slot& mixer, size_t path, const RenderState& state) const
    {
        if (mixer.type < 0 || !controls(mixer).on->get()) return {1, 1};
        const auto pan = liveValue(mixer, 4 + path, state) * 0.01f;
        return {std::min(1.0f, 1 - pan), std::min(1.0f, 1 + pan)};
    }

    void renderChain(juce::AudioBuffer<float>& audio, size_t first, size_t end, RenderState& state)
    {
        if (!state.bypass)
        {
            bool tuner = false, gateMute = false;
            for (size_t i = first; i < end; ++i)
            {
                const auto& slot = renderedBoard[i];
                if (slot.type == 0) tuner |= controls(slot).on->get();
                if (slot.type == 1) gateMute |= controls(slot).on->get() && value(slot, 2) == 1;
            }
            if (tuner || gateMute)
            {
                if (tuner && !state.tuning) capturePitch(audio);
                state.tuning |= tuner;
                audio.clear();
                return;
            }
        }
        for (size_t i = first; i < end; ++i)
        {
            const auto& slot = renderedBoard[i];
            if (slot.type < 0 || slot.type == static_cast<int>(splitPedal)) continue;
            const auto enabled = !state.bypass && controls(slot).on->get();
            const auto fuzz = slot.type == static_cast<int>(octaveFuzzPedal);
            const auto active = enabled || (fuzz && !state.bypass && value(slot, 4) > 0);
            if (slot.type == static_cast<int>(mixPedal))
            {
                if (active) audio.applyGain(mixerLevel(slot, 0, state));
                continue;
            }
            if (slot.type == static_cast<int>(holdPedal))
            {
                if (!state.bypass)
                {
                    state.running[static_cast<size_t>(slot.bank)] = true;
                    voiceFor(slot).processHold(audio, active, value(slot, 0), value(slot, 1));
                }
                continue;
            }
            if (slot.type == static_cast<int>(looperPedal))
            {
                // Keep captured audio available if the user cancels the patch preview.
                if (patchPreviewing.load()) continue;
                if (!active)
                {
                    looper.halt();
                    continue;
                }
                const auto wanted = static_cast<PedalboardLooper::Transport>(juce::roundToInt(value(slot, 2)));
                const auto actual = looper.process(audio, wanted, liveValue(slot, 0, state) * 0.01f,
                                                   liveValue(slot, 1, state) * 0.01f, juce::roundToInt(liveValue(slot, 3, state)));
                auto& transport = *pedals[looperPedal].knobs[2];
                if (actual != wanted) setSilently(transport, transport.convertTo0to1(static_cast<float>(actual)));
                continue;
            }
            const auto type = static_cast<PedalType>(slot.type);
            const auto fineDrive = state.fine && PedalboardVoice::isDrive(type);
            if (!active && !state.bypass && leavesTrail(slot.type) && hasTrails())
            {
                renderTrail(slot, audio, state);
                continue;
            }
            if (!active && !latencyPitch(slot.type) && !fineDrive) continue;
            auto& voice = voiceFor(slot);
            state.running[static_cast<size_t>(slot.bank)] = true;
            if (!active)
            {
                if (fineDrive) voice.processFine(type, audio, {}, false, false);
                else if (type == PedalType::octaveOrgan) voice.bypassOrgan(audio, state.quality);
                else if (type == PedalType::dualPitch || slot.type == static_cast<int>(octavePedal)) voice.bypassOctaves(audio, state.quality);
                else voice.bypassPitch(audio, state.quality);
                continue;
            }
            if (type == PedalType::graphicEq)
            {
                std::array<float, 8> bands;
                for (size_t k = 0; k < bands.size(); ++k) bands[k] = liveValue(slot, k, state);
                voice.graphicEqualizer(audio, bands);
                continue;
            }
            PedalboardVoice::Values settings {};
            const auto count = pedals[static_cast<size_t>(slot.type)].knobs.size();
            for (size_t k = 0; k < count; ++k) settings[k] = liveValue(slot, k, state);
            if (const auto timed = timing(slot); timed.isRate && state.quarter && state.followsProject && controls(slot).sync->getIndex() > 0)
            {
                const auto quarter = *state.quarter + state.blockOffset * state.clockTempo / (60 * pitchRate.load(std::memory_order_relaxed));
                voice.alignPhase(type, quarter * 60 * settings[static_cast<size_t>(timed.knob)] / state.clockTempo);
            }
            if (leavesTrail(slot.type)) trails[static_cast<size_t>(slot.bank)] = {settings, 0, true};
            if (type == PedalType::amberSustain) voice.sustain(audio, settings[3], feedbackPressed(slot));
            if (fineDrive)
            {
                const auto stagesOn = type != PedalType::glassforgeDrive || settings[4] != 0 || settings[5] != 0;
                voice.processFine(type, audio, settings, stagesOn, enabled);
                continue;
            }
            if (slot.type == static_cast<int>(slicerPedal))
            {
                auto quarter = state.quarter;
                if (quarter) *quarter += state.blockOffset * state.tempo / (60 * pitchRate.load(std::memory_order_relaxed));
                voice.processSlicer(audio, settings, state.tempo, quarter);
            }
            else if (hasGateKey(type)) voice.keyedGate(type, audio, state.clean, settings);
            else if (slot.type == static_cast<int>(expressionPedal)) voice.expression(audio, settings, state.quality, state.expression);
            else if (fuzz) voice.octaveFuzz(audio, settings, enabled);
            else voice.process(static_cast<size_t>(slot.type), audio, settings, state.quality);
        }
    }

    void renderSplit(juce::AudioBuffer<float>& audio, Routing route, RenderState& state)
    {
        const auto& split = renderedBoard[route.split];
        const auto throughBoth = state.bypass || controls(split).on->get();
        const auto crossing = !state.bypass && throughBoth && value(split, 1) == 1;
        const auto leftRight = !state.bypass && throughBoth && !crossing && value(split, 0) == 1;
        const auto mixer = route.hasMixer() && !state.bypass ? renderedBoard[route.mix] : Slot{};
        const auto trim = throughBoth && !leftRight && !crossing ? 0.5f : 1.0f;
        const std::array desired {trim * mixerLevel(mixer, 0, state), throughBoth ? trim * mixerLevel(mixer, 1, state) : 0.0f};
        const std::array balance {mixerBalance(mixer, 0, state), mixerBalance(mixer, 1, state)};
        for (size_t path = 0; path < branchGains.size(); ++path)
        {
            if (!gainsReady || state.bypass) branchGains[path].setCurrentAndTargetValue(desired[path]);
            else branchGains[path].setTargetValue(desired[path]);
        }
        gainsReady = !state.bypass;
        const auto delays = pathLatency(renderedBoard, route);
        const auto longest = std::max(delays.a, delays.b);
        const auto origin = state.blockOffset;
        for (int start = 0; start < audio.getNumSamples(); start += branchBlockSize)
        {
            state.blockOffset = origin + start;
            const auto capturedEarlier = state.tuning;
            state.tuning = false;
            const auto frames = std::min(branchBlockSize, audio.getNumSamples() - start);
            juce::AudioBuffer<float> laneA(audio.getArrayOfWritePointers(), 2, start, frames);
            if (state.clean.data() != nullptr) captureGateKey(laneA, state);
            std::array pointers {branchScratch[0].data(), branchScratch[1].data()};
            juce::AudioBuffer<float> laneB(pointers.data(), 2, frames);
            renderChain(laneA, 0, route.split, state);
            laneB.copyFrom(0, 0, laneA, leftRight ? 1 : 0, 0, frames);
            laneB.copyFrom(1, 0, laneA, 1, 0, frames);
            if (leftRight) laneA.copyFrom(1, 0, laneA, 0, 0, frames);
            if (crossing) crossover.process(laneA, laneB, liveValue(split, 2, state), pitchRate.load(std::memory_order_relaxed));
            renderChain(laneA, route.split + 1, route.mix, state);
            renderChain(laneB, slotCount + route.split + 1, slotCount + route.mix, state);
            branchAlignment[0].process(laneA, longest - delays.a);
            branchAlignment[1].process(laneB, longest - delays.b);
            auto* left = laneA.getWritePointer(0);
            auto* right = laneA.getWritePointer(1);
            for (int i = 0; i < frames; ++i)
            {
                const auto gainA = branchGains[0].getNextValue(), gainB = branchGains[1].getNextValue();
                if (leftRight)
                {
                    const auto a = 0.5f * (left[i] + right[i]);
                    const auto b = 0.5f * (pointers[0][i] + pointers[1][i]);
                    left[i] = a * gainA;
                    right[i] = b * gainB;
                }
                else
                {
                    left[i] = left[i] * gainA * balance[0][0] + pointers[0][i] * gainB * balance[1][0];
                    right[i] = right[i] * gainA * balance[0][1] + pointers[1][i] * gainB * balance[1][1];
                }
            }
            if (route.hasMixer()) renderChain(laneA, route.mix + 1, slotCount, state);
            state.tuning |= capturedEarlier;
        }
    }

    void processBoard(juce::AudioBuffer<float>& audio, bool bypass, const juce::MidiBuffer* midi = nullptr)
    {
        auto hostTempo = 0.0;
        std::optional<double> hostQuarter;
        bool hostPlaying = false;
        if (const auto* playhead = getPlayHead())
            if (const auto position = playhead->getPosition())
            {
                if (const auto bpm = position->getBpm(); bpm && std::isfinite(*bpm)) hostTempo = std::clamp(*bpm, 20.0, 400.0);
                if ((hostPlaying = position->getIsPlaying()))
                    if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq)) hostQuarter = *ppq;
            }
        lastHostTempo.store(hostTempo, std::memory_order_relaxed);
        if (audio.getNumSamples() == 0) return;
        beginBlock(audio);
        const auto route = routing(renderedBoard);
        RenderState state{bypass, pitchQuality(pathPitchCounts(renderedBoard, route).total())};
        state.fine = fineDrives();
        state.quarter = hostQuarter;
        if (hostPlaying && hostTempo > 0) state.tempo = hostTempo;
        if (const auto position = expressionControl->get(); std::exchange(lastPanelExpression, position) != position)
            remoteExpression.store(-1, std::memory_order_relaxed);
        if (switchScene(scenePosition->getIndex())) sceneSwitched = true;
        if (!route.isSplit() && gainsReady)
        {
            for (auto& aligner : branchAlignment) aligner.reset();
            gainsReady = false;
        }
        const auto assigned = std::any_of(renderedAssignments.begin(), renderedAssignments.end(), [](const Expression& entry) { return entry.bank >= 0; });
        const auto sampleRate = pitchRate.load(std::memory_order_relaxed);
        auto event = midi != nullptr ? midi->begin() : juce::MidiBufferIterator{};
        const auto end = midi != nullptr ? midi->end() : event;
        int start = 0;
        while (start < audio.getNumSamples())
        {
            while (event != end)
            {
                const auto message = *event;
                if (isPedalboardMidi(message))
                {
                    if (message.samplePosition > start) break;
                    readMidi(message);
                }
                ++event;
            }
            const auto boundary = event == end ? audio.getNumSamples() : std::min(audio.getNumSamples(), (*event).samplePosition);
            state.followsProject = tempoSource->getIndex() == 0 && hostTempo > 0;
            state.clockTempo = state.followsProject ? hostTempo : tempo->get();
            lastTempo.store(state.clockTempo, std::memory_order_relaxed);
            const auto gateKey = !bypass && std::any_of(renderedBoard.begin(), renderedBoard.end(), [&](const auto& slot) {
                return hasGateKey(static_cast<PedalType>(slot.type)) && controls(slot).on->get();
            });
            state.clean = gateKey ? std::span<const float>(cleanPeak) : std::span<const float>{};
            const auto target = expressionPosition();
            const auto remote = remoteExpression.load(std::memory_order_relaxed);
            state.expression = remote >= 0 ? std::optional<float>(remote) : std::nullopt;
            if (!assigned) smoothExpression = target;
            while (start < boundary)
            {
                const auto moving = std::abs(smoothExpression - target) > 0.0005f;
                const auto remaining = boundary - start;
                const auto count = std::min(remaining, moving ? expressionBlock : gateKey ? branchBlockSize : remaining);
                const auto glide = static_cast<float>(-std::expm1(-count / (0.012 * sampleRate)));
                smoothExpression = moving ? std::lerp(smoothExpression, target, glide) : target;
                juce::AudioBuffer<float> part(audio.getArrayOfWritePointers(), 2, start, count);
                state.blockOffset = start;
                if (route.isSplit()) renderSplit(part, route, state);
                else
                {
                    if (gateKey) captureGateKey(part, state);
                    renderChain(part, 0, slotCount, state);
                }
                smoothSceneChange(part);
                start += count;
            }
        }
        if (!state.tuning) clearPitch.store(true, std::memory_order_relaxed);
        for (size_t i = 0; i < voices.size(); ++i)
            if (sounding[i] && !state.running[i]) voices[i].reset();
        sounding = state.running;
        sampleClock += audio.getNumSamples();
    }

    // Carry the step between two scenes as a short decaying offset.
    void smoothSceneChange(juce::AudioBuffer<float>& audio)
    {
        const auto frames = audio.getNumSamples();
        if (frames == 0) return;
        const auto changed = std::exchange(sceneSwitched, false);
        const auto decay = static_cast<float>(std::exp(-1 / (0.004 * pitchRate.load(std::memory_order_relaxed))));
        for (size_t channel = 0; channel < sceneOffset.size(); ++channel)
        {
            auto& offset = sceneOffset[channel];
            auto* samples = audio.getWritePointer(static_cast<int>(channel));
            if (changed) offset = lastOutput[channel] - samples[0];
            for (int i = 0; i < frames && offset != 0; ++i)
            {
                samples[i] += offset;
                offset = std::abs(offset) < 0.00001f ? 0.0f : offset * decay;
            }
            lastOutput[channel] = samples[frames - 1];
        }
    }

    static juce::ParameterID id(size_t pedal, const char* name) { return {juce::String(pedal) + "-" + name, 1}; }
    template <typename T, typename... Args>
    T* parameter(Args&&... args)
    {
        auto value = std::make_unique<T>(std::forward<Args>(args)...);
        auto* result = value.get();
        addHostedParameter(std::move(value));
        return result;
    }

    void addCopy(size_t i)
    {
        const auto prefix = "copy-" + juce::String(static_cast<int>(i + 1));
        const auto label = trf("Pedal copy {0}", {juce::String(static_cast<int>(i + 1))});
        auto& copy = copies[i];
        copy.on = parameter<juce::AudioParameterBool>(juce::ParameterID{prefix + "-on", 1}, label + " " + tr("Enabled"), false);
        for (size_t k = 0; k < 6; ++k)
        {
            const auto number = juce::String(static_cast<int>(k + 1));
            copy.knobs.push_back(parameter<juce::AudioParameterFloat>(
                juce::ParameterID{prefix + "-control-" + number, 1}, label + " " + trf("Control {0}", {number}),
                juce::NormalisableRange<float>{0.0f, 1.0f}, 0.5f));
        }
    }

    void add(size_t pedal, const char* key, const char* label, float low, float high, float initial,
             const char* unit, float step = 0.1f, std::optional<float> centre = {})
    {
        juce::NormalisableRange<float> range{low, high, step};
        if (centre) range.setSkewForCentre(*centre);
        pedals[pedal].knobs.push_back(parameter<juce::AudioParameterFloat>(id(pedal, key), tr(label),
            range, initial, juce::AudioParameterFloatAttributes{}.withLabel(unit)));
    }

    void addChoice(size_t pedal, const char* key, const char* label, std::initializer_list<const char*> values, int initial = 0)
    {
        juce::StringArray options;
        for (const auto* item : values) options.add(tr(item));
        pedals[pedal].knobs.push_back(parameter<juce::AudioParameterChoice>(id(pedal, key), tr(label), options, initial));
    }

    std::array<PedalboardVoice, bankCount> voices;
    std::array<uint32_t, bankCount> renderedGeneration {};
    const bool measuredDriveVoicings;
    std::array<bool, bankCount> sounding {};
    Board renderedBoard = defaultBoard();
    std::atomic<double> pitchRate {48000};
    std::array<std::atomic<int>, 3> pitchLatencies {};
    mutable juce::SpinLock pitchMutex;
    std::atomic<bool> clearPitch {true};
    PitchTuner pitch;
    static constexpr int branchBlockSize = 512;
    std::array<std::array<float, branchBlockSize>, 2> branchScratch {};
    std::array<float, branchBlockSize> cleanPeak {};
    std::array<BranchDelay, 2> branchAlignment;
    std::array<juce::SmoothedValue<float>, 2> branchGains;
    bool gainsReady = false;
    int legacyParameterCount = 0, originalParameterCount = 0, versionThreeParameterCount = 0, versionFourParameterCount = 0,
        versionFiveParameterCount = 0, versionSixParameterCount = 0, versionSevenParameterCount = 0, versionEightParameterCount = 0,
        versionNineParameterCount = 0, versionTenParameterCount = 0, versionElevenParameterCount = 0,
        versionTwelveParameterCount = 0, versionThirteenParameterCount = 0, versionFourteenParameterCount = 0, versionFifteenParameterCount = 0, versionSixteenParameterCount = 0,
        versionSeventeenParameterCount = 0, versionEighteenParameterCount = 0, versionNineteenParameterCount = 0,
        versionTwentyParameterCount = 0, versionTwentyOneParameterCount = 0, versionTwentyTwoParameterCount = 0,
        versionTwentyThreeParameterCount = 0, versionTwentyFourParameterCount = 0, versionTwentyFiveParameterCount = 0;
    int sceneParameterCount = 0, looperTransportIndex = -1;
    struct Trail { PedalboardVoice::Values settings {}; int quiet = 0; bool alive = false; };
    std::array<Trail, bankCount> trails {};
    std::array<std::array<float, branchBlockSize>, 2> trailScratch {};
    PedalboardCrossover crossover;
    PedalboardLooper looper;
    std::atomic<bool> patchPreviewing {false};
    PedalboardTap panelTap, footTap;
    std::mutex looperPreparation;
    bool looperAllocated = false, prepared = false, sceneSwitched = false;
    std::atomic<bool> oversampleDrives {true}, keepTrails {true};
    std::atomic<int> fineLatency {0}, activeScene {0};
    // Assume a slow song until the host supplies a tempo, so an export keeps its synced repeats.
    std::atomic<double> lastTempo {60};
    std::atomic<double> lastHostTempo {0};
    std::atomic<float> remoteExpression {-1};
    std::atomic<uint32_t> feedbackPress {0}; // A slot generation keeps a held switch from following a replaced pedal.
    std::atomic<bool> midiFeedback {false};
    static constexpr int expressionBlock = 64;
    float smoothExpression = 0, lastPanelExpression = 0;
    std::array<float, 2> sceneOffset {}, lastOutput {};
    int64_t sampleClock = 0;
    mutable juce::SpinLock sceneMutex;
    Scenes scenes;
    std::array<bool, sceneCount> sceneStored {};
    std::vector<std::atomic<bool>> changedParameters;
    Expressions assignments {}, renderedAssignments {};
    mutable juce::SpinLock boardMutex;
    Board board = defaultBoard();
    std::atomic<uint32_t> nextGeneration {0};
};

class SoundMeadow : public GuitarPedalboard
{
public:
    SoundMeadow() : GuitarPedalboard(true) {}

    static constexpr auto id = "udaw.ivory-coast";
    const juce::String getName() const override { return tr("Sound Meadow"); }

    static juce::PluginDescription description()
    {
        auto result = GuitarPedalboard::description();
        result.name = "Sound Meadow";
        result.descriptiveName = tr("Sound Meadow");
        result.fileOrIdentifier = id;
        result.uniqueId = juce::String(id).hashCode();
        return result;
    }

    void fillInPluginDescription(juce::PluginDescription& target) const override { target = description(); }

    juce::AudioProcessorEditor* createEditor() override;
};
}
