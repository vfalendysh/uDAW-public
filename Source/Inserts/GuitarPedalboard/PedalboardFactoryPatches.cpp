#include "PedalboardFactoryPatches.h"

namespace studio
{
namespace
{
using P = PedalType;

template <typename... Values>
constexpr PedalboardFactoryPedal patchPedal(PedalType type, Values... settings)
{
    return {type, {static_cast<float>(settings)...}, sizeof...(settings)};
}

constexpr PedalboardFactoryPatch clean[] {
    {"Studio Clean", {patchPedal(PedalType::compressor, 0, 32, 15, 47, 3), patchPedal(PedalType::reverb, 12, 49, 23, 0)}},
    {"Jazz Warmth", {patchPedal(PedalType::equalizer, 0, 2, -1, -4), patchPedal(PedalType::compressor, 0, 27, 19, 42, 3), patchPedal(PedalType::reverb, 11, 40, 22, 0)}},
    {"Bossa Nylon", {patchPedal(PedalType::acousticSim, 64, 42, 68, 1, 0), patchPedal(PedalType::reverb, 14, 43, 29, 0)}},
    {"Country Snap", {patchPedal(PedalType::compressor, 0, 64, 6, 56, 0), patchPedal(PedalType::delay, 16, 8, 93, 1), patchPedal(PedalType::reverb, 16, 58, 26, 3)}},
    {"Surf Spring", {patchPedal(PedalType::equalizer, 0, -2, 0, 3), patchPedal(PedalType::reverb, 49, 73, 62, 3)}},
    {"Chorus Glass", {patchPedal(PedalType::compressor, 0, 29, 15, 54, 3), patchPedal(PedalType::chorus, .66f, 40, 29), patchPedal(PedalType::reverb, 14, 59, 42, 2)}},
    {"Wide Arpeggio", {patchPedal(PedalType::dimension, 2), patchPedal(PedalType::delay, 15, 16, 265, 5), patchPedal(PedalType::reverb, 13, 55, 39, 1)}},
    {"Tremolo Twin", {patchPedal(PedalType::tremolo, 4.2f, 46, 82), patchPedal(PedalType::reverb, 20, 44, 35, 3)}},
    {"Acoustic Air", {patchPedal(PedalType::acousticSim, 47, 61, 63, 2, 0), patchPedal(PedalType::compressor, 0, 23, 24, 54, 3), patchPedal(PedalType::reverb, 12, 57, 23, 0)}},
    {"Funk Comp", {patchPedal(PedalType::compressor, 1, 55, 7, 57, 1), patchPedal(PedalType::filterMatrix), patchPedal(PedalType::reverb, 9, 58, 11, 0)}},
    {"Wide Studio Clean", {
        patchPedal(P::fetComp, 9, -3, 0.7f, 150, 48, 0),
        patchPedal(P::graphicEq, -3, -1, 0, 0, 1, 2, 1, -1),
        patchPedal(P::triChorus, 0.35f, 36, 90, 24)}},
    {"Clear Mid Lift", {patchPedal(P::centerlineBoost, 0, 5, 820, 0),
        patchPedal(P::compactReverb, 11, 0)}},
    {"Wide Open Speakers", {patchPedal(P::twinCabinet, 1, 42, 72, 0, 1),
        patchPedal(P::compactReverb, 15, 1)}},
    {"Warm Console Edge", {patchPedal(P::ironwoodPreamp, -2, 5, 1, 1, 1, 0),
        patchPedal(P::breakwaterReverb, 17, 38, 12, 110, 30, 0)}},
};

constexpr PedalboardFactoryPatch blues[] {
    {"Edge of Breakup", {patchPedal(PedalType::transparentDrive, -2, 9, -2, -2, 0), patchPedal(PedalType::reverb, 14, 48, 31, 3)}},
    {"Texas Shuffle", {patchPedal(PedalType::midDrive, -3, 16, 47), patchPedal(PedalType::delay, 11, 8, 113, 1), patchPedal(PedalType::reverb, 10, 45, 25, 3)}},
    {"Smoky Club", {patchPedal(PedalType::blues, 49, 35, 30), patchPedal(PedalType::reverb, 16, 33, 42, 0)}},
    {"British Blues", {patchPedal(PedalType::americanDrive, -2, 19, 2, 1.5f, 52), patchPedal(PedalType::reverb, 15, 48, 37, 2)}},
    {"Gold Lead", {patchPedal(PedalType::goldDrive, -4, 28, 2), patchPedal(PedalType::delay, 20, 22, 285, 2)}},
    {"Slide Sustain", {patchPedal(PedalType::compressor, 0, 51, 17, 47, 2), patchPedal(PedalType::super, 49, 39, 34), patchPedal(PedalType::reverb, 16, 47, 36, 2)}},
    {"Tweed Slap", {patchPedal(PedalType::blues, 51, 58, 36), patchPedal(PedalType::delay, 19, 13, 127, 2), patchPedal(PedalType::reverb, 12, 52, 27, 3)}},
    {"Vibe Blues", {patchPedal(PedalType::transparentDrive, -2, 15, -3, -1, 1), patchPedal(PedalType::vibe), patchPedal(PedalType::reverb, 12, 50, 25, 0)}},
    {"Warm Fuzz", {patchPedal(PedalType::fuzz, -10, 10, 33), patchPedal(PedalType::reverb, 12, 40, 33, 3)}},
    {"Dynamic Clean Drive", {patchPedal(PedalType::compressor, -1, 25, 21, 47, 3), patchPedal(PedalType::goldDrive, -3, 12, -2), patchPedal(PedalType::reverb, 13, 51, 28, 0)}},
    {"Chicago Club", {patchPedal(PedalType::compressor, -1, 26, 24, 46, 3), patchPedal(PedalType::americanDrive, -3, 13, 1, -1, 32), patchPedal(PedalType::compactReverb, 16, 0)}},
    {"Delta Thumbpick", {patchPedal(PedalType::acousticSim, 74, 36, 58, -1, 0), patchPedal(PedalType::compressor, 0, 20, 27, 44, 3), patchPedal(PedalType::reverb, 8, 39, 22, 0)}},
    {"Jump Blues", {patchPedal(PedalType::equalizer, -1, -2, 2, 1), patchPedal(PedalType::transparentDrive, -2, 8, -1, -3, 2), patchPedal(PedalType::delay, 13, 5, 88, 1)}},
    {"Octave Slide", {patchPedal(PedalType::octaveFuzz, -10, 44, 3, 17, 1), patchPedal(PedalType::bucketEcho, 10, 10, 145, 8, 0, 0), patchPedal(PedalType::compactReverb, 13, 0)}},
    {"Round Fuzz Cleanup", {patchPedal(PedalType::vintageFuzz, -7, 48, -8, 0)}},
    {"Twin British Stack", {patchPedal(PedalType::twinDrive, -5, 10, 13, 56, 2, 2)}},
    {"Treble Into Breakup", {patchPedal(PedalType::vintageBoost, 9, 66, 0), patchPedal(PedalType::twinDrive, -5, 8, 0, 55, 2, 0)}},
    {"British Club Lead", {
        patchPedal(P::vintageBoost, 4, 54, 0),
        patchPedal(P::twinDrive, -7, 9, 7, 50, 2, 1),
        patchPedal(P::bucketEcho, 16, 14, 185, 10, 0, 0)}},
    {"Glass Chime Stack", {patchPedal(P::glassforgeDrive, 27, 2, 5, 62, 2, 1)}},
    {"Open Room Breakup", {patchPedal(P::relayDrive, -3, 7, 65, 3, 1, 0),
        patchPedal(P::twinCabinet, 1, 36, 35, 0, 1), patchPedal(P::compactReverb, 12, 0)}},
    {"Ironwood Pick Response", {patchPedal(P::ironwoodPreamp, -4, 14, 0, 3, -1, 2),
        patchPedal(P::bucketEcho, 13, 13, 156, 10, 0, 0)}},
};

constexpr PedalboardFactoryPatch rock[] {
    {"Classic Crunch", {patchPedal(PedalType::gate, -57, 140, 0), patchPedal(PedalType::crunchLead, -7, 19, 53, 0), patchPedal(PedalType::reverb, 11, 51, 27, 0)}},
    {"British Spring", {patchPedal(PedalType::booster), patchPedal(PedalType::super, 49, 54, 44), patchPedal(PedalType::reverb, 18, 48, 31, 3)}},
    {"Arena Lead", {patchPedal(PedalType::crunchLead, -9, 31, 49, 1), patchPedal(PedalType::delay, 23, 28, 415, 5), patchPedal(PedalType::reverb, 22, 53, 58, 1)}},
    {"Garage Grit", {patchPedal(PedalType::hardClip, -10, 27, 42), patchPedal(PedalType::equalizer, 0, -1, 1, -2)}},
    {"Indie Chime", {patchPedal(PedalType::goldDrive, -4, 16, 4), patchPedal(PedalType::chorus, .88f, 36, 28), patchPedal(PedalType::reverb, 16, 61, 38, 2)}},
    {"Grunge Fuzz", {patchPedal(PedalType::sustainFuzz), patchPedal(PedalType::equalizer, -3, 2, -2, -1), patchPedal(PedalType::reverb, 9, 36, 19, 0)}},
    {"Alt Rock Rat", {patchPedal(PedalType::filteredClip, -9, 27, 51), patchPedal(PedalType::delay, 14, 12, 243, 1)}},
    {"Phaser Riff", {patchPedal(PedalType::phaser), patchPedal(PedalType::blendDrive, -8, 19, 50, 38), patchPedal(PedalType::reverb, 9, 50, 27, 0)}},
    {"Octave Riff", {patchPedal(PedalType::octaveMixer), patchPedal(PedalType::hardClip, -9, 23, 38)}},
    {"Stereo Power Pop", {patchPedal(PedalType::turboDrive, -8, 23, 54, 0), patchPedal(PedalType::dimension, 1), patchPedal(PedalType::reverb, 15, 59, 32, 2)}},
    {"Three-Stage Lead", {patchPedal(PedalType::vintageFuzz, -8, 70, 6, 1)}},
    {"Gated Sixties Fuzz", {patchPedal(PedalType::vintageFuzz, -8, 62, -15, 2)}},
    {"Open Peak Crunch", {patchPedal(PedalType::openDrive, -5, 19, 58, 1)}},
    {"Open Stack Crunch", {
        patchPedal(P::openDrive, -7, 18, 62, 1),
        patchPedal(P::graphicEq, -3, -1, 0, 2, 2, 1, -2, -2),
        patchPedal(P::compactReverb, 14, 0)}},
    {"Forged Bloom Lead", {patchPedal(P::glassforgeDrive, 62, -1.5f, 14, 51, 1, 2),
        patchPedal(P::bucketEcho, 14, 15, 245, 10, 0, 0)}},
    {"First Stage Crunch", {patchPedal(P::relayDrive, -5, 15, 56, 8, 2, 0),
        patchPedal(P::twinCabinet, 1, 65, 40, 1, 2)}},
    {"Post Drive Lift", {patchPedal(P::relayDrive, -8, 14, 57, 6, 0, 1),
        patchPedal(P::twinCabinet, 0, 58, 35, 0, 2), patchPedal(P::bucketEcho, 13, 15, 249, 11, 0, 0)}},
    {"Fixed Comb Crunch", {patchPedal(P::railSweep, 2.15f, 0, 0, -53),
        patchPedal(P::relayDrive, -6, 17, 49, 3, 0, 0), patchPedal(P::twinCabinet, 0, 66, 50, 1, 2)}},
    {"Cabinet in Motion", {patchPedal(P::cabinetSpin, 89, 90, 60, 58, 4, 0),
        patchPedal(P::breakwaterReverb, 12, 40, 18, 160, 41, 1)}},
    {"Fast Horn Crunch", {patchPedal(P::relayDrive, -8, 12, 54, 4, 1, 0),
        patchPedal(P::cabinetSpin, 117, 79, 65, 29, 7, 1)}},
    {"Edge and Sustain", {patchPedal(P::compressor, 2, 36, 15, 47, 1), patchPedal(P::hardClip, -4, 25, 43)}},
};

constexpr PedalboardFactoryPatch metal[] {
    {"Tight Thrash", {patchPedal(PedalType::gate, -46, 83, 0), patchPedal(PedalType::midDrive, -4, 9, 54), patchPedal(PedalType::metal, -11, 28, -1, 2, 2, 950)}},
    {"Modern Rhythm", {patchPedal(PedalType::keyedGate, -39, 38, 54, -72), patchPedal(PedalType::metal, -11, 31, 0, -2, 1, 1100)}},
    {"Doom Fuzz", {patchPedal(PedalType::sustainFuzz), patchPedal(PedalType::equalizer, -4, 5, -1, -2), patchPedal(PedalType::reverb, 16, 35, 53, 1)}},
    {"Swedish Chainsaw", {patchPedal(PedalType::gate, -49, 90, 0), patchPedal(PedalType::chainsaw, -12, 31, 10, 11)}},
    {"Saturated Lead", {patchPedal(PedalType::keyedGate, -45, 66, 90, -64), patchPedal(PedalType::crunchLead, -10, 32, 53, 1), patchPedal(PedalType::delay, 19, 24, 328, 5)}},
    {"Low Tuned Chug", {patchPedal(PedalType::gate, -44, 65, 0), patchPedal(PedalType::metal, -12, 35, -3, 2, -2, 1050), patchPedal(PedalType::equalizer, 0, 0, 0, -2)}},
    {"Progressive Lead", {patchPedal(PedalType::turboDrive, -11, 30, 47, 1), patchPedal(PedalType::dualDigital, 19, 21, 305, 107, .4f, 5800), patchPedal(PedalType::reverb, 12, 48, 38, 2)}},
    {"Melodic Harmony", {patchPedal(PedalType::keyedGate, -48, 52, 83, -64), patchPedal(PedalType::metal, -12, 25, -1, 2, 0, 1050), patchPedal(PedalType::keyHarmony, 31, 4, 1, 0, 12, 0)}},
    {"Old School Scoop", {patchPedal(PedalType::hardClip, -9, 34, 45), patchPedal(PedalType::equalizer, -2, 3, -5, 2), patchPedal(PedalType::reverb, 11, 53, 31, 0)}},
    {"Sludge Wall", {patchPedal(PedalType::gate, -60, 210, 0), patchPedal(PedalType::hyperFuzz, -12, 24, 37, 23), patchPedal(PedalType::filteredClip, -12, 15, 55)}},
    {"Focused Lead Cut", {patchPedal(P::centerlineBoost, -3, 11, 1050, 1),
        patchPedal(P::crunchLead, -10, 24, 50, 1), patchPedal(P::twinCabinet, 1, 70, 24, 0, 2)}},
    {"Tight Stop Rhythm", {patchPedal(P::metal, -11, 27, -1, 2, 1, 950),
        patchPedal(P::clearpathGate, -43, 8, 12, -65, 0, 1), patchPedal(P::twinCabinet, 0, 68, 27, 1, 2)}},
    {"Sustained High-Gain Lead", {patchPedal(P::crunchLead, -9, 27, 51, 1),
        patchPedal(P::tailguardGate, -52, -73, 150, 0), patchPedal(P::bucketEcho, 12, 20, 303, 11, 0, 0)}},
};

constexpr PedalboardFactoryPatch ambient[] {
    {"Shimmer Swell", {patchPedal(PedalType::swell), patchPedal(PedalType::delay, 24, 37, 503, 3), patchPedal(PedalType::reverb, 36, 59, 69, 6)}},
    {"Dotted Echo", {patchPedal(PedalType::compressor, 0, 31, 18, 49, 3), patchPedal(PedalType::delay, 27, 41, 375, 5), patchPedal(PedalType::reverb, 18, 53, 49, 1)}},
    {"Reverse Tide", {patchPedal(PedalType::delay, 34, 26, 534, 4), patchPedal(PedalType::reverb, 32, 42, 71, 1)}},
    {"Tape Bloom", {patchPedal(PedalType::tapeHeads), patchPedal(PedalType::reverb, 25, 47, 59, 4)}},
    {"Slow Rotations", {patchPedal(PedalType::rotary), patchPedal(PedalType::delay, 18, 31, 423, 2), patchPedal(PedalType::reverb, 20, 44, 53, 1)}},
    {"Stereo Drift", {patchPedal(PedalType::stereoDetune), patchPedal(PedalType::dualDigital, 29, 31, 385, 181, .36f, 5600), patchPedal(PedalType::reverb, 18, 54, 45, 2)}},
    {"Harmonic Wash", {patchPedal(PedalType::harmonicTremolo), patchPedal(PedalType::reverb, 32, 38, 68, 4)}},
    {"Warped Fragments", {patchPedal(PedalType::glitchDelay, 37, 4, 72, 1), patchPedal(PedalType::warpDelay, 22, 34, 370)}},
    {"Spring Waves", {patchPedal(PedalType::deepChorus), patchPedal(PedalType::bucketEcho), patchPedal(PedalType::reverb, 27, 49, 49, 3)}},
    {"Octave Canopy", {patchPedal(PedalType::harmonist, 7, 25), patchPedal(PedalType::delay, 25, 32, 492, 3), patchPedal(PedalType::reverb, 34, 63, 73, 6)}},
    {"Glass Garden", {patchPedal(PedalType::chorus, .48f, 38, 26, 1), patchPedal(PedalType::dualDigital, 29, 33, 420, 166, .36f, 6200), patchPedal(PedalType::reverb, 22, 57, 49, 2)}},
    {"Moonlit Halo", {patchPedal(PedalType::stereoDetune, 7, 21, 9, 86), patchPedal(PedalType::reverb, 29, 60, 67, 6)}},
    {"Orbiting Echoes", {patchPedal(PedalType::rotary, 63, 70, 46, 57, 0), patchPedal(PedalType::dualDigital, 34, 38, 414, 231, .45f, 4950)}},
    {"Canyon Plate", {patchPedal(PedalType::delay, 23, 43, 620, 5), patchPedal(PedalType::reverb, 31, 42, 65, 2)}},
    {"Clouded Mirror", {patchPedal(PedalType::delay, 37, 20, 610, 4), patchPedal(PedalType::pitchVibrato, .45f, 2.8f, 32), patchPedal(PedalType::reverb, 32, 49, 65, 1)}},
    {"Slow Flanged Hall", {patchPedal(PedalType::flanger, .19f, 45, 22, 19), patchPedal(PedalType::compactReverb, 43, 2)}},
    {"Tape in the Distance", {patchPedal(PedalType::tapeHeads, 31, 29, 322, 59, 5, 1), patchPedal(PedalType::reverb, 20, 38, 57, 0)}},
    {"Sparse Reflections", {patchPedal(PedalType::touchEcho, 29, 445, 24, 79), patchPedal(PedalType::reverb, 24, 47, 63, 5)}},
    {"Twelve-String Mist", {
        patchPedal(P::dualPitch, 86, 12, 27, -12, 13),
        patchPedal(P::triChorus, 0.29f, 25, 98, 22),
        patchPedal(P::reverb, 23, 56, 58, 2)}},
    {"Rising Echo Hall", {
        patchPedal(P::pitchEcho, 29, 7, 49, 250, 5000),
        patchPedal(P::compactReverb, 27, 1)}},
    {"Slow Rail Wash", {patchPedal(P::railSweep, 3.55f, 61, .22f, 52),
        patchPedal(P::bucketEcho, 18, 22, 341, 17, 0, 0), patchPedal(P::compactReverb, 23, 1)}},
    {"Late Plate Bloom", {patchPedal(P::stereoDetune, 7, 15, 8, 90),
        patchPedal(P::breakwaterReverb, 42, 88, 72, 240, 48, 1)}},
    {"Spring After Dark", {patchPedal(P::breakwaterReverb, 36, 65, 9, 200, 56, 2)}},
};

constexpr PedalboardFactoryPatch bass[] {
    {"Clean DI", {patchPedal(PedalType::bassDi, 0, 0, 15, 1, 0, 0), patchPedal(PedalType::bassLimit, -18, 115, 10, 0)}},
    {"Warm Fingerstyle", {patchPedal(PedalType::bassDi, -1, 8, 42, 2, 0, -2), patchPedal(PedalType::bassLimit, -20, 121, 15, 0)}},
    {"Pick Attack", {patchPedal(PedalType::bassDi, -2, 8, 29, 1, 2, 3), patchPedal(PedalType::bassLimit, -19, 82, 24, 0)}},
    {"Detroit Round", {patchPedal(PedalType::compressor, -1, 43, 20, 35, 3), patchPedal(PedalType::bassDi, -1, 6, 31, 3, 1, -4)}},
    {"Slap Bright", {patchPedal(PedalType::bassDi, -2, 4, 26, 2, -2, 3), patchPedal(PedalType::bassLimit, -22, 86, 32, 0)}},
    {"Grit Parallel", {patchPedal(PedalType::bassDi, -4, 24, 65, 1, 2, 0), patchPedal(PedalType::bassLimit, -17, 95, 9, 0)}},
    {"Deep Dub", {patchPedal(PedalType::bassDi, -1, 3, 17, 5, -1, -5), patchPedal(PedalType::bassLimit, -16, 158, 6, 0)}},
    {"Fretless Chorus", {patchPedal(PedalType::bassDi, -1, 5, 28, 1, 1, -1), patchPedal(PedalType::bassChorus, 34, .56f, 37, 197)}},
    {"Synth Sub", {patchPedal(PedalType::bassSynth, 39, 0, 1, 640), patchPedal(PedalType::bassDi, -2, 2, 20, 1, 0, 0), patchPedal(PedalType::bassLimit, -16, 143, 6, 0)}},
    {"Pulse Bass", {patchPedal(PedalType::bassSynth, 61, 2, 0, 1150), patchPedal(PedalType::bassLimit, -18, 118, 14, -1)}},
    {"Organ Bass Pocket", {
        patchPedal(P::octaveOrgan, 82, 12, 25, 0, 0, 22),
        patchPedal(P::fetComp, 8, -3, 0.6f, 180, 70, 1),
        patchPedal(P::graphicEq, 1, 0, -1, 0, 0, -2, -4, -1)}},
    {"Lowline Finger Drive", {patchPedal(P::lowlineDrive, -2, 13, 32, 1, -1, 195),
        patchPedal(P::bassLimit, -18, 115, 10, 0)}},
    {"Lowline Cabinet Blend", {patchPedal(P::lowlineDrive, -3, 25, 65, 0, 2, 155),
        patchPedal(P::twinCabinet, 2, 74, 17, 2, 3)}},
};

constexpr PedalboardFactoryPatch ambientSwells[] {
    {"Violin Halo", {patchPedal(P::swell, 0, 98, 360, 49, 0), patchPedal(P::delay, 18, 24, 360, 3), patchPedal(P::reverb, 26, 53, 57, 2)}},
    {"Reverse Bow", {patchPedal(P::swell, 0, 170, 340, 50, 0), patchPedal(P::delay, 33, 21, 480, 4), patchPedal(P::reverb, 29, 38, 65, 1)}},
    {"Shimmer Horizon", {patchPedal(P::swell, 0, 420, 620, 48, 0), patchPedal(P::octaveMixer, 82, 0, 24, -2), patchPedal(P::reverb, 38, 66, 74, 6)}},
    {"Slow Tape Bloom", {patchPedal(P::swell, -1, 290, 510, 43, 0), patchPedal(P::tapeHeads, 34, 32, 192, 53, 4, 0), patchPedal(P::reverb, 25, 42, 49, 4)}},
    {"Harmonic Curtain", {patchPedal(P::swell, 0, 360, 550, 46, 0), patchPedal(P::harmonicTremolo, 1.35f, 53, 715, 0), patchPedal(P::dualDigital, 25, 28, 405, 132, .34f, 4950)}},
    {"Cathedral Fade", {patchPedal(P::compressor, 0, 19, 30, 47, 3), patchPedal(P::swell, -1, 620, 700, 51, 0), patchPedal(P::reverb, 47, 47, 83, 1)}},
    {"Quiet Stereo Clouds", {patchPedal(P::swell, 0, 240, 470, 44, 0), patchPedal(P::stereoDetune, 9, 24, 13, 92), patchPedal(P::compactReverb, 37, 2)}},
    {"Soft Octave Drone", {patchPedal(P::swell, -2, 520, 770, 46, 0), patchPedal(P::octaveMixer, 70, 34, 0, -3), patchPedal(P::bucketEcho, 24, 24, 428, 18, 0, 0), patchPedal(P::reverb, 31, 33, 72, 1)}},
};

constexpr PedalboardFactoryPatch jazz[] {
    {"Hollowbody Room", {patchPedal(P::equalizer, 0, 2, 1, -5), patchPedal(P::compressor, 0, 19, 27, 41, 3), patchPedal(P::reverb, 9, 35, 24, 0)}},
    {"Bebop Lines", {patchPedal(P::compressor, 0, 12, 32, 48, 3), patchPedal(P::equalizer, 0, -1, 2, -2)}},
    {"Octaves at Midnight", {patchPedal(P::equalizer, -1, 2, 0, -5), patchPedal(P::octaveMixer, 84, 22, 0, -2), patchPedal(P::reverb, 10, 38, 29, 0)}},
    {"Ballad Plate", {patchPedal(P::compressor, 0, 28, 25, 42, 3), patchPedal(P::stereoDetune, 5, 13, 9, 72), patchPedal(P::reverb, 18, 38, 43, 2)}},
    {"Swing Rhythm", {patchPedal(P::acousticSim, 47, 41, 35, 0, 0), patchPedal(P::equalizer, -1, -2, 2, -3), patchPedal(P::reverb, 7, 42, 18, 0)}},
    {"Jazz Fusion Lead", {patchPedal(P::goldDrive, -5, 19, -2), patchPedal(P::chorus, .68f, 28, 19, 1), patchPedal(P::bucketEcho, 15, 18, 278, 16, 0, 0)}},
    {"Soft Pick", {patchPedal(P::compressor, -1, 36, 15, 34, 3), patchPedal(P::equalizer, 0, 1, 0, -4), patchPedal(P::compactReverb, 12, 1)}},
    {"Small Combo Spring", {patchPedal(P::transparentDrive, -3, 5, -3, -5, 0), patchPedal(P::compactReverb, 15, 0)}},
    {"Trio Chorus", {patchPedal(P::equalizer, 0, 0, 1, -3), patchPedal(P::chorus, .58f, 23, 20, 0), patchPedal(P::reverb, 8, 48, 23, 0)}},
    {"Dry Chord Melody", {patchPedal(P::equalizer, -1, 1, 2, -5), patchPedal(P::compressor, 0, 14, 33, 46, 3)}},
};

constexpr PedalboardFactoryPatch bossaNova[] {
    {"Nylon Close Mic", {patchPedal(P::acousticSim, 66, 43, 57, 0, 0), patchPedal(P::compressor, 0, 14, 29, 43, 3), patchPedal(P::reverb, 7, 48, 19, 0)}},
    {"Rio Balcony", {patchPedal(P::acousticSim, 53, 59, 64, -1, 0), patchPedal(P::stereoDetune, 4, 12, 6, 80), patchPedal(P::reverb, 10, 55, 26, 0)}},
    {"Soft Thumb", {patchPedal(P::equalizer, 0, 2, -1, -4), patchPedal(P::compressor, 0, 24, 21, 40, 3)}},
    {"Nylon and Plate", {patchPedal(P::acousticSim, 64, 48, 68, 0, 0), patchPedal(P::reverb, 15, 46, 32, 2)}},
    {"Bossa Electric", {patchPedal(P::compressor, 0, 19, 24, 49, 3), patchPedal(P::equalizer, 0, 0, 1, -3), patchPedal(P::chorus, .49f, 19, 16, 1)}},
    {"Quiet Duet", {patchPedal(P::acousticSim, 58, 39, 51, -1, 0), patchPedal(P::delay, 9, 8, 117, 5), patchPedal(P::reverb, 10, 46, 30, 0)}},
    {"Bright Nylon Rhythm", {patchPedal(P::acousticSim, 38, 72, 49, 0, 2), patchPedal(P::equalizer, -1, -2, 0, 1), patchPedal(P::compressor, 0, 18, 32, 52, 3)}},
    {"Veranda Spring", {patchPedal(P::booster, 2, 46, 2), patchPedal(P::acousticSim, 57, 48, 46, -2, 0), patchPedal(P::compactReverb, 11, 0)}},
    {"Bossa Solo", {patchPedal(P::equalizer, 0, 0, 2, -1), patchPedal(P::compressor, 1, 32, 25, 49, 3), patchPedal(P::bucketEcho, 11, 14, 188, 8, 0, 0)}},
    {"Nylon Chamber", {patchPedal(P::acousticSim, 68, 55, 68, -1, 1), patchPedal(P::reverb, 13, 52, 34, 1)}},
};

constexpr PedalboardFactoryPatch latin[] {
    {"Son Montuno", {patchPedal(P::equalizer, 0, -2, 2, 1), patchPedal(P::compressor, 0, 30, 12, 54, 1), patchPedal(P::reverb, 8, 58, 20, 0)}},
    {"Bachata Arpeggios", {patchPedal(P::compressor, 0, 29, 18, 59, 3), patchPedal(P::chorus, .72f, 37, 26, 1), patchPedal(P::delay, 14, 15, 212, 5)}},
    {"Tres Chime", {patchPedal(P::octaveMixer, 92, 0, 17, -1), patchPedal(P::equalizer, 0, -3, 2, 3), patchPedal(P::reverb, 8, 61, 17, 0)}},
    {"Salsa Stabs", {patchPedal(P::compressor, -1, 22, 13, 65, 0), patchPedal(P::equalizer, 0, -3, 1, 2)}},
    {"Bolero Lead", {patchPedal(P::goldDrive, -4, 10, -2), patchPedal(P::bucketEcho, 19, 17, 240, 13, 0, 0), patchPedal(P::reverb, 17, 44, 49, 2)}},
    {"Cumbia Tremolo", {patchPedal(P::equalizer, -1, -1, 2, 1), patchPedal(P::tremolo, 3.6f, 43, 70), patchPedal(P::compactReverb, 18, 0)}},
    {"Choro Pick", {patchPedal(P::acousticSim, 65, 62, 62, -1, 0), patchPedal(P::compressor, 0, 20, 25, 57, 3), patchPedal(P::reverb, 8, 51, 21, 0)}},
    {"Latin Rock Lead", {patchPedal(P::midDrive, -4, 16, 57), patchPedal(P::resonantDistortion, 18, 33, 53, -9), patchPedal(P::delay, 16, 19, 284, 1)}},
    {"Rumba Strum", {patchPedal(P::acousticSim, 49, 68, 58, 0, 0), patchPedal(P::equalizer, -1, -3, 1, 2), patchPedal(P::reverb, 8, 58, 24, 0)}},
    {"Latin Fusion Echo", {patchPedal(P::transparentDrive, -3, 10, -3, -1, 0), patchPedal(P::phaser, .55f, 44, 12, 40, 0), patchPedal(P::dualDigital, 20, 21, 270, 118, .55f, 5850)}},
};

constexpr PedalboardFactoryPatch funkAndSoul[] {
    {"Sixteenth-Note Chops", {patchPedal(P::compressor, 1, 52, 8, 65, 0), patchPedal(P::equalizer, -1, -3, 2, 3)}},
    {"Envelope Snap", {patchPedal(P::compressor, 0, 18, 18, 56, 3), patchPedal(P::wah, 49, 47, 58, 74, 1)}},
    {"Soul Warmth", {patchPedal(P::booster, 2, 43, 2), patchPedal(P::compressor, 0, 28, 25, 43, 3), patchPedal(P::reverb, 10, 43, 21, 0)}},
    {"Quiet Storm", {patchPedal(P::compressor, 0, 24, 24, 52, 3), patchPedal(P::dimension, 1), patchPedal(P::reverb, 17, 53, 41, 2)}},
    {"Disco Phaser", {patchPedal(P::equalizer, -1, -2, 1, 2), patchPedal(P::phaser, 1.18f, 69, 18, 57, 0), patchPedal(P::reverb, 8, 59, 18, 0)}},
    {"Pocket Filter", {patchPedal(P::wah, 38, 57, 51, 63, 2), patchPedal(P::compressor, -1, 43, 16, 48, 1)}},
    {"Neo-Soul Glide", {patchPedal(P::pitchVibrato, .68f, 1.6f, 30), patchPedal(P::reverb, 14, 49, 32, 2)}},
    {"Talkbox Cut", {patchPedal(P::wah, 57, 42, 66, 82, 1), patchPedal(P::diodeDrive, -8, 10), patchPedal(P::equalizer, -1, -3, 3, -2)}},
    {"Chorus Comp", {patchPedal(P::compressor, -1, 38, 12, 54, 1), patchPedal(P::chorus, .93f, 45, 23, 0), patchPedal(P::reverb, 8, 50, 20, 0)}},
    {"Half-Time Pulse", {patchPedal(P::slicer, 2, 52, 72, 105, 2), patchPedal(P::delay, 16, 16, 198, 5), patchPedal(P::compactReverb, 14, 1)}},
    {"Envelope Funk", {patchPedal(PedalType::envelopeFilter, 68, 50, 150, 88, 0, 0)}},
    {"Parallel FET Snap", {patchPedal(PedalType::fetComp, 14, -4, .8f, 95, 66, 1)}},
    {"Downstroke Quack", {
        patchPedal(P::envelopeFilter, 64, 54, 110, 78, 1, 1),
        patchPedal(P::fetComp, 8, -2, 0.82f, 95, 50, 0)}},
    {"British Heel Wah", {
        patchPedal(P::wah, 29, 44, 59, 82, 0, 1),
        patchPedal(P::twinDrive, -4, 8, 0, 53, 2, 0),
        patchPedal(P::compactReverb, 12, 0)}},
};

constexpr PedalboardFactoryPatch countryAndRoots[] {
    {"Tele Twang", {patchPedal(P::compressor, 1, 48, 8, 65, 0), patchPedal(P::equalizer, -1, -1, 1, 3), patchPedal(P::compactReverb, 14, 0)}},
    {"Chicken Pickin'", {patchPedal(P::compressor, 1, 66, 6, 57, 0), patchPedal(P::delay, 17, 5, 89, 1)}},
    {"Western Swing", {patchPedal(P::equalizer, 0, 0, 1, -1), patchPedal(P::delay, 11, 4, 95, 2), patchPedal(P::reverb, 11, 46, 27, 3)}},
    {"Rockabilly Slap", {patchPedal(P::blues, 46, 62, 24), patchPedal(P::delay, 23, 7, 101, 2), patchPedal(P::compactReverb, 13, 0)}},
    {"Honky-Tonk Edge", {patchPedal(P::transparentDrive, -3, 12, -2, -1, 0), patchPedal(P::compressor, 0, 22, 18, 55, 3), patchPedal(P::reverb, 10, 55, 26, 3)}},
    {"Desert Spring", {patchPedal(P::equalizer, -1, -2, 2, 2), patchPedal(P::harmonicTremolo, 2.2f, 54, 710, 0), patchPedal(P::compactReverb, 29, 0)}},
    {"Appalachian Flatpick", {patchPedal(P::acousticSim, 70, 68, 72, -1, 1), patchPedal(P::compressor, 0, 18, 31, 55, 3), patchPedal(P::reverb, 7, 52, 21, 0)}},
    {"Steel-Style Swell", {patchPedal(P::swell, 0, 115, 380, 48, 0), patchPedal(P::expressionPitch, 0, 3, 40), patchPedal(P::delay, 20, 23, 320, 3), patchPedal(P::compactReverb, 19, 1)}},
    {"Americana Drive", {patchPedal(P::americanDrive, -4, 13, 1, 2, 45), patchPedal(P::bucketEcho, 13, 15, 180, 12, 0, 0), patchPedal(P::reverb, 10, 46, 29, 0)}},
    {"Open-Tuning Drone", {patchPedal(P::acousticSim, 73, 49, 58, 0, 1), patchPedal(P::dimension, 0), patchPedal(P::reverb, 16, 46, 36, 1)}},
    {"Nashville Spectrum", {patchPedal(PedalType::spectrumDrive, -4, 16, 64, 0)}},
    {"Optical Pulse", {patchPedal(PedalType::opticalTrem, 3.7f, 72, 52)}},
    {"Nashville Tape Slap", {
        patchPedal(P::fetComp, 8, -3, 0.84f, 118, 58, 0),
        patchPedal(P::spectrumDrive, -4, 11, 66, 1),
        patchPedal(P::bucketEcho, 19, 7, 110, 8, 0, 0)}},
};

constexpr PedalboardFactoryPatch shoegazeAndPostRock[] {
    {"Fuzz Into Hall", {patchPedal(P::sustainFuzz, -11, 29, 39, 1), patchPedal(P::compactReverb, 52, 1)}},
    {"Reverse Before Drive", {patchPedal(P::delay, 39, 24, 462, 4), patchPedal(P::resonantDistortion, 14, 31, 60, -9), patchPedal(P::reverb, 29, 48, 54, 2)}},
    {"Octave Bloom", {patchPedal(P::octaveFuzz, -12, 41, 2, 22, 1), patchPedal(P::reverb, 35, 55, 66, 6)}},
    {"Chorus Through Fog", {patchPedal(P::chorus, .43f, 57, 33, 1), patchPedal(P::bucketEcho, 22, 27, 439, 33, 1, 2), patchPedal(P::compactReverb, 44, 2)}},
    {"Slow-Build Tremolo", {patchPedal(P::swell, -1, 280, 420, 44, 0), patchPedal(P::harmonicTremolo, 2.1f, 65, 630, 0), patchPedal(P::delay, 27, 35, 480, 5)}},
    {"Wide Clean Crescendo", {patchPedal(P::swell, 0, 190, 310, 48, 0), patchPedal(P::dualDigital, 26, 31, 386, 173, .38f, 5900), patchPedal(P::reverb, 31, 53, 63, 1)}},
    {"Broken Tape Repeats", {patchPedal(P::tapeHeads, 28, 37, 260, 62, 6, 0), patchPedal(P::touchEcho, 21, 185, 24, 62), patchPedal(P::reverb, 17, 45, 59, 4)}},
    {"Soft Feedback Horizon", {patchPedal(P::transparentDrive, -3, 8, -2, -3, 0), patchPedal(P::feedback, 31, 560, -42, 1), patchPedal(P::compactReverb, 34, 1)}},
    {"Pitch Dives and Trails", {patchPedal(P::expressionPitch, 0, 0, 100), patchPedal(P::resonantDistortion, 23, 42, 56, -10), patchPedal(P::delay, 24, 26, 340, 5), patchPedal(P::reverb, 22, 42, 58, 2)}},
    {"Flanged Room Wash", {patchPedal(P::stereoDetune, 11, 24, 10, 100), patchPedal(P::compactReverb, 58, 2)}},
    {"Octave Organ Wash", {
        patchPedal(P::octaveOrgan, 52, 14, 25, 52, 30, 180),
        patchPedal(P::triChorus, 0.24f, 42, 95, 35),
        patchPedal(P::reverb, 34, 52, 72, 1)}},
    {"Bias Fuzz Wall", {
        patchPedal(P::biasFuzz, 26, -14, 22, 75, -10),
        patchPedal(P::opticalTrem, 2.2f, 46, 55),
        patchPedal(P::compactReverb, 34, 2)}},
};

constexpr PedalboardFactoryPatch reggaeAndDub[] {
    {"Offbeat Snap", {patchPedal(P::compressor, 0, 52, 8, 60, 0), patchPedal(P::equalizer, -2, -5, 2, 3)}},
    {"Sound System Tape", {patchPedal(P::equalizer, -2, -4, 1, -1), patchPedal(P::tapeHeads, 43, 46, 296, 54, 4, 0)}},
    {"Dub Spring Throw", {patchPedal(P::bucketEcho, 39, 44, 387, 21, 0, 0), patchPedal(P::compactReverb, 28, 0)}},
    {"Rubber Bass Pocket", {patchPedal(P::bassDi, -1, 3, 21, 6, -2, -7), patchPedal(P::bassLimit, -18, 148, 6, 0)}},
    {"Kingston Filter", {patchPedal(P::wah, 42, 47, 50, 68, 2), patchPedal(P::delay, 18, 25, 273, 1)}},
    {"Dub Stereo Return", {patchPedal(P::dualDigital, 38, 37, 334, 188, .31f, 3400), patchPedal(P::reverb, 21, 36, 52, 0)}},
};

constexpr PedalboardFactoryPatch surfAndInstrumental[] {
    {"Spring Drip Lead", {patchPedal(P::compressor, -1, 35, 10, 57, 0), patchPedal(P::equalizer, 0, -3, 1, 3), patchPedal(P::compactReverb, 46, 0)}},
    {"Baritone Breakers", {patchPedal(P::octaveMixer, 72, 27, 0, -2), patchPedal(P::reverb, 34, 46, 48, 3)}},
    {"Jetty Slapback", {patchPedal(P::transparentDrive, -2, 7, -2, 0, 0), patchPedal(P::delay, 23, 5, 98, 2), patchPedal(P::compactReverb, 27, 0)}},
    {"Tremolo Coast", {patchPedal(P::tremolo, 5.1f, 56, 52), patchPedal(P::reverb, 29, 65, 48, 3)}},
    {"Spy Theme Staccato", {patchPedal(P::equalizer, -1, -3, 3, 2), patchPedal(P::diodeDrive, -7, 14), patchPedal(P::delay, 17, 6, 114, 1)}},
    {"Pale Blue Instrumental", {patchPedal(P::pitchVibrato, 2.1f, 1.6f, 33), patchPedal(P::bucketEcho, 14, 9, 226, 7, 0, 0), patchPedal(P::reverb, 19, 59, 34, 3)}},
    {"Optical Spring", {
        patchPedal(P::opticalTrem, 4.8f, 72, 46),
        patchPedal(P::graphicEq, -2, -1, 0, 0, 1, 2, -1, 0),
        patchPedal(P::compactReverb, 37, 0)}},
};

constexpr PedalboardFactoryPatch punkAndHardcore[] {
    {"Three-Chord Downstrokes", {patchPedal(P::midDrive, -4, 13, 57), patchPedal(P::crunchLead, -10, 24, 57, 0)}},
    {"Dry Basement Punk", {patchPedal(P::hardClip, -11, 26, 57), patchPedal(P::equalizer, -1, -3, 3, 0)}},
    {"Skate Punk Rhythm", {patchPedal(P::turboDrive, -10, 22, 55, 1), patchPedal(P::reverb, 8, 55, 21, 0)}},
    {"Hardcore Palm Mutes", {patchPedal(P::keyedGate, -45, 37, 56, -68), patchPedal(P::metal, -12, 23, -3, 3, -2, 1150)}},
    {"Garage Hook", {patchPedal(P::blendDrive, -9, 22, 53, 34), patchPedal(P::delay, 13, 7, 130, 1)}},
    {"Punk Pick Bass", {patchPedal(P::bassDi, -3, 18, 52, 0, 4, 2), patchPedal(P::bassLimit, -16, 71, 17, 0)}},
};

constexpr PedalboardFactoryPatch indieAndDreamPop[] {
    {"Soft Focus Chorus", {patchPedal(P::compressor, -1, 24, 22, 48, 3), patchPedal(P::chorus, .38f, 62, 30, 1), patchPedal(P::compactReverb, 26, 2)}},
    {"Bedroom Tape Guitar", {patchPedal(P::pitchVibrato, .41f, 2.4f, 39), patchPedal(P::tapeHeads, 16, 17, 181, 65, 0, 0)}},
    {"Jangle and Plate", {patchPedal(P::booster, 1, 63, 1), patchPedal(P::dimension, 2), patchPedal(P::reverb, 19, 60, 35, 2)}},
    {"Airy Octave Topline", {patchPedal(P::octaveMixer, 85, 0, 26, -2), patchPedal(P::stereoDetune, 6, 19, 12, 86), patchPedal(P::reverb, 21, 54, 45, 1)}},
    {"Soft-Corner Breakup", {patchPedal(P::transparentDrive, -3, 9, -3, -1, 0), patchPedal(P::pitchVibrato, .62f, 1.5f, 23), patchPedal(P::compactReverb, 16, 1)}},
    {"Dream Pop Bass Width", {patchPedal(P::bassDi, -2, 5, 24, 2, 0, -3), patchPedal(P::bassChorus, 31, .49f, 47, 218), patchPedal(P::bassLimit, -17, 123, 8, 0)}},
    {"FET Preamp Jangle", {
        patchPedal(P::vintageBoost, 4, 65, 1),
        patchPedal(P::triChorus, 0.48f, 44, 92, 31),
        patchPedal(P::compactReverb, 20, 2)}},
};

constexpr PedalboardFactoryPatch psychedelicAndProg[] {
    {"Fast Rotary Lead", {patchPedal(P::transparentDrive, -3, 13, -1, -2, 0), patchPedal(P::rotary, 65, 61, 59, 62, 1), patchPedal(P::reverb, 13, 47, 29, 0)}},
    {"Psych Octave Fuzz", {patchPedal(P::octaveFuzz, -13, 46, 4, 29, 1), patchPedal(P::phaser, .39f, 68, 34, 56, 1)}},
    {"Tape Spiral", {patchPedal(P::flanger, .21f, 57, 31, 26), patchPedal(P::tapeHeads, 27, 42, 225, 52, 6, 1)}},
    {"Seventies Vibe Lead", {patchPedal(P::goldDrive, -6, 20, -2), patchPedal(P::vibe), patchPedal(P::bucketEcho, 26, 22, 302, 19, 0, 0)}},
    {"Minor Third Flight", {patchPedal(P::keyHarmony, 31, 9, 1, 0, 12, 0), patchPedal(P::crunchLead, -9, 20, 50, 1), patchPedal(P::delay, 19, 23, 390, 5)}},
    {"Triplet Pulse", {patchPedal(P::slicer, 3, 63, 71, 117, 2), patchPedal(P::dualDigital, 24, 22, 234, 99, .38f, 5300)}},
    {"Staircase Fuzz", {
        patchPedal(P::vintageFuzz, -8, 64, -3, 1),
        patchPedal(P::phaser, 1.12f, 65, 24, 55, 1, 1),
        patchPedal(P::pitchEcho, 18, -5, 37, 215, 3800)}},
};

constexpr PedalboardFactoryPatch worshipAndModernClean[] {
    {"Stereo Echo Chime", {patchPedal(P::compressor, 0, 31, 17, 55, 3), patchPedal(P::delay, 31, 28, 450, 5), patchPedal(P::reverb, 19, 57, 51, 1)}},
    {"Swelling Fifths", {patchPedal(P::swell, 0, 230, 515, 46, 0), patchPedal(P::harmonist, 6, 24), patchPedal(P::reverb, 31, 57, 65, 6)}},
    {"Dual-Delay Arpeggios", {patchPedal(P::dimension, 1), patchPedal(P::dualDigital, 29, 26, 377, 126, .36f, 6150), patchPedal(P::compactReverb, 20, 1)}},
    {"Edge-of-Clean Lead", {patchPedal(P::transparentDrive, -2, 10, -1, 0, 0), patchPedal(P::delay, 19, 17, 346, 3), patchPedal(P::reverb, 17, 63, 43, 2)}},
    {"Cloud Lift", {patchPedal(P::compressor, 0, 19, 20, 49, 3), patchPedal(P::octaveMixer, 83, 0, 19, -2), patchPedal(P::reverb, 33, 60, 75, 6)}},
    {"Verse Space", {patchPedal(P::compressor, -1, 25, 17, 51, 3), patchPedal(P::touchEcho, 13, 247, 16, 24), patchPedal(P::reverb, 13, 45, 38, 5)}},
};

constexpr PedalboardFactoryPatch electronicAndGlitch[] {
    {"Chopped Diode Groove", {patchPedal(P::glitchDelay, 51, 4, 49, 1), patchPedal(P::diodeDrive, -10, 17), patchPedal(P::equalizer, -1, -4, 3, -2)}},
    {"Reverse Stutter Grid", {patchPedal(P::delay, 37, 15, 308, 4), patchPedal(P::slicer, 2, 67, 62, 111, 3)}},
    {"Filter Sequencer", {patchPedal(P::filterMatrix, 60, 56, 43, 76, 0), patchPedal(P::slicer, 1, 57, 72, 114, 2)}},
    {"Sub Pulse Machine", {patchPedal(P::bassSynth, 52, 2, 1, 820), patchPedal(P::slicer, 2, 49, 58, 127, 0), patchPedal(P::bassLimit, -18, 103, 13, -1)}},
    {"Detuned Clock Echo", {patchPedal(P::stereoDetune, 10, 31, 13, 100), patchPedal(P::glitchDelay, 36, 5, 76, 1), patchPedal(P::warpDelay, 24, 32, 341)}},
    {"Square-Wave Guitar", {patchPedal(P::synth, 60, 2, 1, 1600), patchPedal(P::dualDigital, 21, 17, 248, 62, .76f, 4300)}},
    {"Square Sub Riff", {patchPedal(P::squarefoldSynth, -2, 36, 69, 18, 0, 860),
        patchPedal(P::bassLimit, -19, 105, 10, 0)}},
    {"Octaves Through Echo", {patchPedal(P::squarefoldSynth, -3, 0, 32, 53, 47, 2860),
        patchPedal(P::dualDigital, 25, 27, 288, 128, .37f, 4100)}},
};

constexpr PedalboardFactoryPatch bassRockAndMetal[] {
    {"Grind and Clean Low End", {patchPedal(P::bassDi, -5, 26, 66, 2, 4, 0), patchPedal(P::bassLimit, -17, 104, 11, 0)}},
    {"Picked Mid Bark", {patchPedal(P::compressor, -1, 31, 21, 56, 1), patchPedal(P::bassDi, -3, 14, 44, 0, 5, 3)}},
    {"Doom Bass Octaves", {patchPedal(P::octaveMixer, 75, 29, 0, -3), patchPedal(P::bassDi, -4, 22, 52, 4, 3, -4)}},
    {"Clean Modern Bass Attack", {patchPedal(P::bassDi, -2, 9, 32, 1, 3, 2), patchPedal(P::bassLimit, -19, 76, 18, 0)}},
    {"Low-Tuned Bass Tightener", {patchPedal(P::keyedGate, -53, 54, 91, -70), patchPedal(P::bassDi, -4, 17, 45, -2, 5, 1)}},
    {"Fretless Rock Lead", {patchPedal(P::bassDi, -2, 11, 38, 2, 3, -2), patchPedal(P::bassChorus, 27, .61f, 44, 213), patchPedal(P::bucketEcho, 16, 14, 274, 10, 0, 0)}},
    {"Lowline Pick Grit", {patchPedal(P::lowlineDrive, -5, 30, 77, 1, 3, 205),
        patchPedal(P::centerlineBoost, -2, 5, 630, 1), patchPedal(P::bassLimit, -17, 105, 10, 0)}},
};

constexpr PedalboardFactoryPatch ukrainianFolkAndFusion[] {
    {"Bandura-Inspired Sparkle", {patchPedal(P::acousticSim, 65, 59, 65, 0, 0), patchPedal(P::octaveMixer, 89, 0, 17, -2), patchPedal(P::reverb, 18, 52, 32, 2)}},
    {"Carpathian Dance Pick", {patchPedal(P::compressor, 0, 38, 8, 58, 0), patchPedal(P::equalizer, -1, -3, 2, 2), patchPedal(P::delay, 9, 4, 99, 1)}},
    {"Duma Drone", {patchPedal(P::octaveMixer, 82, 28, 0, -3), patchPedal(P::tapeHeads, 20, 26, 270, 42, 3, 0), patchPedal(P::reverb, 16, 40, 45, 1)}},
    {"Village Hall Strum", {patchPedal(P::acousticSim, 63, 46, 53, -1, 1), patchPedal(P::compressor, -1, 25, 26, 48, 3), patchPedal(P::reverb, 15, 46, 30, 0)}},
    {"Kalyna Tremolo", {patchPedal(P::transparentDrive, -3, 7, -2, -1, 0), patchPedal(P::harmonicTremolo, 3.1f, 50, 685, 0), patchPedal(P::compactReverb, 21, 0)}},
    {"Folk Fusion Echo Lead", {patchPedal(P::goldDrive, -5, 16, -1), patchPedal(P::touchEcho, 18, 286, 20, 42), patchPedal(P::reverb, 16, 48, 37, 2)}},
};
}

const std::array<PedalboardFactoryStyle, 22> pedalboardFactoryStyles {{
    {"Clean", clean}, {"Blues", blues}, {"Jazz", jazz}, {"Bossa Nova", bossaNova}, {"Latin", latin},
    {"Funk & Soul", funkAndSoul}, {"Country & Roots", countryAndRoots}, {"Rock", rock}, {"Metal", metal},
    {"Ambient", ambient}, {"Ambient Swells", ambientSwells}, {"Shoegaze & Post-rock", shoegazeAndPostRock}, {"Bass", bass},
    {"Reggae & Dub", reggaeAndDub}, {"Surf & Instrumental", surfAndInstrumental}, {"Punk & Hardcore", punkAndHardcore},
    {"Indie & Dream Pop", indieAndDreamPop}, {"Psychedelic & Prog", psychedelicAndProg},
    {"Worship & Modern Clean", worshipAndModernClean}, {"Electronic & Glitch", electronicAndGlitch},
    {"Bass Rock & Metal", bassRockAndMetal}, {"Ukrainian Folk & Fusion", ukrainianFolkAndFusion},
}};
}
