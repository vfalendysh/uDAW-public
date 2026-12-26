#pragma once

#include <juce_graphics/juce_graphics.h>
#include <array>

namespace studio::ampHardware
{
enum class Panel { bottom, top, recessedTop, offsetTop };
enum class Grille { woven, silver, oxblood, diamond, mesh, steel, wheat, wood };
enum class Knob { black, gold, cream, nickel, pointer };

struct Model
{
    float width, height, depth; // Enclosure dimensions in centimetres.
    Panel panel;
    Grille grille;
    Knob knob;
    int speakers = 0;
    float diameter = 0;
    float faceHeight = 4.6f;
    float baffleTilt = 0.f;
    float rearTopReduction = 0.f;
    juce::uint32 shell = 0, rim = 0, plate = 0;
    float raisedHeadHeight = 0.f;
};

using P = Panel;
using G = Grille;
using K = Knob;

// Physical references are recorded beside the corresponding factory model.
// These reference dimensions are used only by the artwork.
inline constexpr std::array models {
    Model{61.0f, 23.8f, 22.0f, P::top, G::silver, K::black}, // American Clean, Fender Deluxe Reverb Head
    Model{59.7f, 56.8f, 26.7f, P::recessedTop, G::oxblood, K::pointer, 4, 25.4f}, // Tweed Bass, Fender '59 Bassman
    Model{70.5f, 28.4f, 26.6f, P::recessedTop, G::diamond, K::pointer}, // Class A Chime, Vox AC30CH
    Model{75.0f, 31.5f, 21.0f, P::bottom, G::woven, K::gold}, // 80s Cascaded Lead, Marshall 2203
    Model{64.8f, 25.4f, 25.1f, P::bottom, G::steel, K::nickel, 0, 0, 6.9f}, // Modern High Gain, Mesa Dual Rectifier
    Model{66.5f, 26.5f, 20.5f, P::bottom, G::woven, K::gold}, // British Stack, Marshall JTM45
    Model{49.5f, 30.5f, 25.7f, P::bottom, G::wheat, K::black}, // Jazz Clean, Revv D40
    Model{34.2f, 18.5f, 18.5f, P::bottom, G::mesh, K::black}, // Blues Breakup Head, Victory Sheriff 22
    Model{55, 27, 28, P::bottom, G::woven, K::black}, // British Crunch, Orange Rockerverb 50
    Model{75, 54, 27, P::top, G::silver, K::black, 2, 30.48f, 5.4f, 0.f, 2.1f}, // Stereo Jazz, Roland JC-120
    Model{50.5f, 40.6f, 24.1f, P::top, G::silver, K::black, 1, 25.4f}, // Small American, Fender Princeton
    Model{50.8f, 42.5f, 24.1f, P::recessedTop, G::oxblood, K::pointer, 1, 30.48f}, // Tweed Club, Fender '57 Deluxe
    Model{62.2f, 57.2f, 30.5f, P::top, G::mesh, K::cream, 1, 30.48f}, // Cascaded Lead Combo, EVH 5150III 1x12
    Model{74.3f, 31.1f, 22.2f, P::bottom, G::woven, K::gold}, // Ironcrest, Friedman BE-100 Deluxe
    Model{48.3f, 22.9f, 24.8f, P::bottom, G::mesh, K::nickel}, // Needlepoint, Soldano Astro-20
    Model{67.3f, 50.5f, 26.35f, P::top, G::silver, K::black, 2, 30.48f}, // Silverline, Fender Twin Reverb
    Model{46.8f, 47.2f, 37.8f, P::offsetTop, G::mesh, K::nickel, 1, 38.1f, 6.1f, 0.f, 6.4f}, // Harbor Bass, Ashdown OriginAL 1x15 form
    Model{37.5f, 36.5f, 27.0f, P::top, G::mesh, K::black, 1, 25.4f, 5.4f}, // Spark Bass, Markbass CMB 101
    Model{48.3f, 58.4f, 35.6f, P::recessedTop, G::silver, K::cream, 2, 25.4f}, // Foundry Bass, Fender Rumble 500
    Model{59.2f, 43.6f, 25.1f, P::top, G::silver, K::black, 2, 25.4f}, // Compact Jazz, Roland JC-40
    Model{38.5f, 38.0f, 24.0f, P::recessedTop, G::mesh, K::black, 1, 25.4f, 6.7f}, // Amber Cube, Roland Cube-30X
    Model{38.f, 37.5f, 20.5f, P::top, G::woven, K::gold, 1, 20.32f, 5.6f},
    Model{34.9f, 30.5f, 24.7f, P::top, G::wheat, K::black, 1, 16.51f, 7.1f, 10.f},
    Model{68.73f, 24.9f, 24.6f, P::bottom, G::mesh, K::nickel, 0, 0, 7.6f},
    Model{47.8f, 57.4f, 31.2f, P::top, G::mesh, K::black, 1, 30.48f, 6.7f},
    Model{50.f, 25.f, 24.f, P::bottom, G::woven, K::gold},
    Model{66.3f, 49.7f, 24.2f, P::top, G::silver, K::black, 2, 30.48f},
    Model{66.f, 48.5f, 26.f, P::top, G::silver, K::black, 2, 30.48f},
    Model{74.5f, 29.5f, 28.2f, P::bottom, G::woven, K::black, 0, 0, 7.1f},
    Model{27.9f, 29.2f, 12.1f, P::top, G::woven, K::pointer, 1, 20.32f, 5.9f},
    Model{28.6f, 29.2f, 13.3f, P::top, G::woven, K::black, 1, 15.24f, 5.9f},
    Model{46.1f, 33.8f, 23.9f, P::top, G::silver, K::nickel, 2, 16.51f, 5.6f},
    Model{62.2f, 44.5f, 24.1f, P::top, G::wheat, K::black, 1, 30.48f, 5.1f},
    Model{75.0f, 31.0f, 21.5f, P::bottom, G::woven, K::gold, 0, 0.0f, 5.3f, 0.0f, 0.0f, 0xff252322, 0xffd9b17c, 0xffa2783c},
    Model{67.6f, 25.4f, 29.8f, P::bottom, G::mesh, K::black, 0, 0.0f, 6.6f, 0.0f, 0.0f, 0xff202020, 0xff939493, 0xff303332},
    Model{47.62f, 23.49f, 26.23f, P::bottom, G::woven, K::black, 0, 0.0f, 7.0f, 0.0f, 0.0f, 0xff22221e, 0xffaaa49a, 0xff292a2c},
    Model{52.7f, 25.4f, 26.0f, P::bottom, G::diamond, K::black, 0, 0.0f, 5.8f, 0.0f, 0.0f, 0xff594236, 0xffaa8b6d, 0xff242526},
    Model{63.1f, 28.0f, 28.0f, P::bottom, G::woven, K::black, 0, 0.0f, 6.5f, 0.0f, 0.0f, 0xff222427, 0xffbdb9ad, 0xff242526},
    Model{63.5f, 26.04f, 22.23f, P::bottom, G::mesh, K::black, 0, 0.0f, 6.4f, 0.0f, 0.0f, 0xffd2c1a7, 0xff8e8b83, 0xffe3dcca},
    Model{53.34f, 73.66f, 35.56f, P::top, G::silver, K::black, 1, 38.1f, 8.9f, 0.0f, 0.0f, 0xff3c414b, 0xff999993, 0xff45494d, 20.32f},
    Model{61.0f, 29.2f, 32.4f, P::bottom, G::woven, K::black, 0, 0.0f, 10.0f, 0.0f, 0.0f, 0xff28292b, 0xffb2bac2, 0xffc3c3bb},
    Model{63.8f, 63.2f, 26.7f, P::top, G::silver, K::black, 4, 25.4f, 6.0f, 0.0f, 2.0f, 0xff282927, 0xffbcb6a8, 0xff242526},
    Model{60.2f, 45.6f, 26.5f, P::recessedTop, G::diamond, K::pointer, 1, 30.48f, 6.1f, 0.0f, 0.0f, 0xff272323, 0xffc2a375, 0xff4b433c},
    Model{74.0f, 61.0f, 26.5f, P::recessedTop, G::woven, K::gold, 2, 30.48f, 6.5f, 0.0f, 0.0f, 0xff30302c, 0xffaa936a, 0xffa88146},
    Model{74.0f, 31.5f, 22.2f, P::bottom, G::woven, K::black, 0, 0.0f, 6.25f, 0.0f, 0.0f, 0xff9c9da0, 0xffd3d0c8, 0xffb6b4ac},
    Model{64.8f, 50.8f, 26.7f, P::top, G::silver, K::black, 1, 38.1f, 5.4f, 0.0f, 5.08f, 0xff262728, 0xffb3b0a3, 0xff282a2a},
    Model{66.675f, 57.15f, 22.86f, P::recessedTop, G::wheat, K::cream, 2, 30.48f, 6.2f, 0.0f, 0.0f, 0xff664634, 0xff9a7a56, 0xff695240},
    Model{34.3f, 31.8f, 19.3f, P::recessedTop, G::oxblood, K::pointer, 1, 20.32f, 4.8f, 0.0f, 0.0f, 0xff936b3f, 0xffd6b578, 0xffb1a69d},
    Model{71.75f, 30.48f, 26.67f, P::bottom, G::woven, K::black, 0, 0.0f, 7.0f, 0.0f, 0.0f, 0xff29292d, 0xffa7a5a2, 0xffb8b8b7},
    Model{47.3f, 24.8f, 24.0f, P::bottom, G::wood, K::black, 0, 0.0f, 6.4f, 0.0f, 0.0f, 0xff84553a, 0xffae835d, 0xffa8a39a},
    Model{68.6f, 54.61f, 26.67f, P::top, G::woven, K::cream, 2, 30.48f, 7.0f, 0.0f, 0.0f, 0xff3b3028, 0xffd0baa3, 0xff292a2a},
    Model{69.2f, 26.0f, 26.0f, P::bottom, G::woven, K::black, 0, 0.0f, 8.2f, 0.0f, 0.0f, 0xff3c2c29, 0xffb08e60, 0xffa7875b},
    Model{74.0f, 30.0f, 28.0f, P::bottom, G::mesh, K::nickel, 0, 0.0f, 8.3f, 0.0f, 0.0f, 0xff232629, 0xff8b9094, 0xff929497},
    Model{54.5f, 25.5f, 24.0f, P::bottom, G::woven, K::black, 0, 0.0f, 10.2f, 0.0f, 0.0f, 0xffb3531e, 0xffab8860, 0xffdfd0a3},
    Model{61.0f, 53.5f, 23.0f, P::recessedTop, G::woven, K::gold, 1, 30.48f, 5.3f, 0.0f, 0.0f, 0xff2b2925, 0xffb49b73, 0xffa6874c},
    Model{47.6f, 45.7f, 28.6f, P::top, G::diamond, K::black, 1, 30.48f, 7.25f, 0.0f, 0.0f, 0xffb6a086, 0xffd4bea1, 0xff2c2826},
    Model{47.6f, 46.4f, 29.5f, P::top, G::mesh, K::black, 1, 30.48f, 8.7f, 0.0f, 0.0f, 0xff27282a, 0xff9b9a91, 0xff28292a},
    Model{58.1f, 48.9f, 29.845f, P::top, G::wheat, K::black, 1, 30.48f, 7.35f, 0.0f, 0.0f, 0xff6d5032, 0xffbaa681, 0xff4a453c},
    Model{71.0f, 27.0f, 27.0f, P::bottom, G::mesh, K::black, 0, 0.0f, 8.2f, 0.0f, 0.0f, 0xff222427, 0xff898989, 0xff27282b},
    Model{64.77f, 25.4f, 25.08f, P::bottom, G::steel, K::black, 0, 0.0f, 8.0f, 0.0f, 0.0f, 0xff202124, 0xff8a8e93, 0xff262626},
    Model{69.2f, 26.0f, 26.0f, P::bottom, G::mesh, K::black, 0, 0.0f, 7.5f, 0.0f, 0.0f, 0xff29272a, 0xff8b8b83, 0xff2c2b2d},
    Model{48.9f, 49.53f, 26.67f, P::top, G::woven, K::black, 1, 30.48f, 6.2f, 0.0f, 0.0f, 0xff484036, 0xff9e886d, 0xff2c2a25},
    Model{57.15f, 48.9f, 26.67f, P::recessedTop, G::wheat, K::cream, 1, 30.48f, 6.0f, 0.0f, 0.0f, 0xff528d89, 0xffd0c3a2, 0xffede0c6},
    Model{52.39f, 30.48f, 26.99f, P::bottom, G::woven, K::black, 0, 0.0f, 6.75f, 0.0f, 0.0f, 0xff202628, 0xff8f8e87, 0xffa9aca7},
    Model{53.34f, 43.18f, 25.4f, P::recessedTop, G::wheat, K::cream, 1, 30.48f, 5.5f, 0.0f, 2.54f, 0xff6c523c, 0xffc3ae89, 0xffc0a681},
    Model{60.33f, 48.26f, 26.035f, P::top, G::woven, K::black, 1, 30.48f, 6.5f, 0.0f, 0.0f, 0xff292827, 0xffb3a486, 0xff2b2b2d}
};

inline bool verticalSpeakers(const Model& model)
{
    return model.speakers == 2 && model.width < model.diameter * 2;
}

inline juce::Colour knobColour(Knob knob)
{
    constexpr std::array<juce::uint32, 5> colours {0xff1a1c1e, 0xffa87a38, 0xffe2d7b9, 0xff9ba4aa, 0xff282324};
    return juce::Colour(colours[static_cast<size_t>(knob)]);
}

inline juce::Colour shellColour(const Model& model, size_t index, juce::Colour fallback)
{
    if (model.shell != 0) return juce::Colour(model.shell);
    if (model.grille == Grille::oxblood) return juce::Colour(0xffa37b45);
    if (index == 8) return juce::Colour(0xffae501e);
    if (index == 12) return juce::Colour(0xffc8b994);
    return fallback.darker(.22f);
}

inline juce::Colour grilleColour(Grille grille)
{
    switch (grille)
    {
        case Grille::wood:   return juce::Colour(0xff84553a);
        case Grille::wheat:  return juce::Colour(0xffad8c5e);
        case Grille::silver:  return juce::Colour(0xff8d8e89);
        case Grille::oxblood: return juce::Colour(0xff542e2a);
        case Grille::diamond: return juce::Colour(0xff695244);
        case Grille::steel:   return juce::Colour(0xff888e92);
        case Grille::mesh:    return juce::Colour(0xff25282b);
        case Grille::woven:   return juce::Colour(0xff282626);
    }
    return juce::Colour(0xff282626);
}

inline juce::Colour controlPlate(const Model& model, size_t index)
{
    if (model.plate != 0) return juce::Colour(model.plate);
    if (index == 22) return juce::Colour(0xffc7ad7b);
    if (index == 12) return juce::Colour(0xffd4c4a3);
    if (index == 23 || index == 28) return juce::Colour(0xff252528);
    if (index == 29) return juce::Colour(0xffb18a4c);
    if (index == 30) return juce::Colour(0xffaaa9a1);
    if (model.panel == Panel::offsetTop) return juce::Colour(0xff41484b);
    if (model.knob == Knob::gold) return juce::Colour(0xff9c773e);
    if (index == 8 || model.knob == Knob::cream) return juce::Colour(0xffd4c4a3);
    if (model.grille == Grille::oxblood) return juce::Colour(0xff807e74);
    return juce::Colour(0xff282b2d);
}

inline juce::Rectangle<float> fit(juce::Rectangle<float> area, float width, float height)
{
    const auto scale = std::min(area.getWidth() / width, area.getHeight() / height);
    return area.withSizeKeepingCentre(width * scale, height * scale);
}
}
