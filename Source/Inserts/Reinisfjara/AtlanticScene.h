#pragma once

#include "../../Shared/Dsp/SoundscapeDsp.h"
#include "ReinisfjaraRecording.h"

namespace studio::iceland
{
class AtlanticScene
{
public:
    using Mix = std::array<float, 5>;
    using Stereo = std::array<float, 2>;

    void prepare(float inverseRate)
    {
        step = inverseRate;
        soundscapeDsp::Oscillator::prepare();
        for (auto& side : bands)
        {
            side.oceanLow.prepare(12.f, 139.f, step);
            side.foam.prepare(230.f, 5300.f, step);
            side.fallingWater.prepare(440.f, 4710.f, step);
            side.windAir.prepare(134.f, 2180.f, step);
            side.windBody.prepare(21.f, 180.f, step);
            side.steam.prepare(670.f, 7400.f, step);
        }
        reset();
    }

    void reset()
    {
        random.setSeed(0x214ea083);
        weatherEvents.setSeed(0x661074a3);
        for (auto& side : bands)
        {
            side.oceanLow.reset();
            side.foam.reset();
            side.fallingWater.reset();
            side.windAir.reset();
            side.windBody.reset();
            side.steam.reset();
        }
        swell = ripple = vent = whistle = {};
        swell.phase = .14f;
        vent.phase = .08f;
        swellPace = ventPace = swellStrength = 1.f;
        gustLevel = .44f;
        gustTarget = .77f;
        nextGust = .70f;
        nextFracture = 0.f;
        iceFall = iceSplinter = melt = {};
        keyed.fill({});
        keySlot = 0;
        nextIce = .113f;
        nextDrop = .048f;
        levels.fill(0.f);
        ventLevel = 0.f;
        surfPosition = gustPosition = 0.0;
    }

    void strike(float frequency, float velocity, float pan)
    {
        constexpr std::array ratios {1.f, 2.17f, 3.98f, 6.63f};
        auto& voice = keyed[keySlot];
        keySlot = (keySlot + 1) % keyed.size();
        voice.impact.start(frequency, velocity * .32f, 2.6f, step, ratios);
        voice.pan = pan;
    }

    Stereo tick(const Mix& mix, float weather, float gain)
    {
        if (gain < .00001f) return {};
        const auto surfaceBefore = swell.phase;
        swell.tick(step * swellPace * (.087f + .122f * weather));
        if (swell.phase < surfaceBefore)
        {
            swellPace = .67f + .65f * weatherEvents.nextFloat();
            swellStrength = .58f + .52f * weatherEvents.nextFloat();
        }
        const auto wave = swell.phase;
        const auto lift = std::clamp(wave / .34f, 0.f, 1.f);
        const auto wash = std::clamp((.98f - wave) / .64f, 0.f, 1.f);
        const auto breaker = swellStrength * lift * lift * wash * wash;
        const auto foamTrail = std::clamp((wave - .30f) * 16.f, 0.f, 1.f) * wash;
        const auto stream = .5f + .5f * ripple.tick(step * (.58f + .56f * weather));
        const auto center = noise();
        if (due(nextGust))
        {
            gustTarget = .18f + .75f * weatherEvents.nextFloat();
            nextGust = (1.0f + 3.9f * weatherEvents.nextFloat()) / (.74f + .52f * weather);
        }
        gustLevel += step * (1.1f + weather) * (gustTarget - gustLevel);
        const auto gustPeak = gustLevel * (.77f + .23f * stream);
        const auto whistleCycles = (167.f + 170.f * gustLevel + 32.f * stream) * step;
        const auto whistleSound = whistle.tick(whistleCycles) * gustPeak * gustPeak;

        const auto ventBefore = vent.phase;
        vent.tick(step * ventPace * (.149f + .14f * weather));
        if (vent.phase < ventBefore) ventPace = .60f + .61f * weatherEvents.nextFloat();
        const auto phase = vent.phase;
        const auto buildup = std::clamp((phase - .04f) / .18f, 0.f, 1.f);
        const auto jet = std::clamp((phase - .24f) * 18.f, 0.f, 1.f);
        const auto settling = std::clamp((.82f - phase) / .56f, 0.f, 1.f);
        ventLevel = jet * jet * settling * settling;

        constexpr std::array fractureRatios {1.f, 2.41f, 4.81f, 8.17f};
        if (due(nextIce))
        {
            icePitch = 152.f + 118.f * weatherEvents.nextFloat();
            iceFall.start(icePitch, .26f + .14f * weather, .37f + .25f * weather, step, fractureRatios);
            nextFracture = .033f + .10f * weatherEvents.nextFloat();
            nextIce = (1.2f + 2.2f * weatherEvents.nextFloat()) / (.68f + .87f * weather);
        }
        if (nextFracture > 0.f && due(nextFracture))
            iceSplinter.start(icePitch * 1.67f, .14f, .18f, step, fractureRatios);
        if (due(nextDrop))
        {
            constexpr std::array ratios {1.f, 1.94f, 3.69f, 5.42f};
            melt.start(760.f + 490.f * weatherEvents.nextFloat(), .12f, .13f, step, ratios);
            const auto gap = weatherEvents.nextFloat();
            nextDrop = (.105f + .67f * gap * gap) / (.71f + .54f * weather);
        }
        const auto fracture = iceFall.tick(), splinter = iceSplinter.tick();
        const auto drops = melt.tick();
        Stereo keyedSound {};
        for (auto& voice : keyed)
        {
            const auto hit = voice.impact.tick();
            keyedSound[0] += hit * (.67f - .25f * voice.pan);
            keyedSound[1] += hit * (.67f + .25f * voice.pan);
        }

        const auto surf = vikSurf(), gust = beachGust();
        Stereo output {};
        for (size_t channel = 0; channel < 2; ++channel)
        {
            auto& side = bands[channel];
            const auto edge = noise();
            const auto low = side.oceanLow.tick(.66f * center + .34f * edge);
            const auto froth = side.foam.tick(.45f * center + .55f * edge);
            const auto water = side.fallingWater.tick(.62f * center + .38f * edge);
            const auto air = side.windAir.tick(.46f * center + .54f * edge);
            const auto body = side.windBody.tick(.68f * center + .32f * edge);
            const auto vapor = side.steam.tick(.39f * center + .61f * edge);
            const auto position = channel == 0 ? -.26f : .26f;
            const Mix source {
                surf.at(surfPosition, static_cast<int>(channel)) * (.66f + .30f * weather) *
                    (.70f + .30f * breaker) + .54f * low * (.20f + .80f * breaker * (1.f + position * stream)) +
                    .24f * froth * (.14f + .31f * breaker + .55f * foamTrail),
                (.36f * water + .40f * low + .10f * froth) * (.71f + .16f * stream + position * .37f),
                (.25f * body + air * (.22f + .19f * weather)) * (.22f + .78f * gustPeak) +
                    whistleSound * (.007f + .016f * weather) +
                    gust.at(gustPosition, static_cast<int>(channel)) * gustPeak * (.20f + .49f * weather),
                fracture * (.75f - position) + splinter * (.70f + position) +
                    drops * (.64f + position) + keyedSound[channel],
                (.20f * (air + .43f * body) * buildup * (1.f - jet) * (.37f + .63f * stream) +
                 ventLevel * (.59f * vapor + .51f * low + .16f * froth) + .018f * water) * (1.f + position * .27f)
            };
            for (size_t layer = 0; layer < source.size(); ++layer)
            {
                const auto sample = source[layer] * mix[layer] * gain;
                output[channel] += sample;
                levels[layer] = std::max(levels[layer], std::abs(sample));
            }
            output[channel] *= .72f;
        }
        surfPosition += fieldRecording::rate * step * (.94f + .09f * weather + .03f * swellStrength);
        if (surfPosition >= surf.frames) surfPosition -= surf.frames;
        gustPosition += fieldRecording::rate * step * (.89f + .22f * gustLevel);
        if (gustPosition >= gust.frames) gustPosition -= gust.frames;
        return output;
    }

    float surfacePhase() const { return swell.phase; }
    float steamLevel() const { return ventLevel; }
    Mix takeLevels() { return std::exchange(levels, {}); }

private:
    float noise() { return 2.f * random.nextFloat() - 1.f; }

    bool due(float& timer) const
    {
        timer -= step;
        return timer <= 0.f;
    }

    struct Filters
    {
        soundscapeDsp::Band oceanLow, foam, fallingWater, windAir, windBody, steam;
    };
    struct IceVoice
    {
        soundscapeDsp::ModalStrike impact;
        float pan = 0.f;
    };

    std::array<Filters, 2> bands;
    std::array<IceVoice, 6> keyed;
    size_t keySlot = 0;
    soundscapeDsp::ModalStrike iceFall, iceSplinter, melt;
    soundscapeDsp::Oscillator swell, ripple, vent, whistle;
    juce::Random random {0x214ea083}, weatherEvents {0x661074a3};
    Mix levels {};
    double surfPosition = 0.0, gustPosition = 0.0;
    float step = 1.f / 48000.f, nextIce = 0.f, nextDrop = 0.f, ventLevel = 0.f;
    float swellPace = 1.f, ventPace = 1.f, swellStrength = 1.f;
    float nextGust = 0.f, gustLevel = 0.f, gustTarget = 0.f, nextFracture = 0.f, icePitch = 152.f;
};
}
