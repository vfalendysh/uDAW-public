#include "TimelineControls.h"
#include "FactoryTrackPatches.h"
#include "FactoryInsert.h"
#include "../Inserts/BloomReverb/BloomReverb.h"
#include "../Inserts/CabinetIR/CabinetIR.h"
#include "PluginHost.h"
#include "../Inserts/ProductionEffects/ProductionEffects.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "../Inserts/Pitch/PitchCorrection.h"
#include "../Inserts/BuiltIn/ModularSynth.h"
#include "../Inserts/BuiltIn/StockInstruments.h"
#include "../Inserts/BuiltIn/StockEffects.h"
#include "../Inserts/Voice/VoiceEffects.h"
#include <stdexcept>
#include <variant>

namespace studio
{
namespace
{
struct Tone
{
    float lowCut, highCut, lowShelf, lowMid, lowMidHz, presence, air;
};

enum class Colour { dry, deEss, tape, tube, chorus, tremolo };

enum class ChannelChain { standard, linkedBus, opticalStrip, speakerRoom };

struct ChannelPatch
{
    const char* name;
    const char* description;
    Tone tone;
    DynamicsParameters compressor;
    float room = 0;
    Colour colour = Colour::dry;
    float amount = 0;
    ChannelChain chain = ChannelChain::standard;
};

// EQ values are Hz and dB. Compressor values follow the track dynamics controls.
constexpr ChannelPatch vocals[] {
    {"Lead Vocal Focus", "Tight lows and gentle presence keep a lead vocal up front.", {90, 19500, -1, -2.5f, 330, 2.2f, 1}, {-22, 3, 16, 115, 1}, .1f, Colour::deEss, 5},
    {"Intimate Vocal", "Soft top and slow compression retain the shape of close singing.", {65, 14800, .5f, -1.5f, 240, .8f, -1}, {-20, 2, 30, 145, 1}, .06f},
    {"Bright Pop Lead", "Adds articulation and air with a de-esser for sharp consonants.", {105, 22000, -1.5f, -3, 380, 2.7f, 3}, {-26, 3.5f, 10, 90, 2}, .14f, Colour::deEss, 7},
    {"Rock Vocal Edge", "Tube colour and an upper-mid lift help a vocal compete with guitars.", {95, 16500, -1, -2, 280, 3, 0}, {-24, 4, 13, 85, 1}, .07f, Colour::tube, 5},
    {"Warm Soul Lead", "Smooth tape colour and moderate compression soften the top end.", {70, 16800, 1, -2, 340, .5f, -1}, {-23, 2.5f, 26, 175, 1}, .17f, Colour::tape, 4},
    {"Rap Lead Tight", "Dry, quick levelling with a cut in the low mids.", {100, 17800, -1, -3, 290, 2.4f, 1}, {-25, 4, 6, 75, 2}, 0, Colour::deEss, 6},
    {"Breathy Vocal Air", "Adds top-end air while shaving nasal mids.", {110, 22000, -1.5f, -2.5f, 650, .4f, 3.5f}, {-23, 2.2f, 25, 160, 1}, .15f, Colour::deEss, 4},
    {"Soft Harmony Stack", "Rolls off lows and softens presence for backing harmonies.", {170, 14800, -2, -2, 410, -.8f, .8f}, {-24, 3, 14, 145, 1}, .22f},
    {"Vocal Double Width", "A short chorus spreads vocal doubles with restrained low end.", {140, 16500, -2, -2, 370, 1.5f, .7f}, {-22, 2.6f, 15, 125, 1}, .14f, Colour::chorus, 20},
    {"Choir Distance", "Soft presence and a longer space place a choir further back.", {125, 12500, -1.5f, -2.1f, 300, -1.5f, -1}, {-19, 1.8f, 42, 230, 0}, .32f},
    {"Vocal Telephone", "Narrow-band colour for a deliberately distant or filtered vocal.", {480, 3500, -5, -1, 690, 3, -3}, {-28, 4, 8, 100, 1}, 0, Colour::tube, 8},
    {"Dry Narrated Vocal", "Keeps the voice close with no reverb and smooth peak control.", {80, 16000, -1, -2, 330, 1.4f, .5f}, {-24, 2.8f, 12, 125, 1}, 0, Colour::deEss, 4},
};

constexpr ChannelPatch speech[] {
    {"Podcast Host", "A close speech chain with rumble filtering and consistent level.", {75, 15700, -.5f, -2.4f, 310, 1.5f, 0}, {-24, 3, 12, 145, 2}, 0, Colour::deEss, 5},
    {"Podcast Guest", "A stronger low-mid cut helps a boxy guest microphone.", {100, 15000, -1.5f, -3.7f, 470, 2, 0}, {-26, 3.4f, 11, 120, 2}, 0},
    {"Audiobook Natural", "Mild sibilance control and slow compression keep speech natural.", {60, 17200, 0, -1.4f, 280, .7f, 0}, {-22, 2.2f, 22, 190, 1}, 0, Colour::deEss, 4},
    {"Broadcast Presence", "A mid-forward broadcast sound with firmer peak levelling.", {95, 14000, 1, -2.5f, 350, 2.7f, .2f}, {-28, 4, 7, 105, 2}, 0, Colour::tape, 4},
    {"Boom Mic Cleanup", "Cuts rumble and reduces low-mid buildup on a boom recording.", {120, 16200, -2, -3.3f, 230, 1.2f, 0}, {-20, 2, 25, 158, 0}},
    {"Lavalier Clarity", "Reduces chest resonance and restores speech articulation.", {105, 17000, -2, -3, 420, 2.4f, .5f}, {-23, 2.5f, 16, 120, 1}, 0, Colour::deEss, 4},
    {"Harsh Speech Softener", "Tames bright microphones with smoother upper mids.", {85, 10600, 0, -.7f, 350, -2.5f, -2}, {-22, 2.4f, 19, 140, 1}, 0, Colour::deEss, 9},
    {"Deep Voice Definition", "Trims proximity effect and lifts consonant definition.", {68, 15300, -2.5f, -2.6f, 210, 2.4f, .5f}, {-24, 3, 17, 155, 1}},
    {"Quiet Voice Level", "Raises soft narration with a controlled, medium attack.", {82, 14800, -.6f, -1.8f, 330, 1.5f, .4f}, {-30, 3, 13, 220, 4}, 0, Colour::deEss, 5},
    {"Dialogue Room Match", "Adds a little room to dry edits and keeps consonants clear.", {95, 13500, -1, -2.4f, 370, 1.3f, -.5f}, {-22, 2, 24, 145, 1}, .07f},
    {"Radio Comms", "Narrow, driven coloration for dialogue coming through a radio.", {580, 2950, -6, 1, 1000, 3, -4}, {-31, 5, 6, 95, 1}, 0, Colour::tube, 9},
    {"Dialogue Peak Control", "Faster compression for speech with abrupt changes in level.", {88, 14500, -.5f, -1.8f, 285, 1.1f, -.5f}, {-20, 4.5f, 4, 85, 2}},
};

constexpr ChannelPatch acoustic[] {
    {"Acoustic Strum Clear", "Cuts boom and leaves room for vocals over strummed steel strings.", {95, 20000, -1.5f, -3.2f, 240, 1, 1.7f}, {-22, 2.4f, 27, 140, 1}, .10f},
    {"Fingerstyle Warmth", "Supports the body of individual notes without flattening their attack.", {55, 15400, 1.2f, -1.6f, 340, .9f, -.5f}, {-21, 2, 33, 170, 1}, .11f, Colour::tape, 3},
    {"Nylon Guitar Detail", "Keeps nylon-string lows full with enough presence for finger attack.", {62, 17000, .7f, -1.1f, 240, 1.3f, .9f}, {-22, 2.2f, 24, 170, 1}, .12f},
    {"Acoustic DI Tamer", "Rolls back pickup quack and adds a small amount of room.", {85, 12400, .4f, -2, 330, -3.5f, -.2f}, {-23, 2.7f, 19, 135, 1}, .10f},
    {"Dreadnought Boom Cut", "Clears the low resonance of a close-miked dreadnought.", {80, 18300, -2.7f, -4.2f, 155, .8f, 1.2f}, {-21, 2.4f, 25, 165, 1}},
    {"Mandolin Chop", "Keeps short chords crisp while clearing lower mids.", {175, 17000, -2, -1.8f, 460, 2.8f, .5f}, {-24, 2.6f, 14, 94, 1}, .07f},
    {"Ukulele Light Room", "Lifts the top of ukulele strums with a modest room sound.", {165, 19000, -1.4f, -2, 365, .7f, 1.8f}, {-23, 2, 25, 130, 1}, .16f},
    {"Banjo Pick Softener", "Reduces metallic pick edges while keeping the fast attack.", {145, 13200, -1, -1.1f, 410, -2.7f, .3f}, {-22, 2.6f, 20, 97, 1}, .08f},
    {"Fiddle Close Mic", "Softens hard bow frequencies and gently controls peaks.", {110, 15100, -1, -1.8f, 440, -2, .5f}, {-23, 3, 17, 142, 1}, .15f},
    {"Harp Air", "Clears low resonance and retains the air above plucked strings.", {57, 22000, -.4f, -2, 205, 1, 2.3f}, {-20, 1.7f, 35, 220, 0}, .21f},
    {"Acoustic Doubles", "Thin, wide doubles fit around the main acoustic performance.", {150, 15100, -2, -3, 375, 1.3f, .4f}, {-22, 2.6f, 14, 140, 1}, .13f, Colour::chorus, 15},
    {"Resonator Bite", "Adds slide definition and gentle tube colour.", {106, 14500, -1.2f, -1.8f, 280, 2.5f, .6f}, {-20, 2.5f, 25, 155, 1}, .12f, Colour::tube, 4},
};

constexpr ChannelPatch guitars[] {
    {"Clean Electric Comp", "Shapes and levels a clean amp recording.", {76, 13700, -1, -1.6f, 285, 1.5f, 1}, {-22, 2.8f, 22, 125, 1}},
    {"Crunch Rhythm Fit", "Cuts low-mid buildup and tucks the high fizz of crunchy rhythm parts.", {99, 10500, -1.5f, -2.9f, 335, 1.2f, -.9f}, {-19, 2, 30, 110, 0}},
    {"High Gain Fizz Cut", "Low and high cuts focus an already distorted guitar recording.", {110, 7200, -1, -2.4f, 440, -.3f, -2}, {-18, 1, 20, 150, 0}},
    {"Lead Guitar Forward", "A mid lift and gentle space keep a lead line present in the mix.", {90, 12000, -.5f, -1.3f, 305, 2.8f, .5f}, {-23, 3, 16, 135, 1}, .16f},
    {"Clean Electric Chorus", "Adds slow stereo movement and soft room to a clean amp recording.", {93, 15200, -1, -1.7f, 320, 1.2f, .4f}, {-24, 2, 24, 120, 1}, .12f, Colour::chorus, 31},
    {"Electric Tremolo Space", "A gentle tremolo adds movement to sustained chords.", {76, 14000, 0, -.8f, 285, .5f, .4f}, {-20, 2, 28, 140, 1}, .18f, Colour::tremolo, 41},
    {"Double-Tracked Rhythm Trim", "Clears the bottom of rhythm doubles without adding width or reverb.", {126, 8320, -2, -3.3f, 285, .5f, -1.6f}, {-18, 1, 23, 150, 0}},
    {"Electric Jazz Round", "Takes some edge off a clean jazz guitar and gives it a soft room.", {66, 10400, 1, -1.3f, 300, -.5f, -1.2f}, {-21, 2.1f, 25, 160, 1}, .17f},
    {"Baritone Guitar Space", "Keeps the lower register while tidying the low mids.", {47, 10500, .6f, -2, 212, 1.3f, -.8f}, {-22, 2.3f, 24, 162, 1}, .09f},
    {"Miked Cabinet Warmth", "Tape colour softens the top of an amp recorded close to the speaker.", {81, 9400, .4f, -2, 290, .5f, -1.4f}, {-20, 2, 27, 150, 0}, 0, Colour::tape, 4},
    {"Guitar Pick Definition", "Lifts articulation for a part that sits behind drums and bass.", {92, 12700, -.6f, -1.8f, 320, 3.2f, 1}, {-21, 2, 36, 115, 1}},
    {"Electric E-Bow Space", "Softens attack frequencies and gives sustained parts a wide wash.", {101, 11800, -1, -2, 280, -.5f, .8f}, {-22, 1.8f, 45, 210, 1}, .28f, Colour::chorus, 26},
};

constexpr ChannelPatch bass[] {
    {"Bass Fingerstyle Pocket", "Levels fingerstyle bass with a soft low-mid contour.", {32, 7800, 1.8f, -1.8f, 255, .8f, -1}, {-24, 3, 23, 166, 1}},
    {"Bass Pick Definition", "Highlights pick attack for bass that needs to read through guitars.", {38, 9820, .5f, -2.3f, 270, 3, .3f}, {-22, 3.8f, 17, 115, 1}},
    {"Bass Slap Control", "Smooths slap peaks with a low-mid cut and open top end.", {35, 13300, 1.1f, -3.3f, 360, 2.2f, 1.5f}, {-21, 4, 7, 83, 1}},
    {"Bass Dub Foundation", "Round subs and steep high-end rolloff for dub lines.", {27, 2550, 2.8f, -2.5f, 270, -2, -3}, {-25, 3.5f, 24, 221, 1}},
    {"Upright Bass Wood", "Keeps the body of an upright bass while reducing woolly lows.", {42, 6150, -.8f, -3.5f, 195, 1.2f, -1.5f}, {-24, 2.4f, 27, 187, 1}},
    {"Fretless Bass Air", "Shines a light on midrange detail with subtle width.", {35, 9570, 1, -1.6f, 295, 1.7f, .5f}, {-23, 2.6f, 29, 169, 1}, .05f, Colour::chorus, 10},
    {"Bass Tape Round", "Tape colour and slow release round out a soft bass line.", {34, 5610, 1.7f, -1.1f, 250, 0, -1.2f}, {-24, 2.5f,  30, 200, 1}, 0, Colour::tape, 4},
    {"Bass Rock Midrange", "Brings midrange grit forward with a low-shelf cut.", {44, 8980, -.7f, 1.2f, 780, 1.7f, -.1f}, {-23, 3.2f, 19, 121, 1}, 0, Colour::tube, 5},
    {"Bass Sub Cleanup", "Removes infrasonic energy and reins in long low notes.", {31, 4190, -.2f, -2.5f, 189, -.3f, -1}, {-24, 4.5f, 12, 172, 1}},
    {"Low B String Control", "Keeps a low B clear with a tight low-mid cut and steady release.", {25, 7600, .6f, -2.8f, 225, .6f, .3f}, {-25, 3.9f, 18, 157, 1}},
    {"Synth Bass Mix Fit", "Tucks low mids and holds peaks for an already recorded synth bass.", {28, 6420, -.4f, -2.1f, 335, .7f, -.4f}, {-26, 3.7f, 10, 145, 1}},
    {"Picked Bass Drive", "Adds controlled harmonics and enough pick edge for dense mixes.", {40, 8650, .5f, -1.4f, 240, 2.2f, -.4f}, {-24, 3.4f, 12, 112, 1}, 0, Colour::tube, 7},
};

constexpr ChannelPatch drums[] {
    {"Kick Low Punch", "Shapes kick weight and attack with slower compression.", {30, 10700, 2.5f, -4.1f, 280, 2.5f, -.7f}, {-19, 3.2f, 32, 105, 1}},
    {"Kick Tight Click", "A lean kick sound with emphasis on the beater.", {43, 12900, .4f, -4.5f, 360, 4, 1}, {-23, 4, 19, 86, 1}},
    {"Kick Sub Weight", "A rounded low kick with a softer attack band.", {26, 6620, 3.4f, -3.1f, 225, -.8f, -2}, {-22, 3.5f, 26, 130, 1}},
    {"Snare Top Crack", "Brings out attack and tucks the low-mid ring.", {95, 17600, -.5f, -3.6f, 595, 3.3f, 1}, {-21, 3.2f, 23, 105, 1}, .09f},
    {"Snare Bottom Sizzle", "Brightens snare wires while keeping kick spill out of the lows.", {155, 16900, -2.3f, -1.8f, 440, 2.6f, 2.1f}, {-24, 3, 12, 83, 1}},
    {"Snare Brush Detail", "Gentle dynamics and a softer room for brushes.", {100, 18000, -.3f, -1.8f, 455, 1, 1.2f}, {-22, 2, 32, 128, 1}, .13f},
    {"Rack Tom Focus", "Cuts low-mid boxiness and preserves the stick transient.", {53, 14000, 1, -3.4f, 315, 1.9f, .6f}, {-20, 3, 27, 123, 1}},
    {"Floor Tom Body", "Adds weight with a lower cutoff and slower release.", {37, 12100, 2.3f, -3, 270, 1.2f, -.3f}, {-21, 3, 31, 156, 1}},
    {"Overheads Bright", "Adds cymbal air while rolling off drum spill.", {130, 22000, -1.5f, -1.5f, 370, .4f, 2.1f}, {-18, 1.7f, 45, 162, 0}},
    {"Overheads Soft", "Tames bright cymbals while keeping space above the kit.", {101, 15700, -.7f, -1.7f, 455, -1.8f, -1.5f}, {-19, 2, 40, 188, 0}},
    {"Drum Room Crush", "Fast compression and tape colour give room mics a denser sound.", {69, 15500, -1, -2.1f, 390, 1.1f, -.5f}, {-31, 8, 6, 115, 3}, 0, Colour::tape, 6},
    {"Drum Group Glue", "Slow attack and light compression keep the kit moving together.", {30, 19000, .3f, -1.5f, 320, .8f, .6f}, {-16, 2, 32, 135, 1}},
};

constexpr ChannelPatch percussion[] {
    {"Shaker Air", "Clears lower spill and leaves plenty of high-end movement.", {340, 20500, -3, -1.2f, 720, .9f, 1.5f}, {-24, 2.5f, 12, 92, 1}},
    {"Tambourine Trim", "Softens harsh attack and leaves the jingles audible.", {245, 17800, -2, -1.7f, 670, -2, 1.5f}, {-23, 3.2f, 9, 88, 1}, .06f},
    {"Conga Skin Detail", "Cuts boxiness while keeping the open tone and slap distinct.", {75, 14400, .3f, -2.7f, 350, 2.3f, .6f}, {-21, 2.7f, 23, 137, 1}, .10f},
    {"Bongo Attack", "Gives sharper hand attacks room above the accompaniment.", {115, 15100, -.8f, -2, 470, 2.4f, .8f}, {-22, 2.5f, 23, 102, 1}, .09f},
    {"Djembe Floor and Slap", "Retains the bass strike and keeps slap definition.", {53, 14400, 1.4f, -2.4f, 285, 1.8f, .5f}, {-22, 3, 19, 134, 1}, .07f},
    {"Cajon Seat Mic", "Rolls off rumble and tightens the bass and slap balance.", {58, 12600, 1, -3.4f, 240, 2, -.2f}, {-22, 3.4f, 21, 127, 1}},
    {"Handclap Presence", "Focuses the crack of layered claps with a small room.", {185, 18200, -1.7f, -2.3f, 530, 2, 1.8f}, {-23, 3, 17, 82, 1}, .15f},
    {"Claves and Woodblock", "Controls short wood hits without exaggerating their top end.", {145, 13300, -1.6f, -1.2f, 445, 1.5f, -.2f}, {-21, 2.8f, 16, 94, 1}, .07f},
    {"Marimba Warm", "Keeps the round tone of the bars with a touch of room.", {55, 12100, 1.2f, -1.9f, 335, .3f, -.8f}, {-21, 2, 31, 155, 1}, .18f},
    {"Vibraphone Shimmer", "Opens up the ring of the bars with slow stereo movement.", {88, 18200, -.5f, -1.6f, 470, .8f, 1.7f}, {-23, 2, 29, 183, 1}, .22f, Colour::chorus, 16},
    {"Orchestral Percussion Room", "Gentle peak control and a fuller room for orchestral percussion.", {48, 17800, -.5f, -1.7f, 280, .9f, .6f}, {-19, 1.8f, 45, 215, 0}, .26f},
    {"Percussion Group Glue", "Lightly compresses percussion while preserving the transients.", {76, 17600, -.4f, -1.7f, 390, .7f, .9f}, {-18, 2, 33, 136, 1}},
};

constexpr ChannelPatch mix[] {
    {"Low Cut 80 Hz", "High-pass cleanup for any audio or instrument track.", {80, 22000, 0, 0, 300, 0, 0}, {-18, 1, 8, 120, 0}},
    {"Dark Background", "Darkens a layer so it sits behind the lead.", {105, 5600, -1, -1.1f, 390, -1, -2}, {-18, 1, 8, 120, 0}},
    {"Air Shelf", "Adds a small top-end lift to a dull source.", {0, 22000, 0, 0, 260, .4f, 2.5f}, {-18, 1, 8, 120, 0}},
    {"Boxiness Cut", "Dips the low mids without adding dynamics or space.", {55, 22000, 0, -4.2f, 415, .4f, 0}, {-18, 1, 8, 120, 0}},
    {"Presence Lift", "Adds a small upper-mid lift to bring a part closer.", {44, 21000, 0, -.5f, 275, 2.5f, .4f}, {-18, 1, 8, 120, 0}},
    {"Gentle Track Glue", "Light linked compression with a slow attack.", {26, 22000, .2f, -.7f, 325, .3f, .3f}, {-19, 2, 34, 146, 1}},
    {"Fast Peak Catch", "Quick compression for sharp transients on a single track.", {36, 20900, 0, -.4f, 285, .2f, 0}, {-17, 5, 3, 76, 1}},
    {"Tape Softener", "Adds low-drive tape colour with some top-end smoothing.", {29, 15900, .3f, -.5f, 385, -.1f, -.8f}, {-21, 2, 27, 175, 0}, 0, Colour::tape, 5},
    {"Tube Harmonics", "Adds tube colour with a low cut to keep the bass focused.", {55, 17700, .2f, -.9f, 315, .6f, .3f}, {-18, 1, 8, 120, 0}, 0, Colour::tube, 6},
    {"Small Shared Space", "Adds light track reverb and trims low-mid buildup.", {88, 16300, -.6f, -1.9f, 384, .5f, .3f}, {-20, 2, 25, 142, 1}, .18f},
    {"Wide Chorus Layer", "Adds stereo chorus with reduced low-end buildup.", {102, 15200, -1, -2, 310, .6f, .5f}, {-18, 1, 8, 120, 0}, .09f, Colour::chorus, 31},
    {"Band-Limited Insert", "An effects-track tone with intentional low and high cuts.", {410, 3900, -4, -.8f, 660, 2, -2}, {-26, 3.5f, 10, 111, 1}, 0, Colour::tube, 5},
    {.name = "Linked Bus", .description = "A 2:1 stereo compressor with a 20 ms attack to preserve the leading edge.",
     .tone = {}, .compressor = {-14, 2, 20, 150, 0}, .chain = ChannelChain::linkedBus},
    {.name = "Linked Drum Bus", .description = "A slower attack and fast recovery bring out drum transients.",
     .tone = {}, .compressor = {-16, 3, 30, 80, 0}, .chain = ChannelChain::linkedBus},
    {.name = "Linked Vocal Bus", .description = "A gentle ratio and longer recovery smooth a group of voices.",
     .tone = {}, .compressor = {-18, 1.8f, 9, 240, 0}, .chain = ChannelChain::linkedBus},
    {.name = "Optical Channel Strip", .description = "Reorder Console Drive, Tube Shelf EQ and Optical Level as separate inserts.",
     .tone = {}, .compressor = {}, .chain = ChannelChain::opticalStrip},
    {.name = "Speaker and Room", .description = "Choose a speaker in Cabinet IR Loader and adjust room decay in Bloom Reverb.",
     .tone = {}, .compressor = {}, .chain = ChannelChain::speakerRoom},
};

enum class Voice { layeredKeys, waveSynth, electricPiano, modularBass };

struct InstrumentPatch
{
    const char* name;
    const char* description;
    Voice voice;
    int model;
    float timbre, motion, cutoff, attack, release, width, output, room;
};

constexpr InstrumentPatch keys[] {
    {"Velvet Tine Piano", "Dark tine pickup with a smooth decay for soft chords.", Voice::electricPiano, 0, 24, 10, 3600, 8, 490, 55, -7, .12f},
    {"Dry Tine Comping", "A quick tine attack and short release for tightly voiced chords.", Voice::electricPiano, 0, 49, 0, 6300, 4, 156, 24, -6, 0},
    {"Reed Piano Bite", "Reed voicing with a stronger edge for funk comping.", Voice::electricPiano, 1, 68, 0, 7100, 3, 255, 29, -7, .06f},
    {"Slow Tremolo Keys", "Soft tine keys with a clear tremolo pulse.", Voice::electricPiano, 0, 31, 56, 4900, 6, 410, 67, -8, .15f},
    {"Wide Ballad Tines", "A wide tine sound with a long release and gentle tremolo.", Voice::electricPiano, 0, 43, 17, 5850, 8, 820, 90, -8, .20f},
    {"Dark Reed Ballad", "Warm reed voicing with a softer pickup and longer sustain tail.", Voice::electricPiano, 1, 26, 11, 3200, 10, 690, 48, -7, .13f},
    {"Glass Arpeggio Keys", "Bright glass keys with brisk release for moving arpeggios.", Voice::layeredKeys, 1, 67, 0, 8700, 6, 244, 74, -8, .12f},
    {"Soft Drawbar Chords", "Rounded organ-like keys for sustained comping.", Voice::layeredKeys, 3, 40, 0, 4300, 21, 275, 49, -8, .09f},
    {"Jazzy Layered Keys", "A warm electric-key layer with light reverb.", Voice::layeredKeys, 0, 43, 0, 4450, 10, 395, 55, -7, .12f},
    {"Muted Plucked Keys", "Dark short plucks that sit well alongside a lead line.", Voice::layeredKeys, 4, 34, 0, 2800, 3, 102, 30, -6, .05f},
    {"Felt-Soft Key Layer", "Soft pad harmonics blend into a gentle piano-like attack.", Voice::layeredKeys, 2, 32, 0, 2770, 19, 660, 69, -8, .14f},
    {"Mono Bass Keys", "A narrow, low-register keyboard sound with short release.", Voice::layeredKeys, 5, 54, 0, 2100, 6, 138, 0, -8, 0},
};

constexpr InstrumentPatch synths[] {
    {"Soft Sub Waves", "Rounded low end and fast articulation for short bass notes.", Voice::waveSynth, 0, 9, 5, 1060, 4, 118, 0, -9, 0},
    {"Hollow Pulse Bass", "Hollow waves with a narrow image and a quick release.", Voice::waveSynth, 1, 38, 14, 1900, 6, 169, 9, -8, 0},
    {"Metallic Bass Edge", "Brighter wavetable harmonics that cut through a bass arrangement.", Voice::waveSynth, 2, 39, 17, 2950, 5, 158, 15, -9, 0},
    {"Neon Saw Lead", "A bright saw-like lead with restrained motion.", Voice::waveSynth, 0, 64, 12, 7800, 8, 210, 38, -8, .13f},
    {"Thin Pulse Lead", "Narrow pulse texture with movement for a focused midrange lead.", Voice::waveSynth, 1, 72, 27, 5400, 9, 222, 32, -8, .15f},
    {"Metal Bell Lead", "Metallic harmonics and a clear decay for bell-like phrases.", Voice::waveSynth, 2, 81, 11, 9500, 3, 590, 57, -10, .16f},
    {"Slow Horizon Pad", "Wide classic waves that fade in slowly under chords.", Voice::waveSynth, 0, 36, 24, 3350, 620, 1570, 95, -9, .23f},
    {"Hollow Mist Pad", "Soft hollow waves with a long tail and slow motion.", Voice::waveSynth, 1, 21, 37, 2700, 490, 1750, 87, -10, .24f},
    {"Metallic Motion Pad", "A wide pad with metallic harmonics and more internal movement.", Voice::waveSynth, 2, 43, 57, 4650, 380, 1330, 90, -11, .21f},
    {"Quartz Pluck", "Fast metallic plucks with a short release, suited to repeating parts.", Voice::waveSynth, 2, 67, 8, 7400, 2, 113, 49, -9, .08f},
    {"Hollow Arp Steps", "Light hollow waves with enough movement for a rhythmic MIDI line.", Voice::waveSynth, 1, 47, 39, 3700, 5, 141, 61, -9, .10f},
    {"Classic Brass Swell", "Classic waves bloom into held chords with a wider sustain.", Voice::waveSynth, 0, 79, 13, 4950, 155, 558, 65, -9, .13f},
    {"Sliding Bass Steps", "Hold a note during playback for accented sixteenths, a lower octave and filtered drive with tempo delay.",
     Voice::modularBass},
};

template <typename Recipe>
struct Group
{
    const char* name;
    TrackBadge badge;
    TrackPatchType type;
    std::span<const Recipe> recipes;
};

struct Retune { float amount, time; };
struct Harmony { int interval; float mix, time; };
struct Shift { int style; float pitch, formant, mix, trim; };
struct Robot { int style; float carrier, clarity, mix, trim; };

struct VocalPatch
{
    ChannelPatch channel;
    std::variant<Retune, Harmony, Shift, Robot> effect;
};

constexpr Tone lead {82, 19800, -1, -2, 340, 1.6f, 1};
constexpr Tone backing {125, 16500, -1, -2.5f, 440, 0.8f, 0};
constexpr Tone speechTone {76, 15800, -.6f, -2.6f, 320, 1.7f, .3f};
constexpr Tone creative {58, 18400, 0, -1, 310, .5f, 0};
constexpr DynamicsParameters smooth {-22, 2.5f, 21, 140, 1};
constexpr DynamicsParameters punch {-25, 3.6f, 11, 95, 1};
constexpr DynamicsParameters gentle {-19, 1.8f, 32, 170, 0};

constexpr VocalPatch vocalEffects[] {
    {{"Natural Lead Tune", "Soft pitch correction, gentle compression and a light space for a lead vocal.",
      lead, smooth, .08f, Colour::deEss, 4}, Retune{80, 55}},
    {{"Smooth Ballad Tune", "Slow correction keeps expressive slides and vibrato in a softer vocal.",
      {68, 17400, .6f, -2, 300, 1.1f, .5f}, gentle, .18f, Colour::deEss, 4}, Retune{56, 108}},
    {{"Tight Pop Vocal", "Quick correction and bright presence for a tightly pitched pop lead.",
      {98, 22000, -1, -2.9f, 360, 2.7f, 2.1f}, punch, .12f, Colour::deEss, 7}, Retune{95, 12}},
    {{"Hard Tune Lead", "Full-strength instant correction for pronounced pitch steps. Set the song key in Pitch Correction.",
      lead, punch, .09f, Colour::deEss, 6}, Retune{100, 0}},
    {{"Hard Tune Ad-libs", "Stepped pitch with a filtered top and more space for ad-libs.",
      {170, 12500, -2, -3, 390, 2.2f, -.8f}, punch, .24f, Colour::deEss, 5}, Retune{100, 0}},
    {{"Fifth Above Backing", "Blend in a fixed fifth above for a brighter harmonic layer.",
      backing, smooth, .17f, Colour::deEss, 4}, Harmony{2, 24, 28}},
    {{"Fifth Below Backing", "Tuck a fixed lower fifth behind the original vocal.",
      backing, smooth, .12f, Colour::deEss, 4}, Harmony{3, 21, 34}},
    {{"Octave Air Double", "A quiet upper octave adds lift on hooks and backing vocals.",
      {138, 18300, -2, -2.2f, 440, 1.3f, 1.5f}, gentle, .18f, Colour::deEss, 6}, Harmony{4, 18, 30}},
    {{"Octave Shadow", "A low octave adds weight while the original voice stays up front.",
      creative, smooth, .07f}, Harmony{5, 28, 37}},
    {{"Vocal Double Close", "Blend a slightly detuned and softened voice for a close double.",
      backing, smooth, .07f, Colour::deEss, 4}, Shift{0, -.12f, -.8f, 34, 0}},
    {{"Deep Narrator", "Lower pitch and resonance for a fuller character voice with little room.",
      speechTone, smooth, 0, Colour::deEss, 4}, Shift{1, 1, -.7f, 100, 1}},
    {{"Bright Character Voice", "Raise the pitch and resonance for a clear, animated character voice.",
      speechTone, gentle, .03f, Colour::deEss, 5}, Shift{2, 0, .4f, 100, 0}},
    {{"Giant Voice", "A heavily lowered, resonant voice with some room around it.",
      {42, 12000, .4f, -1.7f, 250, .8f, 0}, gentle, .22f}, Shift{3, 0, -.4f, 100, 2}},
    {{"Tiny Cartoon Voice", "Raise pitch and formants for a small, bright character voice.",
      backing, smooth, .08f, Colour::deEss, 5}, Shift{4, 1, .5f, 100, 0}},
    {{"Formant Shadow", "Darken the resonance while holding the original note.",
      speechTone, gentle, .03f}, Shift{0, 0, -3.6f, 100, 0}},
    {{"Classic Robot Vocoder", "A low synth carrier follows the consonants and vowels in the voice.",
      creative, smooth, .04f}, Robot{0, 110, 65, 100, 0}},
    {{"Bright Vocoder Chorus", "A higher carrier and a dry blend give the vocal a clear synth layer.",
      backing, smooth, .20f, Colour::deEss, 4}, Robot{0, 165, 78, 72, -1}},
    {{"Metallic Robot Voice", "Ring modulation makes a fully robotic, metallic voice.",
      creative, gentle, .09f}, Robot{1, 145, 55, 100, 1}},
    {{"Robot Intercom", "A lower ring modulator leaves some dry speech for intelligibility.",
      {165, 5700, -2, -2.8f, 430, 1.8f, -.5f}, punch, 0}, Robot{1, 72, 55, 68, 0}},
    {{"Shortwave Radio Voice", "Narrow, driven speech for radio, phone, and dispatch dialogue.",
      {190, 4800, -3, -1, 430, 2, -1}, punch, .02f}, Robot{2, 110, 75, 100, -2}},
};

constexpr Group<ChannelPatch> channelGroups[] {
    {"Vocal", TrackBadge::microphone, TrackPatchType::audio, vocals},
    {"Voiceover", TrackBadge::microphone, TrackPatchType::audio, speech},
    {"Acoustic", TrackBadge::acousticGuitar, TrackPatchType::audio, acoustic},
    {"Guitar", TrackBadge::electricGuitar, TrackPatchType::audio, guitars},
    {"Bass", TrackBadge::bassGuitar, TrackPatchType::audio, bass},
    {"Drums", TrackBadge::drums, TrackPatchType::audio, drums},
    {"Percussion", TrackBadge::percussion, TrackPatchType::audio, percussion},
    {"Mix & FX", TrackBadge::effects, TrackPatchType::mixAndFx, mix},
};

constexpr Group<InstrumentPatch> instrumentGroups[] {
    {"Keys", TrackBadge::piano, TrackPatchType::midi, keys},
    {"Synth", TrackBadge::synth, TrackPatchType::synth, synths},
};

// Factory identities are used by favourites. Each group owns a fixed range so
// adding recipes to one group does not renumber the others.
constexpr int groupStride = 32;
static_assert(studioVocalPatchBase >= studioTrackPatchBase +
             (std::size(channelGroups) + std::size(instrumentGroups)) * groupStride);
static_assert(std::all_of(std::begin(channelGroups), std::end(channelGroups), [](const auto& group) {
    return group.recipes.size() <= groupStride;
}));
static_assert(std::all_of(std::begin(instrumentGroups), std::end(instrumentGroups), [](const auto& group) {
    return group.recipes.size() <= groupStride;
}));

using factoryInsert::set;
using factoryInsert::slot;

void addColour(Track& track, const ChannelPatch& patch)
{
    using Kind = CreativeEffect::Kind;
    switch (patch.colour)
    {
        case Colour::dry: return;
        case Colour::deEss:
        {
            CreativeEffect filter(Kind::deEsser);
            set(filter, {{"reduction", patch.amount}});
            track.plugins.push_back(slot(filter));
            break;
        }
        case Colour::tape: case Colour::tube:
        {
            CreativeEffect colour(Kind::saturation);
            set(colour, {{"mode", patch.colour == Colour::tube ? 1.0f : 0.0f}, {"drive", patch.amount},
                         {"mix", 33}, {"output", -1}});
            track.plugins.push_back(slot(colour));
            break;
        }
        case Colour::chorus: case Colour::tremolo:
        {
            CreativeEffect modulation(Kind::modulation);
            const auto tremolo = patch.colour == Colour::tremolo;
            set(modulation, {{"mode", tremolo ? 1.0f : 0.0f}, {"rate", tremolo ? 3.1f : .58f},
                             {"depth", tremolo ? 64.0f : 35.0f}, {"mix", patch.amount}});
            track.plugins.push_back(slot(modulation));
            break;
        }
    }
}

void addSpeakerRoom(Track& track)
{
    // Embed the generated impulse in the first slot so the patch is portable.
    CabinetIR speaker;
    if (speaker.loadFactory(CabinetIR::Factory::ovalRadio).isNotEmpty())
        throw std::logic_error("Could not build the factory speaker response");
    track.plugins.push_back(slot(speaker));

    BloomReverb room;
    set(room, {{"mode", 0}, {"time", .85f}, {"tone", 48}, {"level", 24}});
    track.plugins.push_back(slot(room));
}

void addOpticalStrip(Track& track)
{
    ProductionEffect drive(ProductionEffect::Kind::drive);
    set(drive, {{"mode", 1}, {"drive", 6}, {"tone", 16000}, {"mix", 35}, {"output", -1}});
    track.plugins.push_back(slot(drive));

    ProductionEffect eq(ProductionEffect::Kind::tubeEq);
    set(eq, {{"bass-frequency", 85}, {"bass-boost", 1.5f}, {"bass-cut", 1},
             {"air-frequency", 9500}, {"air-boost", 2}, {"air-cut", 0}, {"output", -.5f}});
    track.plugins.push_back(slot(eq));

    // Keep the optical stage external. An unavailable module must leave a
    // required slot so catalog filtering cannot offer a partial strip.
    constexpr auto name = "uDAW Optical Level";
    const auto optical = PluginRuntime::installedUdawPlugin(name);
    track.plugins.push_back({name, optical ? optical->createXml()->toString() : juce::String{}});
}

Track buildChannel(TrackBadge badge, const ChannelPatch& patch)
{
    Track track;
    track.name = tr(patch.name);
    track.badge = badge;
    track.mix.reverb = patch.room;
    track.mix.dynamics.quick = false;
    if (patch.chain == ChannelChain::speakerRoom)
    {
        track.mix.dynamics[DynamicsProcessor::compressor].enabled = false;
        addSpeakerRoom(track);
        return track;
    }
    if (patch.chain == ChannelChain::opticalStrip)
    {
        track.mix.dynamics[DynamicsProcessor::compressor].enabled = false;
        addOpticalStrip(track);
        return track;
    }
    if (patch.chain == ChannelChain::linkedBus)
    {
        // Use one editable insert. No extra EQ or track dynamics precede the bus detector.
        track.mix.dynamics[DynamicsProcessor::compressor].enabled = false;
        StockEffect compressor(static_cast<size_t>(DynamicsProcessor::compressor));
        const auto& p = patch.compressor;
        set(compressor, {{"threshold", p.threshold}, {"ratio", p.ratio}, {"attack", p.attack},
                         {"release", p.release}, {"makeup", p.makeup}});
        track.plugins.push_back(slot(compressor));
        return track;
    }
    track.mix.dynamics[DynamicsProcessor::compressor] = {patch.compressor.ratio > 1, patch.compressor};
    CreativeEffect eq(CreativeEffect::Kind::equalizer);
    set(eq, {{"low-cut", patch.tone.lowCut}, {"high-cut", patch.tone.highCut},
             {"band-0-gain", patch.tone.lowShelf}, {"band-1-frequency", patch.tone.lowMidHz},
             {"band-1-gain", patch.tone.lowMid}, {"band-3-gain", patch.tone.presence},
             {"band-4-gain", patch.tone.air}});
    track.plugins.push_back(slot(eq));
    addColour(track, patch);
    return track;
}

PluginSlot vocalInsert(Retune patch)
{
    PitchCorrection effect;
    set(effect, {{"key", 1}, {"strength", patch.amount}, {"speed", patch.time}});
    return slot(effect);
}

PluginSlot vocalInsert(Harmony patch)
{
    PitchCorrection effect(true);
    set(effect, {{"key", 1}, {"interval", static_cast<float>(patch.interval)}, {"strength", patch.mix}, {"speed", patch.time}});
    return slot(effect);
}

PluginSlot vocalInsert(Shift patch)
{
    VoiceChanger effect;
    set(effect, {{"voice", static_cast<float>(patch.style)}, {"pitch", patch.pitch}, {"formant", patch.formant},
                 {"mix", patch.mix}, {"level", patch.trim}});
    return slot(effect);
}

PluginSlot vocalInsert(Robot patch)
{
    RobotVoice effect;
    set(effect, {{"style", static_cast<float>(patch.style)}, {"carrier", patch.carrier}, {"articulation", patch.clarity},
                 {"mix", patch.mix}, {"level", patch.trim}});
    return slot(effect);
}

void addBassSteps(Track& track)
{
    ModularSynth bass;
    set(bass, {{"clock", 1}, {"division", 2}, {"length", 16}, {"gate", 58}, {"sustain", 1},
               {"attack", 4}, {"decay", 84}, {"glide", 32}, {"cutoff", 430}, {"resonance", 49},
               {"env-depth", 34}, {"cv-depth", 24}, {"level", -10}});
    bass.connect(2, 3); // Accent opens the filter.
    constexpr std::array notes {40, 40, 47, 52, 40, -1, 43, 45, 40, 40, -1, 47, 50, 47, 43, 40};
    for (int i = 0; i < ModularSynth::stepCount; ++i)
    {
        const auto key = i < static_cast<int>(notes.size()) ? notes[static_cast<size_t>(i)] : -1;
        const bool slide = i == 3 || i == 7 || i == 12 || i == 15;
        bass.setStep(i, {key < 0 ? 40 : key, key >= 0, key >= 0 && i % 4 == 0, slide});
    }
    track.instrument = slot(bass);
    track.plugins.push_back(vocalInsert(Shift{0, -12, 0, 30, 0}));

    CreativeEffect drive(CreativeEffect::Kind::saturation);
    set(drive, {{"mode", 1}, {"drive", 15}, {"tone", 2400}, {"mix", 65}, {"output", -2}});
    track.plugins.push_back(slot(drive));

    CreativeEffect delay(CreativeEffect::Kind::delay);
    set(delay, {{"division", 4}, {"feedback", 21}, {"cutoff", 2100}, {"duck", 12}, {"mix", 18}});
    track.plugins.push_back(slot(delay));
}

Track build(const Group<InstrumentPatch>& group, const InstrumentPatch& patch)
{
    Track track;
    track.name = tr(patch.name);
    track.badge = group.badge;
    track.isMidi = true;
    track.mix.reverb = patch.room;
    if (patch.voice == Voice::modularBass)
    {
        addBassSteps(track);
        return track;
    }
    StockInstrument voice(static_cast<size_t>(patch.voice));
    const auto model = static_cast<float>(patch.model);
    if (patch.voice == Voice::layeredKeys) set(voice, {{"sound", model}, {"layer", patch.timbre}});
    else if (patch.voice == Voice::waveSynth) set(voice, {{"table", model}, {"morph", patch.timbre}, {"movement", patch.motion}});
    else set(voice, {{"model", model}, {"bite", patch.timbre}, {"tremolo", patch.motion}});
    set(voice, {{"cutoff", patch.cutoff}, {"attack", patch.attack}, {"release", patch.release},
                {"width", patch.width}, {"output", patch.output}});
    track.instrument = slot(voice);
    return track;
}
}

void appendStudioTrackPatches(std::vector<TrackPatchEntry>& entries)
{
    const auto append = [&](const auto& groups, int groupOffset) {
        for (size_t i = 0; i < std::size(groups); ++i)
        {
            const auto& group = groups[i];
            const auto base = studioTrackPatchBase + (groupOffset + static_cast<int>(i)) * groupStride;
            for (size_t j = 0; j < group.recipes.size(); ++j)
            {
                const auto& recipe = group.recipes[j];
                entries.push_back({tr(recipe.name), tr(group.name), tr(recipe.description), {}, group.type, base + static_cast<int>(j)});
            }
        }
    };
    append(channelGroups, 0);
    append(instrumentGroups, static_cast<int>(std::size(channelGroups)));
    for (size_t i = 0; i < std::size(vocalEffects); ++i)
    {
        const auto& channel = vocalEffects[i].channel;
        entries.push_back({tr(channel.name), tr("Vocal FX"), tr(channel.description), {},
                           TrackPatchType::audio, studioVocalPatchBase + static_cast<int>(i)});
    }
}

Track buildStudioTrackPatch(int preset)
{
    if (preset < studioTrackPatchBase) return {};
    if (preset >= studioVocalPatchBase)
    {
        const auto index = static_cast<size_t>(preset - studioVocalPatchBase);
        if (index >= std::size(vocalEffects)) return {};
        const auto& recipe = vocalEffects[index];
        auto track = buildChannel(TrackBadge::microphone, recipe.channel);
        track.plugins.push_back(std::visit([](const auto& effect) { return vocalInsert(effect); }, recipe.effect));
        return track;
    }
    const auto offset = preset - studioTrackPatchBase;
    const auto group = static_cast<size_t>(offset / groupStride);
    const auto index = static_cast<size_t>(offset % groupStride);
    if (group < std::size(channelGroups))
    {
        const auto& category = channelGroups[group];
        return index < category.recipes.size() ? buildChannel(category.badge, category.recipes[index]) : Track{};
    }
    const auto instrumentGroup = group - std::size(channelGroups);
    if (instrumentGroup >= std::size(instrumentGroups)) return {};
    const auto& category = instrumentGroups[instrumentGroup];
    return index < category.recipes.size() ? build(category, category.recipes[index]) : Track{};
}
}
