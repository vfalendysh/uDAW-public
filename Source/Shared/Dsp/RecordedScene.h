#pragma once

#include "FieldRecording.h"
#include <algorithm>
#include <array>
#include <span>

namespace studio::fieldRecording
{
struct Clip
{
    const char* data = nullptr;
    int size = 0;
    int frames() const noexcept
    {
        if (size < 4) return 0;
        const auto stored = juce::ByteOrder::littleEndianInt(data);
        const auto capacity = static_cast<uint32_t>((size - 4) / 512 * 505);
        return static_cast<int>(std::min(stored, capacity));
    }
};

// An IMA WAV block has an independent predictor per channel. Seeking to a
// new event decodes at most one block, with no heap allocation or file access.
class ClipReader
{
public:
    using Stereo = std::array<float, 2>;

    Stereo read(Clip clip, double position, bool loop) noexcept
    {
        const auto frame = static_cast<int>(position);
        if (frame < 0 || frame >= clip.frames()) return {};
        if (clip.data != source)
        {
            source = clip.data;
            blocks = {-1, -1};
        }
        const auto next = frame + 1 < clip.frames() ? frame + 1 : loop ? 0 : frame;
        const auto first = at(frame), second = at(next);
        const auto fraction = static_cast<float>(position - frame);
        return {std::lerp(first[0], second[0], fraction), std::lerp(first[1], second[1], fraction)};
    }

private:
    static constexpr int blockBytes = 512, framesPerBlock = 505;
    static constexpr std::array steps {
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,
        130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,
        1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,
        6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,
        29794,32767
    };
    static constexpr std::array changes {-1,-1,-1,-1,2,4,6,8};
    using Block = std::array<std::array<int16_t, 2>, framesPerBlock>;

    Stereo at(int frame) noexcept
    {
        const auto number = frame / framesPerBlock;
        const auto slot = static_cast<size_t>(number & 1);
        auto& block = cache[slot];
        if (blocks[slot] != number)
        {
            const auto* data = reinterpret_cast<const uint8_t*>(source + 4 + number * blockBytes);
            for (int channel = 0; channel < 2; ++channel)
            {
                const auto* header = data + channel * 4;
                int value = std::bit_cast<int16_t>(juce::ByteOrder::littleEndianShort(header));
                int index = std::min(88, static_cast<int>(header[2]));
                block[0][channel] = static_cast<int16_t>(value);
                int sample = 1;
                for (int offset = 8 + channel * 4; offset < blockBytes; offset += 8)
                    for (int byte = 0; byte < 4; ++byte)
                        for (int shift : {0, 4})
                        {
                            const auto code = (data[offset + byte] >> shift) & 15;
                            const auto step = steps[static_cast<size_t>(index)];
                            const auto magnitude = ((2 * (code & 7) + 1) * step) >> 3;
                            value = std::clamp(value + ((code & 8) ? -magnitude : magnitude), -32768, 32767);
                            index = std::clamp(index + changes[static_cast<size_t>(code & 7)], 0, 88);
                            block[sample++][channel] = static_cast<int16_t>(value);
                        }
            }
            blocks[slot] = number;
        }
        const auto& sample = block[frame % framesPerBlock];
        return {sample[0] * (1.f / 32768.f), sample[1] * (1.f / 32768.f)};
    }

    const char* source = nullptr;
    std::array<int, 2> blocks {-1, -1};
    std::array<Block, 2> cache {};
};

struct Layer
{
    std::span<const Clip> clips;
    double period = 30.0, delay = 0.0;
    uint32_t start = 0, stride = 1;
    float pan = 0.f;
    bool bed = true;
};

struct Scene
{
    uint32_t seed = 0;
    std::array<Layer, 4> layers {};
};

class Arrangement
{
public:
    using Stereo = ClipReader::Stereo;
    using Mix = std::array<float, 4>;

    Stereo tick(const Scene* scene, const Mix& gains, double time, float gain) noexcept
    {
        Stereo result {};
        if (!scene || gain <= 0.f || !std::isfinite(time) || time < 0.0) return result;
        constexpr double overlap = 3.5;
        for (size_t index = 0; index < scene->layers.size(); ++index)
        {
            const auto& layer = scene->layers[index];
            const auto level = gains[index] * gain;
            const auto clock = time - layer.delay;
            if (layer.clips.empty() || level <= 0.f || clock < 0.0) continue;
            const auto step = static_cast<uint32_t>(clock / layer.period);
            const auto elapsed = clock - step * layer.period;
            if (layer.bed)
            {
                const auto blend = static_cast<float>(std::clamp(elapsed / overlap, 0.0, 1.0));
                const auto fade = blend * blend * (3.f - 2.f * blend);
                add(result, layer, scene->seed, index, step, elapsed, level * (step == 0 ? 1.f : fade));
                if (step > 0 && fade < 1.f)
                    add(result, layer, scene->seed, index, step - 1, elapsed + layer.period, level * (1.f - fade));
            }
            else
            {
                const auto variation = noise(scene->seed + step * 257u + static_cast<uint32_t>(index) * 8191u);
                const auto offset = step == 0 ? 0.0 : 0.18 * layer.period * variation;
                if (elapsed >= offset)
                    add(result, layer, scene->seed, index, step, elapsed - offset, level);
            }
        }
        return result;
    }

private:
    static float noise(uint32_t seed) noexcept
    {
        seed ^= seed >> 16;
        seed *= 0x7feb352du;
        seed ^= seed >> 15;
        seed *= 0x846ca68bu;
        return static_cast<float>((seed ^ (seed >> 16)) >> 8) * (1.f / 16777216.f);
    }

    void add(Stereo& output, const Layer& layer, uint32_t seed, size_t index, uint32_t step,
             double age, float gain) noexcept
    {
        const auto item = (layer.start + step * layer.stride) % layer.clips.size();
        const auto clip = layer.clips[item];
        const auto frames = clip.frames();
        if (frames == 0) return;
        const auto variation = noise(seed + step * 877u + static_cast<uint32_t>(index) * 191u);
        // Start each bed further into its take and vary its level slightly.
        double position = age * rate;
        if (layer.bed)
            position = std::fmod(position + .37 * variation * frames, frames);
        else if (position >= frames) return;

        const auto stereo = readers[index][step & 1u].read(clip, position, layer.bed);
        const auto pan = std::clamp(layer.pan + .22f * (variation - .5f), -1.f, 1.f);
        const auto trim = gain * (.85f + .28f * variation);
        output[0] += trim * stereo[0] * (1.f - .5f * std::max(0.f, pan));
        output[1] += trim * stereo[1] * (1.f + .5f * std::min(0.f, pan));
    }

    std::array<std::array<ClipReader, 2>, 4> readers;
};

inline double sceneTime(const juce::AudioPlayHead::PositionInfo* position, double fallback) noexcept
{
    if (position)
        if (const auto seconds = position->getTimeInSeconds(); seconds && std::isfinite(*seconds))
            return std::clamp(*seconds, 0.0, 172800.0);
    return std::clamp(fallback, 0.0, 172800.0);
}
}
