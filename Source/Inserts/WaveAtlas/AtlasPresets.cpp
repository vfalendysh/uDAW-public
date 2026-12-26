#include "WaveAtlas.h"

namespace studio::atlas
{
namespace
{
struct Osc
{
    float table, position, pitch, cents, volume, path;
};
struct Tone
{
    float type, hz, resonance, pan, level = 100;
};
struct Mod
{
    float from = 0, to = 0, amount = 0;
};

Preset make(const char* name, size_t group, std::array<float, 8> envelopeAndFx,
            Osc a, Osc b, Osc c, Osc d, Tone left, Tone right,
            Mod first, Mod second, Mod third = {6, 5, 15}, Mod fourth = {7, 0, 25},
            std::array<float, 6> rhythm = {0, 1, 1, 65, 1, 28})
{
    Preset result {name, group, {}};
    auto out = std::copy(envelopeAndFx.begin(), envelopeAndFx.end(), result.sound.begin());
    for (const auto& o : {a, b, c, d})
        for (const float value : {o.table, o.position, o.pitch, o.cents, o.volume, o.path}) *out++ = value;
    for (const auto& f : {left, right})
        for (const float value : {f.type, f.hz, f.resonance, f.pan, f.level}) *out++ = value;
    for (const auto& row : {first, second, third, fourth})
        for (const float value : {row.from, row.to, row.amount}) *out++ = value;
    std::copy(rhythm.begin(), rhythm.end(), out);
    return result;
}
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> sounds {
        make("Porcelain Keys", 0, {5, 620, 45, 340, .62f, 12, 0, -6},
             {0, 34, 0, -4, 74, 0}, {1, 20, 0, 5, 57, 1}, {2, 40, 12, 0, 26, 2}, {0, 0, -12, 0, 28, 3},
             {0, 2300, 20, -33}, {0, 4200, 30, 33}, {3, 6, 40}, {1, 3, 18}),
        make("Bell Garden", 0, {2, 970, 14, 1250, .25f, 0, 16, -6},
             {2, 85, 0, 0, 82, 0}, {2, 35, 12, -5, 56, 1}, {0, 0, 0, 4, 21, 2}, {3, 8, 19, 7, 12, 1},
             {0, 6500, 5, -24}, {1, 3500, 54, 48}, {4, 7, 44}, {1, 2, 10}),
        make("Warm Tines", 0, {9, 530, 32, 220, 4.3f, 22, 4, -8},
             {0, 7, 0, 0, 91, 0}, {1, 10, 12, -7, 35, 1}, {2, 14, 0, 6, 33, 2}, {0, 0, -12, 0, 24, 3},
             {0, 1600, 14, -44}, {0, 3700, 20, 45}, {3, 6, 30}, {1, 8, 8}),
        make("Slow Horizon", 1, {1120, 1800, 88, 2500, .12f, 0, 23, -8},
             {3, 48, 0, -9, 70, 0}, {1, 52, 0, 8, 61, 1}, {2, 17, 12, 4, 29, 2}, {0, 25, -12, -2, 43, 2},
             {0, 1200, 50, -75}, {0, 2600, 36, 71}, {1, 0, 36}, {2, 7, 30}, {6, 6, 50}, {3, 9, 10}),
        make("Quiet Choir", 1, {520, 2100, 71, 1350, .28f, 5, 17, -7},
             {3, 14, 0, 4, 67, 1}, {3, 50, 0, -5, 71, 0}, {3, 72, 7, 6, 29, 2}, {0, 15, -12, 0, 32, 3},
             {0, 2100, 51, -48}, {1, 1300, 38, 48}, {1, 1, 29}, {2, 2, -24}),
        make("Ice Current", 1, {180, 1900, 72, 1880, .43f, 8, 32, -7},
             {2, 73, 12, -6, 44, 0}, {1, 72, 0, 9, 74, 1}, {0, 82, 0, -8, 70, 0}, {3, 40, 19, 7, 24, 2},
             {2, 450, 22, 62}, {0, 4600, 40, -68}, {1, 6, 35}, {2, 9, 24}),
        make("Underpass", 2, {4, 305, 64, 95, 1.7f, 35, 0, -8},
             {0, 88, -12, 0, 83, 0}, {0, 0, -12, 0, 52, 3}, {1, 66, 0, -3, 33, 1}, {3, 4, 0, 6, 15, 1},
             {0, 420, 57, 0}, {0, 880, 35, 0}, {3, 6, 71}, {4, 7, 29}),
        make("Muted Wire", 2, {2, 190, 20, 80, 2, 24, 0, -6},
             {1, 48, -12, -4, 84, 0}, {0, 58, -12, 5, 63, 1}, {2, 33, 0, 0, 26, 2}, {0, 0, -12, 0, 20, 3},
             {0, 300, 66, -12}, {0, 650, 37, 12}, {3, 6, 95}, {3, 7, 73}),
        make("Singing Circuit", 3, {19, 290, 89, 178, 5.5f, 23, 18, -9},
             {0, 83, 0, -8, 67, 0}, {0, 64, 0, 8, 67, 1}, {2, 34, 12, 0, 25, 0}, {3, 30, 0, 0, 26, 1},
             {0, 2900, 46, -38}, {0, 2100, 35, 38}, {1, 5, 6}, {3, 7, 25}, {6, 6, 45}),
        make("Brass Lantern", 3, {45, 350, 80, 230, 4, 17, 7, -7},
             {0, 84, 0, -7, 75, 0}, {1, 46, 0, 6, 65, 1}, {3, 22, 12, 0, 28, 2}, {1, 63, -12, 0, 23, 2},
             {0, 1750, 34, -32}, {0, 1050, 40, 32}, {3, 7, 53}, {4, 6, 30}),
        make("Rising Steps", 4, {3, 210, 32, 95, .75f, 16, 25, -6},
             {0, 69, 0, -5, 86, 0}, {2, 56, 0, 4, 45, 1}, {3, 30, 12, 0, 40, 2}, {0, 9, -12, 0, 23, 3},
             {0, 1200, 65, -50}, {0, 2300, 28, 50}, {2, 6, 41}, {1, 0, 25}, {3, 7, 40}, {6, 9, 36},
             {1, 3, 2, 55, 1, 32}),
        make("Turning Glass", 4, {12, 480, 49, 375, .37f, 4, 33, -8},
             {2, 58, 0, 0, 68, 0}, {3, 38, 12, -8, 46, 1}, {0, 43, 0, 6, 41, 2}, {2, 24, -12, 0, 30, 3},
             {0, 3200, 46, -67}, {1, 1700, 73, 67}, {1, 0, 28}, {2, 7, 23}, {5, 6, 18}, {6, 9, -45},
             {3, 1, 2, 74, 0, 28}),
        make("Falling Triplets", 4, {6, 170, 35, 120, .22f, 19, 16, -6},
             {1, 14, 0, 0, 74, 0}, {0, 78, -12, 0, 57, 0}, {2, 48, 12, 0, 33, 1}, {3, 12, 0, 3, 36, 1},
             {0, 1400, 48, -26}, {2, 600, 39, 26}, {1, 0, 20}, {3, 6, 38}, {6, 7, 44}, {4, 8, 10},
             {2, 2, 2, 54, 2, 20})
    };
    return sounds;
}
}

namespace studio
{
WaveAtlas::Patch WaveAtlas::factoryPatch(size_t index) const
{
    auto patch = atlas::presets().at(index).sound;
    for (size_t i = 0; i < patch.size(); ++i) patch[i] = control(i).convertTo0to1(patch[i]);
    return patch;
}

namespace { constexpr int patchMagic = 0x54415755; } // UWAT

std::optional<WaveAtlas::Patch> WaveAtlas::readPatch(const juce::File& file)
{
    if (!file.hasFileExtension(extension)) return {};
    auto stream = file.createInputStream();
    if (!stream || stream->getTotalLength() != 8 + atlas::total * sizeof(float) ||
        stream->readInt() != patchMagic || stream->readInt() != 1) return {};
    Patch result;
    for (auto& value : result)
    {
        value = stream->readFloat();
        if (!std::isfinite(value) || value < 0 || value > 1) return {};
    }
    return result;
}

juce::String WaveAtlas::savePatch(const juce::File& file, const Patch& values)
{
    if (!file.hasFileExtension(extension)) return "Use the .udawwaveatlas extension for Wave Atlas patches.";
    juce::MemoryOutputStream stream;
    stream.writeInt(patchMagic);
    stream.writeInt(1);
    for (const float value : values)
    {
        if (!std::isfinite(value) || value < 0 || value > 1) return "Invalid Wave Atlas patch.";
        stream.writeFloat(value);
    }
    juce::TemporaryFile pending(file);
    if (!pending.getFile().replaceWithData(stream.getData(), stream.getDataSize()) ||
        !pending.overwriteTargetFileWithTemporary()) return "Could not save the patch.";
    return {};
}
}
