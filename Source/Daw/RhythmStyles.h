#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace RhythmStyles
{
enum Family { rock, pop, soul, roots, jazz, reggae, world, hipHop, electronic, oddMeter };
enum class Grid { straight, shuffle, triplet, swungSixteenths };
enum class Bass { root, fifth, octave, walking };
enum Variation { main, verse, chorus, breakdown };
enum Feel { soft, normal, aggressive };
enum Fills { noFills, someFills, frequentFills };

inline constexpr std::array families {"Rock and metal", "Pop", "Funk and soul", "Blues and country",
    "Jazz", "Reggae and ska", "Latin and African", "Hip-hop and R&B", "Electronic", "Odd and compound meter"};
inline constexpr std::array variations {"Main", "Verse", "Chorus", "Breakdown"};
inline constexpr int alternateVariation = static_cast<int>(variations.size()), alternateCount = 4;
inline constexpr std::array feels {"Soft", "Normal", "Aggressive"};
inline constexpr std::array fills {"None", "Some", "Frequent"};
inline constexpr int legacyCount = 5;

struct Style
{
    const char* name;
    Family family;
    std::uint16_t kick, snare, cymbal, percussion, bass;
    Grid grid = Grid::straight;
    Bass movement = Bass::fifth;
    float gate = 0.78f;
    int cymbalKey = 42, percussionKey = 54, snareKey = 38;
    int cycle = 4;
    float dynamics = 1;
};

// Each hexadecimal digit describes one pulse from left to right. Its bits
// 1, 2, 4, 8 land on the beat, e, &, a. Keep IDs stable when extending this table.
inline constexpr auto library = std::to_array<Style>({
    {"Rock",               rock,       0x1050, 0x0101, 0x5555, 0x0000, 0x1151},
    {"Pop",                pop,        0x1450, 0x0101, 0x5555, 0x0004, 0x5154},
    {"Funk",               soul,       0x9492, 0x0303, 0x7f7f, 0x0808, 0x9585, Grid::swungSixteenths, Bass::octave, 0.60f},
    {"Half-Time",          rock,       0x1504, 0x0010, 0x5555, 0x0100, 0x1144, Grid::straight, Bass::root, 0.92f},
    {"Swing",              jazz,       0x1000, 0x0402, 0x1515, 0x0101, 0x1111, Grid::shuffle, Bass::walking, 0.90f, 51, 44},
    {"Classic Rock",       rock,       0x9054, 0x0101, 0x5555, 0x0004, 0x9155},
    {"Hard Rock",          rock,       0x9358, 0x0101, 0x5551, 0x4044, 0x9159, Grid::straight, Bass::fifth, 0.87f, 46, 49},
    {"Punk",               rock,       0x5555, 0x0101, 0x1111, 0x0008, 0x5555, Grid::straight, Bass::root, 0.85f, 46, 49},
    {"Indie Rock",         rock,       0x1418, 0x0112, 0x1555, 0x0400, 0x1549, Grid::straight, Bass::octave},
    {"Metal",              rock,       0xf151, 0x0101, 0x5515, 0x4044, 0x9599, Grid::straight, Bass::fifth, 0.88f, 51, 49},
    {"Double Kick Metal",  rock,       0xffdf, 0x0101, 0x1111, 0x0440, 0xf5f5, Grid::straight, Bass::root, 0.84f, 51, 49},
    {"Grunge",             rock,       0x1914, 0x0111, 0x1554, 0x0040, 0x1554, Grid::straight, Bass::fifth, 0.88f, 46, 45},
    {"Pop Rock",           pop,        0x1540, 0x0101, 0x5557, 0x0404, 0x1515},
    {"Power Pop",          pop,        0x5158, 0x0101, 0x5155, 0x0104, 0x5559, Grid::straight, Bass::octave},
    {"Pop Ballad",         pop,        0x1010, 0x0101, 0x1115, 0x0002, 0x1014, Grid::straight, Bass::root, 0.96f},
    {"Synth Pop",          pop,        0x1141, 0x0101, 0x555f, 0x0404, 0x5595, Grid::straight, Bass::octave, 0.69f, 42, 46, 40},
    {"New Wave",           pop,        0x1115, 0x0101, 0x4445, 0x0104, 0x7555, Grid::straight, Bass::octave, 0.67f, 46, 54, 40},
    {"Detroit Soul",             soul,       0x5181, 0x1111, 0x5555, 0x0101, 0x5995, Grid::straight, Bass::walking, 0.72f},
    {"Soul",               soul,       0x1090, 0x0101, 0x5515, 0x4040, 0x9594, Grid::straight, Bass::fifth, 0.88f},
    {"Neo Soul",           soul,       0x1482, 0x0109, 0x77d5, 0x2008, 0x9419, Grid::swungSixteenths, Bass::octave, 0.89f},
    {"Gospel",             soul,       0x9585, 0x0301, 0x555f, 0x0101, 0x9519, Grid::straight, Bass::walking, 0.76f, 51},
    {"Funk Rock",          soul,       0x5598, 0x0103, 0x757d, 0x0800, 0x9589, Grid::straight, Bass::octave, 0.66f},
    {"Disco",              soul,       0x1111, 0x0101, 0x4444, 0x5555, 0x5555, Grid::straight, Bass::octave, 0.65f, 46},
    {"Boogie",             soul,       0x1151, 0x0101, 0x5545, 0x0044, 0x5594, Grid::swungSixteenths, Bass::octave, 0.68f, 42, 46},
    {"Texas Shuffle",      roots,      0x1141, 0x0301, 0x5555, 0x0004, 0x5555, Grid::shuffle, Bass::walking, 0.83f, 51},
    {"Blues Shuffle",      roots,      0x1111, 0x0101, 0x1555, 0x0040, 0x1155, Grid::shuffle, Bass::walking, 0.89f},
    {"Slow Blues",         roots,      0x1050, 0x0101, 0x7777, 0x0020, 0x1114, Grid::triplet, Bass::fifth, 0.95f, 51},
    {"Country Train",      roots,      0x1010, 0x2121, 0x5555, 0x0008, 0x1115, Grid::straight, Bass::fifth, 0.71f},
    {"Alt Country",        roots,      0x1054, 0x0111, 0x5515, 0x0400, 0x1151, Grid::straight, Bass::walking, 0.83f},
    {"Folk Rock",          roots,      0x1014, 0x0101, 0x1555, 0x0041, 0x1011, Grid::straight, Bass::root, 0.95f},
    {"Jazz Brushes",       jazz,       0x1000, 0x2124, 0x1515, 0x0400, 0x1111, Grid::shuffle, Bass::walking, 0.92f, 51, 44, 40},
    {"Bebop",              jazz,       0x0000, 0x0424, 0x1515, 0x0101, 0x1115, Grid::shuffle, Bass::walking, 0.86f, 51, 44},
    {"Big Band",           jazz,       0x1111, 0x0505, 0x1515, 0x0404, 0x1111, Grid::shuffle, Bass::walking, 0.84f, 51, 49},
    {"Jazz Ballad",        jazz,       0x1000, 0x0102, 0x1511, 0x0004, 0x1010, Grid::shuffle, Bass::root, 0.96f, 51, 44},
    {"Jazz Fusion",        jazz,       0x9485, 0x0112, 0x7775, 0x0880, 0x9559, Grid::straight, Bass::fifth, 0.71f, 51, 46},
    {"One Drop",           reggae,     0x0010, 0x0010, 0x5555, 0x0440, 0x0514, Grid::straight, Bass::root, 0.94f, 42, 54, 40},
    {"Steppers",           reggae,     0x1111, 0x0010, 0x4444, 0x5055, 0x9514, Grid::straight, Bass::octave, 0.90f, 46, 54, 40},
    {"Ska",                reggae,     0x1050, 0x0101, 0x4444, 0x0404, 0x1115, Grid::straight, Bass::walking, 0.80f, 46},
    {"Dub",                reggae,     0x4014, 0x0010, 0x1154, 0x0008, 0x1500, Grid::straight, Bass::root, 0.96f, 42, 46, 40},
    {"Dancehall",          reggae,     0x1150, 0x0412, 0x5555, 0x0808, 0x1154, Grid::straight, Bass::octave, 0.84f, 42, 54, 40},
    {"Bossa Nova",         world,      0x5050, 0x8504, 0x5555, 0x4144, 0x5114, Grid::straight, Bass::fifth, 0.88f, 42, 56, 40},
    {"Samba",              world,      0x9999, 0x2828, 0x5555, 0x5545, 0x9191, Grid::straight, Bass::fifth, 0.80f, 42, 56, 40},
    {"Salsa",              world,      0x0808, 0x8424, 0x1515, 0x5565, 0x4848, Grid::straight, Bass::fifth, 0.91f, 51, 56, 40},
    {"Mambo",              world,      0x2818, 0x4041, 0x1515, 0x6545, 0x9448, Grid::straight, Bass::fifth, 0.89f, 51, 56, 40},
    {"Afrobeat",           world,      0x9594, 0x0452, 0x7575, 0x9412, 0x9594, Grid::straight, Bass::octave, 0.65f, 42, 56},
    {"Afro-Cuban 6/8",      oddMeter,   0x1120, 0x1010, 0x1510, 0x6550, 0x1410, Grid::triplet, Bass::fifth, 0.88f, 51, 56, 40, 3},
    {"Boom Bap",           hipHop,     0x9054, 0x0101, 0x5555, 0x0200, 0x9551, Grid::swungSixteenths, Bass::root, 0.87f},
    {"Lo-Fi Hip-Hop",      hipHop,     0x1412, 0x0101, 0x5157, 0x0802, 0x1514, Grid::swungSixteenths, Bass::fifth, 0.95f, 42, 44, 40},
    {"Trap",               hipHop,     0x9058, 0x0010, 0x55ff, 0x0004, 0x9058, Grid::straight, Bass::root, 0.96f, 42, 46, 40},
    {"Drill",              hipHop,     0x9892, 0x0210, 0x7dd5, 0x0208, 0x9859, Grid::straight, Bass::octave, 0.88f, 42, 46, 40},
    {"R&B",                hipHop,     0x1852, 0x0101, 0x5557, 0x0220, 0x9454, Grid::swungSixteenths, Bass::fifth, 0.84f, 42, 54, 40},
    {"House",              electronic, 0x1111, 0x0101, 0x4444, 0x5555, 0x4454, Grid::straight, Bass::octave, 0.75f, 46, 42, 40},
    {"Techno",             electronic, 0x1111, 0x0104, 0x444c, 0xaaaa, 0x4494, Grid::straight, Bass::root, 0.62f, 46, 42, 40},
    {"UK Garage",          electronic, 0x1842, 0x0101, 0x5d55, 0x0204, 0x1859, Grid::swungSixteenths, Bass::octave, 0.74f, 42, 46, 40},
    {"Drum and Bass",      electronic, 0x1040, 0x0101, 0x5555, 0x2080, 0x1445, Grid::straight, Bass::root, 0.94f},
    {"Breakbeat",          electronic, 0x9442, 0x0103, 0x55d5, 0x4008, 0x9445, Grid::straight, Bass::fifth, 0.72f},
    {"Downtempo",          electronic, 0x1050, 0x0010, 0x5151, 0x0804, 0x1041, Grid::swungSixteenths, Bass::root, 0.95f, 42, 44, 40},
    {"Waltz",              oddMeter,   0x1000, 0x0110, 0x5110, 0x0010, 0x1110, Grid::straight, Bass::fifth, 0.90f, 42, 54, 40, 3},
    {"Five-Beat Groove",   oddMeter,   0x9150, 0x0101, 0x5555, 0x0404, 0x9155, Grid::straight, Bass::fifth, 0.78f, 51},
    {"Seven-Beat Groove",  oddMeter,   0x1518, 0x0110, 0x5515, 0x4004, 0x1955, Grid::straight, Bass::octave, 0.72f, 42}
});

inline constexpr int count = static_cast<int>(library.size());
static_assert(count == 60);
inline constexpr bool validStyle(int id) { return id >= 0 && id < count; }
inline constexpr const Style& at(int id) { return library[static_cast<std::size_t>(id)]; }
inline constexpr int intensity(int feel) { return feel == soft ? 72 : feel == aggressive ? 130 : 100; }

enum class VariationGroup { none = -1, swing, blues, bossa, clave, samba, compound };

inline constexpr VariationGroup variationGroup(int id)
{
    if (!validStyle(id)) return VariationGroup::none;
    const auto& style = at(id);
    const std::string_view name(style.name);
    if (style.family == jazz) return VariationGroup::swing;
    if (name == "Texas Shuffle" || name == "Blues Shuffle" || name == "Slow Blues") return VariationGroup::blues;
    if (name == "Bossa Nova") return VariationGroup::bossa;
    if (name == "Salsa" || name == "Mambo") return VariationGroup::clave;
    if (name == "Samba") return VariationGroup::samba;
    if (name == "Afro-Cuban 6/8") return VariationGroup::compound;
    return VariationGroup::none;
}

// Alternate phrases use the same subdivision masks and voices as the main library.
// Keep the four original variation IDs stable in saved drummer regions.
inline constexpr Style alternateGrooves[][alternateCount] {
    {
        {"Two-beat swing",       jazz,     0x1010, 0x0401, 0x1515, 0x0101, 0x1010, Grid::shuffle, Bass::fifth,   0.93f, 51, 44, 37, 4, 0.85f},
        {"Swing ride comping",   jazz,     0x1000, 0x4422, 0x1555, 0x0101, 0x1111, Grid::shuffle, Bass::walking, 0.86f, 51, 44, 38},
        {"Late-night swing",     jazz,     0x1000, 0x0101, 0x1511, 0x0100, 0x1014, Grid::shuffle, Bass::root,    0.97f, 42, 44, 37, 4, 0.69f},
        {"Swing turnaround",    jazz,     0x1804, 0x0421, 0x1515, 0x0101, 0x1115, Grid::shuffle, Bass::walking, 0.88f, 51, 44, 38},
    },
    {
        {"Shuffle pocket",      roots,    0x1151, 0x0101, 0x5555, 0x0040, 0x5555, Grid::shuffle, Bass::walking, 0.87f, 42, 44, 38},
        {"Straight blues",      roots,    0x1451, 0x0101, 0x5555, 0x0001, 0x1515, Grid::straight, Bass::fifth,  0.81f, 42, 44, 38},
        {"Slow blues triplets", roots,    0x1010, 0x0101, 0x7777, 0x0020, 0x1014, Grid::triplet, Bass::fifth,   0.95f, 51, 44, 38, 4, 0.82f},
        {"Blues turnaround",    roots,    0x1114, 0x0101, 0x5555, 0x0400, 0x1115, Grid::shuffle, Bass::walking, 0.88f, 51, 44, 38},
    },
    {
        {"Soft bossa",          world,    0x1010, 0x0401, 0x5151, 0x0000, 0x1014, Grid::straight, Bass::fifth,  0.94f, 42, 70, 37, 4, 0.72f},
        {"Bossa cross-stick",   world,    0x5050, 0x8144, 0x5555, 0x0000, 0x5115, Grid::straight, Bass::fifth,  0.86f, 42, 70, 37},
        {"Bossa anticipation",  world,    0x5154, 0x1421, 0x5555, 0x4140, 0x5054, Grid::straight, Bass::fifth,  0.81f, 42, 70, 37},
        {"Bossa turnaround",   world,    0x5051, 0x1422, 0x5515, 0x0404, 0x1515, Grid::straight, Bass::walking,0.85f, 51, 70, 37},
    },
    {
        {"3-2 clave",          world,    0x0414, 0x0202, 0x1111, 0x1401, 0x0444, Grid::straight, Bass::fifth,  0.92f, 51, 75, 37},
        {"2-3 clave",          world,    0x1041, 0x0202, 0x1515, 0x0110, 0x4404, Grid::straight, Bass::fifth,  0.91f, 51, 75, 37},
        {"Latin tumbao",       world,    0x0808, 0x4404, 0x1515, 0x5565, 0x0484, Grid::straight, Bass::fifth,  0.94f, 51, 56, 37},
        {"Latin turnaround",   world,    0x9414, 0x0204, 0x1515, 0x6545, 0x5455, Grid::straight, Bass::walking,0.80f, 51, 56, 37},
    },
    {
        {"Samba partido alto", world,    0x1818, 0x4404, 0x5555, 0x6559, 0x9494, Grid::straight, Bass::octave, 0.78f, 42, 70, 37},
        {"Samba de roda",      world,    0x9111, 0x2828, 0x5151, 0x0404, 0x1191, Grid::straight, Bass::fifth,  0.88f, 42, 54, 37},
        {"Samba surdo",        world,    0x1919, 0x0044, 0x5555, 0x4004, 0x1951, Grid::straight, Bass::fifth,  0.92f, 42, 70, 37, 4, 0.81f},
        {"Samba turnaround",   world,    0x9551, 0x4812, 0x5555, 0x6544, 0x9595, Grid::straight, Bass::walking,0.78f, 51, 54, 37},
    },
    {
        {"6/8 bell pattern",   oddMeter, 0x1010, 0x0200, 0x1510, 0x6550, 0x1410, Grid::triplet, Bass::fifth,   0.94f, 51, 56, 37, 3},
        {"6/8 rumba pocket",   oddMeter, 0x1000, 0x1410, 0x5110, 0x5450, 0x1010, Grid::triplet, Bass::root,    0.90f, 42, 75, 37, 3, 0.78f},
        {"6/8 bass pulse",     oddMeter, 0x1410, 0x0110, 0x1510, 0x0540, 0x1410, Grid::triplet, Bass::octave,  0.85f, 51, 56, 37, 3},
        {"6/8 turnaround",     oddMeter, 0x1450, 0x1240, 0x5150, 0x4140, 0x1450, Grid::triplet, Bass::walking, 0.82f, 51, 56, 37, 3},
    },
};

inline constexpr int variationCount(int style)
{
    return alternateVariation + (variationGroup(style) != VariationGroup::none ? alternateCount : 0);
}

inline constexpr bool validVariation(int style, int variation) { return variation >= 0 && variation < variationCount(style); }

inline constexpr Style variationStyle(int id, int variation, int phraseBar)
{
    if (variation < alternateVariation || !validVariation(id, variation)) return at(id);
    const auto group = variationGroup(id);
    const auto index = variation - alternateVariation;
    auto style = alternateGrooves[static_cast<int>(group)][index];
    if (group == VariationGroup::clave && index < 2 && (phraseBar & 1) != 0)
    {
        const auto& other = alternateGrooves[static_cast<int>(group)][1 - index];
        style.percussion = other.percussion;
        style.bass = other.bass;
    }
    return style;
}

inline constexpr const char* variationName(int style, int variation)
{
    return variation < alternateVariation ? variations[static_cast<std::size_t>(variation)]
                                         : variationStyle(style, variation, 0).name;
}

inline constexpr bool hit(std::uint16_t mask, int pulse, int step)
{
    return ((mask >> ((3 - pulse) * 4 + step)) & 1) != 0;
}

inline constexpr int pulseInPhrase(const Style& style, int pulse, int pulses)
{
    // In odd meters, preserve the opening accent and pick up into the next bar.
    if (style.cycle == 4 && pulses > 4 && pulse == pulses - 1)
        return 3;
    return pulse % style.cycle;
}

inline constexpr double offset(Grid grid, int step)
{
    constexpr double positions[][4] {
        {0.0, 0.25, 0.5, 0.75}, {0.0, 1.0 / 3.0, 2.0 / 3.0, 5.0 / 6.0},
        {0.0, 1.0 / 3.0, 2.0 / 3.0, 5.0 / 6.0}, {0.0, 1.0 / 3.0, 0.5, 5.0 / 6.0}
    };
    return positions[static_cast<int>(grid)][step];
}
}
