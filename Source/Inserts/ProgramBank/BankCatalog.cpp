#include "BankCatalog.h"
#include <iterator>

namespace studio::programBank
{
// Original additive spectra, ordered by Colour. Slightly stretched upper
// partials give the struck sounds a different decay from the sustained ranks.
const Spectrum& spectrum(Colour colour)
{
    static constexpr Spectrum profiles[] {
        {{1, 2, 3.001f, 4.003f, 5.006f, 6.012f}, {1, .55f, .28f, .16f, .06f, .05f}}, // felt
        {{1, 2.001f, 3.005f, 4.012f, 5.026f, 8.058f}, {1, .67f, .36f, .27f, .16f, .11f}}, // bright
        {{1, 2, 3, 5, 7, 9}, {1, .17f, .4f, .18f, .08f, .05f}}, // reedKeys
        {{1, 2, 3.5f, 5.19f, 8.6f, 12.73f}, {1, .16f, .23f, .21f, .13f, .08f}}, // tine
        {{1, 4.01f, 9.16f, 12.5f, 15.28f, 17.3f}, {1, .3f, .13f, .065f, .04f, .02f}}, // struck
        {{1, 1.497f, 2.011f, 2.75f, 4.1f, 6.28f}, {.85f, .36f, .46f, .59f, .28f, .26f}}, // bell
        {{1, 2.879f, 4, 6.87f, 9.5f, 13.01f}, {1, .36f, .14f, .12f, .09f, .04f}}, // wood
        {{1, 1.5f, 2, 3, 4, 6}, {1, .47f, .44f, .2f, .15f, .08f}}, // pipes
        {{1, 2, 3, 4, 6, 8}, {.91f, .81f, .38f, .29f, .15f, .14f}}, // drawbars
        {{1, 2, 3, 4, 5, 8}, {.68f, 1, .77f, .51f, .14f, .12f}}, // freeReed
        {{1, 2, 3, 4, 5, 7}, {1, .61f, .49f, .16f, .08f, .04f}}, // nylon
        {{1, 2.001f, 3.001f, 4.003f, 6.004f, 9.015f}, {.86f, .73f, .46f, .37f, .42f, .29f}}, // wire
        {{1, 2, 3, 4, 5, 8}, {1, .57f, .38f, .31f, .13f, .09f}}, // pickup
        {{1, 2, 3, 5, 7, 9}, {.8f, .42f, .61f, .39f, .25f, .19f}}, // drive
        {{1, 2, 3, 4, 5, 6}, {1, .4f, .18f, .06f, .04f, .03f}}, // roundBass
        {{1, 2, 3, 4, 5, 7}, {1, .68f, .32f, .19f, .08f, .07f}}, // stringBass
        {{1, 2, 3, 4, 5, 7}, {.76f, .8f, .63f, .4f, .28f, .11f}}, // bowed
        {{1, 1.003f, 2, 3, 4, 6}, {.93f, .68f, .57f, .38f, .29f, .17f}}, // section
        {{1, 2, 3, 4, 6, 8}, {1, .29f, .12f, .44f, .33f, .12f}}, // choir
        {{1, 2, 3, 4, 5, 6}, {.81f, .96f, .8f, .58f, .41f, .26f}}, // brass
        {{1, 2, 3, 4, 5, 7}, {.84f, .31f, .86f, .49f, .3f, .17f}}, // reed
        {{1, 3, 5, 7, 9, 11}, {1, .53f, .28f, .12f, .08f, .04f}}, // bore
        {{1, 2, 3, 4, 5, 7}, {1, .21f, .09f, .025f, .02f, .01f}}, // flute
        {{1, 3, 5, 7, 9, 11}, {1, .333f, .2f, .143f, .111f, .091f}}, // square
        {{1, 2, 3, 4, 5, 6}, {1, .5f, .333f, .25f, .2f, .167f}}, // saw
        {{1, 1.004f, 2, 2.01f, 3, 5}, {1, .68f, .39f, .26f, .24f, .09f}}, // pad
        {{1, 2.002f, 2.99f, 4.01f, 6.271f, 7.5f}, {1, .36f, .29f, .18f, .21f, .09f}}, // glass
        {{1, 2.01f, 2.756f, 4.532f, 7.18f, 10.7f}, {.87f, .49f, .58f, .23f, .12f, .09f}}, // wireBell
        {{1, 1.462f, 2.35f, 3.47f, 6.63f, 9.71f}, {1, .74f, .68f, .46f, .29f, .12f}}, // noise
    };
    static_assert(std::size(profiles) == static_cast<std::size_t>(Colour::noise) + 1);
    return profiles[static_cast<std::size_t>(colour)];
}

// Standard program order. All sound is generated locally from oscillators
// and filtered noise, including the environmental and percussion programs.
const std::array<Program, 128> programs {{

    // Piano
    {"Hall Piano",           Colour::felt,        3, 1850, 0, 370, 0.79f, 1.6f, 0.04f},
    {"Bright Piano",         Colour::bright,      2, 1310, 0, 245, 1.13f, 2.1f, 0.05f},
    {"Wired Grand",          Colour::bright,      2, 1760, 0, 190, 0.91f, 5.5f, 0.01f},
    {"Saloon Keys",          Colour::felt,        4, 1190, 0, 245, 1.24f, 14, 0.08f},
    {"Reed Piano",           Colour::reedKeys,    3, 1130, 0.08f, 218, 0.73f, 1.2f, 0.01f},
    {"Glass Tine",           Colour::tine,        5, 1560, 0.03f, 340, 0.95f, 2, 0},
    {"Plucked Quill",        Colour::wire,        2, 508, 0.02f, 123, 1.22f, 0.8f, 0.06f},
    {"Clipped Keys",         Colour::pickup,      1, 246, 0.05f, 68, 1.43f, 0, 0.03f},

    // Tuned percussion
    {"Celestial Keys",       Colour::struck,      4, 790, 0, 540, 0.76f, 0.8f, 0.01f},
    {"Silver Bars",          Colour::bell,        1, 873, 0, 920, 1.25f, 0, 0.01f},
    {"Tiny Music Box",       Colour::wireBell,    2, 589, 0, 457, 1.1f, 0.5f, 0.04f},
    {"Vibrating Bars",       Colour::struck,      4, 1500, 0, 750, 0.67f, 5.3f, 0.02f},
    {"Rosewood Bars",        Colour::wood,        2, 463, 0, 240, 0.49f, 0, 0.06f},
    {"Hard Mallet",          Colour::wood,        1, 232, 0, 99, 1.27f, 0, 0.08f},
    {"Tower Chimes",         Colour::bell,        3, 2120, 0, 1400, 1, 2, 0.03f},
    {"Hammer Strings",       Colour::wire,        1, 876, 0, 610, 0.96f, 6, 0.07f},

    // Organs
    {"Warm Drawbars",        Colour::drawbars,    8, 165, 0.91f, 54, 0.57f, 2, 0.03f},
    {"Click Organ",          Colour::drawbars,    1, 100, 0.56f, 42, 1.29f, 0, 0.09f},
    {"Overdriven Organ",     Colour::drive,       6, 220, 0.89f, 55, 0.91f, 4.6f, 0.02f},
    {"Cathedral Pipes",      Colour::pipes,       42, 880, 0.94f, 860, 0.86f, 2, 0.05f},
    {"Bellows Organ",        Colour::freeReed,    64, 510, 0.83f, 210, 0.5f, 3, 0.1f},
    {"Accordion",            Colour::freeReed,    27, 370, 0.84f, 132, 0.91f, 9, 0.06f},
    {"Pocket Reed",          Colour::reed,        23, 300, 0.77f, 104, 1.05f, 1, 0.24f},
    {"Dance Bellows",        Colour::freeReed,    10, 440, 0.65f, 85, 1.23f, 13, 0.04f},

    // Guitars
    {"Nylon Guitar",         Colour::nylon,       4, 845, 0, 118, 0.8f, 0.4f, 0.05f},
    {"Steel Guitar",         Colour::wire,        2, 1280, 0, 245, 1.12f, 1.5f, 0.09f},
    {"Hollow Pickup",        Colour::pickup,      5, 1000, 0.09f, 110, 0.49f, 0, 0.01f},
    {"Clean Pickup",         Colour::pickup,      2, 860, 0.05f, 124, 1.01f, 1.1f, 0.02f},
    {"Palm Mute",            Colour::pickup,      1, 95, 0.01f, 56, 0.64f, 0, 0.14f},
    {"Edge Guitar",          Colour::drive,       3, 1210, 0.18f, 195, 0.86f, 2, 0.05f},
    {"Stack Guitar",         Colour::drive,       2, 1620, 0.31f, 240, 1.26f, 3, 0.08f},
    {"Glass Harmonics",      Colour::tine,        4, 905, 0.02f, 276, 0.62f, 1.1f, 0.02f},

    // Basses
    {"Upright Bass",         Colour::stringBass,  9, 602, 0.09f, 143, 0.6f, 0.3f, 0.13f},
    {"Finger Bass",          Colour::roundBass,   5, 730, 0.17f, 97, 0.67f, 0, 0.04f},
    {"Pick Bass",            Colour::stringBass,  2, 562, 0.21f, 82, 1.1f, 0, 0.08f},
    {"Sliding Bass",         Colour::roundBass,   20, 800, 0.31f, 187, 0.55f, 2, 0.08f},
    {"Thumb Bass",           Colour::stringBass,  1, 362, 0.13f, 68, 1.31f, 0, 0.17f},
    {"Pop Bass",             Colour::pickup,      1, 272, 0.07f, 61, 1.47f, 0, 0.19f},
    {"Pulse Bass",           Colour::square,      2, 270, 0.54f, 106, 0.86f, 0, 0},
    {"Saw Bass",             Colour::saw,         5, 230, 0.52f, 140, 0.81f, 5, 0},

    // Strings
    {"High Bow",             Colour::bowed,       65, 470, 0.81f, 320, 1.18f, 3, 0.09f},
    {"Middle Bow",           Colour::bowed,       94, 645, 0.85f, 410, 0.91f, 2, 0.082f},
    {"Low Bow",              Colour::bowed,       105, 520, 0.88f, 390, 0.72f, 2.6f, 0.12f},
    {"Bass Bow",             Colour::bowed,       133, 420, 0.82f, 312, 0.53f, 1.1f, 0.15f},
    {"Shimmer Strings",      Colour::section,     43, 521, 0.76f, 402, 1.13f, 11, 0.1f},
    {"Plucked Strings",      Colour::nylon,       3, 205, 0.02f, 112, 0.71f, 2, 0.15f},
    {"Harp Cascade",         Colour::nylon,       6, 1270, 0, 719, 0.94f, 1, 0.02f},
    {"Kettle Drums",         Colour::wood,        4, 542, 0, 334, 0.87f, 4, 0.33f},

    // Ensemble
    {"Concert Strings",      Colour::section,     89, 674, 0.78f, 520, 0.82f, 7, 0.06f},
    {"Slow Strings",         Colour::section,     385, 930, 0.86f, 950, 0.65f, 6, 0.04f},
    {"Ribbon Strings",       Colour::saw,         73, 735, 0.77f, 480, 0.82f, 9, 0.01f},
    {"Velvet Strings",       Colour::pad,         168, 790, 0.81f, 686, 0.77f, 12, 0.02f},
    {"Open Choir",           Colour::choir,       125, 310, 0.92f, 595, 0.94f, 5, 0.04f},
    {"Rounded Choir",        Colour::choir,       166, 420, 0.83f, 624, 0.46f, 3, 0.05f},
    {"Synthetic Voices",     Colour::glass,       102, 530, 0.78f, 528, 0.65f, 10, 0},
    {"Orchestra Strike",     Colour::section,     2, 260, 0.03f, 281, 1.41f, 10, 0.21f},

    // Brass
    {"Bright Trumpet",       Colour::brass,       19, 240, 0.76f, 152, 1.23f, 0.8f, 0.07f},
    {"Trombone",             Colour::brass,       48, 305, 0.8f, 180, 0.78f, 1.3f, 0.1f},
    {"Deep Tuba",            Colour::brass,       69, 436, 0.74f, 176, 0.52f, 0.4f, 0.15f},
    {"Muted Trumpet",        Colour::reed,        15, 204, 0.59f, 118, 1.22f, 1, 0.08f},
    {"Round Horn",           Colour::brass,       95, 391, 0.84f, 324, 0.64f, 2.2f, 0.04f},
    {"Brass Section",        Colour::brass,       32, 352, 0.87f, 252, 1.05f, 8, 0.1f},
    {"Pulse Brass",          Colour::saw,         42, 320, 0.75f, 200, 1.22f, 4, 0},
    {"Wide Brass",           Colour::square,      80, 426, 0.84f, 420, 1.03f, 9, 0},

    // Reeds
    {"Soprano Reed",         Colour::reed,        18, 460, 0.72f, 140, 1.16f, 2, 0.12f},
    {"Alto Reed",            Colour::reed,        27, 560, 0.78f, 197, 0.98f, 1.5f, 0.14f},
    {"Tenor Reed",           Colour::reed,        33, 570, 0.81f, 224, 0.85f, 2.3f, 0.16f},
    {"Baritone Reed",        Colour::reed,        46, 425, 0.79f, 242, 0.68f, 1.2f, 0.2f},
    {"Double Reed",          Colour::freeReed,    25, 320, 0.79f, 138, 1.14f, 0.6f, 0.08f},
    {"English Horn",         Colour::freeReed,    43, 385, 0.8f, 176, 0.71f, 1.6f, 0.085f},
    {"Bassoon",              Colour::bore,        36, 338, 0.8f, 164, 1.28f, 0.8f, 0.16f},
    {"Clarinet",             Colour::bore,        29, 460, 0.84f, 120, 0.76f, 1.7f, 0.07f},

    // Winds
    {"Little Flute",         Colour::flute,       15, 370, 0.84f, 116, 1.3f, 1.2f, 0.18f},
    {"Concert Flute",        Colour::flute,       43, 437, 0.8f, 176, 0.88f, 2, 0.16f},
    {"Recorder",             Colour::pipes,       20, 381, 0.86f, 133, 0.72f, 0.4f, 0.13f},
    {"Pan Pipes",            Colour::flute,       31, 390, 0.72f, 214, 0.61f, 1.9f, 0.26f},
    {"Blown Bottle",         Colour::flute,       71, 368, 0.75f, 217, 0.39f, 0.6f, 0.38f},
    {"Bamboo Flute",         Colour::flute,       62, 421, 0.68f, 185, 1.02f, 4.1f, 0.31f},
    {"Clear Whistle",        Colour::flute,       28, 221, 0.94f, 100, 0.23f, 1.7f, 0.03f},
    {"Clay Whistle",         Colour::pipes,       37, 294, 0.91f, 119, 0.34f, 0.6f, 0.12f},

    // Leads
    {"Square Lead",          Colour::square,      4, 250, 0.92f, 130, 1, 0, 0},
    {"Saw Lead",             Colour::saw,         7, 340, 0.84f, 167, 1.12f, 3.1f, 0},
    {"Air Lead",             Colour::flute,       15, 210, 0.86f, 199, 1.16f, 7, 0.13f},
    {"Biting Lead",          Colour::drive,       5, 313, 0.78f, 106, 1.38f, 5, 0},
    {"Plucked Lead",         Colour::wire,        2, 284, 0.44f, 115, 1.21f, 3.8f, 0.08f},
    {"Vocal Lead",           Colour::choir,       56, 296, 0.84f, 188, 1.25f, 6, 0.04f},
    {"Fifth Lead",           Colour::pipes,       8, 426, 0.85f, 215, 1.21f, 11, 0},
    {"Bass And Lead",        Colour::roundBass,   2, 318, 0.79f, 123, 1.32f, 5, 0},

    // Pads
    {"First Light",          Colour::glass,       211, 911, 0.63f, 1200, 0.74f, 5, 0.03f},
    {"Warm Pad",             Colour::pad,         275, 853, 0.86f, 989, 0.64f, 7, 0.012f},
    {"Poly Pad",             Colour::saw,         134, 618, 0.67f, 610, 0.87f, 12, 0},
    {"Vocal Pad",            Colour::choir,       289, 734, 0.76f, 1050, 0.76f, 9, 0.07f},
    {"Bowed Pad",            Colour::bowed,       218, 760, 0.74f, 911, 0.92f, 9, 0.09f},
    {"Metal Pad",            Colour::wireBell,    164, 1400, 0.69f, 1130, 0.58f, 4, 0.012f},
    {"Halo Pad",             Colour::pad,         332, 910, 0.91f, 1260, 1.09f, 11, 0.04f},
    {"Sweep Pad",            Colour::section,     490, 1230, 0.87f, 1290, 1.02f, 15, 0.03f},

    // Textures
    {"Rain Glass",           Colour::glass,       14, 982, 0.13f, 1200, 1.13f, 8, 0.18f},
    {"Film Horizon",         Colour::section,     222, 970, 0.87f, 1300, 1.25f, 5, 0.072f},
    {"Crystal Drops",        Colour::wireBell,    2, 1340, 0.04f, 955, 1.25f, 4, 0.04f},
    {"Atmosphere",           Colour::pad,         384, 1240, 0.76f, 1400, 0.85f, 6, 0.18f},
    {"Flare",                Colour::saw,         13, 471, 0.57f, 659, 1.36f, 14, 0.06f},
    {"Goblins",              Colour::glass,       125, 342, 0.32f, 496, 1.37f, 18, 0.2f},
    {"Echo Shards",          Colour::bell,        5, 476, 0.09f, 890, 0.85f, 16, 0.09f},
    {"Orbit",                Colour::glass,       75, 915, 0.64f, 840, 1.24f, 24, 0.01f},

    // Plucked and folk
    {"Buzzing Zither",       Colour::wire,        1, 960, 0.14f, 277, 1.46f, 10.5f, 0.12f},
    {"Skin Banjo",           Colour::pickup,      1, 352, 0, 126, 1.15f, 1.4f, 0.21f},
    {"Three Strings",        Colour::wire,        1, 320, 0.04f, 134, 1.32f, 1.6f, 0.19f},
    {"Long Zither",          Colour::nylon,       3, 687, 0.05f, 220, 1.32f, 1.3f, 0.09f},
    {"Thumb Piano",          Colour::struck,      1, 326, 0, 274, 0.81f, 0, 0.09f},
    {"Bag Pipes",            Colour::freeReed,    32, 372, 0.97f, 140, 1.38f, 12, 0.12f},
    {"Dance Fiddle",         Colour::bowed,       27, 342, 0.68f, 255, 1.27f, 4, 0.14f},
    {"Piercing Reed",        Colour::reed,        20, 370, 0.88f, 181, 1.42f, 3.4f, 0.16f},

    // Percussive
    {"Sparkle Bells",        Colour::wireBell,    1, 570, 0, 661, 1.42f, 8, 0.16f},
    {"Agogo Bells",          Colour::bell,        1, 349, 0, 120, 1.13f, 0, 0.08f},
    {"Island Pans",          Colour::tine,        3, 439, 0.05f, 335, 1.35f, 2, 0.07f},
    {"Wood Block",           Colour::wood,        1, 85, 0, 78, 1.11f, 0, 0.19f},
    {"Festival Drum",        Colour::wood,        2, 341, 0, 232, 1.04f, 8, 0.32f},
    {"Melodic Tom",          Colour::stringBass,  1, 338, 0, 245, 0.87f, 1, 0.19f},
    {"Electronic Drum",      Colour::roundBass,   1, 253, 0, 195, 0.67f, 0, 0.06f},
    {"Reverse Metal",        Colour::noise,       615, 287, 0, 230, 1.15f, 0, 0.95f},

    // Effects
    {"Fret Slides",          Colour::noise,       7, 154, 0, 109, 1.23f, 8, 0.69f},
    {"Breath",               Colour::noise,       107, 280, 0.41f, 217, 0.45f, 0, 0.98f},
    {"Shore Break",          Colour::noise,       487, 760, 0.65f, 824, 0.63f, 0, 0.96f},
    {"Bird Calls",           Colour::flute,       8, 137, 0.21f, 89, 0.71f, 8, 0.04f},
    {"Telephone",            Colour::bell,        4, 635, 0.73f, 130, 1.31f, 1, 0.04f},
    {"Rotor",                Colour::noise,       182, 640, 0.91f, 426, 0.31f, 0, 0.82f},
    {"Applause",             Colour::noise,       56, 740, 0.74f, 438, 1.17f, 0, 1},
    {"Impact",               Colour::noise,       1, 138, 0, 182, 0.89f, 0, 0.79f},
}};

// Standard percussion notes 35 through 81. Shared choke numbers implement
// closed/open pairs without silencing unrelated percussion voices.
const std::array<Drum, 47> drums {{
    {Hit::kick, 47, 525, 3.1f, .054f}, // 35
    {Hit::kick, 56, 401, 3.7f, .083f}, // 36
    {Hit::wood, 624, 79, .04f, .33f}, // 37
    {Hit::snare, 178, 235, .29f, .71f}, // 38
    {Hit::clap, 760, 209, .05f, .93f}, // 39
    {Hit::snare, 224, 198, .37f, .61f}, // 40
    {Hit::skin, 84, 461, .33f, .13f}, // 41
    {Hit::hat, 535, 86, .02f, .74f, 1}, // 42
    {Hit::skin, 97, 428, .31f, .12f}, // 43
    {Hit::hat, 609, 123, .02f, .81f, 1}, // 44
    {Hit::skin, 115, 411, .24f, .13f}, // 45
    {Hit::hat, 534, 694, .02f, .76f, 1}, // 46
    {Hit::skin, 139, 372, .22f, .14f}, // 47
    {Hit::skin, 163, 336, .2f, .15f}, // 48
    {Hit::cymbal, 318, 1980, .09f, .53f}, // 49
    {Hit::skin, 197, 292, .21f, .15f}, // 50
    {Hit::cymbal, 482, 1500, .01f, .28f}, // 51
    {Hit::metal, 276, 1480, .14f, .62f}, // 52
    {Hit::bell, 692, 934, .02f, .14f}, // 53
    {Hit::metal, 820, 271, .02f, .79f}, // 54
    {Hit::cymbal, 623, 794, .08f, .63f}, // 55
    {Hit::bell, 567, 244, .015f, .05f}, // 56
    {Hit::cymbal, 371, 1718, .051f, .46f}, // 57
    {Hit::rub, 233, 318, .51f, .49f}, // 58
    {Hit::cymbal, 416, 1310, .031f, .36f}, // 59
    {Hit::skin, 381, 151, .25f, .17f}, // 60
    {Hit::skin, 298, 207, .21f, .16f}, // 61
    {Hit::skin, 269, 88, .21f, .42f, 2}, // 62
    {Hit::skin, 249, 336, .17f, .14f, 2}, // 63
    {Hit::skin, 181, 412, .25f, .12f}, // 64
    {Hit::metal, 337, 410, .12f, .22f}, // 65
    {Hit::metal, 241, 465, .14f, .2f}, // 66
    {Hit::bell, 785, 230, .01f, .092f}, // 67
    {Hit::bell, 574, 309, .03f, .12f}, // 68
    {Hit::brush, 602, 246, 0, .96f}, // 69
    {Hit::brush, 933, 117, 0, .99f}, // 70
    {Hit::whistle, 1901, 213, .19f, .03f, 3}, // 71
    {Hit::whistle, 1369, 617, .16f, .05f, 3}, // 72
    {Hit::rub, 793, 134, .35f, .78f, 4}, // 73
    {Hit::rub, 583, 427, .26f, .88f, 4}, // 74
    {Hit::wood, 1051, 84, .02f, .08f}, // 75
    {Hit::wood, 762, 127, .03f, .12f}, // 76
    {Hit::wood, 535, 144, .04f, .14f}, // 77
    {Hit::rub, 247, 145, -.2f, .13f, 5}, // 78
    {Hit::rub, 211, 461, -.24f, .18f, 5}, // 79
    {Hit::metal, 921, 164, 0, .05f, 6}, // 80
    {Hit::metal, 923, 1080, 0, .04f, 6}, // 81
}};
}
