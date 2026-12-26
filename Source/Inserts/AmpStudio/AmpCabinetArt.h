#pragma once

#include "AmpHardwareArt.h"
#include "../CabinetIR/CabinetIR.h"
#include <span>

namespace studio::ampHardware
{
struct Cabinet
{
    CabinetShape enclosure;
    int columns;
    juce::uint32 shell;
    float controlsCm = 0.f;

    juce::Point<float> speaker(int index) const
    {
        const auto rows = enclosure.speakers / columns;
        const auto panel = (controlsCm + (controlsCm > 0.f ? .38f : 0.f)) / 30.f;
        return {(2 * (index % columns) + 1 - columns) * enclosure.width() / columns,
                panel * .5f + (2 * (index / columns) + 1 - rows) * (enclosure.height() - panel * .5f) / rows};
    }

    float speakerRadius() const
    {
        return std::min({enclosure.radius(), (enclosure.width() - .063f) / columns - .015f,
                         (enclosure.height() - controlsCm / 60.f - .063f) / (enclosure.speakers / columns) - .015f});
    }
};

inline Cabinet cabinet(int index)
{
    auto enclosure = cabinetShapeFor(index);
    auto shell = juce::uint32{0xff242426};
    using Factory = CabinetIR::Factory;
    switch (static_cast<Factory>(index))
    {
        case Factory::princeton:   enclosure = {1, 50.5f, 40.6f, 24.1f, 25.4f, 0xff81827e}; break;
        case Factory::deluxe:      enclosure = {1, 62.2f, 44.5f, 24.1f, 30.48f, 0xff767879}; break;
        case Factory::twin:        enclosure = {2, 67.9f, 45.7f, 29.8f, 30.48f, 0xff838380}; break; // Mesa Lone Star 2x12
        case Factory::bassman:     enclosure = {4, 59.7f, 56.8f, 27.f, 25.4f, 0xff73463c}; shell = 0xff987242; break;
        case Factory::chime:       enclosure = {2, 70.5f, 57.1f, 26.8f, 30.48f, 0xff6a4d3d}; break; // Vox V212C
        case Factory::british:     enclosure = {4, 77.f, 75.5f, 36.5f, 30.48f, 0xff343438}; break; // Marshall 1960B
        case Factory::rectifier:   enclosure = {4, 76.5f, 83.5f, 36.2f, 30.48f, 0xff33363c}; break; // Mesa Standard Straight
        case Factory::silverCone:  enclosure = {2, 66.f, 52.f, 30.f, 30.48f, 0xffa29579}; shell = 0xffa85a2d; break; // Orange PPC212OB
        case Factory::studioClean: enclosure = {1, 55.f, 45.f, 29.f, 30.48f, 0xffa68d67}; shell = 0xff9d562d; break; // Orange PPC112
        case Factory::openCombo:   enclosure = {1, 47.6f, 40.f, 29.8f, 30.48f, 0xff796b5e}; break; // Mesa Lone Star 19
        case Factory::acousticNearfield: enclosure = {1, 26.f, 26.f, 16.5f, 20.32f, 0xff545650}; break; // Compact 1x8
        default: break;
    }
    return {enclosure, enclosure.speakers == 1 ? 1 : 2, shell};
}

inline Cabinet comboCabinet(size_t index, juce::uint32 finish)
{
    const auto& model = models[index];
    const auto topControls = model.panel != Panel::recessedTop;
    const auto controlsHeight = model.raisedHeadHeight > 0.f ? model.raisedHeadHeight
        : topControls ? model.faceHeight : 0.f;
    return {{model.speakers, model.width, model.height, model.depth, model.diameter, finish},
            model.speakers == 1 || verticalSpeakers(model) ? 1 : 2, 0xff25262a, controlsHeight};
}

// All surfaces are specified in centimetres. The cabinet front is z = 0,
// positive z points toward the microphones and the back is z = -depth.
struct Enclosure
{
    const Model* model;
    size_t index;
    Cabinet cabinet;
    juce::Colour shell, cloth, trim;
    float bevel, inset;
    bool grilleOpen;
};

inline Enclosure ampEnclosure(size_t index, juce::Colour colour, juce::Colour trim)
{
    const auto& model = models[index];
    auto cabinet = model.speakers > 0 ? comboCabinet(index, grilleColour(model.grille).getARGB())
        : Cabinet{{0, model.width, model.height, model.depth, 0.f, 0}, 1, 0};
    const auto bevel = index == 7 || index == 14 ? .48f : index == 22 ? 1.48f : 1.08f;
    return {&model, index, cabinet, shellColour(model, index, colour), grilleColour(model.grille), trim,
            bevel, model.grille == Grille::mesh ? 1.55f : 1.75f,
            model.grille == Grille::mesh && index != 23};
}

inline Enclosure speakerEnclosure(Cabinet cabinet)
{
    const auto cloth = juce::Colour(cabinet.enclosure.finish);
    return {nullptr, 0, cabinet, juce::Colour(cabinet.shell), cloth, cloth.brighter(.48f), 1.f, 1.9f, false};
}

struct Vertex { float x, y, z; };

template <size_t N, typename Project>
juce::Path polygon(const std::array<Vertex, N>& vertices, const Project& project)
{
    juce::Path face;
    face.startNewSubPath(project(vertices[0]));
    for (size_t i = 1; i < N; ++i)
        face.lineTo(project(vertices[i]));
    face.closeSubPath();
    return face;
}

template <typename Project>
void paintShell(juce::Graphics& g, const Enclosure& enclosure, const Project& project, float yaw)
{
    const auto& shape = enclosure.cabinet.enclosure;
    const auto w = shape.widthCm * .5f, h = shape.heightCm * .5f, d = shape.depthCm;
    const auto b = enclosure.bevel;
    const auto cabinetTexture = enclosure.model != nullptr && enclosure.model->grille == Grille::oxblood;
    const auto ring = [=](float z, float inset) {
        const auto x = w - inset, y = h - inset, corner = b * .65f;
        return std::array{Vertex{-x + corner, -y, z}, Vertex{x - corner, -y, z},
            Vertex{x, -y + corner, z}, Vertex{x, y - corner, z}, Vertex{x - corner, y, z},
            Vertex{-x + corner, y, z}, Vertex{-x, y - corner, z}, Vertex{-x, -y + corner, z}};
    };
    const auto front = ring(0.f, b), edge = ring(-b, 0.f);
    auto rear = ring(-d, 0.f);
    if (enclosure.model != nullptr)
        for (auto& vertex : rear)
            vertex.z += enclosure.model->rearTopReduction * (h - vertex.y) / (2.f * h);
    const auto shell = enclosure.shell;
    // Fill a continuous undercoat first so adjacent antialiased faces cannot leave gaps.
    const auto backing = yaw >= 0.f
        ? polygon(std::array{rear[6], rear[7], rear[0], rear[1], edge[1], edge[2], edge[3], edge[4], edge[5], edge[6]}, project)
        : polygon(std::array{edge[7], edge[0], rear[0], rear[1], rear[2], rear[3], edge[3], edge[4], edge[5], edge[6]}, project);
    g.setColour(shell);
    g.fillPath(backing);
    const auto draw = [&](const auto& face, float light, float dark) {
        const auto path = polygon(face, project);
        const auto bounds = path.getBounds();
        if (bounds.isEmpty()) return;
        g.setGradientFill({shell.withMultipliedBrightness(light), bounds.getTopLeft(),
            shell.withMultipliedBrightness(dark), bounds.getBottomLeft(), false});
        g.fillPath(path);
    };
    const auto strip = [&](size_t i, float light, float dark) {
        const auto next = (i + 1) % edge.size();
        draw(std::array{rear[i], rear[next], edge[next], edge[i]}, light, dark);
        draw(std::array{edge[i], edge[next], front[next], front[i]}, light * .9f, dark * .93f);
    };
    strip(0, 1.42f, 1.04f);
    if (yaw >= 0.f)
    {
        strip(7, 1.15f, .78f);
        strip(6, .94f, .62f);
    }
    else
    {
        strip(1, 1.15f, .78f);
        strip(2, .94f, .62f);
    }
    draw(front, 1.25f, .66f);
    if (cabinetTexture)
    {
        const auto corners = polygon(front, project);
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(corners);
        juce::Path fibers;
        for (auto y = -h + b; y < h - b; y += .5f)
        {
            fibers.startNewSubPath(project({-w + b, y, 0.f}));
            fibers.lineTo(project({w - b, y + shape.widthCm * .25f, 0.f}));
        }
        g.setColour(shell.brighter(.8f).withAlpha(.30f));
        g.strokePath(fibers, juce::PathStrokeType(.6f));
    }
    for (size_t i = 0; i < front.size(); ++i)
    {
        const auto next = (i + 1) % front.size();
        draw(std::array{edge[i], edge[next], front[next], front[i]}, i < 3 || i == 7 ? 1.26f : .87f, .68f);
    }
}

template <typename Project>
juce::AffineTransform surfaceTransform(const Project& project, Vertex origin, Vertex across, Vertex down)
{
    const auto a = project(origin), u = project(across) - a, v = project(down) - a;
    return {u.x, v.x, a.x, u.y, v.y, a.y};
}

enum class Fitting { knob, jack, xlr, rocker, toggle, led, voice, tuner, fader };
struct Control { Fitting fitting; float x, y = .50f, size = 1.f; };

// Positions are normalized measurements along the fascia, independent of the shell dimensions.
inline std::span<const Control> controlLayout(size_t model)
{
    using C = Control;
    using F = Fitting;
    static constexpr C amber[] {{F::jack,.05f},{F::knob,.13f},{F::voice,.23f, .50f,1.24f},{F::knob,.33f},
        {F::knob,.42f},{F::knob,.51f},{F::knob,.59f},{F::knob,.67f},{F::knob,.76f},{F::knob,.84f},
        {F::toggle,.90f,.27f},{F::rocker,.95f}};
    static constexpr C acoustic[] {{F::jack,.045f},{F::toggle,.11f},{F::knob,.17f},{F::knob,.228f},{F::knob,.286f},
        {F::knob,.344f},{F::knob,.402f},{F::knob,.46f},{F::xlr,.54f,.5f,1.3f},{F::knob,.63f},{F::knob,.70f},
        {F::knob,.77f},{F::knob,.84f},{F::knob,.93f},{F::led,.976f,.34f}};
    static constexpr C jazzSmall[] {{F::jack,.062f},{F::jack,.126f},{F::toggle,.19f},{F::knob,.25f},
        {F::knob,.335f},{F::knob,.42f},{F::knob,.505f},{F::knob,.59f},{F::knob,.68f},{F::knob,.77f},
        {F::led,.85f},{F::rocker,.92f}};
    static constexpr C deluxe[] {{F::jack,.049f,.36f,.78f},{F::jack,.049f,.68f,.78f},
        {F::knob,.12f},{F::knob,.18f},{F::knob,.24f},{F::jack,.31f,.36f,.78f},{F::jack,.31f,.68f,.78f},
        {F::knob,.39f},{F::knob,.45f},{F::knob,.51f},{F::knob,.57f},{F::knob,.63f},{F::knob,.69f},{F::led,.955f}};
    static constexpr C brass[] {{F::jack,.044f},{F::knob,.12f},{F::toggle,.19f},{F::knob,.26f},{F::knob,.35f},
        {F::knob,.44f},{F::knob,.53f},{F::knob,.62f},{F::knob,.725f},{F::jack,.823f},{F::jack,.88f},
        {F::led,.928f},{F::rocker,.97f}};
    static constexpr C pocket[] {{F::jack,.07f},{F::knob,.17f},{F::toggle,.26f,.64f},{F::knob,.34f},{F::knob,.45f},
        {F::knob,.56f},{F::knob,.67f},{F::jack,.78f},{F::led,.86f,.68f},{F::rocker,.92f}};
    static constexpr C triple[] {{F::toggle,.03f,.30f},{F::toggle,.065f,.30f},{F::led,.03f,.66f},{F::led,.065f,.66f},
        {F::knob,.145f},{F::knob,.191f},{F::knob,.237f},{F::knob,.307f},
        {F::knob,.365f,.27f},{F::knob,.417f,.27f},{F::knob,.469f,.27f},{F::knob,.521f,.27f},{F::knob,.573f,.27f},
        {F::knob,.365f,.75f},{F::knob,.417f,.75f},{F::knob,.469f,.75f},{F::knob,.521f,.75f},{F::knob,.573f,.75f},
        {F::knob,.66f},{F::knob,.713f},{F::knob,.766f},{F::knob,.819f},
        {F::jack,.95f,.30f},{F::jack,.95f,.71f}};
    static constexpr C night[] {{F::tuner,.085f,.53f,2.5f},{F::jack,.205f},
        {F::knob,.249f},{F::knob,.282f},{F::knob,.315f},{F::knob,.348f},{F::knob,.381f},{F::knob,.414f},
        {F::toggle,.459f},{F::knob,.51f},{F::knob,.55f},{F::knob,.59f},{F::knob,.63f},{F::knob,.69f},
        {F::jack,.82f},{F::rocker,.95f}};
    static constexpr C dsl[] {{F::rocker,.055f},{F::rocker,.118f},{F::knob,.228f},{F::knob,.298f},
        {F::knob,.368f},{F::knob,.438f},{F::knob,.508f},{F::knob,.578f},{F::toggle,.632f},
        {F::knob,.685f},{F::knob,.748f},{F::toggle,.795f},{F::knob,.837f},{F::knob,.897f},{F::jack,.958f}};
    static constexpr C bassman[] {{F::jack,.048f,.33f,.78f},{F::jack,.048f,.69f,.78f},{F::jack,.104f,.33f,.78f},
        {F::jack,.104f,.69f,.78f},{F::knob,.23f},{F::knob,.315f},{F::knob,.40f},{F::knob,.485f},
        {F::knob,.57f},{F::knob,.655f},{F::led,.82f},{F::toggle,.88f},{F::toggle,.94f}};
    static constexpr C chime[] {{F::rocker,.05f},{F::rocker,.105f},{F::knob,.182f},{F::knob,.257f},{F::knob,.332f},
        {F::toggle,.396f},{F::knob,.458f},{F::knob,.523f},{F::knob,.588f},{F::knob,.653f},{F::knob,.718f},
        {F::knob,.791f},{F::jack,.865f},{F::jack,.932f}};
    static constexpr C cascaded[] {{F::rocker,.055f},{F::rocker,.127f},{F::knob,.232f},{F::knob,.326f},{F::knob,.42f},
        {F::knob,.514f},{F::knob,.608f},{F::knob,.702f},{F::jack,.88f,.35f,.83f},{F::jack,.88f,.68f,.83f}};
    static constexpr C rectifier[] {{F::rocker,.035f},{F::rocker,.085f},{F::knob,.172f,.29f},{F::knob,.238f,.29f},
        {F::knob,.304f,.29f},{F::knob,.37f,.29f},{F::knob,.436f,.29f},{F::knob,.502f,.29f},
        {F::knob,.172f,.71f},{F::knob,.238f,.71f},{F::knob,.304f,.71f},{F::knob,.37f,.71f},
        {F::knob,.436f,.71f},{F::knob,.502f,.71f},{F::knob,.63f},{F::knob,.70f},{F::knob,.77f},
        {F::knob,.84f},{F::toggle,.90f},{F::jack,.959f}};
    static constexpr C stack[] {{F::toggle,.05f},{F::toggle,.108f},{F::led,.17f},
        {F::knob,.259f},{F::knob,.355f},{F::knob,.451f},{F::knob,.547f},{F::knob,.643f},{F::knob,.739f},
        {F::jack,.873f,.32f,.9f},{F::jack,.873f,.69f,.9f},{F::jack,.94f,.32f,.9f},{F::jack,.94f,.69f,.9f}};
    static constexpr C revv[] {{F::jack,.042f},{F::knob,.12f},{F::knob,.18f},{F::knob,.24f},{F::knob,.30f},
        {F::knob,.36f},{F::toggle,.416f},{F::knob,.477f},{F::knob,.537f},{F::knob,.597f},{F::knob,.657f},
        {F::knob,.717f},{F::toggle,.773f},{F::knob,.837f},{F::knob,.897f},{F::rocker,.962f}};
    static constexpr C sheriff[] {{F::jack,.068f,.34f,.83f},{F::jack,.068f,.68f,.83f},{F::knob,.188f},
        {F::knob,.288f},{F::knob,.39f},{F::knob,.49f},{F::knob,.59f},{F::knob,.69f},{F::knob,.79f},
        {F::toggle,.89f},{F::led,.95f}};
    static constexpr C rockerverb[] {{F::rocker,.045f},{F::toggle,.105f},{F::knob,.184f},{F::knob,.257f},
        {F::knob,.33f},{F::knob,.403f},{F::toggle,.47f},{F::knob,.535f},{F::knob,.608f},{F::knob,.681f},
        {F::knob,.754f},{F::knob,.827f},{F::knob,.9f},{F::jack,.965f}};
    static constexpr C jazzLarge[] {{F::jack,.034f,.33f,.85f},{F::jack,.034f,.68f,.85f},{F::toggle,.08f},
        {F::knob,.132f},{F::knob,.187f},{F::knob,.242f},{F::knob,.297f},
        {F::jack,.36f,.33f,.85f},{F::jack,.36f,.68f,.85f},{F::toggle,.404f},{F::knob,.455f},{F::knob,.51f},
        {F::knob,.565f},{F::knob,.62f},{F::knob,.675f},{F::knob,.73f},{F::knob,.785f},{F::knob,.84f},
        {F::toggle,.886f},{F::led,.932f},{F::rocker,.966f}};
    static constexpr C princeton[] {{F::jack,.062f},{F::jack,.132f},{F::knob,.252f},{F::knob,.35f},{F::knob,.448f},
        {F::knob,.546f},{F::knob,.644f},{F::knob,.742f},{F::led,.944f}};
    static constexpr C tweed[] {{F::jack,.055f,.32f,.84f},{F::jack,.055f,.69f,.84f},{F::jack,.116f,.32f,.84f},
        {F::jack,.116f,.69f,.84f},{F::knob,.275f},{F::knob,.42f},{F::knob,.57f},{F::led,.82f},{F::toggle,.93f}};
    static constexpr C evh[] {{F::jack,.039f},{F::knob,.112f},{F::knob,.183f},{F::knob,.254f},{F::knob,.325f},
        {F::knob,.396f},{F::toggle,.443f},{F::knob,.495f},{F::knob,.562f},{F::knob,.629f},{F::knob,.696f},
        {F::knob,.763f},{F::knob,.83f},{F::knob,.898f},{F::led,.957f}};
    static constexpr C ironcrest[] {{F::rocker,.036f},{F::toggle,.092f},{F::knob,.164f},{F::knob,.22f},
        {F::knob,.276f},{F::knob,.332f},{F::knob,.388f},{F::knob,.444f},{F::knob,.5f},
        {F::knob,.568f},{F::knob,.624f},{F::knob,.68f},{F::knob,.736f},{F::knob,.792f},
        {F::knob,.848f},{F::knob,.904f},{F::jack,.966f}};
    static constexpr C astro[] {{F::jack,.043f},{F::knob,.123f},{F::knob,.201f},{F::knob,.279f},{F::knob,.357f},
        {F::knob,.435f},{F::knob,.513f},{F::knob,.591f},{F::knob,.669f},{F::knob,.747f},{F::voice,.83f},
        {F::knob,.903f},{F::rocker,.966f}};
    static constexpr C twin[] {{F::jack,.037f,.33f,.82f},{F::jack,.037f,.68f,.82f},{F::toggle,.08f},{F::knob,.136f},
        {F::knob,.194f},{F::knob,.252f},{F::knob,.31f},{F::jack,.374f,.33f,.82f},{F::jack,.374f,.68f,.82f},
        {F::toggle,.413f},{F::knob,.468f},{F::knob,.53f},{F::knob,.592f},{F::knob,.654f},{F::knob,.716f},
        {F::knob,.778f},{F::knob,.84f},{F::knob,.902f},{F::led,.967f}};
    static constexpr C harbor[] {{F::jack,.041f},{F::jack,.105f},{F::knob,.188f},{F::knob,.28f},{F::knob,.372f},
        {F::knob,.464f},{F::knob,.556f},{F::knob,.648f},{F::knob,.74f},{F::xlr,.841f,.51f,1.2f},
        {F::jack,.922f,.34f,.72f},{F::jack,.922f,.68f,.72f},{F::led,.965f}};
    static constexpr C spark[] {{F::jack,.065f},{F::knob,.175f},{F::knob,.285f},{F::knob,.395f},{F::knob,.505f},
        {F::knob,.615f},{F::knob,.725f},{F::jack,.835f},{F::rocker,.946f}};
    static constexpr C foundry[] {{F::jack,.042f},{F::knob,.13f},{F::toggle,.202f,.28f},{F::toggle,.202f,.52f},
        {F::toggle,.202f,.76f},{F::knob,.30f},{F::knob,.392f},{F::knob,.484f},{F::knob,.576f},
        {F::knob,.668f},{F::knob,.76f},{F::knob,.852f},{F::led,.936f}};
    static constexpr C jazzMedium[] {{F::jack,.048f},{F::jack,.108f},{F::toggle,.172f},{F::knob,.233f},
        {F::knob,.306f},{F::knob,.379f},{F::knob,.452f},{F::knob,.525f},{F::knob,.598f},{F::knob,.671f},
        {F::knob,.744f},{F::toggle,.807f},{F::led,.87f},{F::rocker,.935f}};
    static constexpr C ironBass[] {{F::jack,.042f},{F::jack,.103f},{F::toggle,.16f},{F::knob,.224f},
        {F::knob,.313f},{F::knob,.402f},{F::knob,.491f},{F::knob,.58f},{F::jack,.655f,.34f,.75f},
        {F::jack,.655f,.68f,.75f},{F::jack,.722f},{F::jack,.778f},{F::jack,.834f},{F::jack,.89f},{F::led,.955f}};
    static constexpr C frontman[] {{F::jack,.04f},{F::jack,.092f},{F::knob,.152f},{F::knob,.207f},{F::knob,.262f},
        {F::knob,.317f},{F::toggle,.373f},{F::knob,.431f},{F::knob,.486f},{F::knob,.541f},{F::knob,.596f},
        {F::knob,.651f},{F::knob,.706f},{F::jack,.766f},{F::jack,.816f},{F::jack,.866f},{F::led,.96f}};
    static constexpr C champion[] {{F::jack,.036f},{F::jack,.085f},{F::knob,.145f},{F::knob,.194f},{F::knob,.243f},
        {F::knob,.292f},{F::voice,.341f,.50f,1.22f},{F::toggle,.385f},{F::toggle,.42f},{F::knob,.46f},
        {F::knob,.506f},{F::voice,.552f,.5f,1.22f},{F::knob,.598f},{F::knob,.644f},{F::knob,.69f},
        {F::knob,.736f},{F::voice,.782f,.50f,1.22f},{F::jack,.837f,.5f,.7f},{F::jack,.872f,.5f,.7f},
        {F::jack,.907f,.5f,.8f},{F::jack,.947f,.5f,.8f},{F::led,.976f}};
    static constexpr C crownControls[] {
        {F::rocker, 0.06f}, {F::rocker, 0.12f}, {F::knob, 0.26f}, {F::knob, 0.35f}, {F::knob, 0.44f},
        {F::knob, 0.53f}, {F::knob, 0.62f}, {F::knob, 0.71f}, {F::jack, 0.86f, 0.34f}, {F::jack, 0.86f, 0.68f},
        {F::jack, 0.93f, 0.34f}, {F::jack, 0.93f, 0.68f}};
    static constexpr C grindlineControls[] {
        {F::jack, 0.04f}, {F::jack, 0.08f}, {F::toggle, 0.14f}, {F::knob, 0.21f}, {F::knob, 0.28f},
        {F::knob, 0.36f}, {F::knob, 0.43f}, {F::knob, 0.5f}, {F::knob, 0.57f}, {F::knob, 0.65f},
        {F::knob, 0.73f}, {F::knob, 0.81f}, {F::knob, 0.88f}, {F::rocker, 0.94f}, {F::rocker, 0.98f}};
    static constexpr C notchControls[] {
        {F::jack, 0.045f}, {F::knob, 0.123f}, {F::knob, 0.206f}, {F::knob, 0.289f}, {F::knob, 0.372f},
        {F::knob, 0.455f}, {F::knob, 0.538f}, {F::knob, 0.621f}, {F::fader, 0.7f, 0.3f}, {F::fader, 0.745f, 0.44f},
        {F::fader, 0.79f, 0.73f}, {F::fader, 0.835f, 0.4f}, {F::fader, 0.88f, 0.33f}, {F::toggle, 0.935f}, {F::rocker, 0.975f}};
    static constexpr C suedeControls[] {
        {F::jack, 0.05f}, {F::toggle, 0.125f}, {F::toggle, 0.17f}, {F::toggle, 0.215f}, {F::knob, 0.28f},
        {F::knob, 0.36f}, {F::knob, 0.44f}, {F::knob, 0.52f}, {F::toggle, 0.6f}, {F::knob, 0.67f},
        {F::knob, 0.75f}, {F::knob, 0.83f}, {F::knob, 0.91f}, {F::led, 0.96f}};
    static constexpr C graniteControls[] {
        {F::jack, 0.05f, 0.3f}, {F::jack, 0.05f, 0.7f}, {F::jack, 0.11f, 0.3f}, {F::jack, 0.11f, 0.7f}, {F::knob, 0.22f},
        {F::knob, 0.32f}, {F::knob, 0.42f}, {F::knob, 0.52f}, {F::knob, 0.62f}, {F::knob, 0.72f},
        {F::led, 0.83f}, {F::toggle, 0.89f}, {F::toggle, 0.95f}};
    static constexpr C whitefireControls[] {
        {F::jack, 0.04f}, {F::toggle, 0.105f}, {F::toggle, 0.156f}, {F::knob, 0.226f}, {F::knob, 0.314f},
        {F::knob, 0.402f}, {F::knob, 0.49f}, {F::knob, 0.578f}, {F::knob, 0.666f}, {F::knob, 0.754f},
        {F::knob, 0.842f}, {F::led, 0.908f}, {F::toggle, 0.952f}, {F::toggle, 0.987f}};
    static constexpr C fliptopControls[] {
        {F::jack, 0.1f}, {F::jack, 0.18f}, {F::knob, 0.31f}, {F::knob, 0.42f}, {F::knob, 0.54f},
        {F::jack, 0.66f}, {F::knob, 0.74f}, {F::knob, 0.82f}, {F::knob, 0.89f}, {F::led, 0.96f}};
    static constexpr C towerControls[] {
        {F::jack, 0.05f, 0.31f}, {F::jack, 0.05f, 0.69f}, {F::knob, 0.13f}, {F::knob, 0.21f}, {F::knob, 0.29f},
        {F::voice, 0.37f}, {F::knob, 0.45f}, {F::toggle, 0.52f, 0.31f}, {F::toggle, 0.52f, 0.69f}, {F::jack, 0.61f, 0.31f},
        {F::jack, 0.61f, 0.69f}, {F::knob, 0.69f}, {F::knob, 0.76f}, {F::knob, 0.83f}, {F::toggle, 0.89f},
        {F::rocker, 0.95f}};
    static constexpr C silverControls[] {
        {F::jack, 0.045f, 0.34f}, {F::jack, 0.045f, 0.68f}, {F::toggle, 0.09f}, {F::knob, 0.16f}, {F::knob, 0.23f},
        {F::knob, 0.3f}, {F::jack, 0.37f, 0.34f}, {F::jack, 0.37f, 0.68f}, {F::toggle, 0.42f}, {F::knob, 0.49f},
        {F::knob, 0.56f}, {F::knob, 0.63f}, {F::knob, 0.7f}, {F::knob, 0.77f}, {F::knob, 0.84f},
        {F::knob, 0.91f}, {F::led, 0.97f}};
    static constexpr C bellControls[] {
        {F::rocker, 0.055f}, {F::rocker, 0.12f}, {F::knob, 0.22f}, {F::knob, 0.315f}, {F::knob, 0.41f},
        {F::knob, 0.5f}, {F::knob, 0.59f}, {F::knob, 0.68f}, {F::knob, 0.77f}, {F::knob, 0.86f},
        {F::jack, 0.94f}};
    static constexpr C honeybreakControls[] {
        {F::toggle, 0.05f}, {F::toggle, 0.105f}, {F::led, 0.164f}, {F::knob, 0.25f}, {F::knob, 0.32f},
        {F::knob, 0.39f}, {F::knob, 0.46f}, {F::knob, 0.53f}, {F::knob, 0.6f}, {F::knob, 0.68f},
        {F::knob, 0.76f}, {F::jack, 0.86f, 0.33f}, {F::jack, 0.86f, 0.67f}, {F::jack, 0.94f, 0.33f}, {F::jack, 0.94f, 0.67f}};
    static constexpr C jubileeControls[] {
        {F::rocker, 0.055f}, {F::rocker, 0.126f}, {F::knob, 0.245f}, {F::knob, 0.334f}, {F::knob, 0.423f},
        {F::knob, 0.512f}, {F::knob, 0.601f}, {F::knob, 0.69f}, {F::knob, 0.779f}, {F::toggle, 0.88f},
        {F::jack, 0.956f}};
    static constexpr C riverControls[] {
        {F::jack, 0.052f, 0.35f}, {F::jack, 0.052f, 0.69f}, {F::knob, 0.13f}, {F::knob, 0.198f}, {F::knob, 0.266f},
        {F::jack, 0.34f, 0.35f}, {F::jack, 0.34f, 0.69f}, {F::knob, 0.418f}, {F::knob, 0.485f}, {F::knob, 0.552f},
        {F::knob, 0.619f}, {F::knob, 0.686f}, {F::knob, 0.753f}, {F::knob, 0.82f}, {F::led, 0.957f}};
    static constexpr C ribbonControls[] {
        {F::jack, 0.045f}, {F::knob, 0.131f}, {F::knob, 0.217f}, {F::knob, 0.303f}, {F::toggle, 0.383f},
        {F::jack, 0.455f}, {F::knob, 0.53f}, {F::knob, 0.617f}, {F::knob, 0.702f}, {F::toggle, 0.779f},
        {F::knob, 0.849f}, {F::knob, 0.918f}, {F::led, 0.971f}};
    static constexpr C tweedControls[] {
        {F::jack, 0.18f, 0.5f, 0.85f}, {F::jack, 0.31f, 0.5f, 0.85f}, {F::knob, 0.56f, 0.5f, 1.4f}, {F::led, 0.82f}};
    static constexpr C sterlingControls[] {
        {F::jack, 0.04f}, {F::jack, 0.087f}, {F::toggle, 0.141f}, {F::toggle, 0.179f}, {F::knob, 0.246f},
        {F::knob, 0.315f}, {F::knob, 0.384f}, {F::knob, 0.453f}, {F::voice, 0.54f}, {F::voice, 0.627f},
        {F::knob, 0.713f}, {F::knob, 0.792f}, {F::led, 0.864f}, {F::toggle, 0.919f}, {F::toggle, 0.967f}};
    static constexpr C walnutControls[] {
        {F::jack, 0.07f}, {F::knob, 0.185f}, {F::knob, 0.3f}, {F::knob, 0.415f}, {F::knob, 0.53f},
        {F::knob, 0.645f}, {F::led, 0.755f}, {F::toggle, 0.84f}, {F::toggle, 0.93f}};
    static constexpr C twinControls[] {
        {F::jack, 0.047f}, {F::jack, 0.101f}, {F::knob, 0.171f}, {F::knob, 0.249f}, {F::knob, 0.327f},
        {F::jack, 0.407f}, {F::jack, 0.459f}, {F::knob, 0.53f}, {F::voice, 0.616f}, {F::knob, 0.704f},
        {F::knob, 0.787f}, {F::toggle, 0.866f}, {F::led, 0.919f}, {F::toggle, 0.969f}};
    static constexpr C velvetControls[] {
        {F::jack, 0.035f}, {F::toggle, 0.087f, 0.31f}, {F::toggle, 0.087f, 0.69f}, {F::knob, 0.147f}, {F::knob, 0.218f},
        {F::knob, 0.289f}, {F::knob, 0.36f}, {F::knob, 0.431f}, {F::knob, 0.502f}, {F::knob, 0.573f},
        {F::knob, 0.644f}, {F::knob, 0.715f}, {F::toggle, 0.775f, 0.28f}, {F::toggle, 0.775f, 0.72f}, {F::knob, 0.839f},
        {F::toggle, 0.899f}, {F::rocker, 0.947f}};
    static constexpr C ironControls[] {
        {F::jack, 0.03f}, {F::knob, 0.093f}, {F::knob, 0.149f}, {F::knob, 0.205f}, {F::knob, 0.261f},
        {F::knob, 0.317f}, {F::knob, 0.373f}, {F::knob, 0.429f}, {F::knob, 0.485f}, {F::knob, 0.541f},
        {F::knob, 0.597f}, {F::knob, 0.653f}, {F::knob, 0.709f}, {F::knob, 0.765f}, {F::knob, 0.821f},
        {F::knob, 0.877f}, {F::toggle, 0.928f}, {F::rocker, 0.974f}};
    static constexpr C copperfieldControls[] {
        {F::jack, 0.07f}, {F::jack, 0.13f}, {F::voice, 0.26f}, {F::knob, 0.39f}, {F::knob, 0.52f},
        {F::knob, 0.65f}, {F::knob, 0.78f}, {F::led, 0.87f}, {F::toggle, 0.925f}, {F::toggle, 0.974f}};
    static constexpr C clubControls[] {
        {F::toggle, 0.068f}, {F::led, 0.145f}, {F::knob, 0.267f}, {F::knob, 0.359f}, {F::knob, 0.451f},
        {F::knob, 0.543f}, {F::knob, 0.635f}, {F::knob, 0.727f}, {F::jack, 0.853f}, {F::jack, 0.93f}};
    static constexpr C canyonControls[] {
        {F::jack, 0.056f}, {F::jack, 0.142f}, {F::knob, 0.242f}, {F::knob, 0.343f}, {F::knob, 0.444f},
        {F::knob, 0.545f}, {F::knob, 0.646f}, {F::knob, 0.747f}, {F::led, 0.858f}, {F::toggle, 0.933f}};
    static constexpr C contourControls[] {
        {F::jack, 0.04f}, {F::knob, 0.105f, 0.29f}, {F::knob, 0.105f, 0.69f}, {F::knob, 0.185f, 0.29f}, {F::knob, 0.185f, 0.69f},
        {F::knob, 0.265f, 0.29f}, {F::knob, 0.265f, 0.69f}, {F::knob, 0.345f, 0.29f}, {F::knob, 0.345f, 0.69f}, {F::knob, 0.425f, 0.29f},
        {F::knob, 0.425f, 0.69f}, {F::knob, 0.505f, 0.29f}, {F::knob, 0.505f, 0.69f}, {F::knob, 0.585f, 0.29f}, {F::knob, 0.585f, 0.69f},
        {F::fader, 0.67f, 0.36f}, {F::fader, 0.717f, 0.55f}, {F::fader, 0.764f, 0.7f}, {F::fader, 0.811f, 0.46f}, {F::fader, 0.858f, 0.3f},
        {F::toggle, 0.921f}, {F::rocker, 0.968f}};
    static constexpr C prairieControls[] {
        {F::jack, 0.042f}, {F::toggle, 0.09f}, {F::knob, 0.157f, 0.3f}, {F::knob, 0.157f, 0.7f}, {F::knob, 0.24f, 0.3f},
        {F::knob, 0.24f, 0.7f}, {F::knob, 0.323f, 0.3f}, {F::knob, 0.323f, 0.7f}, {F::knob, 0.406f, 0.3f}, {F::knob, 0.406f, 0.7f},
        {F::knob, 0.489f, 0.3f}, {F::knob, 0.489f, 0.7f}, {F::knob, 0.572f, 0.3f}, {F::knob, 0.572f, 0.7f}, {F::toggle, 0.654f, 0.3f},
        {F::toggle, 0.654f, 0.7f}, {F::knob, 0.721f}, {F::knob, 0.805f}, {F::led, 0.88f}, {F::toggle, 0.932f},
        {F::rocker, 0.973f}};
    static constexpr C razorControls[] {
        {F::jack, 0.036f}, {F::knob, 0.093f, 0.28f}, {F::knob, 0.093f, 0.72f}, {F::knob, 0.158f, 0.28f}, {F::knob, 0.158f, 0.72f},
        {F::knob, 0.223f, 0.28f}, {F::knob, 0.223f, 0.72f}, {F::knob, 0.288f, 0.28f}, {F::knob, 0.288f, 0.72f}, {F::knob, 0.353f, 0.28f},
        {F::knob, 0.353f, 0.72f}, {F::knob, 0.418f, 0.28f}, {F::knob, 0.418f, 0.72f}, {F::knob, 0.483f, 0.28f}, {F::knob, 0.483f, 0.72f},
        {F::knob, 0.55f}, {F::knob, 0.62f}, {F::knob, 0.69f}, {F::knob, 0.76f}, {F::knob, 0.83f},
        {F::knob, 0.9f}, {F::rocker, 0.966f}};
    static constexpr C highControls[] {
        {F::rocker, 0.038f}, {F::rocker, 0.087f}, {F::knob, 0.16f, 0.28f}, {F::knob, 0.16f, 0.7f}, {F::knob, 0.235f, 0.28f},
        {F::knob, 0.235f, 0.7f}, {F::knob, 0.31f, 0.28f}, {F::knob, 0.31f, 0.7f}, {F::knob, 0.385f, 0.28f}, {F::knob, 0.385f, 0.7f},
        {F::knob, 0.46f, 0.28f}, {F::knob, 0.46f, 0.7f}, {F::knob, 0.535f, 0.28f}, {F::knob, 0.535f, 0.7f}, {F::knob, 0.61f},
        {F::knob, 0.686f}, {F::knob, 0.762f}, {F::knob, 0.838f}, {F::toggle, 0.91f}, {F::jack, 0.969f}};
    static constexpr C tectonicControls[] {
        {F::jack, 0.035f}, {F::knob, 0.106f}, {F::knob, 0.175f}, {F::knob, 0.244f}, {F::knob, 0.313f},
        {F::knob, 0.382f}, {F::knob, 0.451f}, {F::toggle, 0.512f}, {F::knob, 0.577f}, {F::knob, 0.646f},
        {F::knob, 0.715f}, {F::knob, 0.784f}, {F::knob, 0.853f}, {F::led, 0.909f}, {F::rocker, 0.964f}};
    static constexpr C cutlineControls[] {
        {F::jack, 0.061f}, {F::knob, 0.169f}, {F::knob, 0.269f}, {F::knob, 0.369f}, {F::knob, 0.469f},
        {F::knob, 0.569f}, {F::knob, 0.669f}, {F::knob, 0.769f}, {F::led, 0.865f}, {F::toggle, 0.945f}};
    static constexpr C turquoiseControls[] {
        {F::jack, 0.062f}, {F::toggle, 0.123f}, {F::knob, 0.2f}, {F::knob, 0.293f}, {F::knob, 0.386f},
        {F::knob, 0.479f}, {F::knob, 0.572f}, {F::knob, 0.665f}, {F::knob, 0.758f}, {F::knob, 0.851f},
        {F::led, 0.918f}, {F::toggle, 0.964f}};
    static constexpr C clearwaterControls[] {
        {F::jack, 0.04f}, {F::toggle, 0.112f}, {F::toggle, 0.151f}, {F::toggle, 0.19f}, {F::knob, 0.263f},
        {F::knob, 0.351f}, {F::knob, 0.439f}, {F::knob, 0.527f}, {F::knob, 0.615f}, {F::knob, 0.703f},
        {F::knob, 0.791f}, {F::toggle, 0.866f}, {F::led, 0.916f}, {F::toggle, 0.965f}};
    static constexpr C pineControls[] {
        {F::toggle, 0.048f}, {F::led, 0.12f}, {F::knob, 0.217f}, {F::knob, 0.31f}, {F::knob, 0.403f},
        {F::knob, 0.496f}, {F::knob, 0.589f}, {F::knob, 0.682f}, {F::knob, 0.775f}, {F::toggle, 0.866f},
        {F::jack, 0.946f}};
    static constexpr C blackControls[] {
        {F::jack, 0.052f}, {F::toggle, 0.116f}, {F::knob, 0.197f}, {F::knob, 0.283f}, {F::knob, 0.369f},
        {F::knob, 0.455f}, {F::knob, 0.541f}, {F::knob, 0.627f}, {F::knob, 0.713f}, {F::knob, 0.799f},
        {F::toggle, 0.873f}, {F::led, 0.924f}, {F::rocker, 0.967f}};
    static constexpr std::array<std::span<const Control>, models.size()> layouts {
        deluxe, bassman, chime, cascaded, rectifier, stack, revv, sheriff, rockerverb, jazzLarge, princeton, tweed,
        evh, ironcrest, astro, twin, harbor, spark, foundry, jazzMedium, amber, brass, acoustic, triple, ironBass,
        dsl, frontman, champion, night, pocket, pocket, jazzSmall, deluxe,
        crownControls, grindlineControls, notchControls, suedeControls,
        graniteControls, whitefireControls, fliptopControls, towerControls,
        silverControls, bellControls, honeybreakControls, jubileeControls,
        riverControls, ribbonControls, tweedControls, sterlingControls,
        walnutControls, twinControls, velvetControls, ironControls,
        copperfieldControls, clubControls, canyonControls, contourControls,
        prairieControls, razorControls, highControls, tectonicControls,
        cutlineControls, turquoiseControls, clearwaterControls, pineControls,
        blackControls
    };
    return layouts[model];
}

template <typename Project, typename Lift>
void paintControls(juce::Graphics& g, juce::Rectangle<float> panel, const Enclosure& enclosure,
                   const Project& project, const Lift& lift)
{
    const auto& model = *enclosure.model;
    const auto plate = controlPlate(model, enclosure.index);
    const auto width = panel.getWidth(), height = panel.getHeight();
    {
        constexpr auto inset = 0.f;
        const auto colour = plate;
        const auto path = polygon(std::array{lift(panel.getX(), panel.getY(), inset),
            lift(panel.getRight(), panel.getY(), inset), lift(panel.getRight(), panel.getBottom(), inset),
            lift(panel.getX(), panel.getBottom(), inset)}, project);
        const auto bounds = path.getBounds();
        g.setGradientFill({colour.brighter(.15f), bounds.getTopLeft(), colour.darker(.28f), bounds.getBottomRight(), false});
        g.fillPath(path);
    }
    const auto fittings = controlLayout(enclosure.index);
    const auto draw = [&](Control control) {
        const auto x = panel.getX() + control.x * width, y = panel.getY() + control.y * height;
        const auto size = std::min(height * .41f, width * .024f + .9f) * control.size;
        const auto paintShape = [&](float rise) {
            const auto a = lift(x, y, rise);
            return surfaceTransform(project, a, lift(x + 1, y, rise), lift(x, y + 1, rise));
        };
        const auto cap = juce::Rectangle<float>(size, size).withCentre({});
        const auto fitting = control.fitting;
        const auto cylindrical = fitting == Fitting::knob || fitting == Fitting::voice;
        const auto raised = cylindrical ? size * .32f : fitting == Fitting::toggle ? size * .14f : 0.f;
        if (raised > 0.f)
        {
            auto shadow = juce::Path();
            shadow.addEllipse(cap.expanded(size * .04f));
            g.setColour(juce::Colour(0xff101114));
            g.fillPath(shadow, paintShape(0.f));
            const auto delta = project(lift(x, y, raised)) - project(lift(x, y, 0.f));
            const auto side = juce::Point<float>(-delta.y, delta.x);
            juce::Path skirt;
            for (const auto sign : {-1.f, 1.f})
            {
                const auto a = project(lift(x + sign * size * .43f, y, 0.f));
                const auto b = project(lift(x + sign * size * .43f, y, raised));
                if (sign < 0.f) { skirt.startNewSubPath(a); skirt.lineTo(b); }
                else { skirt.lineTo(b); skirt.lineTo(a); }
            }
            if (std::abs(side.y) > std::abs(side.x))
            {
                const auto r = size * .43f;
                skirt.clear();
                skirt.startNewSubPath(project(lift(x, y - r, 0.f)));
                skirt.lineTo(project(lift(x, y - r, raised)));
                skirt.lineTo(project(lift(x, y + r, raised)));
                skirt.lineTo(project(lift(x, y + r, 0.f)));
            }
            skirt.closeSubPath();
            g.setColour(knobColour(model.knob).darker(.75f));
            g.fillPath(skirt);
        }
        const juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(paintShape(raised));
        if (fitting == Fitting::fader)
        {
            g.setColour(juce::Colour(0xff151516));
            g.fillRoundedRectangle(juce::Rectangle<float>(size * .20f, height * .64f)
                .withCentre({0.f, panel.getCentreY() - y}), .12f);
            g.setColour(juce::Colour(0xffbab6a9));
            g.fillRoundedRectangle(cap.withSizeKeepingCentre(size * .69f, size * .28f), .12f);
            return;
        }
        if (fitting == Fitting::tuner || fitting == Fitting::rocker)
        {
            g.setColour(juce::Colour(0xff111215));
            g.fillRoundedRectangle(cap, .22f);
            g.setColour(fitting == Fitting::rocker && (enclosure.index == 25 || enclosure.index == 28)
                ? juce::Colour(0xffa14b36) : juce::Colour(0xff3a3e3e));
            g.fillRoundedRectangle(cap.reduced(size * .14f), .14f);
            if (fitting == Fitting::tuner)
            {
                g.setColour(juce::Colour(0xff77a98c));
                for (int i = -2; i <= 2; ++i)
                    g.fillEllipse(cap.getCentreX() + i * size * .13f, -size * .09f, size * .08f, size * .08f);
            }
            return;
        }
        if (fitting == Fitting::jack || fitting == Fitting::xlr)
        {
            g.setColour(juce::Colour(0xffa5a6a1));
            g.fillEllipse(cap);
            g.setColour(juce::Colour(0xff131419));
            g.fillEllipse(cap.reduced(size * .16f));
            if (fitting == Fitting::xlr)
            {
                g.setColour(juce::Colour(0xff686a69));
                for (const auto pin : {juce::Point<float>{-.15f, -.10f}, {.15f, -.10f}, {0.f, .15f}})
                    g.fillEllipse(cap.withSizeKeepingCentre(size * .12f, size * .12f).withCentre(pin * size));
            }
            return;
        }
        if (fitting == Fitting::led)
        {
            g.setColour(juce::Colour(0xff672b22));
            g.fillEllipse(cap.reduced(size * .20f));
            g.setColour(juce::Colour(0xfff48652));
            g.fillEllipse(cap.reduced(size * .33f));
            return;
        }
        const auto tint = fitting == Fitting::toggle ? juce::Colour(0xffa5aaa4)
            : fitting == Fitting::voice && enclosure.index == 27 ? knobColour(Knob::cream) : knobColour(model.knob);
        g.setGradientFill({tint.brighter(.65f), cap.getTopLeft(), tint.darker(.49f), cap.getBottomRight(), false});
        g.fillEllipse(cap);
        g.setColour(tint.contrasting(.8f));
        g.drawLine(0, -size * .42f, size * .12f, -size * .15f, size * .095f);
    };
    for (const auto fitting : fittings)
        draw(fitting);
}
template <typename Project>
void paintSingleEnclosure(juce::Graphics& g, const Enclosure& enclosure, const Project& project, float yaw, bool detailed)
{
    paintShell(g, enclosure, project, yaw);
    const auto& shape = enclosure.cabinet.enclosure;
    const auto w = shape.widthCm * .5f, h = shape.heightCm * .5f;
    const auto* model = enclosure.model;
    const auto front = [h, model](float x, float y, float rise) {
        const auto tilt = model != nullptr ? std::tan(juce::degreesToRadians(model->baffleTilt)) : 0.f;
        return Vertex{x, y, (y - h) * tilt + rise - .4f};
    };
    auto frame = juce::Rectangle<float>(-w, -h, 2 * w, 2 * h).reduced(enclosure.inset);
    auto grille = frame;
    juce::Rectangle<float> panel;
    constexpr auto seam = .38f;
    if (model != nullptr && model->panel != Panel::recessedTop)
    {
        panel = model->panel == Panel::bottom ? grille.removeFromBottom(model->faceHeight)
                                             : grille.removeFromTop(model->faceHeight);
        if (model->panel == Panel::bottom) grille.removeFromBottom(seam);
        else grille.removeFromTop(seam);
        if (model->panel == Panel::offsetTop)
            panel = panel.withWidth(panel.getWidth() * .81f);
    }
    const auto drawFace = [&](juce::Rectangle<float> rect, float depth) {
        return polygon(std::array{front(rect.getX(), rect.getY(), depth), front(rect.getRight(), rect.getY(), depth),
            front(rect.getRight(), rect.getBottom(), depth), front(rect.getX(), rect.getBottom(), depth)}, project);
    };
    const auto inner = drawFace(frame.expanded(.25f), 0.f);
    g.setColour(juce::Colour(0xff131315));
    g.fillPath(inner);
    // The tilted baffle is recessed inside the shell. The rim closes the reveal at every viewing angle.
    const auto trim = drawFace(grille, .18f);
    g.setColour(enclosure.trim.withMultipliedBrightness(.85f));
    g.fillPath(trim);
    grille = grille.reduced(.23f);
    const auto fabric = drawFace(grille, .2f);
    const auto bounds = fabric.getBounds();
    g.setColour(enclosure.cloth.darker(.85f));
    g.fillPath(fabric);
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(fabric);
        for (int i = 0; i < shape.speakers; ++i)
        {
            const auto centre = enclosure.cabinet.speaker(i) * 30.f;
            const auto lift = [&](float x, float y) {
                return front(centre.x + x, centre.y + y, -1.25f);
            };
            const auto transform = surfaceTransform(project, lift(0.f, 0.f), lift(30.f, 0.f), lift(0.f, 30.f));
            const juce::Graphics::ScopedSaveState speakerState(g);
            g.addTransform(transform);
            drawCabinetCone(g, {}, enclosure.cabinet.speakerRadius());
        }
        if (enclosure.index == 22 && model != nullptr)
        {
            const juce::Point<float> tweeter{grille.getX() + grille.getWidth() * .72f, grille.getY() + grille.getHeight() * .25f};
            const auto lift = [&](float x, float y) { return front(tweeter.x + x, tweeter.y + y, -1.25f); };
            const juce::Graphics::ScopedSaveState speakerState(g);
            g.addTransform(surfaceTransform(project, lift(0, 0), lift(30, 0), lift(0, 30)));
            drawCabinetCone(g, {}, 1.27f / 30.f);
        }
        if (model != nullptr && (enclosure.index == 16 || enclosure.index == 24))
        {
            // The bass combos have a lower port, visible through their perforated grille.
            const auto port = grille.withHeight(grille.getHeight() * .065f)
                .withY(grille.getBottom() - 1.4f - grille.getHeight() * .065f)
                .reduced(grille.getWidth() * .10f, 0.f);
            g.setColour(juce::Colour(0xff101010));
            g.fillPath(drawFace(port, -.8f));
        }
        // The entire grille is in front of the driver. Light through the weave can reveal its outline.
        const auto opacity = enclosure.grilleOpen ? .83f : model != nullptr && model->grille == Grille::wheat ? .96f : .91f;
        g.setGradientFill({enclosure.cloth.brighter(.20f).withAlpha(opacity), bounds.getTopLeft(),
            enclosure.cloth.darker(.19f).withAlpha(opacity), bounds.getBottomLeft(), false});
        g.fillPath(fabric);
        if (detailed)
        {
            const auto material = model != nullptr ? model->grille : Grille::woven;
            const auto mesh = material == Grille::mesh || material == Grille::steel;
            const auto diamond = material == Grille::diamond || material == Grille::oxblood || material == Grille::steel;
            const auto pitch = material == Grille::wood ? .62f : mesh ? .72f : material == Grille::silver ? .75f : .44f;
            const auto at = [&](float x, float y) { return project(front(x, y, .21f)); };
            const auto lines = [&](float weight, float opacity, bool vertical) {
                juce::Path threads;
                const auto skew = diamond ? (vertical ? grille.getHeight() : grille.getWidth()) * .46f : 0.f;
                const auto low = vertical ? grille.getX() - skew : grille.getY();
                const auto high = vertical ? grille.getRight() : grille.getBottom() + skew;
                for (auto a = low + pitch * .6f; a < high; a += pitch)
                {
                    if (vertical)
                    {
                        threads.startNewSubPath(at(a, grille.getY()));
                        threads.lineTo(at(a + skew, grille.getBottom()));
                    }
                    else
                    {
                        threads.startNewSubPath(at(grille.getX(), a));
                        threads.lineTo(at(grille.getRight(), a - skew));
                    }
                }
                g.setColour((vertical ? enclosure.cloth.brighter(.78f) : juce::Colours::black).withAlpha(opacity));
                g.strokePath(threads, juce::PathStrokeType(weight));
            };
            // Fade subpixel threads as they become too fine for the current camera.
            const auto centre = grille.getCentre();
            const auto pixelPitchX = at(centre.x, centre.y).getDistanceFrom(at(centre.x + pitch, centre.y));
            const auto pixelPitchY = at(centre.x, centre.y).getDistanceFrom(at(centre.x, centre.y + pitch));
            const auto visibility = [](float pixels) { return juce::jlimit(0.f, 1.f, (pixels - 1.f) * 1.6f); };
            const auto raster = std::min(pixelPitchX, pixelPitchY);
            if (mesh && enclosure.grilleOpen && raster > 1.8f)
            {
                juce::Path holes;
                auto stagger = false;
                for (auto y = grille.getY() + pitch * .55f; y < grille.getBottom(); y += pitch)
                {
                    for (auto x = grille.getX() + pitch * (stagger ? .85f : .35f); x < grille.getRight(); x += pitch)
                        holes.addEllipse(juce::Rectangle<float>(pixelPitchX * .43f, pixelPitchY * .37f).withCentre(at(x, y)));
                    stagger = !stagger;
                }
                g.setColour(juce::Colours::black.withAlpha(.49f));
                g.fillPath(holes);
            }
            else
            {
                lines(mesh ? .41f : .48f, (mesh ? .21f : .32f) * visibility(pixelPitchY), false);
                if (material != Grille::wood)
                    lines(mesh ? .36f : .40f, (mesh ? .22f : .38f) * visibility(pixelPitchX), true);
            }
        }
    }
    if (model != nullptr)
    {
        if (!panel.isEmpty())
            paintControls(g, panel, enclosure, project, front);
        if (model->panel == Panel::recessedTop)
        {
            const auto d = shape.depthCm;
            const auto nearEdge = -d * (enclosure.index == 20 ? .37f : .94f);
            const auto farEdge = nearEdge + std::min(model->faceHeight + .8f, d * .28f);
            const auto top = [h](float x, float z, float rise) { return Vertex{x, -h - rise, z}; };
            paintControls(g, {-w + 1.8f, nearEdge, 2.f * w - 3.6f, farEdge - nearEdge}, enclosure, project, top);
        }
        if (enclosure.index == 23)
        {
            // Polished vent cheeks on either side of the perforated front.
            const auto cheek = [&](float sign) {
                const auto x = sign * (w - enclosure.inset - .5f);
                const auto y = grille.getY() + .65f, bottom = grille.getBottom() - .45f;
                const auto shape = polygon(std::array{front(x, y, .28f), front(sign * w * .46f, y, .28f),
                    front(sign * w * .65f, bottom, .28f), front(x, bottom, .28f)}, project);
                const juce::Graphics::ScopedSaveState saved(g);
                g.reduceClipRegion(shape);
                g.setGradientFill({juce::Colour(0xffb6b5a5), shape.getBounds().getTopLeft(),
                    juce::Colour(0xff5c5d57), shape.getBounds().getBottomLeft(), false});
                g.fillPath(shape);
                g.setColour(juce::Colour(0xff252525));
                for (int i = 1; i <= 5; ++i)
                {
                    const auto ySlot = y + (bottom - y) * i / 6.f;
                    g.drawLine({project(front(x - sign * .55f, ySlot, .3f)),
                        project(front(sign * w * (.47f + i * .035f), ySlot, .3f))}, 1.3f);
                }
            };
            cheek(-1.f);
            cheek(1.f);
        }
        if (enclosure.index == 9 || enclosure.index == 19 || enclosure.index == 31)
        {
            // The Jazz cabinets use metal rails and riveted black corner mouldings.
            g.setColour(juce::Colour(0xffb3b0a3));
            for (const auto y : {grille.getY(), grille.getBottom()})
                g.drawLine({project(front(grille.getX(), y, .25f)), project(front(grille.getRight(), y, .25f))}, 1.25f);
            for (const auto x : {-w + enclosure.inset * .62f, w - enclosure.inset * .62f})
                for (const auto y : {-h + 3.f, -.25f * h, .36f * h, h - 3.f})
                {
                    const auto position = project({x, y, .02f});
                    g.setColour(juce::Colour(0xff17191a));
                    g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(position));
                    g.setColour(juce::Colour(0xff9a9685));
                    g.fillEllipse(juce::Rectangle<float>(1.3f, 1.3f).withCentre(position.translated(-.25f, -.25f)));
                }
        }
    }
}

template <typename Project>
void paintEnclosure(juce::Graphics& g, const Enclosure& enclosure, const Project& project, float yaw, bool detailed)
{
    const auto* model = enclosure.model;
    if (model == nullptr || model->raisedHeadHeight <= 0.f)
    {
        paintSingleEnclosure(g, enclosure, project, yaw, detailed);
        return;
    }

    // The flip-top bass head sits above the speaker box in its playing position.
    auto speaker = enclosure;
    speaker.model = nullptr;
    speaker.cabinet.controlsCm = 0.f;
    speaker.cabinet.enclosure.heightCm -= model->raisedHeadHeight;
    paintSingleEnclosure(g, speaker, [&](Vertex v) {
        v.y += model->raisedHeadHeight * .5f;
        return project(v);
    }, yaw, detailed);

    auto chassis = *model;
    chassis.grille = Grille::mesh;
    chassis.panel = Panel::bottom;
    auto head = enclosure;
    head.model = &chassis;
    const auto width = model->width * .80f, depth = model->depth * .84f;
    const auto height = model->raisedHeadHeight - .8f;
    head.cabinet.enclosure = {0, width, height, depth, 0.f, 0};
    head.shell = juce::Colour(0xff434547);
    head.cloth = juce::Colour(0xff484b4c);
    head.grilleOpen = true;
    paintSingleEnclosure(g, head, [&](Vertex v) {
        v.y -= (speaker.cabinet.enclosure.heightCm + .8f) * .5f;
        v.z -= (model->depth - depth) * .48f;
        return project(v);
    }, yaw, detailed);
}

inline void paintPreview(juce::Graphics& g, juce::Rectangle<float> area, const Enclosure& enclosure, bool detailed)
{
    if (area.isEmpty()) return;
    const auto& shape = enclosure.cabinet.enclosure;
    const auto halfWidth = shape.widthCm * .5f, halfHeight = shape.heightCm * .5f;
    constexpr auto yaw = .26f;
    const auto unit = [](Vertex point) {
        const auto length = 1.f / (1.f - point.z / 210.f);
        return juce::Point<float>{point.x * .965f + point.z * .257f,
            point.y - point.x * .067f + point.z * .32f} * length;
    };
    const auto corners = std::array{Vertex{-halfWidth, -halfHeight, 0}, Vertex{halfWidth, halfHeight, 0},
        Vertex{halfWidth, -halfHeight, 0}, Vertex{-halfWidth, halfHeight, 0},
        Vertex{-halfWidth, -halfHeight, -shape.depthCm}, Vertex{halfWidth, halfHeight, -shape.depthCm},
        Vertex{-halfWidth, halfHeight, -shape.depthCm}, Vertex{halfWidth, -halfHeight, -shape.depthCm}};
    const auto extent = polygon(corners, unit).getBounds();
    const auto fitted = fit(area, extent.getWidth(), extent.getHeight());
    const auto scale = fitted.getWidth() / extent.getWidth();
    const auto project = [&](Vertex v) { return fitted.getCentre() + (unit(v) - extent.getCentre()) * scale; };
    paintEnclosure(g, enclosure, project, yaw, detailed);
}

inline void paintCabinet(juce::Graphics& g, juce::Rectangle<float> area, const Cabinet& cabinet)
{
    paintPreview(g, area, speakerEnclosure(cabinet), false);
}
}
