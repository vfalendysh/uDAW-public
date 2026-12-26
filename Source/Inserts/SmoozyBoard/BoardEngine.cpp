#include "BoardEngine.h"

namespace studio::smoozy
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
constexpr float rootEight = 0.35355339f;
constexpr std::array roomScale {.60f, 1.24f, .86f, .64f, 1.09f, 1.06f, 1.15f, .92f};
constexpr std::array preDelay {.006f, .025f, .010f, .003f, .017f, .014f, .028f, .110f};
constexpr std::array tankSeconds {.0297f, .0359f, .0437f, .0533f, .0677f, .0781f, .0919f, .1069f};

float pole(double rate, float hz)
{
    return static_cast<float>(-std::expm1(-turn * std::min<double>(hz, .45 * rate) / rate));
}

float filter(float& state, float sample, float amount)
{
    return state += amount * (sample - state);
}

float soft(float value)
{
    const auto x = std::clamp(value, -3.f, 3.f);
    const auto squared = x * x;
    return x * (27.f + squared) / (27.f + 9.f * squared);
}

template<class Shape>
float clip(float& previous, float input, Shape shape)
{
    const float between = .5f * (previous + input);
    previous = input;
    return .45f * shape(between) + .55f * shape(input);
}

float advance(float& phase, float step)
{
    phase += step;
    if (phase >= 1.f) phase -= 1.f;
    return phase;
}

template<class Read>
float liftOctave(float phase, float window, Read read)
{
    const auto other = advance(phase, .5f);
    const float weight = 1.f - std::abs(2.f * phase - 1.f);
    return weight * read(2.f + window * (1.f - phase))
         + (1.f - weight) * read(2.f + window * (1.f - other));
}
}

void BoardEngine::Ring::prepare(double samples)
{
    data.resize(static_cast<std::size_t>(std::ceil(samples)) + 4);
}

void BoardEngine::Ring::reset()
{
    position = written = 0;
}

float BoardEngine::Ring::read(float distance) const
{
    distance = std::clamp(distance, 1.f, static_cast<float>(data.size() - 2));
    const auto whole = static_cast<std::size_t>(distance);
    if (whole > written) return 0.f;
    const auto from = position >= whole ? position - whole : data.size() + position - whole;
    const auto earlier = from > 0 ? from - 1 : data.size() - 1;
    return std::lerp(data[from], whole < written ? data[earlier] : 0.f, distance - static_cast<float>(whole));
}

void BoardEngine::Ring::push(float value)
{
    data[position] = value;
    if (++position == data.size()) position = 0;
    written = std::min(written + 1, data.size());
}

void BoardEngine::prepare(double sampleRate)
{
    rate = sampleRate;
    for (auto& side : lanes)
    {
        side.echo.prepare(4.15 * rate);
        side.reverbFeed.prepare(.31 * rate);
        side.reverbPitch.prepare(.060 * rate);
    }
    for (auto& line : tank) line.prepare(.17 * rate);
    dc = pole(rate, 16);
    bass = pole(rate, 260);
    treble = pole(rate, 2300);
    fast = pole(rate, 38);
    pickupSlow = pole(rate, 2.6f);
    pickupFast = pole(rate, 7.5f);
    reset();
}

void BoardEngine::reset()
{
    for (auto& lane : lanes)
    {
        lane.echo.reset();
        lane.reverbFeed.reset();
        lane.reverbPitch.reset();
        lane.compTone = lane.previousCut = lane.cutBass = lane.cutTreble = lane.cutDc = 0;
        lane.previousSun = lane.sunBass = lane.sunTreble = lane.sunDc = 0;
        lane.previousGold = lane.goldBass = lane.goldTreble = lane.goldDc = lane.echoTone = lane.reverbSpring = 0;
    }
    for (auto& line : tank) line.reset();
    tankColour.fill(0.f);
    for (auto& amount : smooth) amount.reset(rate, .016);
    for (auto& time : tankTime) time.reset(rate, .052);
    echoOutput.reset(rate, .012);
    roomDamping.reset(rate, .022);
    compEnvelope = roomEnvelope = phase = roomPhase = echoPitch = roomPitch = 0;
    first = true;
}

void BoardEngine::configure(const Sound& sound)
{
    values = sound;
    for (const auto id : {compSustain, compBlend, compTone, cutGain, cutBass, cutTreble, sunGain, sunBass,
                          sunTreble, sunTrim, goldGain, goldTreble, echoLevel, echoFeedback, roomLevel})
        values[id] *= .01f;
    for (const auto id : {compLevel, cutVolume, sunLevel, goldOutput})
        values[id] = juce::Decibels::decibelsToGain(values[id]);
    values[echoTime] *= static_cast<float>(.001 * rate);
    const auto time = sound[echoTime] * .001f;
    const int mode = static_cast<int>(sound[echoMode]);
    const bool warpMode = mode == warp;
    const float feedback = warpMode ? std::lerp(.40f, .94f, values[echoFeedback]) : .94f * values[echoFeedback];
    values[echoFeedback] = std::min(feedback, std::pow(.001f, time / 12.f));
    constexpr std::array cutoffs {20000.f, 2600.f, 4250.f, 5100.f, 7900.f, 13500.f, 4900.f, 6100.f, 5100.f, 13000.f};
    delayPole = mode == digital ? 1.f : pole(rate, cutoffs[static_cast<std::size_t>(mode)]);
    compColour = pole(rate, 2400);
    updateRoom(static_cast<int>(sound[roomMode]), sound[roomTime], sound[roomTone]);
    const float wet = (sound[echoTrails] > .5f || sound[echoOn] > .5f) ? values[echoLevel] : 0.f;
    if (first) echoOutput.setCurrentAndTargetValue(wet);
    else echoOutput.setTargetValue(wet);
    for (std::size_t i = 0; i < smooth.size(); ++i)
    {
        if (first || i == compPickup || i == cutClip || i == echoMode || i == roomMode || i == echoTrails)
            smooth[i].setCurrentAndTargetValue(values[i]);
        else
            smooth[i].setTargetValue(values[i]);
    }
    first = false;
}

void BoardEngine::updateRoom(int mode, float time, float tone)
{
    const auto colour = pole(rate, std::lerp(1600.f, 13700.f, tone * .01f) * (mode == spring ? .64f : 1.f));
    if (first) roomDamping.setCurrentAndTargetValue(colour);
    else roomDamping.setTargetValue(colour);
    for (std::size_t i = 0; i < tank.size(); ++i)
    {
        const float seconds = tankSeconds[i] * roomScale[static_cast<std::size_t>(mode)];
        tankLength[i] = static_cast<float>(rate * seconds);
        tankGain[i] = std::pow(.001f, seconds / time);
        if (first) tankTime[i].setCurrentAndTargetValue(tankLength[i]);
        else tankTime[i].setTargetValue(tankLength[i]);
    }
}

BoardEngine::Stereo BoardEngine::process(Stereo sample)
{
    Sound local;
    for (std::size_t i = 0; i < smooth.size(); ++i)
        local[i] = smooth[i].getNextValue();
    sample = processDrives(sample, local);
    sample = processEcho(sample, local);
    return processRoom(sample, local);
}

BoardEngine::Stereo BoardEngine::processDrives(Stereo signal, const Sound& v)
{
    const float peak = std::max(std::abs(signal[0]), std::abs(signal[1]));
    const float release = v[compPickup] > .5f ? pickupFast : pickupSlow;
    filter(compEnvelope, peak, peak > compEnvelope ? fast : release);
    const float threshold = std::lerp(.48f, .075f, v[compSustain]);
    const float reduction = std::max(1.f, compEnvelope / threshold);
    const float compression = (1.f + 1.4f * v[compSustain]) /
        std::lerp(1.f, std::sqrt(reduction), .47f + .53f * v[compSustain]);

    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto& lane = lanes[i];
        const float input = signal[i];
        const float compressed = input * compression;
        const float high = compressed - filter(lane.compTone, compressed, compColour);
        const float parallel = std::lerp(input, compressed + (v[compTone] - .5f) * 1.15f * high, v[compBlend]);
        const float toCut = std::lerp(input, parallel * v[compLevel], v[compOn]);

        const float cutInput = toCut + (v[cutBass] - 1.f) * .90f * filter(lane.cutBass, toCut, bass);
        const auto cutShape = [&v](float x) {
            const float amount = 1.1f + 11.f * v[cutGain] * v[cutGain];
            if (v[cutClip] >= 1.5f) return 1.05f * soft(x * amount * .79f);
            const float limit = v[cutClip] >= .5f && x < 0.f ? .49f : .70f;
            return limit * soft(x * amount / limit);
        };
        const float cutWet = clip(lane.previousCut, cutInput, cutShape);
        const float cut = cutWet - filter(lane.cutDc, cutWet, dc);
        const float cutTop = cut - filter(lane.cutTreble, cut, treble);
        const float toSun = std::lerp(toCut, (cut + (v[cutTreble] - 1.f) * .90f * cutTop) * v[cutVolume], v[cutOn]);

        const auto sunShape = [&v](float x) {
            const float gain = 1.03f + 6.8f * v[sunGain] * v[sunGain];
            const float bias = .025f + .105f * v[sunTrim];
            const float trim = 1.f + 2.5f * v[sunTrim] * v[sunTrim];
            const float stage = soft(x * gain + bias) - soft(bias);
            return std::lerp(stage, soft(stage * trim), .62f);
        };
        const float sunWet = clip(lane.previousSun, toSun, sunShape);
        const float sun = sunWet - filter(lane.sunDc, sunWet, dc);
        const float sunLow = filter(lane.sunBass, sun, bass);
        const float sunHigh = sun - filter(lane.sunTreble, sun, treble);
        const float toGold = std::lerp(toSun, (sun + (v[sunBass] - .5f) * sunLow
            + (v[sunTreble] - .5f) * 1.25f * sunHigh) * v[sunLevel], v[sunOn]);

        const float goldInput = toGold - .58f * filter(lane.goldBass, toGold, bass);
        const auto goldShape = [&v](float x) {
            return .69f * soft((1.55f + 17.5f * v[goldGain] * v[goldGain]) * x);
        };
        const float goldWet = clip(lane.previousGold, goldInput, goldShape);
        const float gold = goldWet - filter(lane.goldDc, goldWet, dc);
        const float sum = std::lerp(toGold, gold, v[goldGain] * .95f);
        const float goldHigh = sum - filter(lane.goldTreble, sum, treble);
        signal[i] = std::lerp(toGold, (sum + (v[goldTreble] - .5f) * 1.5f * goldHigh) * v[goldOutput], v[goldOn]);
    }
    return signal;
}

BoardEngine::Stereo BoardEngine::processEcho(Stereo input, const Sound& v)
{
    const auto mode = static_cast<int>(v[echoMode]);
    const auto delay = v[echoTime];
    const auto sampleRate = static_cast<float>(rate);
    const float wet = echoOutput.getNextValue();
    const float pitchWindow = sampleRate * .047f;
    advance(echoPitch, 1.f / pitchWindow);
    advance(phase, mode == reverse ? 1.f / delay : .66f / sampleRate);

    Stereo repeat {}, output {};
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto& side = lanes[i];
        const auto offset = static_cast<float>(i) * .25f;
        auto read = [&side](float position) { return side.echo.read(position); };
        float tap = delay;
        if (mode == tape || mode == modulated || mode == warp)
        {
            const float depth = mode == modulated ? .0035f : mode == warp ? .0017f : .00072f;
            tap += sampleRate * depth * std::sin(turn * (phase + offset));
        }
        auto delayed = read(tap);
        if (mode == reverse)
        {
            float alternate = phase;
            advance(alternate, .5f);
            const float blend = 1.f - std::abs(2.f * phase - 1.f);
            delayed = blend * read(2.f + 2.f * delay * phase)
                + (1.f - blend) * read(2.f + 2.f * delay * alternate);
        }
        else if (mode == diffuse)
        {
            delayed = .65f * delayed + .20f * read(delay + sampleRate * (.017f + offset * .028f))
                - .16f * read(delay + sampleRate * (.035f - offset * .024f))
                + .15f * read(delay + sampleRate * .057f);
        }
        else if (mode == octave)
        {
            delayed = .58f * delayed + .42f * liftOctave(echoPitch, pitchWindow, [&](float d) {
                return read(delay + d);
            });
        }
        else if (mode == glitch)
        {
            delayed = .59f * read(delay * .25f) - .31f * read(delay * .375f)
                + .41f * read(delay * .625f);
        }
        repeat[i] = filter(side.echoTone, delayed, delayPole);
        output[i] = input[i] + wet * repeat[i];
    }
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        float record = input[i] * v[echoOn];
        const float cross = mode == digital ? 0.f : mode == glitch ? .53f : .20f;
        if (v[echoTrails] > .5f || v[echoOn] > .0001f)
            record += v[echoFeedback] * std::lerp(repeat[i], repeat[1 - i], cross);
        lanes[i].echo.push(mode == tape || mode == warp ? soft(record) : record);
    }
    return output;
}

BoardEngine::Stereo BoardEngine::processRoom(Stereo input, const Sound& v)
{
    const int mode = static_cast<int>(v[roomMode]);
    const float sampleRate = static_cast<float>(rate);
    const float wet = v[roomOn] * v[roomLevel];
    const float damping = roomDamping.getNextValue();
    const float pre = sampleRate * preDelay[static_cast<std::size_t>(mode)];
    const float window = sampleRate * .045f;
    advance(roomPitch, 1.f / window);
    advance(roomPhase, .59f / sampleRate);
    filter(roomEnvelope, std::max(std::abs(input[0]), std::abs(input[1])), fast);

    Stereo early {};
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto& side = lanes[i];
        const float spacing = i == 0 ? .0061f : .0087f;
        early[i] = side.reverbFeed.read(pre) + .54f * side.reverbFeed.read(pre + spacing * sampleRate)
            - .34f * side.reverbFeed.read(pre + 2.75f * spacing * sampleRate);
        side.reverbFeed.push(input[i] * v[roomOn]);
        if (mode == spring)
        {
            const float ripple = filter(side.reverbSpring, early[i], treble);
            early[i] += .78f * (early[i] - ripple);
        }
    }

    std::array<float, 8> diffuseSignals;
    for (std::size_t i = 0; i < tank.size(); ++i)
    {
        float length = tankTime[i].getNextValue();
        if (mode == modulation || mode == shimmer)
            length += sampleRate * .0018f * std::sin(turn * (roomPhase + static_cast<float>(i) * .123f));
        diffuseSignals[i] = filter(tankColour[i], tank[i].read(length), damping);
    }
    Stereo diffuseMix {
        rootEight * (diffuseSignals[0] + diffuseSignals[1] - diffuseSignals[2] + diffuseSignals[3]
            + diffuseSignals[4] - diffuseSignals[5] + diffuseSignals[6] - diffuseSignals[7]),
        rootEight * (diffuseSignals[0] - diffuseSignals[1] + diffuseSignals[2] + diffuseSignals[3]
            - diffuseSignals[4] + diffuseSignals[5] - diffuseSignals[6] - diffuseSignals[7])
    };
    for (std::size_t step = 1; step < tank.size(); step *= 2)
        for (std::size_t group = 0; group < tank.size(); group += 2 * step)
            for (std::size_t offset = 0; offset < step; ++offset)
            {
                const auto a = group + offset;
                const auto b = a + step;
                const auto sum = diffuseSignals[a] + diffuseSignals[b];
                diffuseSignals[b] = diffuseSignals[a] - diffuseSignals[b];
                diffuseSignals[a] = sum;
            }

    Stereo pitched {};
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto& line = lanes[i].reverbPitch;
        if (mode == shimmer)
            pitched[i] = liftOctave(roomPitch, window, [&line](float d) { return line.read(d); });
        line.push(diffuseMix[i]);
    }
    for (std::size_t i = 0; i < tank.size(); ++i)
    {
        const float polarity = i < tank.size() / 2 ? 1.f : -1.f;
        const float injected = (early[i % 2] + .11f * pitched[i % 2]) * .28f * polarity;
        tank[i].push(injected + tankGain[i] * rootEight * diffuseSignals[i]);
    }
    const float ducked = mode == dynamic ? wet / (1.f + 16.f * roomEnvelope) : wet;
    const float reflections = mode == echoRoom ? .57f : mode == room ? .40f : .25f;
    for (std::size_t i = 0; i < lanes.size(); ++i)
        input[i] += ducked * (reflections * early[i] + .82f * diffuseMix[i] + .44f * pitched[i]);
    return input;
}
}
