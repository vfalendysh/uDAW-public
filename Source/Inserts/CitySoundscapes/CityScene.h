#pragma once

#include "KyotoRecording.h"
#include "TokyoCrowd.h"
#include "TokyoRail.h"
#include "TokyoSignals.h"

namespace studio::citySoundscapes
{
using soundscapeDsp::Band;
using soundscapeDsp::ModalStrike;
using soundscapeDsp::Oscillator;

class CityScene
{
public:
    explicit CityScene(City selected) : city(selected) {}

    void prepare(float inverseRate)
    {
        step = inverseRate;
        Oscillator::prepare();
#if !defined(UDAW_CITY_KYOTO)
        if (city == City::tokyo)
        {
            rail.prepare(step);
            for (auto& train : platforms) train.prepare(step);
            crowd.prepare(step);
            streetBlend.reset(1.0 / step, .03);
            for (auto& blend : signalBlends) blend.reset(1.0 / step, .03);
        }
#endif
        waterAir.prepare(520.f, 3700.f, step);
        leaves.prepare(330.f, 6700.f, step);
        reset();
    }

    void reset()
    {
        source = 0x65a168f1u;
        gardenActivity.setSeed(0x7ed4c125);
        gardenRecordingTiming.setSeed(0x4bb27c16);
        travel = slowActivity = {};
#if !defined(UDAW_CITY_KYOTO)
        if (city == City::tokyo)
        {
            rail.reset();
            for (auto& train : platforms) train.reset();
            streetBlend.setCurrentAndTargetValue(streetBlend.getTargetValue());
            for (auto& blend : signalBlends) blend.setCurrentAndTargetValue(blend.getTargetValue());
            for (auto& signal : freeSignals) signal.reset();
            crossingChimes.reset();
            crowd.reset();
            trafficPosition = 0.0;
        }
#endif
        crosswalkPhase = crosswalkCrowdPosition = 0.0;
        wasCrossing = hasRenderedTokyo = false;
        gardenLoops.fill(0.0);
        gardenEvents.fill(-1.0);
        nextGardenEvent.fill(.12);
        waterAir.reset();
        leaves.reset();
        knocks = bambooReturn = drops = bells = {};
        nextBambooReturn = 0.f;
        nextKnock = .14f;
        nextDrop = .24f;
        nextBell = .065f;
        bellIndex = 0;
        scenePhase = 0.f;
        dropPan = 0.f;
        levels = {};
    }

    using Stereo = std::array<float, 2>;

    void setTokyoChoices(SignalVoice voice, TrainType type, EventRate trains, EventRate calls, bool station = false)
    {
        for (size_t index = 0; index < signalBlends.size(); ++index)
        {
            auto& blend = signalBlends[index];
            const auto target = index == static_cast<size_t>(voice) ? 1.f : 0.f;
            if (!hasRenderedTokyo)
                blend.setCurrentAndTargetValue(target);
            else if (target != blend.getTargetValue())
            {
                if (target > 0.f && blend.getCurrentValue() == 0.f) freeSignals[index].reset();
                blend.setTargetValue(target);
            }
        }
        if (station != busyStation)
        {
            busyStation = station;
            if (busyStation)
                for (auto& train : platforms) train.reset();
            else
                rail.reset();
        }
        if (!busyStation) rail.choose(type);
        trainCadence = eventCadence(trains);
        signalCadence = eventCadence(calls);
    }

    void setCrosswalk(bool enabled)
    {
        if (!hasRenderedTokyo)
            streetBlend.setCurrentAndTargetValue(enabled ? 1.f : 0.f);
        else
            streetBlend.setTargetValue(enabled ? 1.f : 0.f);
    }

    Stereo render(const std::array<float, 3>& mix, float speed, float gain, float traffic = 0.f,
                  float field = 0.f, float wind = 0.f, float chatter = 0.f)
    {
        if (gain < .00001f) return {};
        const auto noise = random();
        const auto other = random();
        const auto movement = travel.tick(step * (.048f + .12f * speed));
        scenePhase = travel.phase;
        const auto activity = slowActivity.tick(step / (city == City::tokyo ? 83.f : 107.f));
        Stereo output {};
#if !defined(UDAW_CITY_KYOTO)
        if (city == City::tokyo)
        {
            if (busyStation)
            {
                for (size_t i = 0; i < platforms.size(); ++i)
                {
                    const auto train = platforms[i].tick(speed, i == 0 ? noise : random(), i == 0 ? other : random(), trainCadence);
                    addTrain(output, train, mix[0] * gain);
                }
            }
            else
            {
                const auto train = rail.tick(speed, noise, other, trainCadence);
                addTrain(output, train, mix[0] * gain);
            }

            renderTokyoStreet(output, mix, speed, gain, traffic, activity);
        }
#endif
#if !defined(UDAW_CITY_TOKYO)
        if (city == City::kyoto)
        {
            if (field > 0.f || wind > 0.f || chatter > 0.f)
                renderGarden(output, mix, speed, gain, field, wind * (1.f + .20f * activity), chatter * (1.f - .21f * activity));
            const auto synthGain = gain * (1.f - field);
            constexpr std::array bambooRatios {1.f, 2.23f, 3.68f, 5.27f};
            if (due(nextKnock))
            {
                bambooPitch = 204.f + 39.f * gardenActivity.nextFloat();
                knocks.start(bambooPitch, .28f, .245f, step, bambooRatios);
                nextBambooReturn = .085f + .065f * gardenActivity.nextFloat();
                nextKnock = (3.4f + 4.3f * gardenActivity.nextFloat()) / (.70f + .63f * speed);
            }
            if (nextBambooReturn > 0.f && due(nextBambooReturn))
                bambooReturn.start(bambooPitch * .81f, .083f, .11f, step, bambooRatios);

            const auto rustle = .14f * leaves.tick(noise) * (.62f + .28f * movement + .10f * movement * movement);
            add(output, 0, knocks.tick() + bambooReturn.tick(), -.49f, mix[0] * synthGain);
            add(output, 0, rustle, -.37f + .23f * movement, mix[0] * synthGain);

            if (due(nextDrop))
            {
                constexpr std::array dropRatios {1.f, 1.79f, 3.26f, 4.73f};
                const auto pitch = 720.f + 490.f * gardenActivity.nextFloat();
                drops.start(pitch, .095f + .055f * gardenActivity.nextFloat(), .09f, step, dropRatios);
                dropPan = .27f + .34f * gardenActivity.nextFloat();
                const auto interval = gardenActivity.nextFloat();
                nextDrop = (.085f + .46f * interval * interval) / (.74f + .54f * speed);
            }
            add(output, 1, .285f * waterAir.tick(other) * (.75f + .25f * movement), .35f, mix[1] * synthGain);
            add(output, 1, drops.tick(), dropPan, mix[1] * synthGain);

            if (due(nextBell))
            {
                constexpr std::array bellRatios {1.f, 1.48f, 2.16f, 3.49f};
                constexpr std::array pitches {196.f, 147.f, 174.61f};
                const auto force = .23f + .15f * gardenActivity.nextFloat();
                bells.start(pitches[bellIndex % pitches.size()], force, 6.1f + 1.4f * gardenActivity.nextFloat(),
                            step, bellRatios);
                ++bellIndex;
                nextBell = (6.8f + 5.7f * gardenActivity.nextFloat()) / (.71f + .64f * speed);
            }
            add(output, 2, bells.tick(), .23f, mix[2] * synthGain);
        }
#endif
        return output;
    }

    float phase() const { return scenePhase; }
    std::array<TokyoRail::Display, 3> trainView() const
    {
        if (busyStation) return {platforms[0].view(), platforms[1].view(), platforms[2].view()};
        auto hidden = TokyoRail::Display{};
        hidden.visible = false;
        return {rail.view(), hidden, hidden};
    }

    bool atBusyStation() const { return busyStation; }

    std::array<float, 3> takeLevels() { return std::exchange(levels, {}); }

    float random()
    {
        source ^= source << 13;
        source ^= source >> 17;
        source ^= source << 5;
        return static_cast<float>(source >> 8) / 8388608.f - 1.f;
    }

private:
#if !defined(UDAW_CITY_KYOTO)
    void renderTokyoStreet(Stereo& output, const std::array<float, 3>& mix, float speed, float gain, float traffic, float activity)
    {
        hasRenderedTokyo = true;
        const auto crossingMix = streetBlend.getNextValue();
        const auto freeMix = 1.f - crossingMix;
        auto trafficGain = .48f * traffic * gain * (1.f + .12f * activity * crossingMix);
        const auto signalGain = mix[2] * gain;
        const auto crowdGain = mix[1] * gain * (1.f - .16f * activity);
        float crossingSignalGain = 0.f;
        double signalPosition = 0.0;
        if (crossingMix > 0.f)
        {
            if (crosswalkPhase == 0.0) crosswalkPeriod = 12.0 + 20.0 / signalCadence;
            const auto position = static_cast<float>(crosswalkPhase);
            const auto walk = std::clamp(std::min((position - 7.f) / 2.f, (21.f - position) / 2.f), 0.f, 1.f);
            const auto active = position >= 8.f && position < 20.f;
            if (active && !wasCrossing) crossingChimes.restartCrossing();
            wasCrossing = active;
            signalPosition = (crosswalkPhase - 8.0) * tokyoRecording::rate;
            crossingSignalGain = signalGain * crossingMix *
                std::clamp(std::min(position - 8.f, 20.f - position) * 5.f, 0.f, 1.f);
            trafficGain *= 1.f - .88f * walk * crossingMix;
            addLoop(output, tokyoRecording::crosswalkCrowd(), crosswalkCrowdPosition,
                    .55f * crowdGain * crossingMix * (.17f + .83f * walk), 1);
            crosswalkPhase += step;
            if (crosswalkPhase >= crosswalkPeriod)
            {
                crosswalkPhase -= crosswalkPeriod;
                // Apply rate changes at the next cycle boundary so the current walk phase can finish.
                crosswalkPeriod = 12.0 + 20.0 / signalCadence;
            }
        }
        else
        {
            crosswalkPhase = 0.0;
            wasCrossing = false;
        }
        if (freeMix > 0.f)
        {
            crowd.render(speed, [&](float sample, float pan) {
                add(output, 1, sample, pan, crowdGain * freeMix);
            });
        }
        if (traffic > 0.f)
        {
            const auto recording = tokyoRecording::streetTraffic();
            for (int channel = 0; channel < recording.channels; ++channel)
                output[channel] += trafficGain * recording.at(trafficPosition, channel);
            trafficPosition += tokyoRecording::rate * step;
            if (trafficPosition >= recording.frames) trafficPosition -= recording.frames;
        }

        // Keep each signal alive during its fade so changing the type cannot cut a playing waveform.
        for (size_t index = 0; index < signalBlends.size(); ++index)
        {
            const auto blend = signalBlends[index].getNextValue();
            if (blend <= 0.f) continue;
            if (freeMix > 0.f)
            {
                const auto call = freeSignals[index].tick(step, speed, signalCadence);
                add(output, 2, call.sample, call.pan, signalGain * freeMix * blend);
            }
            if (!wasCrossing) continue;
            if (index == static_cast<size_t>(SignalVoice::chimes))
            {
                const auto call = crossingChimes.tick(step, speed, 1.f);
                add(output, 2, call.sample, call.pan, crossingSignalGain * blend);
            }
            else
                addRecording(output, tokyoRecording::crossingSignal(index == static_cast<size_t>(SignalVoice::cuckoo)),
                             signalPosition, .53f * crossingSignalGain * blend, 2);
        }
    }
#endif

    bool due(float& countdown)
    {
        countdown -= step;
        return countdown <= 0.f;
    }

    void addLoop(Stereo& output, tokyoRecording::Sample sample, double& position, float gain, size_t layer)
    {
        if (gain <= 0.f) return;
        addRecording(output, sample, position, gain, layer);
        position += tokyoRecording::rate * step;
        if (position >= sample.frames) position -= sample.frames;
    }

    void addRecording(Stereo& output, tokyoRecording::Sample sample, double position, float gain, size_t layer)
    {
        if (position < 0.0 || position >= sample.frames) return;
        for (int channel = 0; channel < sample.channels; ++channel)
        {
            const auto value = gain * sample.at(position, channel);
            output[channel] += value;
            levels[layer] = std::max(levels[layer], std::abs(value));
        }
    }

    void playGardenEvent(Stereo& output, size_t event, GardenRecording recording, size_t layer,
                         float gain, float pan, float speed, float interval)
    {
        if (gain <= 0.f) return;
        auto& position = gardenEvents[event];
        if (position < 0.0)
        {
            nextGardenEvent[event] -= step;
            if (nextGardenEvent[event] > 0.0) return;
            position = 0.0;
        }
        const auto sample = gardenRecording(recording);
        add(output, layer, sample.at(position), pan, gain);
        position += tokyoRecording::rate * step;
        if (position >= sample.frames)
        {
            position = -1.0;
            nextGardenEvent[event] = interval * (.68 + .64 * gardenRecordingTiming.nextDouble()) / (.76 + .48 * speed);
        }
    }

    void renderGarden(Stereo& output, const std::array<float, 3>& mix, float speed,
                      float gain, float field, float wind, float chatter)
    {
        addLoop(output, gardenRecording(GardenRecording::water), gardenLoops[0], .36f * field * mix[1] * gain, 1);
        addLoop(output, gardenRecording(GardenRecording::wind), gardenLoops[1], .23f * wind * gain, 0);
        playGardenEvent(output, 0, GardenRecording::bamboo, 0, .46f * field * mix[0] * gain, -.44f, speed, 5.f);
        playGardenEvent(output, 1, GardenRecording::bowl, 2, .43f * field * mix[2] * gain, .18f, speed, 10.f);
        playGardenEvent(output, 2, GardenRecording::chatter, 2, .24f * chatter * gain, .34f, speed, 12.f);
        playGardenEvent(output, 3, GardenRecording::floor, 0, .16f * chatter * gain, -.28f, speed, 17.f);
    }

    void addTrain(Stereo& output, const TokyoRail::Output& train, float gain)
    {
        for (size_t channel = 0; channel < output.size(); ++channel)
        {
            const auto sample = (train.rolling[channel] + train.joints[channel]) * gain;
            output[channel] += sample;
            levels[0] = std::max(levels[0], std::abs(sample));
        }
    }

    void add(Stereo& output, size_t layer, float value, float pan, float gain)
    {
        const auto sample = value * gain;
        output[0] += sample * (.68f - .31f * pan);
        output[1] += sample * (.68f + .31f * pan);
        levels[layer] = std::max(levels[layer], std::abs(sample));
    }

    const City city;
    bool hasRenderedTokyo = false, wasCrossing = false;
    juce::SmoothedValue<float> streetBlend;
    std::array<juce::SmoothedValue<float>, 3> signalBlends {
        juce::SmoothedValue<float>{1.f}, juce::SmoothedValue<float>{0.f}, juce::SmoothedValue<float>{0.f}
    };
    double crosswalkPhase = 0.0, crosswalkPeriod = 32.0, crosswalkCrowdPosition = 0.0;
    std::array<double, 2> gardenLoops {};
    std::array<double, 4> gardenEvents {}, nextGardenEvent {};
    juce::Random gardenRecordingTiming {0x4bb27c16};
    uint32_t source = 0x65a168f1u;
    float step = 1.f / 48000.f, scenePhase = 0.f;
    Oscillator travel, slowActivity;
    Band waterAir, leaves;
    ModalStrike knocks, bambooReturn, drops, bells;
    TokyoRail rail;
    std::array<TokyoRail, 3> platforms {TokyoRail(0), TokyoRail(1), TokyoRail(2)};
    bool busyStation = false;
    std::array<TokyoSignals, 3> freeSignals {
        TokyoSignals{SignalVoice::chimes}, TokyoSignals{SignalVoice::piyo}, TokyoSignals{SignalVoice::cuckoo}
    };
    TokyoSignals crossingChimes;
    TokyoCrowd crowd;
    double trafficPosition = 0.0;
    juce::Random gardenActivity {0x7ed4c125};
    float trainCadence = 1.f, signalCadence = 1.f;
    float nextKnock = 0.f, nextBambooReturn = 0.f, bambooPitch = 200.f;
    float nextDrop = 0.f, nextBell = 0.f, dropPan = 0.f;
    size_t bellIndex = 0;
    std::array<float, 3> levels {};
};
}
