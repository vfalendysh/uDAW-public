#include "OrbitTheatre.h"

namespace studio
{
namespace
{
constexpr float twoPi = juce::MathConstants<float>::twoPi;

float finite(float sample)
{
    return std::isfinite(sample) ? sample : 0.f;
}

float onePole(float input, float amount, float& memory)
{
    memory += amount * (input - memory);
    return memory;
}

float trackEnvelope(float value, float attack, float release, float& memory)
{
    return onePole(value, value > memory ? attack : release, memory);
}

float secondOrbitOffset(float spread)
{
    return .32f + .16f * spread;
}
}

OrbitTheatre::OrbitTheatre()
{
    amount("speed", "Speed", .02f, .8f, .01f, .12f, "Hz", .6f);
    amount("radius", "Radius", 0, 100, 1, 64, "%");
    amount("tilt", "Tilt", -60, 60, 1, 21, "°");
    amount("spread", "Spread", 0, 100, 1, 70, "%");
    amount("distance", "Distance", 0, 100, 1, 20, "%");
    amount("response", "Response", 0, 100, 1, 55, "%");
    amount("reflections", "Reflections", 0, 100, 1, 26, "%");
    amount("focus", "Focus", 0, 100, 1, 58, "%");
    amount("mix", "Mix", 0, 100, 1, 100, "%");
    amount("output-gain", "Output gain", -18, 12, .1f, 0, "dB");
    reset();
}

void OrbitTheatre::fillInPluginDescription(juce::PluginDescription& result) const
{
    result = describe("udaw-orbit-theatre", "Orbit Theatre", 675);
    result.numInputChannels = getTotalNumInputChannels();
    result.numOutputChannels = getTotalNumOutputChannels();
}

juce::RangedAudioParameter& OrbitTheatre::control(size_t id) const
{
    return static_cast<juce::RangedAudioParameter&>(*getParameters()[static_cast<int>(id)]);
}

OrbitTheatre::Sound OrbitTheatre::normalized(Sound values) const
{
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = control(i).convertTo0to1(values[i]);
    return values;
}

OrbitTheatre::Sound OrbitTheatre::effectiveSound()
{
    const auto preview = audition.playback(*this);
    Sound values;
    for (size_t i = 0; i < values.size(); ++i)
    {
        const auto draft = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        const auto& parameter = control(i);
        values[i] = std::isfinite(draft) ? draft : parameter.convertFrom0to1(parameter.getValue());
    }
    return values;
}

OrbitTheatre::Sound OrbitTheatre::asPlaybackValues(Sound values)
{
    for (const auto id : {radius, spread, distance, response, reflections, focus, mix}) values[id] *= .01f;
    values[output] = juce::Decibels::decibelsToGain(values[output]);
    return values;
}

void OrbitTheatre::prepareToPlay(double rate, int)
{
    sampleRate = static_cast<float>(std::clamp(rate, 8000.0, 384000.0));
    lineSize = static_cast<size_t>(std::ceil(sampleRate * ringSeconds)) + 4;
    for (auto& source : sources) source.history.resize(lineSize);
    lowPole = pole(sampleRate, 170.f);
    brightnessPole = pole(sampleRate, 2400.f);
    shadePole = pole(sampleRate, 1350.f);
    roomPole = pole(sampleRate, 3100.f);
    attack = 1.f - std::exp(-1.f / (.055f * sampleRate));
    release = 1.f - std::exp(-1.f / (.320f * sampleRate));
    for (auto& amount : smooth) amount.reset(sampleRate, .060);
    reset();
}

void OrbitTheatre::resetHistory()
{
    for (auto& source : sources)
    {
        std::fill(source.history.begin(), source.history.end(), 0.f);
        source.shadow = {};
        source.low = source.brightnessLow = source.roomLow = 0.f;
    }
    cursor = 0;
    envelope = highs = 0.f;
    turn = .10;
    fresh = true;
    bypassed = false;
}

void OrbitTheatre::reset()
{
    resetHistory();
    const auto values = asPlaybackValues(effectiveSound());
    Motion scene;
    scene.radius = values[radius];
    scene.tilt = values[tilt];
    scene.spread = values[spread];
    scene.distance = values[distance];
    scene.response = values[response];
    scene.sources[0] = positionAt(0, static_cast<float>(turn), scene);
    scene.sources[1] = positionAt(1, static_cast<float>(turn) + secondOrbitOffset(scene.spread), scene);
    publish(scene);
}

OrbitTheatre::Point OrbitTheatre::positionAt(size_t source, float turnFraction, const Motion& scene) noexcept
{
    const float angle = twoPi * turnFraction;
    const float inclination = juce::degreesToRadians(scene.tilt +
        (source == 0 ? 7.f : -10.f) * scene.spread);
    const float activity = scene.response * scene.energy;
    const float highArc = scene.response * scene.brightness * scene.energy;
    const float orbitRadius = scene.radius * (source == 0 ? 1.f : .86f) *
        std::lerp(.84f, 1.13f, activity);
    const float depth = std::cos(angle) * orbitRadius * std::lerp(.68f, .92f, scene.distance);
    return {std::sin(angle) * orbitRadius,
            depth * std::sin(inclination) + highArc * (source == 0 ? .14f : -.10f),
            depth * std::cos(inclination)};
}

void OrbitTheatre::publish(const Motion& scene) noexcept
{
    size_t i = 0;
    for (const auto& source : scene.sources)
        for (const auto value : {source.x, source.y, source.z})
            display[i++].store(value, std::memory_order_relaxed);
    for (const auto value : {scene.radius, scene.tilt, scene.spread, scene.distance,
                             scene.energy, scene.brightness, scene.response})
        display[i++].store(value, std::memory_order_relaxed);
}

OrbitTheatre::Motion OrbitTheatre::motion() const noexcept
{
    const auto read = [&](size_t i) { return display[i].load(std::memory_order_relaxed); };
    Motion scene;
    scene.sources = {Point{read(0), read(1), read(2)}, Point{read(3), read(4), read(5)}};
    scene.radius = read(6);
    scene.tilt = read(7);
    scene.spread = read(8);
    scene.distance = read(9);
    scene.energy = read(10);
    scene.brightness = read(11);
    scene.response = read(12);
    return scene;
}

void OrbitTheatre::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const StereoBlock block(audio, getTotalNumInputChannels() > 1);
    if (!block.left || lineSize == 0 || audio.getNumSamples() == 0) return;
    if (bypassed) resetHistory();
    const auto sound = asPlaybackValues(effectiveSound());
    for (size_t i = 0; i < sound.size(); ++i)
    {
        if (fresh) smooth[i].setCurrentAndTargetValue(sound[i]);
        else smooth[i].setTargetValue(sound[i]);
    }
    fresh = false;

    Motion scene;
    for (int sample = 0; sample < audio.getNumSamples(); ++sample)
    {
        Sound v;
        for (size_t i = 0; i < v.size(); ++i) v[i] = smooth[i].getNextValue();
        auto dry = block.input(sample);
        for (auto& value : dry) value = finite(value);
        std::array<float, 2> bass, airborne;
        float level = 0, bright = 0;
        for (size_t i = 0; i < sources.size(); ++i)
        {
            auto& source = sources[i];
            const auto input = std::clamp(dry[i], -4.f, 4.f);
            bass[i] = onePole(input, lowPole, source.low);
            airborne[i] = input - bass[i];
            source.history[cursor] = airborne[i];
            level += .5f * std::abs(input);
            bright += .5f * std::abs(input - onePole(input, brightnessPole, source.brightnessLow));
        }

        trackEnvelope(level, attack, release, envelope);
        trackEnvelope(bright, attack, release, highs);
        scene.radius = v[radius];
        scene.tilt = v[tilt];
        scene.spread = v[spread];
        scene.distance = v[distance];
        scene.energy = std::clamp(envelope * 4.5f, 0.f, 1.f);
        scene.brightness = std::clamp(highs / (envelope + .003f), 0.f, 1.f);
        scene.response = v[response];
        const float motionRate = v[speed] * (1.f + scene.response * scene.energy * (.28f + .42f * scene.brightness));
        turn += static_cast<double>(motionRate) / sampleRate;
        if (turn >= 1.f) turn -= 1.f;
        scene.sources[0] = positionAt(0, static_cast<float>(turn), scene);
        scene.sources[1] = positionAt(1, static_cast<float>(turn) + secondOrbitOffset(scene.spread), scene);

        // Keep the bass anchored at the original stereo positions and preserve
        // an early, unmodulated signal for speaker and mono listening.
        const float bed = std::lerp(.49f, .24f, v[focus]);
        std::array<float, 2> wet {bass[0] + bed * airborne[0], bass[1] + bed * airborne[1]};
        for (size_t i = 0; i < sources.size(); ++i)
        {
            auto& source = sources[i];
            const auto position = scene.sources[i];
            const float pan = std::clamp(position.x * (.61f + .32f * v[spread]), -.95f, .95f);
            const float rear = std::clamp(-position.z, 0.f, 1.f);
            const float depth = std::clamp(v[distance] * .82f - position.z * .25f, 0.f, 1.f);
            const float direct = (1.f - bed) * .53f / (1.f + .64f * depth);
            const float surface = v[reflections] * (.07f + .11f * depth);

            // Near-ear path remains immediate. Only the far ear is delayed
            // and darkened. Reflection taps are feed-forward and end quickly.
            const float bounce = .55f * readDelay(source.history, cursor, sampleRate * (.009f + .006f * v[distance])) +
                .45f * readDelay(source.history, cursor, sampleRate * (.021f + .012f * v[distance]));
            const float room = onePole(bounce, roomPole, source.roomLow);
            for (size_t ear = 0; ear < wet.size(); ++ear)
            {
                const float side = (ear == 0 ? -pan : pan);
                const float farEar = std::max(0.f, -side);
                const float interaural = sampleRate * (.00064f * farEar * v[focus]);
                const auto delayed = readDelay(source.history, cursor, interaural);
                const auto muffled = onePole(delayed, shadePole, source.shadow[ear]);
                const float shadow = std::clamp(.56f * farEar * v[focus] + .22f * rear +
                    .17f * depth - .07f * position.y, 0.f, .85f);
                const float levelAtEar = 1.f + .64f * side;
                wet[ear] += direct * levelAtEar * std::lerp(delayed, muffled, shadow) +
                    surface * (1.f - .46f * side) * room;
            }
        }

        block.output(sample, std::lerp(dry[0], wet[0] * v[output], v[mix]),
                             std::lerp(dry[1], wet[1] * v[output], v[mix]));
        if (++cursor == lineSize) cursor = 0;
    }
    publish(scene);
}

void OrbitTheatre::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    bypassed = true;
}
}
