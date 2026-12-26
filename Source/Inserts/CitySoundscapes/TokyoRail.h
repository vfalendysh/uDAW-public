#pragma once

#include "CityPresets.h"
#include "TokyoRailCrossings.h"
#include "TokyoRailPropagation.h"
#include "TokyoRailRecording.h"
#include "../../Shared/Dsp/SoundscapeDsp.h"

namespace studio::citySoundscapes
{
class TokyoRail
{
public:
    struct Display
    {
        float position = .43f;
        bool express = false, westbound = false, visible = true;
    };

    using Output = TokyoRailPropagation::Output;

    explicit TokyoRail(int stationTrack = -1) : platform(stationTrack) {}

    void prepare(float inverseRate)
    {
        step = inverseRate;
        rumble.prepare(14.f, 215.f, step);
        scrape.prepare(175.f, 4380.f, step);
        airflow.prepare(285.f, 6200.f, step);
        rollingLowpass = lowpassCoefficient(950.f);
        propagation.prepare(1.0 / step, rangeAt(expressPathLength * .5 + expressCarSpacing, true));
        for (size_t joint = 0; joint < jointPaths.size(); ++joint)
        {
            const auto position = TokyoRailCrossings::position(joint);
            const auto distance = rangeAt(position, false);
            const auto cutoff = 750.f + 4600.f * static_cast<float>(40.0 / (40.0 + distance));
            jointPaths[joint] = {propagation.delayFrames(distance), gainAt(distance), panAt(position, distance),
                                 lowpassCoefficient(cutoff)};
        }
        reset();
    }

    void reset()
    {
        traffic.setSeed(0x3b5af702 + (platform + 1) * 3571);
        impacts.setSeed(0x6d44b741 + (platform + 1) * 3769);
        passCount = 0;
        elapsed = remainingGap = 0.0;
        propagation.reset();
        jointVoices = {};
        trainView = {};
        trainView.visible = platform < 0;
        initialDelay = platform < 0 ? 0.0 : platform * 1.45;
        needsPass = true;
        cars = {};
        rumble.reset();
        scrape.reset();
        airflow.reset();
    }

    void choose(TrainType type)
    {
        if (selection == type) return;
        selection = type;
        needsPass = true;
    }

    Display view() const { return trainView; }

    Output tick(float motion, float noise, float detail, float cadence)
    {
        if (needsPass)
        {
            initialDelay -= step;
            if (initialDelay > 0.0) return propagation.listen();
            startPass(motion, true);
        }
        if (elapsed >= duration)
        {
            trainView.position = trainView.westbound ? 0.f : 1.f;
            remainingGap -= step * cadence;
            trainView.visible = false;
            if (remainingGap > 0.0) return propagation.listen();
            startPass(motion, false);
        }

        const auto [progress, movement, airRelease] = positionAt(elapsed);
        trainView.position = static_cast<float>(trainView.westbound ? 1.0 - progress : progress);
        if (!trainView.express)
        {
            crossings.advance(progress * TokyoRailCrossings::pathLength, trainView.westbound, [&](size_t joint, size_t axle) {
                strikeJoint(joint, axle, movement);
            });
            emitJoints();
        }
        emitRolling(progress, movement, airRelease, noise, detail);
        elapsed += step;
        return propagation.listen();
    }

private:
    struct Position
    {
        double progress;
        float movement = 1.f, airRelease = 0.f;
    };

    Position positionAt(double time) const
    {
        if (platform < 0 || trainView.express) return {time / duration};

        const auto leg = travelTime * .75;
        if (time < leg)
        {
            const auto t = time / leg;
            return {.5 * t * (2.0 - t), static_cast<float>(1.0 - t), static_cast<float>(.07 * t * t)};
        }
        if (time < leg + dwell)
            return {.5, 0.f, .085f * std::max(0.f, 1.f - static_cast<float>((time - leg) / .70))};
        const auto t = (time - leg - dwell) / leg;
        return {.5 + .5 * t * t, static_cast<float>(t)};
    }

    static constexpr double closestTrack = 8.0, expressPathLength = 360.0, expressCarSpacing = 30.0;

    float lowpassCoefficient(float cutoff) const noexcept
    {
        return -std::expm1(-juce::MathConstants<float>::twoPi * cutoff * step);
    }

    void emitRolling(double progress, float movement, float airRelease, float noise, float detail)
    {
        const auto express = trainView.express;
        const auto bed = tokyoRecording::rolling(express);
        const auto edge = static_cast<float>(std::clamp(10.0 * std::min(progress, 1.0 - progress), 0.0, 1.0));
        const auto along = (progress - .5) * (express ? expressPathLength : TokyoRailCrossings::pathLength);
        const auto spacing = express ? expressCarSpacing : TokyoRailCrossings::carLength;
        const auto low = rumble.tick(noise);
        const auto wind = airflow.tick(.68f * detail + .32f * noise);
        const auto metal = scrape.tick(detail);
        for (size_t car = 0; car < cars.size(); ++car)
        {
            auto& rolling = cars[car];
            const auto carPosition = along + (1.0 - static_cast<double>(car)) * spacing;
            const auto position = trainView.westbound ? -carPosition : carPosition;
            const auto distance = rangeAt(position, express);
            auto sample = .68f * bed.at(rolling.cursor) * movement + .11f * low * movement;
            const auto speed = express ? 1.f : std::lerp(.3f, 1.f, movement);
            rolling.cursor += step * tokyoRecording::rate * rolling.rate * speed;
            if (rolling.cursor >= bed.frames) rolling.cursor -= bed.frames;
            if (express)
                sample += (car == 0 ? .48f : car + 1 == cars.size() ? .36f : .24f) * wind;
            else
                sample += airRelease * wind + (platform >= 0 ? .15f * (1.f - movement) * movement * metal : 0.f);
            rolling.low += rollingLowpass * (sample - rolling.low);
            sample = std::lerp(rolling.low, sample, static_cast<float>(24.0 / (24.0 + distance)));
            propagation.sendMoving(car, distance, passLevel * edge * edge * gainAt(distance) * sample, panAt(position, distance));
        }
    }

    double rangeAt(double position, bool express) const noexcept
    {
        const auto lateral = platform >= 0 ? closestTrack + platform * 8.0 : express ? 12.0 : closestTrack;
        return std::sqrt(position * position + lateral * lateral);
    }

    static float gainAt(double distance) noexcept { return static_cast<float>(closestTrack / distance); }

    float panAt(double position, double distance) const noexcept
    {
        const auto direction = static_cast<float>(position / distance);
        return platform < 0 ? direction * .87f : direction * .59f + (platform - 1) * .29f;
    }

    void startPass(float motion, bool alreadyApproaching)
    {
        const auto first = passCount == 0;
        const auto express = platform >= 0 ? platform == 2 : selection == TrainType::shinkansen ||
            (selection == TrainType::mixed && (passCount == 1 || (!first && traffic.nextFloat() < .37f)));
        trainView.express = express;
        trainView.westbound = platform >= 0 ? platform == 1 : !first && !alreadyApproaching && traffic.nextBool();
        trainView.visible = true;
        ++passCount;
        const auto pace = .69f + .67f * motion;
        const auto localSpeed = (40.0 / 3.6) * std::lerp(.72, 1.28, static_cast<double>(motion));
        const auto expressSpeed = express ? std::lerp(205.0, 305.0, .82 * motion + .18 * traffic.nextFloat()) / 3.6 : 0.0;
        duration = express ? expressPathLength / expressSpeed : TokyoRailCrossings::pathLength / localSpeed;
        remainingGap = (13.5f + 34.f * traffic.nextFloat()) / pace;
        if (platform >= 0)
        {
            travelTime = duration;
            dwell = express ? 0.0 : 2.7 + 4.9 * traffic.nextFloat();
            duration = express ? travelTime : travelTime * 1.5 + dwell;
            remainingGap = (4.5 + (platform == 2 ? 18.0 : 12.0) * traffic.nextFloat()) / pace;
            const auto leg = travelTime * .75;
            elapsed = first ? (platform == 0 ? leg * .45 : platform == 1 ? leg + dwell - .55 : .17 * duration) : 0.0;
        }
        else
            elapsed = 0.0;
        jointVoices = {};
        propagation.beginPass();
        crossings.reset(positionAt(elapsed).progress * TokyoRailCrossings::pathLength);
        passLevel = first || alreadyApproaching ? 1.f : .57f + .43f * traffic.nextFloat();
        // Give each car a separate starting point and a slightly different rolling texture.
        const auto recording = tokyoRecording::rolling(express);
        const auto rollingRate = .91f + .18f * traffic.nextFloat();
        for (auto& car : cars)
            car = {static_cast<double>(impacts.nextFloat()) * recording.frames, rollingRate * (.95f + .10f * impacts.nextFloat()), 0.f};
        if (platform >= 0) passLevel *= platform == 0 ? .60f : platform == 1 ? .49f : .46f;
        needsPass = false;
    }

    struct RollingCar
    {
        double cursor = 0.0;
        float rate = 1.f, low = 0.f;
    };

    struct JointPath
    {
        size_t delay = 0;
        float gain = 0.f, pan = 0.f, lowpass = 0.f;
    };

    struct JointVoice
    {
        double cursor = 0.0, stride = 0.0;
        float gain = 0.f, low = 0.f;
        int recording = 0;
    };

    void strikeJoint(size_t joint, size_t axle, float movement)
    {
        const auto strength = (axle % 2 == 0 ? 1.f : .74f) * std::lerp(.47f, 1.f, movement);
        jointVoices[joint] = {0.0, step * tokyoRecording::rate * (.86f + .28f * impacts.nextFloat()),
                              .34f * strength * (.8f + .2f * impacts.nextFloat()), 0.f,
                              impacts.nextInt(tokyoRecording::impactCount)};
    }

    void emitJoints()
    {
        for (size_t joint = 0; joint < jointVoices.size(); ++joint)
        {
            auto& voice = jointVoices[joint];
            if (voice.stride == 0.0) continue;
            const auto& path = jointPaths[joint];
            const auto raw = voice.gain * tokyoRecording::impact(voice.recording).at(voice.cursor);
            voice.low += path.lowpass * (raw - voice.low);
            propagation.sendJoint(path.delay, passLevel * path.gain * voice.low, path.pan);
            voice.cursor += voice.stride;
            if (voice.cursor >= tokyoRecording::impactFrames) voice = {};
        }
    }

    const int platform;
    TrainType selection = TrainType::mixed;
    bool needsPass = true;
    Display trainView;
    juce::Random traffic {0x3b5af702}, impacts {0x6d44b741};
    uint32_t passCount = 0;
    double elapsed = 0., duration = 1., remainingGap = 0.;
    double initialDelay = 0., travelTime = 1., dwell = 0.;
    float rollingLowpass = 0.f, step = 1.f / 48000.f, passLevel = 1.f;
    TokyoRailCrossings crossings;
    TokyoRailPropagation propagation;
    std::array<RollingCar, TokyoRailCrossings::carCount> cars {};
    std::array<JointPath, TokyoRailCrossings::jointCount> jointPaths {};
    std::array<JointVoice, TokyoRailCrossings::jointCount> jointVoices {};
    soundscapeDsp::Band rumble, scrape, airflow;
};
}
