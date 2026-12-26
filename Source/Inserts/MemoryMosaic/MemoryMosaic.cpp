#include "MemoryMosaic.h"

namespace studio
{
namespace
{
constexpr float captureSeconds = .168f;
constexpr float silence = .00045f;

float follower(float& history, float sample, float coefficient)
{
    return history += coefficient * (sample - history);
}

float protectWet(float sample)
{
    const float magnitude = std::abs(sample);
    if (magnitude <= 1.5f) return sample;
    const auto excess = magnitude - 1.5f;
    return std::copysign(1.5f + excess / (1.f + .4f * excess), sample);
}

std::uint64_t pack(MemoryMosaic::Descriptor descriptor, std::uint32_t generation)
{
    const auto byte = [](float value) {
        return static_cast<std::uint64_t>(juce::roundToInt(255.f * std::clamp(value, 0.f, 1.f)));
    };
    return (static_cast<std::uint64_t>(generation) << 32) | (byte(descriptor.level) << 24)
        | (byte(descriptor.weight) << 16) | (byte(descriptor.attack) << 8) | byte(descriptor.brightness);
}

MemoryMosaic::VisualTile unpack(std::uint64_t value)
{
    const auto read = [value](int offset) { return static_cast<float>((value >> offset) & 255u) / 255.f; };
    return {{read(0), read(8), read(16), read(24)}, static_cast<std::uint32_t>(value >> 32)};
}
}

MemoryMosaic::MemoryMosaic()
{
    amount("similarity", "Similarity", 0, 100, 1, 72, "%");
    amount("variety", "Variety", 0, 100, 1, 31, "%");
    amount("memory", "Memory", .5f, 16, .1f, 8, "s", .72f);
    amount("length", "Tile length", 36, 160, 1, 121, "ms");
    amount("density", "Density", 6, 32, 1, 14, "Hz");
    amount("spread", "Spread", 0, 100, 1, 58, "%");
    amount("air", "Air", 0, 100, 1, 68, "%");
    amount("afterimage", "Afterimage", 0, 100, 1, 48, "%");
    amount("mix", "Mix", 0, 100, 1, 100, "%");
    amount("output-gain", "Output gain", -18, 12, .1f, 0, "dB");
}

juce::RangedAudioParameter& MemoryMosaic::control(std::size_t id) const
{
    return static_cast<juce::RangedAudioParameter&>(*getParameters()[static_cast<int>(id)]);
}

MemoryMosaic::Sound MemoryMosaic::normalized(Sound values) const
{
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = control(i).convertTo0to1(values[i]);
    return values;
}

void MemoryMosaic::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.memory-mosaic", "Memory Mosaic", 673);
    info.category = "Delay";
}

void MemoryMosaic::prepareToPlay(double sampleRate, int)
{
    rate = static_cast<float>(sampleRate);
    tileFrames = std::max(4, juce::roundToInt(captureSeconds * rate));
    analysisFrames = std::max(4, juce::roundToInt(.047f * rate));
    corpus.setSize(2, tileFrames * static_cast<int>(tileCount));
    lowPole = pole(rate, 310.f);
    upperPole = pole(rate, 2380.f);
    for (std::size_t i = 0; i < window.size(); ++i)
        window[i] = .5f - .5f * std::cos(juce::MathConstants<float>::twoPi *
            static_cast<float>(i) / static_cast<float>(window.size() - 1));
    reset();
}

void MemoryMosaic::reset()
{
    tiles = {};
    voices = {};
    low = upper = wetFilter = {};
    analysis = captureAnalysis = {};
    target = {};
    frame = lastSound = lastMatchTime = 0;
    generation = matchedGeneration = 0;
    recording = lastTile = -1;
    recordFrame = nextTile = nextMatch = 0;
    seed = 0xb7462adeu;
    confidence = 0.f;
    fresh = true;
    heard = bypassed = false;
    for (auto& amount : controls) amount.reset(rate, .025);
    wetPole.reset(rate, .025);
    for (auto& tile : visibleTiles) tile.store(0u, std::memory_order_relaxed);
    publish(0.f);
}

void MemoryMosaic::configure(const Sound& sound)
{
    auto settings = sound;
    for (const auto id : {similarity, variety, spread, air, afterimage, mix}) settings[id] *= .01f;
    settings[memory] *= rate;
    settings[length] *= .001f * rate;
    settings[output] = juce::Decibels::decibelsToGain(settings[output]);
    const auto tone = pole(rate, std::lerp(950.f, 15800.f, settings[air] * settings[air]));
    if (fresh) wetPole.setCurrentAndTargetValue(tone);
    else wetPole.setTargetValue(tone);
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        if (fresh) controls[i].setCurrentAndTargetValue(settings[i]);
        else controls[i].setTargetValue(settings[i]);
    }
    fresh = false;
}

MemoryMosaic::Features MemoryMosaic::features(Stereo samples)
{
    Features result {};
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const auto bottom = follower(low[i], samples[i], lowPole);
        const auto top = follower(upper[i], samples[i], upperPole);
        const auto mid = top - bottom, high = samples[i] - top;
        result.bass += .5f * bottom * bottom;
        result.mid += .5f * mid * mid;
        result.edge += .5f * high * high;
        result.power += .5f * samples[i] * samples[i];
    }
    return result;
}

void MemoryMosaic::Accumulator::add(Features value)
{
    bass += value.bass;
    mid += value.mid;
    edge += value.edge;
    power += value.power;
    peak = std::max(peak, value.power);
    lift += std::max(0.f, value.power - previous);
    previous = value.power;
    ++count;
}

MemoryMosaic::Descriptor MemoryMosaic::Accumulator::finish() const
{
    const float energy = bass + mid + edge + 1.e-12f;
    const float rms = std::sqrt(power / std::max(1, count));
    const float crest = std::sqrt(peak / std::max(1.e-12f, power / std::max(1, count)));
    const float level = juce::Decibels::gainToDecibels(rms, -70.f);
    return {
        std::sqrt((edge + .43f * mid) / energy),
        std::clamp(.17f * std::max(0.f, crest - 1.f) + 4.f * lift / (power + 1.e-12f), 0.f, 1.f),
        std::sqrt(bass / energy),
        std::clamp((level + 70.f) / 58.f, 0.f, 1.f)
    };
}

void MemoryMosaic::capture(Stereo sample, Features value, bool audible)
{
    if (recording < 0)
    {
        if (!audible) return;
        const auto capacity = static_cast<int>(tiles.size());
        for (int i = 0; i < capacity; ++i)
        {
            const auto index = (nextTile + i) % capacity;
            if (tiles[static_cast<std::size_t>(index)].readers > 0) continue;
            recording = index;
            nextTile = (index + 1) % capacity;
            tiles[static_cast<std::size_t>(index)] = {};
            visibleTiles[static_cast<std::size_t>(index)].store(0u, std::memory_order_relaxed);
            break;
        }
        if (recording < 0) return;
    }
    const auto offset = recording * tileFrames + recordFrame;
    for (std::size_t i = 0; i < sample.size(); ++i)
        corpus.setSample(static_cast<int>(i), offset, sample[i]);
    captureAnalysis.add(value);
    if (++recordFrame < tileFrames) return;

    auto& tile = tiles[static_cast<std::size_t>(recording)];
    if (captureAnalysis.power > captureAnalysis.count * silence * silence)
    {
        tile.descriptor = captureAnalysis.finish();
        tile.capturedAt = frame;
        tile.generation = ++generation;
        visibleTiles[static_cast<std::size_t>(recording)].store(pack(tile.descriptor, tile.generation),
                                                               std::memory_order_relaxed);
    }
    recording = -1;
    recordFrame = 0;
    captureAnalysis = {};
}

float MemoryMosaic::random()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed >> 8) * (1.f / 16777216.f);
}

void MemoryMosaic::choose(const Sound& v)
{
    const float diversity = v[variety];
    const float preferredDistance = .58f * (1.f - v[similarity]) * (1.f - v[similarity]);
    const auto horizon = static_cast<std::int64_t>(v[memory]);
    const auto exclude = static_cast<std::int64_t>(.085f * rate);
    int best = -1;
    float bestScore = std::numeric_limits<float>::infinity(), distance = 0.f;
    for (std::size_t i = 0; i < tiles.size(); ++i)
    {
        const auto& tile = tiles[i];
        const auto age = frame - tile.capturedAt;
        if (tile.generation == 0 || age < exclude || age > horizon) continue;
        const auto& d = tile.descriptor;
        const float brightnessDelta = d.brightness - target.brightness;
        const float attackDelta = d.attack - target.attack;
        const float weightDelta = d.weight - target.weight;
        const float levelDelta = d.level - target.level;
        const float descriptorDistance = std::sqrt(.39f * brightnessDelta * brightnessDelta +
            .25f * attackDelta * attackDelta + .19f * weightDelta * weightDelta + .17f * levelDelta * levelDelta);
        const auto order = static_cast<int>(i);
        const bool adjacent = lastTile >= 0 && std::abs(tile.capturedAt - lastMatchTime - tileFrames) < tileFrames / 3;
        const float continuity = adjacent ? -.072f * (1.f - diversity) : 0.f;
        const float repetition = order == lastTile ? .012f + .092f * diversity : 0.f;
        const float score = std::abs(descriptorDistance - preferredDistance) + continuity + repetition
            + static_cast<float>(tile.readers) * .021f + random() * .110f * diversity * diversity;
        if (score >= bestScore) continue;
        best = order;
        bestScore = score;
        distance = descriptorDistance;
    }
    if (best < 0) return;
    auto voice = std::find_if(voices.begin(), voices.end(), [](const auto& candidate) { return candidate.tile < 0; });
    if (voice == voices.end()) return;

    auto& tile = tiles[static_cast<std::size_t>(best)];
    const int frames = std::clamp(juce::roundToInt(v[length] * std::lerp(1.f, .86f + .28f * random(), diversity)),
                                 3, tileFrames);
    const int start = juce::roundToInt(static_cast<float>(tileFrames - frames) * (.12f + .76f * random()));
    const float pan = (2.f * random() - 1.f) * v[spread] * .70f;
    const float gain = std::clamp(std::exp2((target.level - tile.descriptor.level) * 2.6f), .52f, 1.42f);
    *voice = {best, best * tileFrames + start, frames, 0, pan, gain, .60f + .52f * v[spread]};
    ++tile.readers;
    lastTile = best;
    lastMatchTime = tile.capturedAt;
    matchedGeneration = tile.generation;
    confidence = std::clamp(1.f - distance, 0.f, 1.f);
}

MemoryMosaic::Stereo MemoryMosaic::render(float& coverage)
{
    Stereo outputSample {};
    coverage = 0.f;
    for (auto& voice : voices)
    {
        if (voice.tile < 0) continue;
        const auto table = static_cast<float>(voice.phase) * (window.size() - 1) / (voice.frames - 1);
        const auto index = static_cast<std::size_t>(table);
        const float envelope = std::lerp(window[index], window[std::min(index + 1, window.size() - 1)],
                                         table - static_cast<float>(index));
        const auto position = voice.first + voice.phase;
        const auto left = corpus.getSample(0, position), right = corpus.getSample(1, position);
        const float mid = .5f * (left + right), side = .5f * (left - right) * voice.width;
        outputSample[0] += (mid + side) * envelope * voice.gain * (1.f - voice.pan);
        outputSample[1] += (mid - side) * envelope * voice.gain * (1.f + voice.pan);
        coverage += envelope;
        if (++voice.phase == voice.frames)
        {
            --tiles[static_cast<std::size_t>(voice.tile)].readers;
            voice.tile = -1;
        }
    }
    const float scale = 1.f / std::max(1.f, coverage);
    return {outputSample[0] * scale, outputSample[1] * scale};
}

void MemoryMosaic::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const StereoBlock block(audio, getTotalNumInputChannels() > 1);
    if (!block.left || tileFrames == 0 || audio.getNumSamples() == 0) return;
    if (bypassed) reset();
    const auto preview = audition.playback(*this);
    Sound values;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        const auto local = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        auto& param = control(i);
        values[i] = std::isfinite(local) ? local : param.convertFrom0to1(param.getValue());
    }
    configure(values);

    float peak = 0.f;
    for (int index = 0; index < audio.getNumSamples(); ++index, ++frame)
    {
        auto input = block.input(index);
        for (auto& sample : input) if (!std::isfinite(sample)) sample = 0.f;
        const Stereo record {std::clamp(input[0], -4.f, 4.f), std::clamp(input[1], -4.f, 4.f)};
        const auto analysisInput = features(record);
        const bool audible = std::max(std::abs(record[0]), std::abs(record[1])) >= silence;
        if (audible)
        {
            heard = true;
            lastSound = frame;
        }
        analysis.add(analysisInput);
        if (analysis.count >= analysisFrames)
        {
            if (analysis.power > analysis.count * silence * silence) target = analysis.finish();
            analysis = {};
        }
        capture(record, analysisInput, audible);

        Sound local;
        for (std::size_t i = 0; i < local.size(); ++i) local[i] = controls[i].getNextValue();
        const float ring = rate * std::lerp(.10f, 1.62f, local[afterimage]);
        const float gap = static_cast<float>(frame - lastSound);
        const float tail = heard ? std::clamp(1.f - gap / ring, 0.f, 1.f) : 0.f;
        if (nextMatch <= 0)
        {
            if (tail > 0.f) choose(local);
            const float timing = 1.f + (.30f * random() - .15f) * local[variety];
            nextMatch = std::max(1, juce::roundToInt(rate * timing / local[density]));
        }
        --nextMatch;
        float coverage;
        const auto wet = render(coverage);
        const float blend = local[mix] * std::min(1.f, coverage) * tail;
        const auto tone = wetPole.getNextValue();
        Stereo result;
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            const auto filtered = follower(wetFilter[i], wet[i], tone);
            const float coloured = protectWet(std::lerp(filtered, wet[i], .26f * local[air]) * local[output]);
            peak = std::max(peak, std::abs(coloured * blend));
            result[i] = std::lerp(input[i], coloured * std::sqrt(tail), blend);
        }
        block.output(index, result[0], result[1]);
    }
    publish(peak);
}

void MemoryMosaic::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    bypassed = true;
}

MemoryMosaic::VisualState MemoryMosaic::visualState() const
{
    VisualState result;
    const auto focus = unpack(visibleTarget.load(std::memory_order_acquire));
    result.target = focus.descriptor;
    result.matchedGeneration = focus.generation;
    result.confidence = visibleConfidence.load(std::memory_order_relaxed);
    result.activity = visibleActivity.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < visibleTiles.size(); ++i)
    {
        result.tiles[i] = unpack(visibleTiles[i].load(std::memory_order_relaxed));
        if (result.tiles[i].generation != 0) ++result.captured;
    }
    return result;
}

void MemoryMosaic::publish(float activity)
{
    visibleConfidence.store(confidence, std::memory_order_relaxed);
    visibleActivity.store(std::clamp(activity * 3.f, 0.f, 1.f), std::memory_order_relaxed);
    visibleTarget.store(pack(target, matchedGeneration), std::memory_order_release);
}
}
