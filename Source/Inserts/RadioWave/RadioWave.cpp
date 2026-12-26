#include "RadioWave.h"

namespace studio
{
namespace
{
constexpr float turn = juce::MathConstants<float>::twoPi;
constexpr std::array<std::array<RadioWave::Station, 5>, 3> dial {{
    {{{"Low Tower", 9}, {"Field Relay", 26}, {"Central Carrier", 50}, {"Town Signal", 74}, {"Night Transit", 91}}},
    {{{"Blue Ridge", 11}, {"Valley Relay", 29}, {"Clear Carrier", 50}, {"Harbor Signal", 71}, {"High Ridge", 92}}},
    {{{"Low Horizon", 5}, {"Distant Ridge", 23}, {"Main Relay", 50}, {"Skywave", 69}, {"Far Meridian", 89}}}
}};
constexpr std::array<std::array<float, 5>, 3> stationColour {{
    {{.76f, 1.02f, .93f, .68f, .86f}},
    {{.82f, .89f, 1.00f, 1.04f, .91f}},
    {{.71f, .87f, 1.00f, .78f, 1.08f}}
}};
constexpr std::array lowCut {175.f, 52.f, 240.f};
constexpr std::array highCut {5550.f, 16700.f, 4260.f};
constexpr std::array selectivity {.86f, 1.0f, .72f};
constexpr std::array fadeDepth {.33f, .26f, .80f};
constexpr std::array driftRange {2.9f, 1.45f, 4.45f};
constexpr std::array hissAmount {.055f, .13f, .081f};
constexpr std::array staticAmount {.089f, .038f, .105f};

float filter(float& state, float sample, float coefficient)
{
    return state += coefficient * (sample - state);
}

float fastPole(float sampleRate, float hz)
{
    const auto angle = turn * std::min(hz, .45f * sampleRate) / sampleRate;
    return angle / (1.f + angle);
}

float sine(float phase)
{
    return std::sin(turn * phase);
}

void advance(float& phase, float step)
{
    phase += step;
    if (phase >= 1.f) phase -= 1.f;
}

float saturate(float value)
{
    const float limited = std::clamp(value, -3.f, 3.f);
    const float square = limited * limited;
    return limited * (27.f + square) / (27.f + 9.f * square);
}
}

const std::array<RadioWave::Station, 5>& RadioWave::stations(int index)
{
    return dial[static_cast<std::size_t>(std::clamp(index, static_cast<int>(am), static_cast<int>(shortwave)))];
}

juce::String RadioWave::frequencyText(int index, float position)
{
    const auto unit = std::clamp(position, 0.f, 100.f) * .01f;
    if (index == am) return juce::String(juce::roundToInt(std::lerp(530.f, 1710.f, unit))) + " kHz";
    if (index == shortwave) return juce::String(std::lerp(4.8f, 21.85f, unit), 2) + " MHz";
    return juce::String(std::lerp(88.f, 108.f, unit), 2) + " MHz";
}

RadioWave::ReceiverState RadioWave::receiver() const
{
    return {tuned.load(std::memory_order_relaxed), reception.load(std::memory_order_relaxed),
            interferenceMeter.load(std::memory_order_relaxed), displayedBand.load(std::memory_order_relaxed)};
}

RadioWave::RadioWave()
{
    options("band", "Band", {"AM", "FM", "Shortwave"}, fm);
    amount("tuning", "Tuning", 0, 100, .01f, 50, "%");
    amount("bandwidth", "Bandwidth", 0, 100, 1, 74, "%");
    amount("drive", "Drive", 0, 100, 1, 9, "%");
    amount("noise", "Noise", 0, 100, 1, 0, "%");
    amount("interference", "Interference", 0, 100, 1, 0, "%");
    amount("drift", "Drift", 0, 100, 1, 0, "%");
    amount("sweep", "Sweep", 0, 100, 1, 0, "%");
    amount("sweep-rate", "Sweep rate", .02f, 2, .01f, .18f, "Hz", .58f);
    amount("mix", "Mix", 0, 100, 1, 100, "%");
    amount("output-gain", "Output gain", -18, 12, .1f, 0, "dB");
}

juce::RangedAudioParameter& RadioWave::control(std::size_t id) const
{
    return static_cast<juce::RangedAudioParameter&>(*getParameters()[static_cast<int>(id)]);
}

RadioWave::Sound RadioWave::normalized(Sound values) const
{
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] = control(i).convertTo0to1(values[i]);
    return values;
}

void RadioWave::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.radio-wave", "Radio Wave", 672);
    info.category = "Filter";
}

void RadioWave::prepareToPlay(double sampleRate, int)
{
    rate = static_cast<float>(sampleRate);
    hissPole = pole(rate, 980.f);
    staticPole = pole(rate, 3400.f);
    crackleDecay = 1.f - pole(rate, 150.f);
    reset();
}

void RadioWave::reset()
{
    sections = {};
    const auto bandId = static_cast<int>(control(band).convertFrom0to1(control(band).getValue()));
    tuned.store(control(tuning).convertFrom0to1(control(tuning).getValue()), std::memory_order_relaxed);
    displayedBand.store(bandId, std::memory_order_relaxed);
    reception.store(0.f, std::memory_order_relaxed);
    interferenceMeter.store(0.f, std::memory_order_relaxed);
    seed = 0x60ac3a11u;
    latestStrength = sweepPhase = slowPhase = flutterPhase = whistlePhase = 0.f;
    for (std::size_t i = 0; i < controls.size(); ++i) controls[i].reset(rate, i == tuning ? .072 : .028);
    for (auto& amount : bandMix) amount.reset(rate, .036);
    fresh = true;
    bypassed = false;
}

void RadioWave::configure(const Sound& sound)
{
    auto values = sound;
    for (const auto key : {bandwidth, drive, noise, interference, drift, sweep, mix})
        values[key] *= .01f;
    values[output] = juce::Decibels::decibelsToGain(values[output]);
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        if (fresh) controls[i].setCurrentAndTargetValue(values[i]);
        else controls[i].setTargetValue(values[i]);
    }
    for (std::size_t i = 0; i < bandMix.size(); ++i)
    {
        const auto selected = static_cast<std::size_t>(sound[band]) == i ? 1.f : 0.f;
        if (fresh) bandMix[i].setCurrentAndTargetValue(selected);
        else bandMix[i].setTargetValue(selected);
    }
    fresh = false;
}

RadioWave::Reception RadioWave::signalAt(int index, float tunedPosition, float width)
{
    const auto selected = static_cast<std::size_t>(index);
    const auto& bandStations = dial[selected];
    std::size_t nearest = 0;
    float offset = std::abs(tunedPosition - bandStations[0].tuning);
    for (std::size_t i = 1; i < bandStations.size(); ++i)
    {
        const auto distance = std::abs(tunedPosition - bandStations[i].tuning);
        if (distance >= offset) continue;
        nearest = i;
        offset = distance;
    }
    const float window = (6.1f + width * 4.3f) * selectivity[selected];
    const float range = std::clamp(1.f - offset / window, 0.f, 1.f);
    const float strength = range * range * (3.f - 2.f * range);
    return {strength, std::lerp(1.f, stationColour[selected][nearest], strength), offset};
}

RadioWave::ChannelSound RadioWave::receive(const Sound& v, const std::array<float, 3>& weights, float tunedPosition)
{
    ChannelSound sound {};
    float strength = 0, oscillatorRate = 0;
    for (std::size_t i = 0; i < weights.size(); ++i)
    {
        const auto weight = weights[i];
        if (weight == 0.f) continue;
        const auto station = signalAt(static_cast<int>(i),
            std::clamp(tunedPosition + driftRange[i] * v[drift] * sine(flutterPhase), 0.f, 100.f), v[bandwidth]);
        const float wobble = .59f + .28f * sine(slowPhase) + .13f * sine(flutterPhase);
        const float faded = station.strength * (1.f - fadeDepth[i] * v[drift] * wobble);
        const float gap = 1.f - faded;
        strength += weight * faded;
        sound.highpass += weight * lowCut[i] * (1.f + .68f * gap);
        sound.lowpass += weight * highCut[i] * station.colour
            * std::lerp(.21f, 1.f, v[bandwidth]) * (.36f + .64f * faded);
        sound.stereo += i == fm ? weight * faded * faded : 0.f;
        sound.hiss += weight * hissAmount[i] * v[noise] * (.07f + .93f * gap);
        sound.staticLevel += weight * staticAmount[i] * v[interference] * (.12f + .88f * gap);
        const float sideband = std::min(1.f, station.detune * .32f);
        const float beat = i == fm ? .006f : i == am ? .045f : .062f;
        sound.whistle += weight * beat * v[interference] * sideband * (.23f + .77f * gap);
        oscillatorRate += weight * (230.f + station.detune * (i == shortwave ? 236.f : 171.f));
    }
    latestStrength = std::clamp(strength, 0.f, 1.f);
    sound.signal = .026f + .974f * strength;
    sound.drive = 1.f + (3.8f + 2.1f * (1.f - weights[fm])) * v[drive] * v[drive]
        + .24f * (1.f - strength);
    sound.highpass = fastPole(rate, sound.highpass);
    sound.lowpass = fastPole(rate, sound.lowpass);
    advance(whistlePhase, std::min(oscillatorRate, rate * .40f) / rate);
    return sound;
}

float RadioWave::random()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed >> 8) * (1.f / 16777216.f);
}

float RadioWave::randomBipolar()
{
    return 2.f * random() - 1.f;
}

void RadioWave::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const StereoBlock block(audio, getTotalNumInputChannels() > 1);
    if (!block.left || audio.getNumSamples() == 0) return;
    if (bypassed) reset();
    const auto preview = audition.playback(*this);
    Sound values;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        const auto v = preview.values ? preview.values[i] : std::numeric_limits<float>::quiet_NaN();
        auto& parameter = control(i);
        values[i] = std::isfinite(v) ? v : parameter.convertFrom0to1(parameter.getValue());
    }
    configure(values);

    float position = values[tuning], noisePeak = 0.f;
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        Sound v;
        for (std::size_t i = 0; i < v.size(); ++i) v[i] = controls[i].getNextValue();
        std::array<float, 3> weights;
        for (std::size_t i = 0; i < weights.size(); ++i) weights[i] = bandMix[i].getNextValue();
        advance(sweepPhase, v[sweepRate] / rate);
        advance(slowPhase, .37f / rate);
        advance(flutterPhase, 1.75f / rate);
        position = v[tuning] + 46.f * v[sweep] * sine(sweepPhase);
        const float movement = v[drift] * (weights[am] * driftRange[am] + weights[fm] * driftRange[fm]
            + weights[shortwave] * driftRange[shortwave]) * sine(flutterPhase);
        const auto sound = receive(v, weights, position);
        position = std::clamp(position + movement, 0.f, 100.f);
        const float whistle = sound.whistle * sine(whistlePhase);
        const float sharedNoise = randomBipolar();
        const float clickRate = sound.staticLevel * 740.f;
        const bool crackle = random() < clickRate / rate;
        const auto click = crackle ? sharedNoise * sound.staticLevel * 1.55f : 0.f;
        auto input = block.input(frame);
        for (auto& sample : input) if (!std::isfinite(sample)) sample = 0.f;
        const float centre = .5f * std::clamp(input[0], -8.f, 8.f) + .5f * std::clamp(input[1], -8.f, 8.f);
        std::array<float, 2> result;
        for (std::size_t ch = 0; ch < sections.size(); ++ch)
        {
            auto& state = sections[ch];
            const float sample = std::lerp(centre, std::clamp(input[ch], -8.f, 8.f), sound.stereo);
            const float low = filter(state.low, sample, sound.highpass);
            const float colour = (sample - low) * sound.drive;
            const float nonlinear = .65f * saturate(colour) + .35f * saturate(.5f * (colour + state.previous));
            state.previous = colour;
            const float first = filter(state.first, nonlinear, sound.lowpass);
            const float second = filter(state.second, first, sound.lowpass);
            const float dryLine = std::lerp(first, second, .49f - .30f * weights[fm]) * sound.signal;

            const float white = std::lerp(sharedNoise, randomBipolar(), .12f + .66f * weights[fm]);
            const float hiss = (white - filter(state.hissLow, white, hissPole)) * sound.hiss;
            state.crackle = state.crackle * crackleDecay + click;
            const float staticNoise = filter(state.staticLow, white, staticPole) * sound.staticLevel * .46f;
            const float artifacts = hiss + whistle + staticNoise + std::clamp(state.crackle, -.13f, .13f);
            noisePeak = std::max(noisePeak, std::abs(artifacts));
            result[ch] = std::lerp(input[ch], (dryLine + artifacts) * v[output], v[mix]);
        }
        block.output(frame, result[0], result[1]);
    }
    tuned.store(position, std::memory_order_relaxed);
    reception.store(latestStrength, std::memory_order_relaxed);
    interferenceMeter.store(std::clamp(noisePeak * 5.f, 0.f, 1.f), std::memory_order_relaxed);
    displayedBand.store(static_cast<int>(values[band]), std::memory_order_relaxed);
}

void RadioWave::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    if (getTotalNumInputChannels() == 1 && audio.getNumChannels() > 1)
        audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    bypassed = true;
}
}
