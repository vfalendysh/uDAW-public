#pragma once

#include <juce_core/juce_core.h>
#include <array>

namespace studio::acousticSpaces
{
enum class Group { close, room, hall, stone, outdoor, metal };
inline constexpr std::array groupNames {"Close spaces", "Rooms and studios", "Halls and stages",
                                        "Concrete and stone", "Outdoor echoes", "Metal and experimental"};

struct Reflection { float ms, level, pan; };
struct Space
{
    const char* name;
    const char* description;
    juce::uint32 accent;
    std::array<Reflection, 6> reflections;
    std::array<float, 4> lateMs;
    float decaySeconds, brightness, diffuseLevel;
    Group group;
};

// Keep the original entries in order. Their indices are stored in the legacy Environment control.
inline constexpr size_t originalCount = 9;
inline constexpr std::array<Space, 64> presets {{
    {"Metal Pipe", "Closely spaced metallic repeats with a ringing tail.", 0xffe5a26e,
     {{{29, .66f, -.17f}, {58, -.46f, .25f}, {88, .36f, -.25f}, {117, -.27f, .34f}, {147, .19f, -.37f}, {176, -.14f, .40f}}},
     {31, 47, 61, 79}, 2.6f, 9900, .56f, Group::metal},
    {"Silent Room", "Very short, quiet reflections from an absorbent room.", 0xffa7b5ca,
     {{{3.8f, .15f, -.36f}, {5.6f, .10f, .34f}, {7.9f, .075f, .62f}, {11, .051f, -.48f}, {15, .035f, .31f}, {20, .022f, -.30f}}},
     {8, 11, 15, 19}, .12f, 1920, .12f, Group::close},
    {"Mountains", "Distant, separated echoes travel across the stereo field.", 0xff75bcf0,
     {{{238, .83f, -.72f}, {408, .55f, .77f}, {642, .43f, -.91f}, {893, .32f, .42f}, {1180, .22f, .9f}, {1460, .14f, -.45f}}},
     {261, 317, 373, 429}, 2.6f, 4500, .10f, Group::outdoor},
    {"Forest", "Soft, scattered reflections with a dark, diffuse tail.", 0xff97ce79,
     {{{17, .36f, -.63f}, {29, .30f, .60f}, {43, .26f, -.16f}, {61, .23f, .84f}, {96, .19f, -.91f}, {137, .12f, .32f}}},
     {31, 45, 57, 73}, 1.1f, 2500, .55f, Group::outdoor},
    {"Stairwell", "Uneven repeats bounce between landings and walls.", 0xffbca1f4,
     {{{22, .60f, -.24f}, {37, .49f, .46f}, {57, .36f, -.68f}, {88, .30f, .27f}, {131, .24f, .78f}, {183, .16f, -.53f}}},
     {27, 46, 65, 89}, 1.8f, 6600, .49f, Group::stone},
    {"Tiled Bathroom", "Bright, tight reflections crowd the start of the reverb.", 0xff77d9de,
     {{{2.8f, .51f, -.54f}, {4.2f, .42f, .62f}, {7.1f, .34f, -.69f}, {9.8f, .28f, .41f}, {13, .20f, -.28f}, {17, .14f, .72f}}},
     {11, 17, 23, 31}, .72f, 11000, .52f, Group::close},
    {"Parking Garage", "Wide concrete slaps are followed by a hollow tail.", 0xfff1b572,
     {{{54, .70f, -.51f}, {99, .54f, .72f}, {153, .45f, -.78f}, {231, .33f, .28f}, {328, .23f, .89f}, {474, .14f, -.41f}}},
     {61, 83, 109, 147}, 2.9f, 5500, .40f, Group::stone},
    {"Stone Cathedral", "Widely spaced reflections bloom into a long, diffuse tail.", 0xffc4a6f1,
     {{{33, .47f, -.64f}, {52, .41f, .62f}, {79, .35f, -.81f}, {109, .29f, .34f}, {152, .24f, .89f}, {213, .16f, -.30f}}},
     {37, 51, 73, 101}, 4.4f, 4900, .79f, Group::hall},
    {"Grain Silo", "Evenly spaced echoes build a narrow, resonant ring.", 0xffefa08a,
     {{{41, .59f, -.15f}, {81, .48f, .21f}, {122, .38f, -.22f}, {163, .31f, .27f}, {203, .23f, -.31f}, {244, .17f, .34f}}},
     {41, 62, 82, 103}, 4.1f, 6600, .55f, Group::metal},

    {"Silk Booth", "Soft fabric damps a very short, narrow reflection.", 0xffa7c3d7,
     {{{2.2f, .22f, -.44f}, {3.9f, .12f, .45f}, {6.1f, .09f, -.28f}, {9, .067f, .3f}, {12, .042f, -.23f}, {16, .028f, .26f}}},
     {7, 11, 13, 19}, .16f, 2350, .16f, Group::close},
    {"Nearfield Alcove", "A compact reflection with a little air on either side.", 0xffa7c3d7,
     {{{3.3f, .29f, .53f}, {5.2f, .20f, -.51f}, {8.9f, .14f, .29f}, {12, .10f, -.25f}, {17, .065f, .73f}, {24, .036f, -.58f}}},
     {9, 13, 17, 23}, .24f, 5500, .20f, Group::close},
    {"Curtained Corner", "A warm early bounce with very little lingering sound.", 0xffa7c3d7,
     {{{4.3f, .32f, -.25f}, {6.5f, .17f, .4f}, {9.2f, .12f, -.65f}, {13, .086f, .53f}, {18, .048f, .26f}, {23, .025f, -.4f}}},
     {11, 15, 23, 29}, .19f, 2900, .22f, Group::close},
    {"Padded Cabinet", "A cushioned slap close enough to retain pick detail.", 0xffa7c3d7,
     {{{1.8f, .36f, -.20f}, {3.2f, -.17f, .34f}, {5.7f, .13f, -.39f}, {8.3f, -.08f, .48f}, {12, .059f, -.44f}, {16, .029f, .37f}}},
     {7, 9, 13, 17}, .21f, 4300, .17f, Group::close},
    {"Dry Rehearsal Booth", "Small side reflections leave the source clear.", 0xffa7c3d7,
     {{{5.4f, .23f, -.75f}, {8.2f, .19f, .77f}, {12, .11f, -.33f}, {16, .071f, .5f}, {22, .043f, -.61f}, {31, .029f, .34f}}},
     {13, 17, 19, 29}, .30f, 4100, .27f, Group::close},
    {"Paper Panels", "Quiet scattered returns with a soft high end.", 0xffa7c3d7,
     {{{6.7f, .33f, -.41f}, {9.3f, .23f, .5f}, {14, .17f, -.43f}, {20, .105f, .67f}, {27, .051f, -.51f}, {39, .032f, .34f}}},
     {11, 19, 23, 31}, .40f, 3800, .32f, Group::close},
    {"Glass Nook", "A sharp side reflection gives way to a short clear tail.", 0xffa7c3d7,
     {{{3.1f, .45f, -.72f}, {5.9f, .38f, .62f}, {9.4f, -.24f, -.51f}, {14, .19f, .35f}, {19, .13f, .76f}, {26, .079f, -.62f}}},
     {11, 17, 23, 29}, .58f, 9850, .37f, Group::close},
    {"Closet Door", "A close front reflection followed by a darker return.", 0xffa7c3d7,
     {{{4.8f, .35f, -.17f}, {8.9f, .23f, .41f}, {14, .17f, -.67f}, {21, .10f, .69f}, {29, -.071f, -.2f}, {38, .049f, .52f}}},
     {13, 19, 23, 37}, .35f, 2750, .25f, Group::close},
    {"Rattan Screen", "A wide cluster of soft reflections behind the dry sound.", 0xffa7c3d7,
     {{{6.4f, .31f, -.85f}, {10, .24f, .72f}, {15, .17f, -.3f}, {19, .11f, .45f}, {26, .072f, -.79f}, {33, .050f, .61f}}},
     {13, 17, 29, 37}, .47f, 3600, .30f, Group::close},
    {"Desk and Wall", "Dry desk bounce and a second reflection farther back.", 0xffa7c3d7,
     {{{1.9f, .40f, .36f}, {5.8f, .33f, -.54f}, {10, .20f, .59f}, {15, .151f, -.72f}, {22, .088f, .24f}, {30, .045f, .68f}}},
     {17, 23, 29, 37}, .39f, 7350, .22f, Group::close},
    {"Wood Live Room", "A warm floor bounce opens into a wide studio sound.", 0xff78c5bb,
     {{{9, .45f, -.51f}, {16, .30f, .55f}, {27, .25f, -.78f}, {39, .20f, .71f}, {56, .14f, -.40f}, {76, .09f, .30f}}},
     {19, 31, 41, 53}, .83f, 5950, .52f, Group::room},
    {"Brick Tracking Room", "Firm sidewall slap with a warm decay behind it.", 0xff78c5bb,
     {{{11, .53f, .47f}, {19, .48f, -.55f}, {32, .32f, .72f}, {45, .26f, -.77f}, {63, .16f, .38f}, {86, .09f, -.42f}}},
     {23, 31, 43, 59}, .98f, 5100, .47f, Group::room},
    {"Neutral Mix Room", "A modest stereo reflection and short, even tail.", 0xff78c5bb,
     {{{8, .28f, -.42f}, {15, .22f, .46f}, {22, .15f, -.60f}, {33, .11f, .57f}, {48, .069f, -.45f}, {65, .049f, .4f}}},
     {19, 29, 37, 47}, .56f, 4900, .33f, Group::room},
    {"Plaster Parlor", "Clean walls add a rounded medium-length decay.", 0xff78c5bb,
     {{{12, .49f, -.46f}, {17, .38f, .60f}, {29, .29f, -.68f}, {44, .21f, .46f}, {66, .151f, .69f}, {94, .086f, -.74f}}},
     {26, 37, 53, 67}, 1.26f, 6850, .55f, Group::room},
    {"Small Workshop", "Wide, irregular reflections keep drums lively.", 0xff78c5bb,
     {{{10, .48f, .65f}, {24, .41f, -.79f}, {34, .28f, .45f}, {51, .24f, -.61f}, {72, .16f, .56f}, {97, .093f, -.34f}}},
     {23, 37, 47, 61}, 1.06f, 7200, .42f, Group::room},
    {"Upholstered Lounge", "A soft floor and damp walls warm a close source.", 0xff78c5bb,
     {{{15, .37f, -.34f}, {23, .29f, .62f}, {33, .23f, -.55f}, {49, .16f, .50f}, {68, .10f, -.46f}, {98, .064f, .64f}}},
     {29, 41, 53, 71}, .82f, 2850, .49f, Group::room},
    {"Mirror Practice Room", "A bright pair of side reflections with a lively decay.", 0xff78c5bb,
     {{{9, .58f, -.84f}, {14, .55f, .86f}, {27, .36f, -.64f}, {43, .23f, .62f}, {66, .19f, -.5f}, {93, .1f, .48f}}},
     {23, 37, 53, 67}, 1.18f, 10500, .60f, Group::room},
    {"Maple Studio", "Balanced wood tone and a smooth, spreading decay.", 0xff78c5bb,
     {{{17, .47f, -.72f}, {24, .43f, .59f}, {36, .32f, -.33f}, {51, .23f, .78f}, {71, .16f, -.45f}, {99, .109f, .26f}}},
     {31, 43, 59, 71}, 1.42f, 6200, .61f, Group::room},
    {"Bamboo Room", "Fine, scattered reflections and a light tail.", 0xff78c5bb,
     {{{13, .41f, -.60f}, {22, .27f, .81f}, {32, .21f, -.44f}, {47, .152f, .75f}, {61, .113f, -.79f}, {81, .067f, .46f}}},
     {23, 41, 47, 67}, .93f, 5450, .45f, Group::room},
    {"High Ceiling Studio", "Roomy ceiling reflections keep the initial note clear.", 0xff78c5bb,
     {{{24, .53f, -.62f}, {37, .41f, .70f}, {53, .32f, -.42f}, {81, .26f, .57f}, {112, .18f, -.85f}, {154, .11f, .51f}}},
     {29, 47, 59, 83}, 1.75f, 6800, .58f, Group::room},
    {"Velvet Recital Hall", "A soft stage reflection builds into a smooth tail.", 0xffc7abed,
     {{{24, .46f, -.52f}, {38, .40f, .61f}, {57, .31f, -.74f}, {84, .26f, .75f}, {114, .20f, -.42f}, {161, .12f, .30f}}},
     {31, 47, 61, 79}, 2.35f, 4800, .72f, Group::hall},
    {"Wide Concert Hall", "Broad reflections leave space ahead of a long decay.", 0xffc7abed,
     {{{39, .44f, -.77f}, {53, .41f, .83f}, {74, .34f, -.61f}, {102, .29f, .48f}, {137, .23f, -.87f}, {189, .16f, .72f}}},
     {47, 61, 83, 109}, 3.65f, 6500, .80f, Group::hall},
    {"Empty Theater", "An empty audience area returns clear front-to-back echoes.", 0xffc7abed,
     {{{31, .46f, -.48f}, {47, .40f, .73f}, {69, .34f, .49f}, {100, .28f, -.81f}, {144, .21f, .74f}, {221, .13f, -.55f}}},
     {43, 61, 79, 103}, 2.9f, 7200, .67f, Group::hall},
    {"Oak Auditorium", "Warm walls support a full but controlled decay.", 0xffc7abed,
     {{{28, .47f, -.64f}, {45, .40f, .60f}, {67, .34f, .77f}, {99, .28f, -.43f}, {139, .21f, .65f}, {209, .14f, -.81f}}},
     {37, 53, 67, 97}, 2.8f, 4950, .74f, Group::hall},
    {"Draped Stage", "A soft, short stage return leaves dialogue clear.", 0xffc7abed,
     {{{20, .35f, -.45f}, {31, .29f, .55f}, {47, .25f, -.68f}, {65, .18f, .38f}, {94, .12f, -.55f}, {130, .082f, .64f}}},
     {29, 41, 53, 71}, 1.33f, 3600, .54f, Group::hall},
    {"Upper Balcony", "A later right-side reflection answers a low stage return.", 0xffc7abed,
     {{{37, .44f, -.26f}, {62, .41f, .84f}, {86, .32f, -.56f}, {116, .26f, .54f}, {178, .18f, -.75f}, {254, .12f, .88f}}},
     {43, 67, 83, 113}, 2.7f, 5650, .70f, Group::hall},
    {"Choral Vault", "A dense, dark bloom trails a wide initial reflection.", 0xffc7abed,
     {{{42, .40f, -.71f}, {61, .37f, .66f}, {92, .30f, -.83f}, {136, .27f, .77f}, {181, .20f, -.49f}, {261, .14f, .53f}}},
     {59, 79, 107, 137}, 5.15f, 4150, .82f, Group::hall},
    {"Atrium Concert", "A glassy top and a spacious, even decay.", 0xffc7abed,
     {{{34, .48f, -.61f}, {57, .39f, .75f}, {87, .30f, -.87f}, {125, .24f, .62f}, {180, .19f, -.75f}, {254, .125f, .48f}}},
     {47, 67, 89, 127}, 3.25f, 8500, .71f, Group::hall},
    {"Long Wooden Chapel", "A warm open space with clearly separated side echoes.", 0xffc7abed,
     {{{45, .47f, -.67f}, {63, .41f, .45f}, {92, .32f, .79f}, {129, .27f, -.86f}, {179, .22f, .32f}, {252, .14f, .68f}}},
     {53, 71, 103, 131}, 4.3f, 4750, .77f, Group::hall},
    {"Canvas Theater", "Soft reflections spread wide before a medium decay.", 0xffc7abed,
     {{{35, .43f, -.73f}, {48, .35f, .76f}, {68, .28f, -.6f}, {98, .23f, .39f}, {141, .17f, .72f}, {199, .11f, -.57f}}},
     {41, 61, 83, 107}, 1.95f, 3850, .64f, Group::hall},
    {"Underground Platform", "Strong wall echoes ring along a long platform.", 0xffe8bd88,
     {{{53, .56f, .35f}, {94, .45f, -.52f}, {151, .36f, .83f}, {214, .27f, -.79f}, {337, .19f, .72f}, {482, .13f, -.48f}}},
     {61, 97, 127, 167}, 2.8f, 6150, .41f, Group::stone},
    {"Cistern Steps", "Damp stone throws uneven hollow reflections.", 0xffe8bd88,
     {{{34, .46f, -.48f}, {71, .44f, .70f}, {123, .32f, -.82f}, {189, .26f, .52f}, {265, .19f, -.64f}, {391, .129f, .75f}}},
     {47, 79, 97, 127}, 3.65f, 4100, .69f, Group::stone},
    {"Basalt Tunnel", "Dark repeats stretch down a narrow stone passage.", 0xffe8bd88,
     {{{69, .63f, -.3f}, {139, .51f, .37f}, {209, .40f, -.47f}, {293, .30f, .54f}, {398, .22f, -.61f}, {551, .15f, .59f}}},
     {73, 113, 151, 199}, 3.9f, 3850, .53f, Group::stone},
    {"Concrete Loading Bay", "Bright flat walls throw a pair of strong stereo slaps.", 0xffe8bd88,
     {{{46, .67f, -.85f}, {88, .53f, .79f}, {137, .42f, -.63f}, {213, .31f, .51f}, {302, .21f, -.71f}, {408, .15f, .43f}}},
     {61, 89, 113, 151}, 2.1f, 7100, .35f, Group::stone},
    {"Brick Underpass", "A low arch scatters a succession of uneven echoes.", 0xffe8bd88,
     {{{32, .58f, -.62f}, {61, .47f, .51f}, {97, .35f, -.82f}, {149, .30f, .83f}, {228, .20f, -.70f}, {328, .135f, .61f}}},
     {43, 71, 97, 131}, 2.47f, 5200, .43f, Group::stone},
    {"Flooded Vault", "A long, dark decay follows distant stone returns.", 0xffe8bd88,
     {{{57, .50f, -.77f}, {83, .43f, .64f}, {127, .35f, -.21f}, {192, .29f, .71f}, {282, .22f, -.83f}, {423, .15f, .62f}}},
     {79, 107, 149, 191}, 5.3f, 3100, .76f, Group::stone},
    {"Granite Courtyard", "Wide wall returns surround an open, short tail.", 0xffe8bd88,
     {{{50, .53f, -.84f}, {99, .43f, .92f}, {143, .34f, -.66f}, {212, .25f, .75f}, {315, .18f, -.8f}, {460, .12f, .57f}}},
     {101, 127, 163, 211}, 1.72f, 5800, .25f, Group::stone},
    {"Gallery Stair", "Staggered landings alternate the returning reflections.", 0xffe8bd88,
     {{{28, .53f, .45f}, {54, .47f, -.68f}, {87, .36f, .82f}, {126, .26f, -.79f}, {183, .21f, .59f}, {267, .154f, -.33f}}},
     {41, 61, 89, 117}, 1.67f, 6050, .51f, Group::stone},
    {"Canyon Switchback", "Distant, hard echoes return from alternating slopes.", 0xff8ccbb7,
     {{{276, .77f, -.93f}, {483, .58f, .9f}, {694, .42f, -.64f}, {925, .28f, .79f}, {1160, .20f, -.81f}, {1484, .13f, .64f}}},
     {293, 347, 389, 431}, 2.55f, 4500, .09f, Group::outdoor},
    {"Snowy Clearing", "Soft, sparse echoes fade quickly into open air.", 0xff8ccbb7,
     {{{76, .31f, -.73f}, {158, .22f, .83f}, {251, .18f, -.46f}, {364, .125f, .65f}, {512, .090f, -.53f}, {715, .055f, .82f}}},
     {97, 137, 181, 229}, .92f, 2050, .22f, Group::outdoor},
    {"Pine Hillside", "Dark scattered reflections follow the tree line.", 0xff8ccbb7,
     {{{44, .35f, -.69f}, {80, .31f, .83f}, {146, .27f, -.53f}, {242, .20f, .64f}, {385, .15f, -.76f}, {599, .089f, .40f}}},
     {71, 103, 151, 193}, 1.57f, 2900, .31f, Group::outdoor},
    {"Cliff Face", "One strong cliff return followed by a sparse valley echo.", 0xff8ccbb7,
     {{{327, .84f, .64f}, {589, .50f, -.76f}, {782, .37f, .74f}, {999, .24f, -.63f}, {1229, .176f, .8f}, {1490, .112f, -.54f}}},
     {347, 379, 409, 433}, 2.87f, 6200, .08f, Group::outdoor},
    {"Across the Lake", "Separated echoes return across a wide stereo field.", 0xff8ccbb7,
     {{{205, .59f, -.74f}, {396, .47f, .83f}, {682, .35f, -.51f}, {900, .25f, .86f}, {1130, .17f, -.63f}, {1350, .10f, .59f}}},
     {239, 293, 349, 401}, 2.38f, 3500, .10f, Group::outdoor},
    {"Rock Garden", "Several short rough echoes with little late energy.", 0xff8ccbb7,
     {{{34, .43f, -.78f}, {68, .34f, .76f}, {115, .27f, .52f}, {182, .20f, -.9f}, {280, .14f, .68f}, {425, .078f, -.55f}}},
     {71, 103, 139, 181}, 1.19f, 4450, .17f, Group::outdoor},
    {"Distant Ridge", "A long pause leaves room for a broad, restrained echo.", 0xff8ccbb7,
     {{{560, .60f, -.89f}, {711, .46f, .83f}, {910, .30f, -.58f}, {1110, .22f, .69f}, {1305, .15f, -.86f}, {1510, .087f, .46f}}},
     {377, 401, 421, 441}, 2.05f, 3200, .06f, Group::outdoor},
    {"Open Amphitheater", "A circle of seats reflects the source with a short decay.", 0xff8ccbb7,
     {{{92, .52f, -.67f}, {148, .43f, .75f}, {214, .33f, -.83f}, {299, .23f, .40f}, {409, .173f, -.68f}, {546, .11f, .6f}}},
     {109, 149, 191, 241}, 1.85f, 6150, .29f, Group::outdoor},
    {"Steel Coil", "Closely spaced alternating reflections give a metallic ring.", 0xffe9a895,
     {{{19, .55f, -.35f}, {39, -.43f, .47f}, {59, .34f, -.58f}, {78, -.29f, .69f}, {99, .22f, -.62f}, {121, -.17f, .50f}}},
     {23, 31, 43, 59}, 2.02f, 10800, .52f, Group::metal},
    {"Copper Duct", "Hollow metal returns run tightly down both sides.", 0xffe9a895,
     {{{31, .61f, -.37f}, {67, -.48f, .44f}, {102, .37f, -.57f}, {136, -.30f, .56f}, {174, .22f, -.68f}, {209, -.14f, .72f}}},
     {37, 53, 67, 89}, 3.45f, 8650, .57f, Group::metal},
    {"Rain Collector", "A drum-like tank returns a slowly darkening ring.", 0xffe9a895,
     {{{36, .54f, -.32f}, {66, .46f, .38f}, {102, .35f, -.55f}, {140, .29f, .64f}, {180, .20f, -.58f}, {219, .14f, .52f}}},
     {43, 67, 83, 113}, 3.8f, 5150, .63f, Group::metal},
    {"Grated Walkway", "Short bright slaps move quickly across the stereo field.", 0xffe9a895,
     {{{13, .56f, -.87f}, {26, -.41f, .93f}, {43, .33f, -.66f}, {68, .23f, .75f}, {103, -.18f, -.74f}, {152, .1f, .61f}}},
     {19, 31, 47, 71}, 1.24f, 11500, .43f, Group::metal},
    {"Machine Hall", "Bright dense repeats feed a long industrial tail.", 0xffe9a895,
     {{{44, .62f, -.81f}, {77, .49f, .67f}, {122, -.34f, -.65f}, {181, .28f, .73f}, {257, -.20f, -.84f}, {379, .145f, .51f}}},
     {53, 89, 113, 151}, 3.25f, 7900, .62f, Group::metal},
    {"Hollow Vessel", "A narrow reflection train sustains a dark vessel tone.", 0xffe9a895,
     {{{51, .58f, -.18f}, {105, .47f, .23f}, {159, .38f, -.31f}, {217, .29f, .37f}, {274, .22f, -.48f}, {332, .15f, .43f}}},
     {53, 79, 107, 137}, 4.85f, 4050, .66f, Group::metal},
    {"Glass Spiral", "Bright taps circle the stereo field with alternating polarity.", 0xffe9a895,
     {{{21, .50f, -.92f}, {43, -.43f, .91f}, {76, .35f, -.74f}, {120, -.29f, .71f}, {173, .20f, -.59f}, {237, -.137f, .83f}}},
     {31, 47, 67, 97}, 2.45f, 10300, .55f, Group::metal},
    {"Telegraph Plates", "Short bright reflections give way to isolated wide taps.", 0xffe9a895,
     {{{12, .58f, .15f}, {25, -.43f, -.66f}, {52, .35f, .80f}, {99, .28f, -.87f}, {194, -.181f, .53f}, {382, .099f, -.49f}}},
     {21, 53, 89, 173}, 1.59f, 9300, .32f, Group::metal},
    {"Spaced Mirrors", "Distinct alternating taps make a geometric stereo pattern.", 0xffe9a895,
     {{{78, .54f, -.96f}, {156, .47f, .95f}, {234, -.37f, -.97f}, {312, .30f, .91f}, {390, -.21f, -.90f}, {468, .144f, .95f}}},
     {83, 137, 179, 239}, 2.2f, 8800, .38f, Group::metal},
}};

static_assert([] {
    for (const auto& space : presets)
    {
        float last = 0.0f;
        for (const auto& reflection : space.reflections)
        {
            // Delay lines reserve enough space for Size at 150%.
            if (reflection.ms <= last || reflection.ms * 1.5f >= 2400 ||
                reflection.pan < -1 || reflection.pan > 1 || reflection.level < -1 || reflection.level > 1)
                return false;
            last = reflection.ms;
        }
        for (const auto delay : space.lateMs)
            if (delay <= 0 || delay * 1.5f >= 700 || space.decaySeconds * 1.22f + delay * .0015f > 7.5f)
                return false;
        if (space.decaySeconds <= 0 || space.brightness <= 0 || space.diffuseLevel < 0 || space.diffuseLevel > 1)
            return false;
    }
    return true;
}(), "Acoustic Spaces presets must fit the delay lines and reported tail.");
}
