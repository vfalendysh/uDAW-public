#include "CopperDuo.h"
#include "../../Shared/Ui/PluginPresetPanel.h"
#include "../../Shared/Ui/PluginParameterDraft.h"
#include "../../Shared/UserWorkspace.h"
#include <span>
#include <string_view>

namespace studio
{
namespace
{
struct ParameterSpec
{
    const char *id, *name, *unit;
    float low, high, step, initial, skew = 1;
};

constexpr std::array<ParameterSpec, CopperDuo::controlCount> parameters {{
    {"wave-a", "Wave A", "%", 0, 100, 0.1f, 33},
    {"octave-a", "Octave A", "oct", -2, 2, 1, 0},
    {"wave-b", "Wave B", "%", 0, 100, 0.1f, 55},
    {"octave-b", "Octave B", "oct", -2, 2, 1, 0},
    {"detune", "Detune B", "cents", -50, 50, 0.1f, 6},
    {"sync", "Oscillator sync", "", 0, 1, 1, 0},
    {"glide", "Glide", "ms", 0, 600, 1, 0, 0.4f},
    {"level-a", "Level A", "%", 0, 100, 1, 66},
    {"level-b", "Level B", "%", 0, 100, 1, 45},
    {"sub", "Sub level", "%", 0, 100, 1, 28},
    {"noise", "Noise level", "%", 0, 100, 1, 0},
    {"cutoff", "Cutoff", "Hz", 25, 16000, 1, 1250, 0.32f},
    {"resonance", "Resonance", "%", 0, 100, 1, 22},
    {"drive", "Drive", "%", 0, 100, 1, 25},
    {"key-track", "Key tracking", "%", 0, 100, 1, 50},
    {"amp-attack", "Amp attack", "ms", 2, 3000, 1, 5, 0.35f},
    {"amp-decay", "Amp decay", "ms", 3, 4000, 1, 220, 0.35f},
    {"amp-sustain", "Amp sustain", "%", 0, 100, 1, 78},
    {"amp-release", "Amp release", "ms", 3, 5000, 1, 160, 0.35f},
    {"filter-attack", "Filter attack", "ms", 2, 3000, 1, 4, 0.35f},
    {"filter-decay", "Filter decay", "ms", 3, 4000, 1, 280, 0.35f},
    {"filter-sustain", "Filter sustain", "%", 0, 100, 1, 30},
    {"filter-release", "Filter release", "ms", 3, 5000, 1, 200, 0.35f},
    {"filter-env", "Filter envelope", "oct", -5, 5, 0.01f, 1.8f},
    {"lfo-rate", "LFO rate", "Hz", 0.1f, 22, 0.01f, 5.2f, 0.55f},
    {"vibrato", "Wheel vibrato", "st", 0, 3, 0.01f, 0.55f},
    {"filter-mod", "Wheel filter", "oct", 0, 4, 0.01f, 1},
    {"velocity", "Velocity depth", "%", 0, 100, 1, 60},
    {"output", "Output", "dB", -36, 0, 0.1f, -7}
}};

struct PatchSetting
{
    CopperDuo::Control control;
    float value;
};

enum PatchGroup { Bass, Leads, Plucks, Keys, Duo, Textures };

struct FactoryPatch
{
    const char* name;
    PatchGroup group;
    bool duo, wideFilter;
    std::array<float, CopperDuo::controlCount> values {};

    constexpr FactoryPatch(const char* title, PatchGroup category, bool twoVoices, bool shallowSlope,
                           std::initializer_list<PatchSetting> settings)
        : name(title), group(category), duo(twoVoices), wideFilter(shallowSlope)
    {
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = parameters[i].initial;
        std::array<bool, CopperDuo::controlCount> seen {};
        for (const auto& [control, value] : settings)
        {
            const auto& spec = parameters[control];
            if (seen[control] || value < spec.low || value > spec.high)
                throw "Factory preset controls must be unique and in range.";
            values[control] = value;
            seen[control] = true;
        }
    }
};

using C = CopperDuo;
// Common encoder and fader assignments, in physical control order.
constexpr std::array<std::pair<int, C::Control>, 8> encoders {{
    {74, C::cutoff}, {71, C::resonance}, {76, C::lfoRate}, {77, C::vibrato},
    {93, C::drive}, {18, C::waveA}, {19, C::waveB}, {16, C::detune}
}};
constexpr std::array<std::pair<int, C::Control>, 4> faders {{
    {82, C::ampAttack}, {83, C::ampDecay}, {85, C::ampSustain}, {17, C::ampRelease}
}};

constexpr auto presetExtension = ".udawcopperduo";
constexpr int presetMagic = 0x50554443;
constexpr int presetVersion = 1;

constexpr std::array patchGroups {"Bass", "Leads", "Plucks", "Keys", "Duo and swells", "Textures and FX"};

constexpr std::array patches {
    FactoryPatch{"Copper bass", Bass, false, false, {}},
    FactoryPatch{"Round sub", Bass, false, false, {{C::waveA, 0}, {C::levelB, 12}, {C::sub, 75}, {C::cutoff, 420}, {C::filterEnvelope, 0.5f}}},
    FactoryPatch{"Driven lead", Leads, false, true, {{C::waveB, 83}, {C::cutoff, 2850}, {C::resonance, 53}, {C::drive, 69}, {C::glide, 90}}},
    FactoryPatch{"Duo fifths", Duo, true, false, {{C::waveA, 70}, {C::waveB, 15}, {C::sub, 16}, {C::cutoff, 1900}, {C::ampRelease, 350}}},
    FactoryPatch{"Slow bloom", Duo, true, true, {{C::waveA, 11}, {C::waveB, 37}, {C::ampAttack, 260}, {C::filterAttack, 630}, {C::ampRelease, 920}}},
    FactoryPatch{"Desert Drone", Duo, true, false, {{C::waveA, 50}, {C::octaveA, -1}, {C::waveB, 27}, {C::detune, 12},
                  {C::levelB, 51}, {C::sub, 52}, {C::noise, 12}, {C::cutoff, 520}, {C::resonance, 38},
                  {C::drive, 46}, {C::filterEnvelope, 2.7f}, {C::glide, 140}, {C::ampAttack, 510},
                  {C::ampDecay, 1800}, {C::ampSustain, 82}, {C::ampRelease, 2100}, {C::filterAttack, 1320},
                  {C::filterDecay, 2300}, {C::filterSustain, 56}, {C::filterRelease, 1650}, {C::lfoRate, 1.2f},
                  {C::vibrato, 0.24f}, {C::filterMod, 1.7f}, {C::output, -10}}},
    FactoryPatch{"Resonant pluck", Plucks, false, false, {{C::waveA, 100}, {C::noise, 12}, {C::cutoff, 480}, {C::resonance, 65}, {C::filterEnvelope, 4},
                                                        {C::ampDecay, 170}, {C::ampSustain, 0}, {C::filterDecay, 100}, {C::filterSustain, 0}}},

    FactoryPatch{"Low Lantern", Bass, false, false, {{C::waveA, 2}, {C::levelB, 0}, {C::sub, 46}, {C::cutoff, 240},
                  {C::resonance, 6}, {C::drive, 12}, {C::filterEnvelope, 0.25f}, {C::ampSustain, 94}, {C::ampRelease, 115}}},
    FactoryPatch{"Knee Deep Pulse", Bass, false, false, {{C::waveA, 78}, {C::waveB, 31}, {C::octaveB, -1}, {C::sub, 12},
                  {C::cutoff, 440}, {C::resonance, 38}, {C::filterEnvelope, 2.1f}, {C::filterDecay, 130},
                  {C::filterSustain, 12}, {C::ampSustain, 54}, {C::ampRelease, 92}}},
    FactoryPatch{"Saturated Steps", Bass, false, true, {{C::waveA, 31}, {C::waveB, 41}, {C::detune, -11}, {C::sub, 43},
                  {C::cutoff, 850}, {C::drive, 83}, {C::resonance, 24}, {C::filterEnvelope, 0.9f}, {C::output, -12}}},
    FactoryPatch{"Elastic Floor", Bass, false, false, {{C::waveA, 35}, {C::waveB, 68}, {C::levelB, 22}, {C::glide, 115},
                  {C::cutoff, 280}, {C::resonance, 66}, {C::filterEnvelope, 3.8f}, {C::filterDecay, 230},
                  {C::filterSustain, 7}, {C::ampSustain, 62}, {C::ampRelease, 85}, {C::output, -10}}},
    FactoryPatch{"Soft Mallet Bass", Bass, false, true, {{C::waveA, 4}, {C::waveB, 12}, {C::octaveB, 1}, {C::levelB, 16},
                  {C::cutoff, 765}, {C::drive, 9}, {C::ampDecay, 285}, {C::ampSustain, 22}, {C::filterDecay, 72},
                  {C::filterSustain, 0}, {C::filterEnvelope, 0.65f}, {C::velocity, 88}}},
    FactoryPatch{"Double Current", Bass, true, false, {{C::waveA, 30}, {C::waveB, 72}, {C::octaveB, 1}, {C::detune, 4},
                  {C::levelB, 31}, {C::sub, 41}, {C::cutoff, 580}, {C::drive, 33}, {C::filterEnvelope, 1.4f}, {C::ampRelease, 110}}},

    FactoryPatch{"Ribbon Glide", Leads, false, true, {{C::waveA, 18}, {C::waveB, 71}, {C::detune, 9}, {C::glide, 75},
                  {C::sub, 7}, {C::cutoff, 2220}, {C::resonance, 36}, {C::ampAttack, 15}, {C::ampRelease, 250},
                  {C::vibrato, 0.85f}, {C::lfoRate, 4.6f}}},
    FactoryPatch{"Arc Sync", Leads, false, false, {{C::waveA, 13}, {C::waveB, 35}, {C::octaveB, 2}, {C::sync, 1},
                  {C::levelA, 28}, {C::levelB, 75}, {C::sub, 8}, {C::cutoff, 1460}, {C::filterEnvelope, 2.7f},
                  {C::filterDecay, 390}, {C::drive, 44}, {C::filterMod, 2.1f}}},
    FactoryPatch{"Split Reed", Leads, true, true, {{C::waveA, 70}, {C::waveB, 92}, {C::detune, 2}, {C::sub, 0}, {C::noise, 7},
                  {C::cutoff, 1970}, {C::drive, 18}, {C::ampAttack, 32}, {C::filterAttack, 52}, {C::filterEnvelope, 0.6f}}},
    FactoryPatch{"Furnace Beam", Leads, false, true, {{C::waveA, 40}, {C::waveB, 59}, {C::octaveB, 1}, {C::detune, -15}, {C::sub, 15},
                  {C::cutoff, 3250}, {C::resonance, 45}, {C::drive, 86}, {C::glide, 26}, {C::output, -13}}},
    FactoryPatch{"Velvet Whistle", Leads, false, false, {{C::waveA, 1}, {C::levelB, 3}, {C::sub, 0}, {C::cutoff, 2890},
                  {C::resonance, 39}, {C::drive, 6}, {C::ampAttack, 40}, {C::ampRelease, 125}, {C::filterEnvelope, 0.18f},
                  {C::vibrato, 1.15f}, {C::lfoRate, 6.8f}}},
    FactoryPatch{"High Wire Pulse", Leads, false, false, {{C::waveA, 98}, {C::waveB, 46}, {C::octaveB, 1}, {C::sub, 0},
                  {C::cutoff, 3380}, {C::drive, 22}, {C::keyTrack, 80}, {C::filterEnvelope, 1.35f}, {C::ampDecay, 590},
                  {C::ampSustain, 70}, {C::filterMod, 1.8f}}},

    FactoryPatch{"Snapwood", Plucks, false, false, {{C::waveA, 31}, {C::waveB, 9}, {C::octaveB, 1}, {C::levelB, 19},
                  {C::sub, 10}, {C::noise, 5}, {C::cutoff, 610}, {C::resonance, 34}, {C::filterEnvelope, 3.2f},
                  {C::filterDecay, 62}, {C::filterSustain, 0}, {C::ampAttack, 2}, {C::ampDecay, 110}, {C::ampSustain, 0}, {C::ampRelease, 86}}},
    FactoryPatch{"Soda Drops", Plucks, false, false, {{C::waveA, 0}, {C::waveB, 59}, {C::detune, 14}, {C::sub, 5},
                  {C::cutoff, 350}, {C::resonance, 72}, {C::filterEnvelope, 4.1f}, {C::filterDecay, 155},
                  {C::filterSustain, 0}, {C::ampDecay, 235}, {C::ampSustain, 0}, {C::output, -11}}},
    FactoryPatch{"Dry Plectrum", Plucks, false, true, {{C::waveA, 70}, {C::waveB, 24}, {C::sub, 0}, {C::noise, 4},
                  {C::cutoff, 1360}, {C::resonance, 10}, {C::filterEnvelope, 1.55f}, {C::filterDecay, 40},
                  {C::filterSustain, 0}, {C::ampDecay, 76}, {C::ampSustain, 0}, {C::ampRelease, 42}}},
    FactoryPatch{"Two Pebbles", Plucks, true, true, {{C::waveA, 0}, {C::waveB, 9}, {C::sub, 0}, {C::drive, 8},
                  {C::cutoff, 2870}, {C::resonance, 18}, {C::filterEnvelope, 0.45f}, {C::filterDecay, 85},
                  {C::ampDecay, 175}, {C::ampSustain, 0}, {C::ampRelease, 190}, {C::velocity, 91}}},
    FactoryPatch{"Paper Spark", Plucks, false, true, {{C::waveA, 15}, {C::waveB, 88}, {C::octaveB, 1}, {C::levelB, 18},
                  {C::sub, 0}, {C::noise, 37}, {C::cutoff, 3150}, {C::filterEnvelope, 1.4f}, {C::filterDecay, 29},
                  {C::ampAttack, 2}, {C::ampDecay, 59}, {C::ampSustain, 0}, {C::ampRelease, 46}}},
    FactoryPatch{"Bellows Drop", Plucks, false, false, {{C::waveA, 71}, {C::waveB, 34}, {C::sub, 19}, {C::cutoff, 2940},
                  {C::resonance, 43}, {C::filterEnvelope, -2.4f}, {C::filterAttack, 35}, {C::filterDecay, 235},
                  {C::filterSustain, 0}, {C::ampAttack, 3}, {C::ampDecay, 410}, {C::ampSustain, 0}, {C::ampRelease, 210}}},

    FactoryPatch{"Felt and Foil", Keys, true, false, {{C::waveA, 4}, {C::waveB, 16}, {C::levelB, 56}, {C::sub, 5},
                  {C::cutoff, 1470}, {C::drive, 9}, {C::filterEnvelope, 0.9f}, {C::filterDecay, 125},
                  {C::ampAttack, 8}, {C::ampDecay, 580}, {C::ampSustain, 35}, {C::ampRelease, 470}, {C::velocity, 90}}},
    FactoryPatch{"Tin Tines", Keys, false, true, {{C::waveA, 0}, {C::waveB, 53}, {C::octaveB, 2}, {C::levelB, 20},
                  {C::sub, 0}, {C::cutoff, 1450}, {C::resonance, 24}, {C::filterEnvelope, 1.6f}, {C::filterDecay, 135},
                  {C::ampAttack, 3}, {C::ampDecay, 680}, {C::ampSustain, 24}, {C::ampRelease, 280}, {C::velocity, 93}}},
    FactoryPatch{"Soft Drawbars", Keys, true, true, {{C::waveA, 5}, {C::waveB, 16}, {C::octaveB, 1}, {C::detune, 0},
                  {C::sub, 15}, {C::cutoff, 3440}, {C::drive, 13}, {C::filterEnvelope, 0.2f}, {C::ampSustain, 100},
                  {C::ampRelease, 82}, {C::velocity, 18}, {C::vibrato, 0.26f}, {C::lfoRate, 6.3f}}},
    FactoryPatch{"Window Reed", Keys, false, true, {{C::waveA, 17}, {C::waveB, 31}, {C::detune, -6}, {C::sub, 0}, {C::cutoff, 1610},
                  {C::drive, 31}, {C::filterEnvelope, 1.05f}, {C::filterDecay, 180}, {C::ampDecay, 500},
                  {C::ampSustain, 46}, {C::ampRelease, 210}, {C::vibrato, 0.32f}, {C::lfoRate, 5.1f}}},
    FactoryPatch{"Brass Valves", Keys, true, false, {{C::waveA, 37}, {C::waveB, 30}, {C::sub, 3}, {C::cutoff, 970}, {C::resonance, 24},
                  {C::filterEnvelope, 1.9f}, {C::filterAttack, 83}, {C::filterDecay, 410}, {C::filterSustain, 61},
                  {C::ampAttack, 26}, {C::ampSustain, 87}, {C::ampRelease, 205}}},
    FactoryPatch{"Porcelain Chime", Keys, false, true, {{C::waveA, 0}, {C::waveB, 1}, {C::octaveB, 2}, {C::detune, 32}, {C::sub, 0},
                  {C::cutoff, 3700}, {C::drive, 3}, {C::filterEnvelope, 1.2f}, {C::filterDecay, 280}, {C::ampAttack, 4},
                  {C::ampDecay, 1120}, {C::ampSustain, 15}, {C::ampRelease, 550}}},

    FactoryPatch{"Dusk Strings", Duo, true, true, {{C::waveA, 33}, {C::waveB, 35}, {C::detune, 12}, {C::sub, 0}, {C::cutoff, 1110},
                  {C::drive, 9}, {C::ampAttack, 320}, {C::ampRelease, 1080}, {C::filterAttack, 540}, {C::filterEnvelope, 1.35f},
                  {C::filterSustain, 68}, {C::vibrato, 0.19f}, {C::filterMod, 1.25f}, {C::lfoRate, 1.7f}}},
    FactoryPatch{"Hollow Halo", Duo, true, false, {{C::waveA, 68}, {C::waveB, 76}, {C::detune, -15}, {C::sub, 13}, {C::cutoff, 760},
                  {C::resonance, 38}, {C::ampAttack, 89}, {C::ampRelease, 1440}, {C::filterEnvelope, 0.75f}, {C::filterAttack, 180},
                  {C::filterRelease, 1240}, {C::drive, 14}}},
    FactoryPatch{"Cloud Through Glass", Duo, true, true, {{C::waveA, 5}, {C::waveB, 20}, {C::octaveB, 1}, {C::noise, 15}, {C::sub, 0},
                  {C::cutoff, 1310}, {C::ampAttack, 710}, {C::ampRelease, 2100}, {C::filterEnvelope, 1.45f},
                  {C::filterAttack, 1100}, {C::filterSustain, 67}, {C::filterRelease, 1750}, {C::output, -10}}},
    FactoryPatch{"Open Stairwell", Duo, true, true, {{C::waveA, 22}, {C::waveB, 54}, {C::octaveB, 1}, {C::detune, 8}, {C::sub, 23},
                  {C::cutoff, 1260}, {C::ampAttack, 48}, {C::ampRelease, 845}, {C::filterEnvelope, 1.15f},
                  {C::filterAttack, 145}, {C::filterSustain, 52}, {C::drive, 13}}},
    FactoryPatch{"Low Orbit Swell", Duo, false, false, {{C::waveA, 4}, {C::waveB, 47}, {C::octaveB, -1}, {C::sub, 37}, {C::noise, 11},
                  {C::glide, 220}, {C::cutoff, 475}, {C::ampAttack, 920}, {C::ampRelease, 1850}, {C::filterAttack, 1300},
                  {C::filterEnvelope, 1.8f}, {C::filterSustain, 71}, {C::filterMod, 1.6f}, {C::lfoRate, 0.55f}}},
    FactoryPatch{"Receding Light", Duo, true, true, {{C::waveA, 26}, {C::waveB, 45}, {C::detune, -8}, {C::sub, 5},
                  {C::cutoff, 2670}, {C::resonance, 30}, {C::filterEnvelope, -1.65f}, {C::filterAttack, 780},
                  {C::filterDecay, 1450}, {C::filterSustain, 84}, {C::ampAttack, 180}, {C::ampRelease, 1370}}},

    FactoryPatch{"Distant Antenna", Textures, false, false, {{C::waveA, 6}, {C::waveB, 49}, {C::octaveB, 2}, {C::sync, 1}, {C::sub, 0},
                  {C::cutoff, 1160}, {C::resonance, 59}, {C::filterEnvelope, 1.3f}, {C::filterMod, 2.9f}, {C::vibrato, 1.18f},
                  {C::lfoRate, 2.4f}, {C::ampAttack, 240}, {C::ampRelease, 890}, {C::output, -12}}},
    FactoryPatch{"Grain Gust", Textures, false, true, {{C::levelA, 12}, {C::levelB, 0}, {C::sub, 0}, {C::noise, 100},
                  {C::cutoff, 1520}, {C::resonance, 48}, {C::filterEnvelope, 2.4f}, {C::filterAttack, 370},
                  {C::filterDecay, 1250}, {C::ampAttack, 260}, {C::ampRelease, 900}, {C::filterMod, 2.5f}}},
    FactoryPatch{"Spindle Sweep", Textures, false, false, {{C::waveA, 34}, {C::waveB, 83}, {C::glide, 270}, {C::sub, 0},
                  {C::cutoff, 185}, {C::resonance, 81}, {C::drive, 30}, {C::filterEnvelope, 4.8f}, {C::filterAttack, 570},
                  {C::filterDecay, 890}, {C::filterSustain, 27}, {C::ampAttack, 98}, {C::ampRelease, 750}, {C::output, -13}}},
    FactoryPatch{"Fault Line", Textures, true, false, {{C::waveA, 40}, {C::octaveA, -1}, {C::waveB, 80}, {C::octaveB, -1},
                  {C::detune, -39}, {C::sub, 57}, {C::noise, 19}, {C::cutoff, 430}, {C::drive, 67}, {C::resonance, 38},
                  {C::ampAttack, 140}, {C::ampRelease, 1550}, {C::filterMod, 2.4f}, {C::lfoRate, 0.78f}, {C::output, -13}}},
    FactoryPatch{"Spray Tick", Textures, false, true, {{C::waveA, 27}, {C::levelA, 23}, {C::levelB, 0}, {C::sub, 0}, {C::noise, 82},
                  {C::cutoff, 4100}, {C::resonance, 44}, {C::filterEnvelope, 0.7f}, {C::ampAttack, 2}, {C::ampDecay, 93},
                  {C::ampSustain, 0}, {C::ampRelease, 51}, {C::velocity, 92}}},
    FactoryPatch{"Reverse Pressure", Textures, false, true, {{C::waveA, 61}, {C::waveB, 35}, {C::octaveB, 1}, {C::sub, 0}, {C::noise, 42},
                  {C::cutoff, 2250}, {C::resonance, 55}, {C::filterEnvelope, -3.05f}, {C::filterAttack, 720}, {C::filterSustain, 93},
                  {C::ampAttack, 650}, {C::ampRelease, 75}, {C::filterMod, 2.7f}, {C::lfoRate, 0.5f}}},
    FactoryPatch{"Velour Sub", Bass, false, false, {{C::waveA, 0}, {C::levelB, 12}, {C::sub, 61}, {C::cutoff, 305}, {C::drive, 3},
                  {C::ampAttack, 19}, {C::ampRelease, 222}, {C::filterEnvelope, 0.16f}, {C::keyTrack, 26}}},
    FactoryPatch{"Worn Cog", Bass, false, false, {{C::waveA, 94}, {C::waveB, 45}, {C::levelB, 24}, {C::octaveB, -1}, {C::cutoff, 664},
                  {C::drive, 63}, {C::ampDecay, 160}, {C::ampSustain, 64}, {C::filterDecay, 83}, {C::filterEnvelope, 2.1f}}},
    FactoryPatch{"Afterhours Rubber", Bass, false, true, {{C::waveA, 32}, {C::waveB, 71}, {C::detune, 18}, {C::sub, 35}, {C::cutoff, 205},
                  {C::resonance, 72}, {C::filterEnvelope, 4.3f}, {C::filterDecay, 180}, {C::filterSustain, 5}, {C::glide, 67}}},
    FactoryPatch{"Pressboard Bass", Bass, false, true, {{C::waveA, 10}, {C::waveB, 22}, {C::octaveB, 1}, {C::levelB, 21},
                  {C::sub, 39}, {C::cutoff, 1230}, {C::ampDecay, 181}, {C::ampSustain, 28}, {C::velocity, 89}}},
    FactoryPatch{"Lower Rungs", Bass, true, false, {{C::waveA, 39}, {C::waveB, 13}, {C::octaveA, -1}, {C::levelB, 35},
                  {C::sub, 12}, {C::cutoff, 695}, {C::drive, 48}, {C::ampRelease, 101}}},
    FactoryPatch{"Sleek Octaves", Bass, false, true, {{C::waveA, 1}, {C::waveB, 52}, {C::octaveA, -1}, {C::levelB, 48},
                  {C::sub, 0}, {C::cutoff, 1070}, {C::glide, 181}, {C::ampAttack, 12}, {C::filterEnvelope, 0.69f}}},
    FactoryPatch{"Damp Circuit", Bass, false, false, {{C::waveA, 55}, {C::waveB, 56}, {C::detune, -19}, {C::cutoff, 490},
                  {C::filterEnvelope, -0.65f}, {C::filterAttack, 158}, {C::ampSustain, 92}, {C::drive, 45}, {C::output, -10}}},
    FactoryPatch{"Chisel Bark", Bass, false, true, {{C::waveA, 41}, {C::waveB, 63}, {C::octaveB, 1}, {C::sync, 1}, {C::levelB, 29},
                  {C::cutoff, 715}, {C::ampDecay, 217}, {C::ampSustain, 68}, {C::drive, 72}, {C::filterDecay, 77}, {C::output, -12}}},
    FactoryPatch{"Soft Landing", Bass, false, false, {{C::waveA, 8}, {C::waveB, 9}, {C::octaveA, -1}, {C::sub, 6}, {C::cutoff, 530},
                  {C::ampAttack, 56}, {C::ampRelease, 378}, {C::resonance, 9}, {C::drive, 11}, {C::velocity, 34}}},

    FactoryPatch{"Signal Flare", Leads, false, false, {{C::waveA, 37}, {C::waveB, 71}, {C::sync, 1}, {C::octaveB, 2}, {C::levelB, 73},
                  {C::cutoff, 840}, {C::resonance, 41}, {C::filterEnvelope, 3.7f}, {C::filterAttack, 67}, {C::filterDecay, 230}}},
    FactoryPatch{"Silver Piping", Leads, false, true, {{C::waveA, 0}, {C::waveB, 13}, {C::octaveB, 1}, {C::levelB, 15}, {C::sub, 0},
                  {C::cutoff, 2320}, {C::ampAttack, 78}, {C::vibrato, 1.2f}, {C::lfoRate, 5.8f}, {C::drive, 4}}},
    FactoryPatch{"Cinder Circuit", Leads, false, false, {{C::waveA, 86}, {C::waveB, 92}, {C::detune, -25}, {C::sub, 1}, {C::cutoff, 2850},
                  {C::resonance, 52}, {C::drive, 78}, {C::glide, 13}, {C::filterEnvelope, 1.1f}, {C::output, -12}}},
    FactoryPatch{"Twin Kites", Leads, true, true, {{C::waveA, 20}, {C::waveB, 68}, {C::levelB, 57}, {C::detune, 2}, {C::sub, 0},
                  {C::cutoff, 3890}, {C::ampAttack, 34}, {C::ampRelease, 302}, {C::vibrato, 0.63f}}},
    FactoryPatch{"Broken Sextant", Leads, false, true, {{C::waveA, 33}, {C::waveB, 96}, {C::octaveB, -1}, {C::detune, 35},
                  {C::cutoff, 2720}, {C::filterEnvelope, -1.8f}, {C::filterAttack, 141}, {C::filterSustain, 74}, {C::glide, 111}}},
    FactoryPatch{"Tapered Beam", Leads, false, false, {{C::waveA, 30}, {C::waveB, 9}, {C::octaveB, 1}, {C::detune, -2},
                  {C::cutoff, 1690}, {C::ampDecay, 566}, {C::ampSustain, 46}, {C::filterDecay, 175}, {C::filterSustain, 14}}},
    FactoryPatch{"Polar Relay", Leads, false, true, {{C::waveA, 52}, {C::waveB, 38}, {C::octaveB, 1}, {C::sync, 1}, {C::sub, 0},
                  {C::cutoff, 4350}, {C::drive, 49}, {C::filterMod, 2.6f}, {C::lfoRate, 11.2f}, {C::vibrato, 0.35f}}},
    FactoryPatch{"Slow Corner", Leads, false, true, {{C::waveA, 9}, {C::waveB, 55}, {C::detune, 14}, {C::sub, 12}, {C::glide, 240},
                  {C::cutoff, 2180}, {C::filterAttack, 174}, {C::ampAttack, 55}, {C::ampRelease, 330}}},
    FactoryPatch{"Bitten Reed", Leads, false, false, {{C::waveA, 98}, {C::waveB, 10}, {C::levelB, 25}, {C::noise, 11}, {C::cutoff, 1630},
                  {C::ampAttack, 24}, {C::filterEnvelope, 2.85f}, {C::filterDecay, 134}, {C::drive, 37}, {C::keyTrack, 78}}},
    FactoryPatch{"Sharp Orbit", Leads, true, false, {{C::waveA, 45}, {C::waveB, 75}, {C::octaveB, 1}, {C::levelB, 46}, {C::sub, 0},
                  {C::cutoff, 1670}, {C::resonance, 37}, {C::filterEnvelope, 2.4f}, {C::ampRelease, 239}, {C::filterMod, 1.55f}}},

    FactoryPatch{"Knuckle Tap", Plucks, false, false, {{C::waveA, 5}, {C::waveB, 32}, {C::octaveB, -1}, {C::noise, 10}, {C::cutoff, 800},
                  {C::ampAttack, 2}, {C::ampDecay, 74}, {C::ampSustain, 0}, {C::filterEnvelope, 1.8f}, {C::filterDecay, 41}}},
    FactoryPatch{"Ceramic Dice", Plucks, true, true, {{C::waveA, 0}, {C::waveB, 21}, {C::octaveB, 2}, {C::levelB, 29}, {C::sub, 0},
                  {C::cutoff, 3310}, {C::ampDecay, 121}, {C::ampSustain, 0}, {C::ampRelease, 80}, {C::drive, 5}}},
    FactoryPatch{"Glow Seed", Plucks, false, true, {{C::waveA, 30}, {C::waveB, 46}, {C::detune, -16}, {C::sub, 0}, {C::cutoff, 640},
                  {C::resonance, 52}, {C::filterEnvelope, 2.9f}, {C::filterDecay, 250}, {C::ampDecay, 435}, {C::ampSustain, 0}}},
    FactoryPatch{"Muted Wicker", Plucks, false, false, {{C::waveA, 76}, {C::waveB, 2}, {C::levelB, 55}, {C::sub, 15}, {C::cutoff, 1140},
                  {C::ampDecay, 162}, {C::ampSustain, 0}, {C::ampRelease, 58}, {C::filterEnvelope, 1.02f}}},
    FactoryPatch{"Cut Glass", Plucks, false, true, {{C::waveA, 14}, {C::waveB, 71}, {C::octaveB, 2}, {C::levelB, 22}, {C::sub, 0},
                  {C::cutoff, 4610}, {C::drive, 8}, {C::ampDecay, 226}, {C::ampSustain, 0}, {C::keyTrack, 80}}},
    FactoryPatch{"Nail and Thread", Plucks, false, false, {{C::waveA, 50}, {C::waveB, 49}, {C::detune, 26}, {C::noise, 17}, {C::cutoff, 855},
                  {C::filterEnvelope, 3.1f}, {C::filterDecay, 74}, {C::ampDecay, 357}, {C::ampSustain, 5}, {C::ampRelease, 251}}},
    FactoryPatch{"Drop Hammer", Plucks, false, true, {{C::waveA, 21}, {C::waveB, 80}, {C::octaveB, -1}, {C::sub, 49}, {C::noise, 24},
                  {C::cutoff, 2500}, {C::filterEnvelope, -2.4f}, {C::filterAttack, 106}, {C::ampDecay, 156}, {C::ampSustain, 0}}},
    FactoryPatch{"Little Spring", Plucks, true, false, {{C::waveA, 89}, {C::waveB, 73}, {C::levelB, 31}, {C::sub, 0}, {C::cutoff, 480},
                  {C::resonance, 78}, {C::filterEnvelope, 3.4f}, {C::filterDecay, 160}, {C::ampDecay, 295}, {C::ampSustain, 0}}},
    FactoryPatch{"Salt Cracker", Plucks, false, true, {{C::waveA, 54}, {C::levelA, 32}, {C::levelB, 15}, {C::noise, 55}, {C::sub, 0},
                  {C::cutoff, 2980}, {C::ampAttack, 2}, {C::ampDecay, 46}, {C::ampSustain, 0}, {C::ampRelease, 35}}},
    FactoryPatch{"Soft Spokes", Plucks, false, false, {{C::waveA, 2}, {C::waveB, 16}, {C::octaveB, 1}, {C::cutoff, 1110},
                  {C::ampDecay, 464}, {C::ampSustain, 0}, {C::ampRelease, 379}, {C::filterEnvelope, 0.36f}, {C::velocity, 95}}},

    FactoryPatch{"Ash Tines", Keys, false, true, {{C::waveA, 1}, {C::waveB, 42}, {C::octaveB, 1}, {C::levelB, 35}, {C::sub, 0},
                  {C::cutoff, 1330}, {C::ampDecay, 804}, {C::ampSustain, 36}, {C::ampRelease, 220}, {C::velocity, 95}}},
    FactoryPatch{"Loft Organ", Keys, true, true, {{C::waveA, 0}, {C::waveB, 9}, {C::octaveB, 2}, {C::levelB, 26}, {C::sub, 5},
                  {C::cutoff, 3030}, {C::ampSustain, 100}, {C::ampRelease, 78}, {C::velocity, 13}, {C::filterEnvelope, 0.23f}}},
    FactoryPatch{"Twin Felt", Keys, true, false, {{C::waveA, 13}, {C::waveB, 4}, {C::levelB, 65}, {C::sub, 0}, {C::cutoff, 982},
                  {C::ampDecay, 715}, {C::ampSustain, 48}, {C::ampRelease, 363}, {C::drive, 12}, {C::velocity, 87}}},
    FactoryPatch{"Amber Bell", Keys, false, true, {{C::waveA, 0}, {C::waveB, 2}, {C::octaveB, 2}, {C::detune, -34}, {C::cutoff, 2510},
                  {C::ampDecay, 1680}, {C::ampSustain, 10}, {C::ampRelease, 653}, {C::sub, 0}, {C::drive, 5}}},
    FactoryPatch{"Box Reeds", Keys, true, false, {{C::waveA, 66}, {C::waveB, 11}, {C::levelA, 45}, {C::levelB, 65}, {C::sub, 0}, {C::noise, 9},
                  {C::cutoff, 1790}, {C::filterEnvelope, 0.63f}, {C::ampAttack, 31}, {C::ampRelease, 148}}},
    FactoryPatch{"Pocket Clav", Keys, false, true, {{C::waveA, 48}, {C::waveB, 78}, {C::octaveB, 1}, {C::sub, 0}, {C::cutoff, 2410},
                  {C::ampAttack, 2}, {C::ampDecay, 276}, {C::ampSustain, 12}, {C::filterDecay, 57}, {C::ampRelease, 57}}},
    FactoryPatch{"Violet Bars", Keys, false, false, {{C::waveA, 3}, {C::waveB, 33}, {C::octaveB, 1}, {C::levelB, 25}, {C::cutoff, 1560},
                  {C::ampDecay, 1260}, {C::ampRelease, 525}, {C::ampSustain, 32}, {C::lfoRate, 6.3f}, {C::vibrato, 0.43f}}},
    FactoryPatch{"Tin Brass", Keys, true, true, {{C::waveA, 31}, {C::waveB, 37}, {C::sub, 0}, {C::cutoff, 760}, {C::filterEnvelope, 2.63f},
                  {C::filterAttack, 62}, {C::filterSustain, 65}, {C::ampAttack, 25}, {C::ampRelease, 115}, {C::velocity, 90}}},
    FactoryPatch{"Burnished Organ", Keys, false, false, {{C::waveA, 0}, {C::waveB, 55}, {C::octaveB, 1}, {C::levelB, 25},
                  {C::sub, 15}, {C::cutoff, 1950}, {C::drive, 63}, {C::ampSustain, 100}, {C::ampRelease, 69}}},
    FactoryPatch{"Rubber Mallets", Keys, true, true, {{C::waveA, 16}, {C::waveB, 4}, {C::sub, 5}, {C::cutoff, 620}, {C::drive, 12},
                  {C::filterEnvelope, 0.9f}, {C::filterDecay, 97}, {C::ampDecay, 326}, {C::ampSustain, 19}, {C::velocity, 98}}},

    FactoryPatch{"Snow Drapes", Duo, true, false, {{C::waveA, 28}, {C::waveB, 22}, {C::detune, 7}, {C::sub, 0}, {C::noise, 18},
                  {C::cutoff, 695}, {C::ampAttack, 690}, {C::ampRelease, 1450}, {C::filterAttack, 1110}, {C::filterSustain, 61}}},
    FactoryPatch{"Soft Contrails", Duo, true, true, {{C::waveA, 0}, {C::waveB, 6}, {C::octaveB, 1}, {C::detune, 19}, {C::sub, 0},
                  {C::cutoff, 1500}, {C::ampAttack, 435}, {C::ampRelease, 1860}, {C::vibrato, 0.33f}, {C::lfoRate, 0.64f}}},
    FactoryPatch{"Dry Rain", Duo, true, true, {{C::waveA, 55}, {C::waveB, 17}, {C::sub, 0}, {C::noise, 11}, {C::cutoff, 1170},
                  {C::ampAttack, 138}, {C::ampRelease, 779}, {C::filterAttack, 120}, {C::filterSustain, 5}, {C::filterDecay, 418}}},
    FactoryPatch{"Dune Shade", Duo, false, false, {{C::waveA, 17}, {C::waveB, 76}, {C::octaveA, -1}, {C::detune, -12},
                  {C::sub, 43}, {C::cutoff, 365}, {C::noise, 8}, {C::ampAttack, 790}, {C::filterAttack, 1220}, {C::ampRelease, 1910}}},
    FactoryPatch{"Blade Canopy", Duo, true, true, {{C::waveA, 40}, {C::waveB, 60}, {C::levelB, 52}, {C::sub, 0}, {C::cutoff, 1490},
                  {C::ampAttack, 210}, {C::ampRelease, 1005}, {C::resonance, 38}, {C::filterEnvelope, 2.22f}, {C::filterAttack, 500}}},
    FactoryPatch{"Vapor Stair", Duo, true, false, {{C::waveA, 30}, {C::waveB, 47}, {C::octaveB, 2}, {C::levelB, 32}, {C::sub, 7},
                  {C::cutoff, 815}, {C::ampAttack, 454}, {C::ampRelease, 2230}, {C::filterMod, 2.2f}, {C::lfoRate, 0.38f}}},
    FactoryPatch{"Sinking Linen", Duo, true, true, {{C::waveA, 10}, {C::waveB, 70}, {C::detune, -13}, {C::sub, 11}, {C::noise, 15},
                  {C::cutoff, 2950}, {C::filterEnvelope, -2.65f}, {C::filterAttack, 820}, {C::filterSustain, 90}, {C::ampRelease, 1240}}},
    FactoryPatch{"Cobalt Breath", Duo, true, false, {{C::waveA, 51}, {C::waveB, 4}, {C::octaveB, 1}, {C::sub, 4}, {C::noise, 23},
                  {C::cutoff, 640}, {C::filterAttack, 560}, {C::filterEnvelope, 3.1f}, {C::ampAttack, 285}, {C::ampRelease, 1490}}},
    FactoryPatch{"Quiet Kiln", Duo, false, true, {{C::waveA, 29}, {C::waveB, 33}, {C::detune, 17}, {C::glide, 370}, {C::sub, 4},
                  {C::cutoff, 940}, {C::ampAttack, 530}, {C::ampRelease, 1840}, {C::filterEnvelope, 0.76f}, {C::drive, 31}}},

    FactoryPatch{"Radio Flotilla", Textures, false, false, {{C::waveA, 20}, {C::waveB, 70}, {C::octaveB, 2}, {C::sync, 1}, {C::sub, 0},
                  {C::cutoff, 660}, {C::resonance, 76}, {C::filterMod, 3.8f}, {C::lfoRate, 4.18f}, {C::output, -12}}},
    FactoryPatch{"Velvet Static", Textures, false, true, {{C::waveA, 0}, {C::levelA, 26}, {C::levelB, 0}, {C::sub, 0}, {C::noise, 88},
                  {C::cutoff, 1440}, {C::ampAttack, 790}, {C::ampRelease, 2210}, {C::resonance, 27}, {C::filterMod, 1.9f}}},
    FactoryPatch{"Crane Call", Textures, false, false, {{C::waveA, 65}, {C::waveB, 15}, {C::octaveB, 1}, {C::detune, 25},
                  {C::sub, 0}, {C::cutoff, 1740}, {C::vibrato, 2.8f}, {C::lfoRate, 3.7f}, {C::glide, 389}, {C::filterEnvelope, 0.6f}}},
    FactoryPatch{"Brushed Steam", Textures, false, true, {{C::levelA, 11}, {C::levelB, 0}, {C::sub, 0}, {C::noise, 100},
                  {C::cutoff, 6200}, {C::filterEnvelope, -1.8f}, {C::filterAttack, 97}, {C::ampDecay, 220}, {C::ampSustain, 0}}},
    FactoryPatch{"Solder Drops", Textures, false, false, {{C::waveA, 80}, {C::waveB, 46}, {C::sync, 1}, {C::octaveB, 2}, {C::sub, 0},
                  {C::cutoff, 330}, {C::resonance, 86}, {C::filterEnvelope, 4.7f}, {C::filterDecay, 76},
                  {C::ampDecay, 160}, {C::ampSustain, 0}, {C::output, -13}}},
    FactoryPatch{"Deep Buoy", Textures, true, true, {{C::waveA, 8}, {C::waveB, 70}, {C::octaveA, -2}, {C::detune, -44}, {C::sub, 25},
                  {C::cutoff, 599}, {C::ampAttack, 167}, {C::ampRelease, 1950}, {C::vibrato, 1.4f}, {C::lfoRate, 0.29f}}},
    FactoryPatch{"Scattered Beacons", Textures, true, false, {{C::waveA, 88}, {C::waveB, 90}, {C::octaveB, 1}, {C::sub, 0}, {C::cutoff, 1460},
                  {C::resonance, 63}, {C::filterMod, 2.1f}, {C::lfoRate, 14.3f}, {C::ampDecay, 750}, {C::ampSustain, 22}}},
    FactoryPatch{"Sand Current", Textures, false, false, {{C::waveA, 45}, {C::levelA, 23}, {C::levelB, 0}, {C::sub, 0}, {C::noise, 81},
                  {C::cutoff, 530}, {C::resonance, 56}, {C::filterEnvelope, 3.5f}, {C::filterAttack, 1250}, {C::ampAttack, 410}}},
    FactoryPatch{"Threadbare Signal", Textures, false, true, {{C::waveA, 33}, {C::waveB, 58}, {C::octaveB, 1}, {C::noise, 39},
                  {C::cutoff, 3430}, {C::resonance, 50}, {C::filterEnvelope, -2.7f}, {C::filterAttack, 325},
                  {C::filterMod, 3.6f}, {C::vibrato, 1.95f}, {C::lfoRate, 7.1f}}}
};

static_assert([] {
    std::array<std::string_view, patches.size()> names;
    for (size_t index = 0; index < patches.size(); ++index)
    {
        names[index] = patches[index].name;
        for (size_t earlier = 0; earlier < index; ++earlier)
            if (names[earlier] == names[index]) return false;
    }
    return true;
}(), "Factory preset names must be unique.");

double edge(double phase, double step)
{
    // PolyBLEP correction around the wrap or pulse edge.
    if (phase < step)
    {
        const auto value = phase / step - 1;
        return -value * value;
    }
    if (phase > 1 - step)
    {
        const auto value = (phase - 1) / step + 1;
        return value * value;
    }
    return 0;
}

float waveform(double phase, double step, float position, bool bandlimitWrap = true)
{
    const auto wrap = bandlimitWrap ? edge(phase, step) : 0.0;
    const auto pulse = [phase, step, wrap](double width) {
        auto offset = phase - width;
        if (offset < 0) offset += 1;
        return (phase < width ? 1.0 : -1.0) + wrap - edge(offset, step) - (2 * width - 1);
    };
    const auto shape = position * 0.03f;
    if (shape >= 2)
        return static_cast<float>(pulse(std::lerp(0.5, 0.18, static_cast<double>(shape - 2))));
    const auto saw = 2 * phase - 1 - wrap;
    return static_cast<float>(shape < 1
        ? std::lerp(1 - 4 * std::abs(phase - 0.5), saw, static_cast<double>(shape))
        : std::lerp(saw, pulse(0.5), static_cast<double>(shape - 1)));
}

bool advance(double& phase, double step)
{
    phase += step;
    if (phase < 1) return false;
    phase -= 1;
    return true;
}

void setEnvelope(juce::ADSR& envelope, juce::ADSR::Parameters next)
{
    const auto& current = envelope.getParameters();
    if (current.attack != next.attack || current.decay != next.decay ||
        current.sustain != next.sustain || current.release != next.release)
        envelope.setParameters(next);
}
}

CopperDuo::CopperDuo() : ParameterEffect(true)
{
    mode = options("voices", "Voice mode", {"Mono", "Duo"});
    slope = options("slope", "Filter slope", {"24 dB/oct", "12 dB/oct"});
    for (size_t i = 0; i < controls.size(); ++i)
    {
        const auto& spec = parameters[i];
        controls[i] = amount(spec.id, spec.name, spec.low, spec.high, spec.step, spec.initial, spec.unit, spec.skew);
    }
    encoderMode = options("encoder-mode", "MIDI encoder mode", {"Absolute", "Relative 1", "Relative 2", "Relative 3"});
}

void CopperDuo::setStateInformation(const void* data, int size)
{
    if (size < static_cast<int>(sizeof(int))) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    if (stream.readInt() != 1) return;
    const auto bytes = stream.getNumBytesRemaining();
    if (bytes != parameterBytes() && bytes != parameterBytes() - static_cast<int64_t>(sizeof(float))) return;
    for (auto* parameter : getParameters())
    {
        // Old projects omit the last parameter and use the factory encoder mode.
        const auto value = stream.isExhausted() ? parameter->getDefaultValue() : stream.readFloat();
        if (std::isfinite(value)) parameter->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
    }
}

void CopperDuo::fillInPluginDescription(juce::PluginDescription& result) const
{
    result = describe("udaw.copper-duo", name, 358);
    result.category = "Synth";
    result.isInstrument = true;
    result.numInputChannels = 0;
}

bool CopperDuo::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    return layout.getMainInputChannelSet().isDisabled() &&
        (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono());
}

double CopperDuo::getTailLengthSeconds() const { return controls[ampRelease]->get() * 0.001 + 0.02; }

void CopperDuo::prepareToPlay(double sampleRate, int blockSize)
{
    rate = sampleRate;
    ampEnvelope.setSampleRate(rate);
    toneEnvelope.setSampleRate(rate);
    ampEnvelope.setParameters(ampEnvelope.getParameters());
    toneEnvelope.setParameters(toneEnvelope.getParameters());
    ladder.prepare({rate, static_cast<juce::uint32>(blockSize), 1});
    reset();
}

void CopperDuo::reset()
{
    channels = {};
    primary = secondary = {};
    noteOrder = 0;
    ampEnvelope.reset();
    toneEnvelope.reset();
    ladder.reset();
    phaseA = phaseB = phaseSub = phaseLfo = 0;
    pitchA = pitchB = 0;
    noteVelocity.reset(rate, 0.005);
    noteVelocity.setCurrentAndTargetValue(0);
    syncCorrection = 0;
    resetOscillatorB = false;
    gate = wasDuo = false;
    rng = 0xc012af17u;
    filterTick = 0;
    displayedNotes.store(-1, std::memory_order_relaxed);
    for (auto& sample : scope) sample.store(0, std::memory_order_relaxed);
    scopeCursor.store(0, std::memory_order_relaxed);
    scopeDecimation = 0;
}

void CopperDuo::selectNotes(bool duo)
{
    Note latest, lowest, highest;
    for (const auto& channel : channels)
        for (const auto& note : channel.notes)
            if (note.key >= 0)
            {
                if (note.order > latest.order) latest = note;
                if (lowest.key < 0 || note.key < lowest.key || (note.key == lowest.key && note.order > lowest.order))
                    lowest = note;
                if (note.key > highest.key || (note.key == highest.key && note.order > highest.order))
                    highest = note;
            }
    if (latest.key < 0)
    {
        if (gate)
        {
            gate = false;
            ampEnvelope.noteOff();
            toneEnvelope.noteOff();
            displayedNotes.store(-1, std::memory_order_relaxed);
        }
        return;
    }

    primary = duo ? lowest : latest;
    secondary = duo ? highest : primary;
    const auto velocity = primary.order >= secondary.order ? primary.velocity : secondary.velocity;
    noteVelocity.setTargetValue(velocity);
    if (!gate)
    {
        if (!ampEnvelope.isActive())
        {
            pitchA = primary.key;
            pitchB = secondary.key;
            noteVelocity.setCurrentAndTargetValue(velocity);
        }
        gate = true;
        ampEnvelope.noteOn();
        toneEnvelope.noteOn();
    }
    displayedNotes.store(primary.key | (secondary.key << 8), std::memory_order_relaxed);
}

void CopperDuo::applyMidi(const juce::MidiMessage& message, bool duo)
{
    if (message.getChannel() == 0) return;
    const auto index = static_cast<size_t>(message.getChannel() - 1);
    auto& channel = channels[index];
    if (message.isNoteOn())
    {
        const auto key = message.getNoteNumber();
        channel.notes[static_cast<size_t>(key)] = {key, static_cast<int>(index), ++noteOrder, message.getFloatVelocity(), true};
    }
    else if (message.isNoteOff())
    {
        auto& note = channel.notes[static_cast<size_t>(message.getNoteNumber())];
        if (channel.sustain) note.down = false;
        else note = {};
    }
    else if (message.isPitchWheel())
    {
        channel.bend = static_cast<float>(message.getPitchWheelValue() - 8192) / 8192;
        return;
    }
    else if (message.isControllerOfType(1))
    {
        channel.modulation = message.getControllerValue() / 127.0f;
        return;
    }
    else if (message.isControllerOfType(64))
    {
        channel.sustain = message.isSustainPedalOn();
        if (!channel.sustain)
            for (auto& note : channel.notes)
                if (!note.down) note = {};
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        channel.notes.fill({});
        channel.sustain = false;
    }
    else return;

    selectNotes(duo);
    if (message.isAllSoundOff() && !gate)
    {
        ampEnvelope.reset();
        toneEnvelope.reset();
        ladder.reset();
    }
}

bool CopperDuo::applyMappedController(int cc, int value)
{
    const auto encoder = std::find_if(encoders.begin(), encoders.end(), [cc](const auto& entry) { return entry.first == cc; });
    const auto fader = std::find_if(faders.begin(), faders.end(), [cc](const auto& entry) { return entry.first == cc; });
    if (encoder == encoders.end() && fader == faders.end()) return false;
    auto& parameter = *controls[encoder != encoders.end() ? encoder->second : fader->second];
    const auto previous = parameter.convertTo0to1(parameter.get());
    auto target = value / 127.0f;
    const auto relative = encoder != encoders.end() ? encoderMode->getIndex() : 0;
    if (relative != 0)
    {
        constexpr std::array centers {0, 64, 0, 16};
        auto steps = value - centers[static_cast<size_t>(relative)];
        if (relative == 2 && value >= 64) steps -= 128;
        if (steps == 0 || std::abs(steps) > 3) return false;
        target = std::clamp(previous + steps / 127.0f, 0.0f, 1.0f);
        if (parameter.convertFrom0to1(target) == parameter.get())
            target = parameter.convertTo0to1(parameter.get() + std::copysign(parameter.getNormalisableRange().interval, static_cast<float>(steps)));
    }
    target = parameter.convertTo0to1(parameter.convertFrom0to1(target));
    if (target == previous) return false;
    parameter.setValueNotifyingHost(target);
    return true;
}

void CopperDuo::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    audio.clear();
    if (audio.getNumChannels() == 0) return;
    const Sound* preview = nullptr;
    if (!isNonRealtime())
    {
        // Reuse the last complete snapshot if the editor is publishing a new one.
        const std::unique_lock lock(auditionMutex, std::try_to_lock);
        if (lock.owns_lock()) renderAudition = audition;
        if (renderAudition) preview = &*renderAudition;
    }
    std::array<float, controlCount> values;
    const auto updateControls = [&] {
        for (size_t i = 0; i < controls.size(); ++i)
            values[i] = preview ? controls[i]->convertFrom0to1((*preview)[i + 2]) : controls[i]->get();
        setEnvelope(ampEnvelope, {values[ampAttack] * 0.001f, values[ampDecay] * 0.001f,
                                  values[ampSustain] * 0.01f, values[ampRelease] * 0.001f});
        setEnvelope(toneEnvelope, {values[filterAttack] * 0.001f, values[filterDecay] * 0.001f,
                                   values[filterSustain] * 0.01f, values[filterRelease] * 0.001f});
        ladder.setResonance(values[resonance] * 0.01f);
        ladder.setDrive(1 + values[drive] * 0.03f);
    };
    updateControls();
    const auto wideFilter = preview ? (*preview)[1] >= 0.5f : slope->getIndex() != 0;
    ladder.setMode(wideFilter ? juce::dsp::LadderFilterMode::LPF12 : juce::dsp::LadderFilterMode::LPF24);
    const auto duo = preview ? (*preview)[0] >= 0.5f : mode->getIndex() != 0;
    if (gate && duo != wasDuo) selectNotes(duo);
    wasDuo = duo;

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : left;
    const auto count = audio.getNumSamples();
    int rendered = 0;
    for (const auto event : midi)
    {
        if (event.samplePosition >= count) break;
        if (event.numBytes > 3 || event.data[0] >= 0xf0) continue;
        const auto next = std::max(rendered, event.samplePosition);
        render(left, right, rendered, next, values);
        const auto message = event.getMessage();
        if (!preview && message.isController() && applyMappedController(message.getControllerNumber(), message.getControllerValue()))
            updateControls();
        else
            applyMidi(message, duo);
        rendered = next;
    }
    render(left, right, rendered, count, values);
}

void CopperDuo::render(float* left, float* right, int begin, int end, const std::array<float, controlCount>& values)
{
    const auto glideStep = values[glide] > 0 ? 1 - std::exp(-1 / (rate * values[glide] * 0.001)) : 1;
    const auto& channelA = channels[static_cast<size_t>(primary.channel)];
    const auto& channelB = channels[static_cast<size_t>(secondary.channel)];
    const auto lfoIncrement = values[lfoRate] / rate;
    const auto level = juce::Decibels::decibelsToGain(values[output]) * 0.72f;
    const auto driveAmount = 1 + values[drive] * 0.024f;
    const auto level1 = values[levelA] * 0.006f, level2 = values[levelB] * 0.006f;
    const auto levelSub = values[sub] * 0.004f, levelNoise = values[noise] * 0.0025f;
    const auto previousCursor = scopeCursor.load(std::memory_order_relaxed);
    auto cursor = previousCursor;
    for (int i = begin; i < end; ++i)
    {
        float sample = 0;
        if (ampEnvelope.isActive())
        {
            const auto mod = static_cast<float>(1 - 4 * std::abs(phaseLfo - 0.5)) * channelA.modulation;
            pitchA += glideStep * (primary.key - pitchA);
            pitchB += glideStep * (secondary.key - pitchB);
            const auto vibratoSemitones = values[vibrato] * mod;
            const auto pitchOffsetA = 12 * values[octaveA] + 2 * channelA.bend + vibratoSemitones;
            const auto pitchOffsetB = 12 * values[octaveB] + 2 * channelB.bend + vibratoSemitones + values[detune] * 0.01f;
            const auto referenceStep = 440.0 / rate;
            const auto stepA = std::min(0.45, referenceStep * std::exp2((pitchA + pitchOffsetA - 69) / 12));
            const auto stepB = std::min(0.45, referenceStep * std::exp2((pitchB + pitchOffsetB - 69) / 12));
            const auto hardSync = values[sync] > 0 && !wasDuo && phaseA + stepA >= 1;
            const auto resetAt = hardSync ? (1 - phaseA) / stepA : 1.0;
            const auto naturalWrap = !resetOscillatorB && (!hardSync || phaseB + stepB * resetAt >= 1);
            auto oscillatorB = waveform(phaseB, stepB, values[waveB], naturalWrap) + syncCorrection;
            syncCorrection = 0;
            resetOscillatorB = hardSync;
            if (hardSync)
            {
                // Apply a two-sample PolyBLEP at the actual reset, including fractional phase overshoot.
                const auto before = phaseB + stepB * resetAt;
                const auto halfJump = 0.5f * (waveform(0, 0, values[waveB]) - waveform(before - std::floor(before), 0, values[waveB]));
                const auto after = 1 - resetAt;
                oscillatorB += halfJump * static_cast<float>(after * after);
                syncCorrection = -halfJump * static_cast<float>(resetAt * resetAt);
                phaseB = stepB * after;
            }
            else
                advance(phaseB, stepB);
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            const auto random = static_cast<float>(rng >> 8) * (1.0f / 8388608.0f) - 1;
            const auto raw = waveform(phaseA, stepA, values[waveA]) * level1 + oscillatorB * level2 +
                             waveform(phaseSub, stepA * 0.5, 200.0f / 3) * levelSub + random * levelNoise;
            const auto tone = toneEnvelope.getNextSample();
            if (--filterTick <= 0)
            {
                const auto octave = values[filterEnvelope] * tone + values[filterMod] * mod +
                    static_cast<float>(pitchA - 60) * values[keyTrack] / 1200;
                ladder.setCutoffFrequencyHz(std::clamp(values[cutoff] * std::exp2(octave), 20.0f, static_cast<float>(rate * 0.4)));
                filterTick = 16;
            }
            const auto filtered = ladder.tick(raw) * driveAmount;
            const auto touch = std::lerp(1.0f, noteVelocity.getNextValue(), values[velocity] * 0.01f);
            sample = filtered / std::sqrt(1 + filtered * filtered) * ampEnvelope.getNextSample() * touch * level;
            advance(phaseA, stepA);
            advance(phaseSub, stepA * 0.5);
        }
        advance(phaseLfo, lfoIncrement);
        left[i] = right[i] = sample;
        if (++scopeDecimation == 5)
        {
            scopeDecimation = 0;
            scope[cursor % scopeSize].store(sample, std::memory_order_relaxed);
            ++cursor;
        }
    }
    if (cursor != previousCursor) scopeCursor.store(cursor, std::memory_order_release);
}

CopperDuo::Sound CopperDuo::captureSound() const
{
    Sound sound;
    const auto& all = getParameters();
    for (size_t i = 0; i < sound.size(); ++i)
        sound[i] = all[static_cast<int>(i)]->getValue();
    return sound;
}

void CopperDuo::applySound(const Sound& sound)
{
    const auto& all = getParameters();
    for (size_t i = 0; i < sound.size(); ++i)
    {
        auto& parameter = *all[static_cast<int>(i)];
        if (sound[i] == parameter.getValue()) continue;
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost(sound[i]);
        parameter.endChangeGesture();
    }
}

CopperDuo::Sound CopperDuo::factorySound(size_t index) const
{
    const auto& preset = patches[index];
    Sound sound;
    sound[0] = mode->convertTo0to1(preset.duo ? 1.0f : 0.0f);
    sound[1] = slope->convertTo0to1(preset.wideFilter ? 1.0f : 0.0f);
    for (size_t i = 0; i < controls.size(); ++i)
        sound[i + 2] = controls[i]->convertTo0to1(preset.values[i]);
    return sound;
}

void CopperDuo::auditionSound(const Sound& sound)
{
    const std::scoped_lock lock(auditionMutex);
    audition = sound;
}

void CopperDuo::finishAudition(bool use)
{
    if (use)
    {
        std::optional<Sound> selected;
        {
            const std::scoped_lock lock(auditionMutex);
            selected = audition;
        }
        // Keep auditioning until the committed sound is in place.
        if (selected) applySound(*selected);
    }
    const std::scoped_lock lock(auditionMutex);
    audition.reset();
}

std::optional<CopperDuo::Sound> CopperDuo::readSoundPreset(const juce::File& file)
{
    std::array<char, 2 * sizeof(juce::int32) + Sound{}.size() * sizeof(float)> bytes {};
    juce::FileInputStream source(file);
    if (!file.hasFileExtension(presetExtension) || !source.openedOk() ||
        source.getTotalLength() != static_cast<juce::int64>(bytes.size()) ||
        source.read(bytes.data(), static_cast<int>(bytes.size())) != static_cast<int>(bytes.size()))
        return {};
    juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
    if (stream.readInt() != presetMagic || stream.readInt() != presetVersion) return {};
    Sound sound {};
    for (auto& value : sound)
    {
        value = stream.readFloat();
        if (!std::isfinite(value) || value < 0.0f || value > 1.0f) return {};
    }
    return sound;
}

juce::String CopperDuo::saveSoundPreset(const juce::File& file) const
{
    return writeSoundPreset(file, captureSound());
}

juce::String CopperDuo::writeSoundPreset(const juce::File& file, const Sound& sound)
{
    if (!file.hasFileExtension(presetExtension))
        return "Use the .udawcopperduo extension for Copper Duo presets.";
    juce::MemoryOutputStream bytes;
    bytes.writeInt(presetMagic);
    bytes.writeInt(presetVersion);
    for (const auto value : sound) bytes.writeFloat(value);
    juce::TemporaryFile pending(file);
    if (!pending.getFile().replaceWithData(bytes.getData(), bytes.getDataSize()) ||
        !pending.overwriteTargetFileWithTemporary())
        return "Could not save the preset.";
    return {};
}

juce::String CopperDuo::loadSoundPreset(const juce::File& file)
{
    if (const auto sound = readSoundPreset(file))
    {
        applySound(*sound);
        return {};
    }
    return "Could not read the preset.";
}

class CopperDuo::Editor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor(CopperDuo& synth) : AudioProcessorEditor(synth), effect(synth)
    {
        addAndMakeVisible(page);
        for (auto* group : groups) { group->useFaceplateFrame(); page.addAndMakeVisible(*group); }
        display.setComponentID("copper-signal-display");
        page.addAndMakeVisible(display);
        configureAction(open, "Open...", "Open a saved Copper Duo preset.", "copper-open");
        configureAction(save, "Save...", "Save the current Copper Duo sound.", "copper-save");
        instrumentPanel::useFooterIcon(open, instrumentPanel::FooterAction::open);
        instrumentPanel::useFooterIcon(save, instrumentPanel::FooterAction::save);
        open.onClick = [this] { choosePreset(false); };
        save.onClick = [this] { choosePreset(true); };
        page.addAndMakeVisible(presetName);
        presetName.customName = [this] {
            return namedPatch && namedPatch->first == draft.values() ? namedPatch->second : tr("Custom");
        };
        instrumentPanel::configureSynthPresetName(presetName, patches, [this](size_t i) { return effect.factorySound(i); },
                                                 [this] { return draft.values(); });
        patchStatus.setColour(juce::Label::textColourId, reverbLab::mint);
        patchStatus.setBorderSize({});
        patchStatus.setInterceptsMouseClicks(false, false);
        page.addAndMakeVisible(patchStatus);
        for (auto* selector : {&voiceSelector, &slopeSelector, &encoderSelector})
            page.addAndMakeVisible(*selector);
        voiceSelector.bind(draft.parameter(*effect.mode));
        slopeSelector.bind(draft.parameter(*effect.slope));
        encoderSelector.bind(*effect.encoderMode);

        const std::array<std::span<const Control>, 4> order {oscillatorControls, filterControls, envelopeControls, performanceControls};
        for (size_t panel = 0; panel < groups.size(); ++panel)
            for (const auto control : order[panel])
            {
                auto cell = std::make_unique<Cell>(*groups[panel], draft.parameter(*effect.controls[control]), look, control);
                fields[panel].push_back(std::move(cell));
            }
        page.layout = [this](juce::Rectangle<int> area) {
            using Layout = instrumentPanel::SynthControls;
            constexpr auto gap = SettingsPanel::padding;
            const auto screen = area.removeFromTop(Layout::displayHeight);
            display.setBounds(screen);
            presetName.placeOnScreen(screen.toFloat());
            patchStatus.setBounds(Layout::statusBounds(screen));
            area.removeFromTop(gap);
            auto controls = area.removeFromTop(instrumentPanel::SpaceControls::selectorHeight);
            constexpr auto groupGap = instrumentPanel::SpaceControls::groupGap;
            const int width = voiceSelector.preferredWidth() + slopeSelector.preferredWidth() + encoderSelector.preferredWidth() + 2 * groupGap;
            controls = controls.withSizeKeepingCentre(width, controls.getHeight());
            for (auto* selector : {&voiceSelector, &slopeSelector, &encoderSelector})
            {
                selector->setBounds(controls.removeFromLeft(selector->preferredWidth()));
                controls.removeFromLeft(groupGap);
            }
            area.removeFromTop(gap);
            constexpr std::array columns {3, 3, 3, 2};
            const auto panels = Layout::panelBounds(area, columns);
            for (size_t i = 0; i < groups.size(); ++i)
            {
                groups[i]->setBounds(panels[i]);
                auto content = groups[i]->contentBounds();
                const auto columnCount = static_cast<size_t>(columns[i]);
                for (size_t row = 0; row < fields[i].size(); row += columnCount)
                {
                    auto strip = SettingsPanel::nextRow(content, instrumentPanel::compactKnobHeight);
                    for (size_t col = 0; col < columnCount && row + col < fields[i].size(); ++col)
                        fields[i][row + col]->place(SettingsPanel::nextColumn(strip, static_cast<int>(columnCount - col)));
                }
            }
        };
        setSize(instrumentPanel::SynthControls::width, instrumentPanel::SpaceControls::height
                - instrumentPanel::footerHeight - 2 * reverbLab::faceplateInset);
        startTimerHz(24);
        configurePresets();
    }

    ~Editor() override
    {
        effect.finishAudition(false);
    }

    void resized() override
    {
        if (presets) presets->layoutFooter();
        else page.setBounds(getLocalBounds());
        instrumentPanel::layoutFileButtons(getLocalBounds(), open, save);
    }

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

private:
    class OscillatorSyncSwitch final : public juce::Slider
    {
    public:
        explicit OscillatorSyncSwitch(const juce::String& name)
        {
            look.names = {tr("Off"), tr("On")};
            look.useWideStops = true;
            look.captionSize = 10.f;
            look.captionInk = reverbLab::ink;
            look.selectedInk = juce::Colour(0xff914b10);
            setLookAndFeel(&look);
            setComponentID("copper-oscillator-sync");
            setTitle(name);
            setTooltip(tr("Reset oscillator B on oscillator A in Mono mode."));
            setSliderStyle(LinearHorizontal);
            setTextBoxStyle(NoTextBox, false, 0, 0);
            setScrollWheelEnabled(false);
            setWantsKeyboardFocus(true);
        }

        ~OscillatorSyncSwitch() override { setLookAndFeel(nullptr); }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!event.mods.isLeftButtonDown()) return;
            if (isShowing()) grabKeyboardFocus();
            toggle();
        }

        void mouseDrag(const juce::MouseEvent&) override {}
        void mouseUp(const juce::MouseEvent&) override {}

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
            {
                toggle();
                return true;
            }
            if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
            {
                setValue(key == juce::KeyPress::rightKey ? 1 : 0, juce::sendNotificationSync);
                return true;
            }
            return juce::Slider::keyPressed(key);
        }

    private:
        void toggle() { setValue(1 - getValue(), juce::sendNotificationSync); }

        PedalSliderSwitchLook look;
    };

    struct Cell
    {
        struct Legend final : juce::Label
        {
            void paint(juce::Graphics& g) override
            {
                const auto area = getLocalBounds().reduced(4, 0);
                const auto caption = getText();
                auto labelFont = getFont();
                const auto width = juce::GlyphArrangement::getStringWidth(labelFont, caption);
                if (width > area.getWidth()) labelFont = labelFont.withHorizontalScale(area.getWidth() / width);
                g.setFont(labelFont);
                g.setColour(findColour(juce::Label::textColourId));
                g.drawText(caption, area, juce::Justification::centred, false);
            }
        };

        Cell(SettingsPanel& owner, juce::RangedAudioParameter& param, juce::LookAndFeel& look, Control control)
        {
            const auto name = param.getName(80);
            SettingsPanel::styleLabel(label, {});
            label.setColour(juce::Label::textColourId, reverbLab::ink);
            label.setText(name, juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centred);
            owner.addAndMakeVisible(label);
            if (control == sync)
            {
                slide = std::make_unique<OscillatorSyncSwitch>(name);
                owner.addAndMakeVisible(*slide);
                attachment = std::make_unique<juce::SliderParameterAttachment>(param, *slide);
                return;
            }

            SettingsPanel::styleParameterSlider(knob, look, name, true);
            if (control == waveA || control == waveB)
                knob.setTooltip(tr("Morph from triangle through saw and square to pulse."));
            owner.addAndMakeVisible(knob);
            attachment = std::make_unique<juce::SliderParameterAttachment>(param, knob);
        }

        ~Cell() { knob.setLookAndFeel(nullptr); }
        void place(juce::Rectangle<int> area)
        {
            if (slide)
            {
                auto body = area.removeFromTop(instrumentPanel::compactKnobSize);
                slide->setBounds(body.withSizeKeepingCentre(48, SettingsPanel::rowHeight));
                label.setBounds(area.withTrimmedTop(instrumentPanel::knobLabelGap));
            }
            else instrumentPanel::placeCompactKnob(area, knob, label);
            label.setBounds(label.getBounds().expanded(SettingsPanel::padding / 2, 0));
        }

        Legend label;
        ValueHintSlider knob;
        std::unique_ptr<OscillatorSyncSwitch> slide;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
    };

    struct SignalDisplay final : juce::Component
    {
        explicit SignalDisplay(const CopperDuo& synth) : effect(synth) {}
        void paint(juce::Graphics& g) override
        {
            const auto copper = juce::Colour(0xffe5a574);
            auto frame = getLocalBounds().toFloat().reduced(0.5f);
            reverbLab::screen(g, frame);
            auto body = frame.reduced(18, 10);
            body.removeFromLeft(body.getWidth() / 2);
            auto readout = body.removeFromRight(142);
            const auto key = effect.displayedNotes.load(std::memory_order_relaxed);
            g.setColour(reverbLab::mint);
            g.setFont(juce::FontOptions(11));
            g.drawText(tr("Oscillator notes"), readout.removeFromTop(16), juce::Justification::centredLeft, false);
            g.setColour(copper);
            g.setFont(juce::FontOptions(21, juce::Font::bold));
            const auto noteName = [](int number) { return juce::MidiMessage::getMidiNoteName(number, true, true, 4); };
            const auto notes = key >= 0 ? noteName(key & 127) + "  /  " + noteName(key >> 8) : tr("Ready");
            g.drawText(notes, readout, juce::Justification::centredLeft, false);
            body.removeFromRight(12);
            g.setColour(grid.withAlpha(0.65f));
            for (int i = 0; i <= 8; ++i)
            {
                const auto x = body.getX() + body.getWidth() * i / 8;
                g.drawVerticalLine(static_cast<int>(x), body.getY(), body.getBottom());
            }
            g.drawHorizontalLine(static_cast<int>(body.getCentreY()), body.getX(), body.getRight());
            juce::Path signal;
            const auto cursor = effect.scopeCursor.load(std::memory_order_acquire);
            for (size_t i = 0; i < scopeSize; ++i)
            {
                const auto value = effect.scope[(cursor + i) % scopeSize].load(std::memory_order_relaxed);
                const auto x = body.getX() + body.getWidth() * static_cast<float>(i) / static_cast<float>(scopeSize - 1);
                const auto y = body.getCentreY() - body.getHeight() * 0.49f * std::clamp(value * 2.5f, -1.0f, 1.0f);
                if (i == 0) signal.startNewSubPath(x, y);
                else signal.lineTo(x, y);
            }
            g.setColour(copper.withAlpha(0.90f));
            g.strokePath(signal, juce::PathStrokeType(1.5f));
        }
        const CopperDuo& effect;
    };

    static void drawVoiceIcon(juce::Graphics& g, int choice)
    {
        const auto wave = [&g](float y) {
            juce::Path path;
            path.startNewSubPath(-9.f, y + 2.f);
            path.quadraticTo(-4.5f, y - 7.f, 0.f, y);
            path.quadraticTo(4.5f, y + 7.f, 9.f, y - 2.f);
            g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
        };
        if (choice == 0) wave(0.f);
        else { wave(-4.5f); wave(4.5f); }
    }

    static void drawSlopeIcon(juce::Graphics& g, int choice)
    {
        juce::Path path;
        path.startNewSubPath(-10.f, -4.f);
        path.lineTo(-3.f, -4.f);
        path.quadraticTo(0.f, -4.f, 2.f, -1.f);
        path.lineTo(choice == 0 ? 7.f : 11.f, 8.f);
        g.strokePath(path, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine(-10.f, 8.f, -5.f, 8.f, 1.f);
    }

    static void drawEncoderIcon(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawEllipse(-7.5f, -7.5f, 15.f, 15.f, 1.5f);
            g.drawLine(0.f, 0.f, 3.5f, -4.f, 1.6f);
            return;
        }
        juce::Path arrow;
        arrow.addCentredArc(0.f, 0.f, 8.5f, 8.5f, 0.f, 0.65f, 5.43f, true);
        arrow.startNewSubPath(-8.5f, -2.2f);
        arrow.lineTo(-6.4f, -5.7f);
        arrow.lineTo(-2.1f, -5.4f);
        g.strokePath(arrow, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        for (int mark = 0; mark < choice; ++mark)
            g.fillEllipse((mark - (choice - 1) * .5f) * 3.5f - 1.2f, -.9f, 2.4f, 2.4f);
    }

    void configureAction(juce::TextButton& button, const char* caption, const char* hint, const char* id)
    {
        styleButton(button);
        setUiCaption(button, caption);
        setUiTitle(button, caption);
        setUiTooltip(button, hint);
        button.setComponentID(id);
        addAndMakeVisible(button);
    }

    void configurePresets()
    {
        SoundPresetBrowser::Options options {"Copper Duo presets", "Find a factory patch or open one you saved.",
                                             TrackBadge::midi, "copper-preset", {}, {}};
        for (const auto* group : patchGroups) options.groups.push_back(tr(group));
        for (size_t i = 0; i < patches.size(); ++i)
        {
            const auto group = static_cast<size_t>(patches[i].group);
            options.factory.push_back({tr(patches[i].name), options.groups[group], {}, group, i});
        }
        options.sidePanel = true;
        options.instrument = true;
        auto content = std::make_unique<SoundPresetBrowser>(scanner, effect.browserState, std::move(options));
        auto* view = content.get();
        view->onPreview = [this](const SoundPresetBrowser::Patch& patch) -> juce::String {
            const auto sound = patch.isFactory() ? std::optional{effect.factorySound(patch.preset)}
                                                 : effect.readSoundPreset(patch.file);
            if (!sound) return "Could not read the preset.";
            draft.select(*sound);
            if (!patch.isFactory()) namedPatch = std::pair{draft.values(), patch.name};
            presetName.refresh();
            return {};
        };
        view->onUse = [this](const SoundPresetBrowser::Patch& patch) {
            if (!patch.isFactory()) lastPreset = patch.file;
            showPresetStatus(trf("Loaded preset {0}.", {patch.name}));
        };
        presets = std::make_unique<PluginPresetPanel>(*this, page, effect.presetPanelOpen, std::move(content),
                                                      "copper-browse", "copper-preset-browser");
        presets->refreshLibrary = [this, view] {
            const auto workspace = userWorkspace::root().getChildFile(userWorkspace::copperDuoPresets);
            view->refreshSaved({workspace, {}, lastPreset == juce::File{} ? juce::File{} : lastPreset.getParentDirectory(), presetExtension});
        };
        draft.onPreview = [this](const Sound& values) {
            effect.auditionSound(values);
        };
        const auto finish = [this](bool keep) {
            draft.finish(keep);
            effect.finishAudition(false);
        };
        presets->usePresetFooter("copper-preset", [finish] { finish(false); }, [finish] { finish(true); });
    }

    void choosePreset(bool saving)
    {
        if (chooser) return;
        const auto directory = lastPreset == juce::File{} ? userWorkspace::folder(userWorkspace::copperDuoPresets)
                                                          : lastPreset.getParentDirectory();
        const auto suggested = saving ? directory.getChildFile("Copper Duo" + juce::String(presetExtension)) : directory;
        chooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save Copper Duo preset" : "Open Copper Duo preset"),
                                                     suggested, "*" + juce::String(presetExtension), true, false, this);
        using Flags = juce::FileBrowserComponent;
        page.setEnabled(false);
        open.setEnabled(false);
        save.setEnabled(false);
        chooser->launchAsync(Flags::canSelectFiles | (saving ? Flags::saveMode | Flags::warnAboutOverwriting : Flags::openMode),
            [safe = juce::Component::SafePointer<Editor>(this), saving](const juce::FileChooser& picker) {
                const auto file = picker.getResult();
                juce::MessageManager::callAsync([safe, file, saving] {
                    if (auto* editor = safe.getComponent()) editor->presetChosen(file, saving);
                });
            });
    }

    void presetChosen(const juce::File& file, bool saving)
    {
        chooser.reset();
        page.setEnabled(true);
        open.setEnabled(true);
        save.setEnabled(true);
        if (file == juce::File{}) return;
        juce::String error;
        if (saving) error = effect.writeSoundPreset(file, draft.values());
        else if (const auto sound = effect.readSoundPreset(file))
        {
            presets->clearPresetSelection();
            draft.select(*sound);
            namedPatch = std::pair{draft.values(), file.getFileNameWithoutExtension()};
            presetName.refresh();
        }
        else error = "Could not read the preset.";
        if (error.isEmpty()) lastPreset = file;
        showPresetStatus(error.isNotEmpty() ? tr(error)
            : trf(saving ? "Saved preset {0}." : "Loaded preset {0}.", {file.getFileNameWithoutExtension()}));
    }

    void showPresetStatus(const juce::String& message)
    {
        patchStatus.setText(message, juce::dontSendNotification);
        patchStatus.setTooltip(message);
    }

    void timerCallback() override { display.repaint(); }

    static constexpr std::array oscillatorControls {waveA, waveB, octaveA, octaveB, levelA, levelB, detune, sync};
    static constexpr std::array filterControls {sub, noise, cutoff, resonance, drive, keyTrack, filterEnvelope};
    static constexpr std::array envelopeControls {ampAttack, filterAttack, ampDecay, filterDecay, ampSustain, filterSustain, ampRelease, filterRelease};
    static constexpr std::array performanceControls {glide, lfoRate, vibrato, filterMod, velocity, output};
    CopperDuo& effect;
    PluginParameterDraft<Sound> draft {effect};
    SettingsPage page {CopperDuo::name, "Two oscillators, one ladder filter, and expressive MIDI control.", TrackBadge::midi, 3};
    SettingsPanel oscillators {"Oscillators"}, filter {"Mixer and filter"}, envelopes {"Envelopes"}, performance {"Performance"};
    std::array<SettingsPanel*, 4> groups {&oscillators, &filter, &envelopes, &performance};
    reverbLab::HardwareLook look;
    SignalDisplay display {effect};
    instrumentPanel::PresetName presetName {"copper-current-preset"};
    std::optional<std::pair<Sound, juce::String>> namedPatch;
    instrumentPanel::Selector voiceSelector {*effect.mode, drawVoiceIcon}, slopeSelector {*effect.slope, drawSlopeIcon};
    instrumentPanel::Selector encoderSelector {*effect.encoderMode, drawEncoderIcon};
    instrumentPanel::SwitchButton open, save;
    juce::Label patchStatus;
    juce::File lastPreset;
    PresetLibraryScanner scanner;
    std::unique_ptr<PluginPresetPanel> presets;
    std::unique_ptr<juce::FileChooser> chooser;
    std::array<std::vector<std::unique_ptr<Cell>>, 4> fields;
    juce::TooltipWindow tips {this, 550};
};

juce::AudioProcessorEditor* CopperDuo::createEditor() { return new Editor(*this); }
}
