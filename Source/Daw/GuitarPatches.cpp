#include "TransportControls.h"
#include "TimelineControls.h"
#include "GuitarPatches.h"
#include "PluginHost.h"
#include "../Inserts/AmpStudio/AmpHead.h"
#include "../Inserts/AmpStudio/AmpStudio.h"
#include "../Inserts/CabinetIR/CabinetIR.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "FactoryTrackPatches.h"
#include "../Inserts/GuitarPedalboard/GuitarPedalboard.h"

namespace studio
{
namespace
{
using Pedal = PedalType;
using Cab = CabinetIR::Factory;
enum class AmpVoice { blackface, tweed, chime, mark, rectifier, british };
enum class Sync { off = 0, quarter = 6, dottedEighth = 8, eighth = 9 };

struct PedalSetting
{
    constexpr PedalSetting() = default;
    constexpr PedalSetting(Pedal type, std::initializer_list<float> values, Sync division = Sync::off)
        : pedal(type), count(static_cast<int>(values.size())), sync(division)
    {
        std::copy(values.begin(), values.end(), controls.begin());
    }

    Pedal pedal = Pedal::tuner;
    std::array<float, 8> controls {};
    int count = -1;
    Sync sync = Sync::off;
    std::optional<size_t> cell;
};

constexpr PedalSetting lowerLane(PedalSetting setting)
{
    setting.cell = GuitarPedalboard::slotCount + 1;
    return setting;
}

struct AmpRig
{
    Cab cabinet;
    std::array<float, 7> controls;
};

constexpr AmpRig amp(AmpVoice voice, Cab cabinet, float drive, float bass, float mid, float treble, float presence, float output)
{
    return {cabinet, {static_cast<float>(voice), drive, bass, mid, treble, presence, output}};
}

struct SongPatch
{
    GuitarPatchInfo info;
    std::array<PedalSetting, 3> beforeAmp;
    std::optional<AmpRig> rig;
    std::array<PedalSetting, 5> afterAmp;
    std::optional<std::array<float, 2>> speakerCuts = std::nullopt;
};

constexpr std::array legacyGuitarPatches {
    GuitarPatchInfo{"Warm Jazz", "Round clean tone with soft compression and room reverb."},
    GuitarPatchInfo{"Bossa Acoustic", "Small-body acoustic tone with a clear attack."},
    GuitarPatchInfo{"Blues Breakup", "An open combo that breaks up as you dig in."},
    GuitarPatchInfo{"Blues Lead", "Mid-forward sustain with a short tape echo."},
    GuitarPatchInfo{"Wide Clean", "Clean stereo detune with plate reverb."},
    GuitarPatchInfo{"Ambient Chords", "Slow swells, chord hold, and shimmer."},
    GuitarPatchInfo{"Open-Back Jazz Clean", "Open-back clean with light compression and a touch of spring."},
    GuitarPatchInfo{"80s Thrash Rhythm", "Tight cascaded gain, mid cut, and a British sealed 4x12."},
    GuitarPatchInfo{"High-Gain Modern Rhythm", "Modern high gain through an oversized ceramic 4x12."},
    GuitarPatchInfo{"Tweed Roots", "Touch-sensitive tweed breakup through four alnico tens."},
    GuitarPatchInfo{"Chime Edge", "Bright combo breakup through an alnico 2x12."},
    GuitarPatchInfo{"British Stack Lead", "Rich British crunch with short tape echo."},
    GuitarPatchInfo{GuitarRig::amps[0], ""},
    GuitarPatchInfo{GuitarRig::amps[1], ""},
    GuitarPatchInfo{GuitarRig::amps[2], ""},
    GuitarPatchInfo{GuitarRig::amps[3], "", true},
    GuitarPatchInfo{ampStudioPresets[0].name, ampStudioPresets[0].description},
    GuitarPatchInfo{ampStudioPresets[1].name, ampStudioPresets[1].description},
    GuitarPatchInfo{ampStudioPresets[2].name, ampStudioPresets[2].description},
    GuitarPatchInfo{ampStudioPresets[3].name, ampStudioPresets[3].description},
    GuitarPatchInfo{"Bass DI Clean", "Clean direct bass with a little extra weight.", true},
    GuitarPatchInfo{"Bass DI Warm", "Rounded highs and lightly driven bass.", true},
    GuitarPatchInfo{"Bass DI Grit", "Driven upper harmonics with a solid low end.", true},
    GuitarPatchInfo{"Midnight Twang", "Clean open-back amp, spring reverb, digital echo, and subtle stereo chorus."}
};

#include "GuitarSongPatches.inc"

constexpr auto makeGuitarCatalog()
{
    std::array<GuitarPatchInfo, legacyGuitarPatches.size() + songPatches.size()> entries {};
    const auto next = std::copy(legacyGuitarPatches.begin(), legacyGuitarPatches.end(), entries.begin());
    std::transform(songPatches.begin(), songPatches.end(), next, [](const auto& patch) { return patch.info; });
    return entries;
}

static_assert(legacyGuitarPatches.size() == firstSongGuitarPatch);
static_assert(guitarPatchPresetBase + legacyGuitarPatches.size() + songPatches.size() <= studioTrackPatchBase);
constexpr auto guitarCatalog = makeGuitarCatalog();

void applySetting(juce::RangedAudioParameter& parameter, float setting)
{
    parameter.setValueNotifyingHost(parameter.convertTo0to1(setting));
}

void setControls(juce::AudioPluginInstance& effect, std::span<const float> settings)
{
    int i = 0;
    for (const auto value : settings)
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(effect.getParameters()[i++]))
            applySetting(*parameter, value);
}

void addInsert(Track& track, juce::AudioPluginInstance& effect)
{
    const auto description = effect.getPluginDescription();
    auto state = std::make_shared<juce::MemoryBlock>();
    effect.getStateInformation(*state);
    track.plugins.push_back({description.name, description.createXml()->toString(), std::move(state)});
}

void addBoard(Track& track, std::span<const PedalSetting> pedals, bool audition = false)
{
    if (pedals.empty() || pedals.front().count < 0) return;
    const auto board = std::make_unique<SoundMeadow>();
    for (size_t i = 0; i < board->slotCount; ++i) board->setPedal(i, GuitarPedalboard::emptySlot);
    size_t i = 0;
    for (const auto& entry : pedals)
    {
        if (entry.count < 0) break;
        const auto slot = entry.cell ? *entry.cell : i++;
        if (!board->setPedal(slot, static_cast<int>(entry.pedal))) continue;
        const auto& controls = board->controls(board->layout()[slot]);
        const auto count = std::min(static_cast<size_t>(entry.count), controls.knobs.size());
        for (size_t control = 0; control < count; ++control)
            applySetting(*controls.knobs[control], entry.controls[control]);
        if (controls.sync && entry.sync != Sync::off)
            applySetting(*controls.sync, static_cast<float>(entry.sync));
        if (audition && entry.pedal == Pedal::chordHold) controls.on->setValueNotifyingHost(1);
    }
    addInsert(track, *board);
}

void addBoard(Track& track, std::initializer_list<PedalSetting> pedals, bool audition = false)
{
    addBoard(track, std::span<const PedalSetting>{pedals.begin(), pedals.size()}, audition);
}

void addAmp(Track& track, std::span<const float> controls, bool collection)
{
    AmpHead amp(collection);
    setControls(amp, controls);
    addInsert(track, amp);
}

void addAmp(Track& track, std::initializer_list<float> controls, bool collection = false)
{
    addAmp(track, std::span<const float>{controls.begin(), controls.size()}, collection);
}

void addCabinet(Track& track, CabinetIR::Factory model)
{
    CabinetIR cabinet;
    if (cabinet.loadFactory(model).isEmpty()) addInsert(track, cabinet);
}

void addRhythmEq(Track& track, float low, float dip, float high)
{
    CreativeEffect eq(CreativeEffect::Kind::equalizer);
    // The amp and cabinet supply the voice. These cuts and broad bands set the mix position.
    const std::array values {low, high, 85.0f, 1.5f, 240.0f, -0.8f, 1.0f, 750.0f, dip, 1.0f, 2200.0f, 1.6f, 1.0f, 6600.0f, -0.8f};
    setControls(eq, values);
    addInsert(track, eq);
}

}

const std::span<const GuitarPatchInfo> guitarPatches = guitarCatalog;

bool guitarPatchAvailable(int preset, const juce::Array<juce::PluginDescription>& enabled)
{
    const auto index = preset - guitarPatchPresetBase;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(guitarPatches.size()))) return false;
    const auto available = [&](juce::PluginDescription plugin) {
        return PluginRuntime::patchPluginAvailable(plugin.createXml()->toString(), {}, false, enabled);
    };
    if (index >= firstSongGuitarPatch)
    {
        const auto& song = songPatches[static_cast<size_t>(index - firstSongGuitarPatch)];
        const auto hasPedals = [](const auto& list) { return !list.empty() && list.front().count >= 0; };
        return ((!hasPedals(song.beforeAmp) && !hasPedals(song.afterAmp)) || available(SoundMeadow::description())) &&
               (!song.rig || available(CabinetIR::description()));
    }
    if (index >= firstAmpStudioGuitarPatch && index < firstBassDiPatch)
        return available(SoundMeadowAmpStudio::description());
    if (index >= firstBassDiPatch && index < midnightTwangPatch)
        return available(SoundMeadow::description());
    const auto hasBoard = index < 10 || index == 11 || index == midnightTwangPatch;
    return (!hasBoard || available(SoundMeadow::description())) && available(CabinetIR::description());
}

Track builtInGuitarPatch(int preset, bool audition)
{
    const auto index = preset - guitarPatchPresetBase;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(guitarPatches.size()))) return {};
    Track track;
    const auto& info = guitarPatches[static_cast<size_t>(index)];
    track.name = tr(info.name);
    track.badge = info.bass ? TrackBadge::bassGuitar : index == 1 ? TrackBadge::acousticGuitar : TrackBadge::electricGuitar;
    track.mix.effectsEnabled = true;
    if (index >= firstSongGuitarPatch)
    {
        const auto& song = songPatches[static_cast<size_t>(index - firstSongGuitarPatch)];
        addBoard(track, song.beforeAmp, audition);
        if (song.rig)
        {
            addAmp(track, song.rig->controls, true);
            addCabinet(track, song.rig->cabinet);
        }
        addBoard(track, song.afterAmp, audition);
        if (song.speakerCuts)
        {
            CreativeEffect speakerFilter(CreativeEffect::Kind::equalizer);
            setControls(speakerFilter, *song.speakerCuts);
            addInsert(track, speakerFilter);
        }
        return track;
    }
    if (index >= firstBassDiPatch && index < midnightTwangPatch)
    {
        switch (index - firstBassDiPatch)
        {
            case 0: addBoard(track, {{Pedal::bassDi, {0, 0, 15, 1, 0, 0}}}); break;
            case 1: addBoard(track, {{Pedal::bassDi, {-1, 8, 42, 2, 0, -2}}}); break;
            case 2: addBoard(track, {{Pedal::bassDi, {-4, 24, 65, 1, 2, 0}}}); break;
        }
        return track;
    }
    if (index >= firstAmpStudioGuitarPatch && index < firstBassDiPatch)
    {
        SoundMeadowAmpStudio amp;
        amp.loadFactoryRig(index - firstAmpStudioGuitarPatch);
        addInsert(track, amp);
        return track;
    }
    switch (index)
    {
        case 0:
            addBoard(track, {{Pedal::compressor, {1, 32, 18, 41, 3}}});
            addAmp(track, {0, 3.8f, 5.7f, 5.6f, 3.7f, 4, -1});
            addCabinet(track, CabinetIR::Factory::studioClean);
            addBoard(track, {{Pedal::reverb, {14, 41, 26, 0}}});
            break;
        case 1:
            addBoard(track, {{Pedal::acousticSim, {62, 61, 100, 1, 0}},
                             {Pedal::compressor, {1, 22, 20, 55, 1}}});
            addAmp(track, {0, 3.6f, 5.2f, 4.7f, 5.2f, 5, 1});
            addCabinet(track, CabinetIR::Factory::acousticNearfield);
            addBoard(track, {{Pedal::reverb, {10, 56, 20, 0}}});
            break;
        case 2:
            addBoard(track, {{Pedal::blues, {46, 43, 16}}});
            addAmp(track, {1, 4, 5.5f, 5.2f, 4.9f, 4.6f, -5});
            addCabinet(track, CabinetIR::Factory::openCombo);
            addBoard(track, {{Pedal::reverb, {12, 48, 25, 3}}});
            break;
        case 3:
            addBoard(track, {{Pedal::compressor, {1, 42, 12, 51, 1}}, {Pedal::midDrive, {-3, 14, 48}}});
            addAmp(track, {1, 5.3f, 4.8f, 6.7f, 5.7f, 5.2f, -8});
            addCabinet(track, CabinetIR::Factory::openCombo);
            addBoard(track, {{Pedal::delay, {21, 25, 175, 2}}, {Pedal::reverb, {9, 45, 25, 3}}});
            break;
        case 4:
            addAmp(track, {0, 4.2f, 5, 5, 5.7f, 5, 0});
            addCabinet(track, CabinetIR::Factory::studioClean);
            addBoard(track, {{Pedal::stereoDetune, {9, 35, 11, 100}}, {Pedal::reverb, {22, 50, 34, 2}}});
            break;
        case 5:
            addBoard(track, {{Pedal::chordHold, {42, 650, 0}}, {Pedal::swell, {3, 280, 520, 47, 0}}}, audition);
            addAmp(track, {0, 4.3f, 5, 4.8f, 5.3f, 4.5f, 1});
            addCabinet(track, CabinetIR::Factory::studioClean);
            addBoard(track, {{Pedal::reverb, {38, 55, 55, 6}}});
            break;
        case 6:
            addBoard(track, {{Pedal::compressor, {0, 26, 38, 38, 2}}});
            addAmp(track, {0, 3.6f, 5.2f, 5.5f, 4.5f, 4.5f, -3}, true);
            addCabinet(track, CabinetIR::Factory::twin);
            addBoard(track, {{Pedal::reverb, {13, 47, 26, 3}}});
            break;
        case 7:
            addBoard(track, {{Pedal::gate, {-51, 115, 0}}});
            addAmp(track, {3, 5.7f, 4.0f, 5.4f, 5.5f, 5.2f, -8}, true);
            addCabinet(track, CabinetIR::Factory::british);
            addRhythmEq(track, 76, -5.2f, 8800);
            break;
        case 8:
            addBoard(track, {{Pedal::gate, {-48, 100, 0}}, {Pedal::midDrive, {-5, 9, 51}}});
            addAmp(track, {4, 5.6f, 4.5f, 4.4f, 5.2f, 5.0f, -9}, true);
            addCabinet(track, CabinetIR::Factory::rectifier);
            addRhythmEq(track, 81, -2.0f, 8000);
            break;
        case 9:
            addAmp(track, {1, 4.1f, 4.9f, 5.6f, 4.8f, 4.4f, -5}, true);
            addCabinet(track, CabinetIR::Factory::bassman);
            addBoard(track, {{Pedal::reverb, {8, 43, 24, 3}}});
            break;
        case 10:
            addAmp(track, {2, 4.3f, 4.5f, 5.2f, 5.4f, 4.1f, -6}, true);
            addCabinet(track, CabinetIR::Factory::chime);
            break;
        case 11:
            addAmp(track, {5, 6.1f, 4.6f, 5.8f, 5.1f, 4.6f, -8}, true);
            addCabinet(track, CabinetIR::Factory::british);
            addBoard(track, {{Pedal::delay, {12, 19, 118, 2}}});
            break;
        case 12:
            addAmp(track, {0, 3.9f, 5.6f, 5.2f, 4.9f, 5.0f, -2});
            addCabinet(track, CabinetIR::Factory::deluxe);
            break;
        case 13:
            addAmp(track, {2, 5.5f, 5.0f, 5.8f, 5.2f, 5.0f, -8});
            addCabinet(track, CabinetIR::Factory::british);
            break;
        case 14:
            addAmp(track, {4, 6.1f, 4.8f, 4.8f, 5.7f, 5.4f, -9}, true);
            addCabinet(track, CabinetIR::Factory::rectifier);
            break;
        case 15:
            addAmp(track, {0, 4.5f, 6.3f, 5.3f, 3.6f, 4.0f, -3});
            addCabinet(track, CabinetIR::Factory::bassman);
            break;
        case midnightTwangPatch:
            addAmp(track, {0, 3.5f, 4.6f, 4.4f, 5.9f, 4.7f, -2}, true);
            addCabinet(track, CabinetIR::Factory::deluxe);
            addBoard(track, {{Pedal::reverb, {17, 53, 36, 3}},
                             {Pedal::delay, {24, 23, 240, 0}},
                             {Pedal::triChorus, {0.42f, 24, 90, 19}},
                             {Pedal::compactReverb, {12, 1}}});
            break;
    }
    return track;
}

Clip guitarPatchAuditionPhrase(double rate)
{
    struct Note { double start, duration; int midi; float level; };
    constexpr std::array phrase {
        Note{0.06, 1.12, 50, 0.65f}, Note{0.08, 0.98, 57, 0.49f},
        Note{0.10, 0.87, 60, 0.50f}, Note{0.12, 0.98, 65, 0.52f},
        Note{0.76, 0.39, 69, 0.60f}, Note{1.08, 0.25, 67, 0.68f},
        Note{1.38, 0.29, 64, 0.62f}, Note{1.70, 1.28, 48, 0.77f},
        Note{1.73, 1.18, 55, 0.66f}, Note{1.77, 1.12, 59, 0.62f},
        Note{1.79, 1.08, 64, 0.61f}, Note{2.42, 0.60, 67, 0.85f}, Note{2.72, 0.60, 71, 0.75f}
    };
    auto source = std::make_shared<AudioSource>();
    source->rate = rate;
    source->name = "Guitar audition";
    source->samples.setSize(1, juce::roundToInt(rate * 3.5));
    source->samples.clear();
    auto* samples = source->samples.getWritePointer(0);
    for (const auto& note : phrase)
    {
        const auto start = juce::roundToInt(note.start * rate);
        const auto frames = juce::roundToInt(note.duration * rate);
        const auto frequency = juce::MidiMessage::getMidiNoteInHertz(note.midi);
        for (int harmonic = 1; harmonic <= 10; ++harmonic)
        {
            auto phase = 0.15 * harmonic * (note.midi % 7);
            auto envelope = 0.17f * note.level * static_cast<float>(std::sin(0.57 * harmonic) / std::pow(harmonic, 0.9));
            const auto advance = juce::MathConstants<double>::twoPi * frequency * harmonic / rate;
            const auto decay = static_cast<float>(std::exp(-(2.3 + 0.58 * harmonic) / rate));
            for (int i = 0; i < frames; ++i)
            {
                const auto edge = std::min({1.0, i / (rate * 0.003), (frames - i) / (rate * 0.035)});
                samples[start + i] += envelope * static_cast<float>(edge * std::sin(phase));
                phase += advance;
                envelope *= decay;
            }
        }
    }
    return {source, 0, 0, source->duration()};
}
}
