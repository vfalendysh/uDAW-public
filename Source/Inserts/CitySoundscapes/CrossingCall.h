#pragma once

#include "CityPresets.h"
#include "../../Shared/Dsp/SoundscapeDsp.h"

namespace studio::citySoundscapes
{
// Inspired by Japan's alternating calls from opposite ends of a crossing.
class CrossingCall
{
public:
    void reset()
    {
        elapsed = 0.f;
        answer = false;
    }

    struct Output { float sample, pan; };

    Output tick(SignalVoice voice, float step, float motion)
    {
        const auto position = elapsed - .048f;
        float sample = 0.f;
        if (voice == SignalVoice::piyo)
        {
            sample = chirp(position);
            if (answer) sample += chirp(position - .194f);
        }
        else
        {
            sample = sweep(position, .075f, 842.f, 756.f);
            if (answer) sample += sweep(position - .094f, .064f, 842.f, 756.f);
            sample += .89f * sweep(position - (answer ? .185f : .114f), .205f, 645.f, 584.f);
        }

        const auto pan = answer ? .82f : -.82f;
        elapsed += step;
        const auto period = .92f - .22f * motion;
        if (elapsed >= period)
        {
            elapsed -= period;
            answer = !answer;
        }
        return {.23f * sample, pan};
    }

private:
    static float sweep(float time, float length, float start, float end)
    {
        if (time < 0.f || time >= length) return 0.f;
        const auto progress = time / length;
        const auto envelope = std::min({1.f, progress * 14.f, (1.f - progress) * 4.f});
        const auto phase = time * std::lerp(start, end, .5f * progress);
        return envelope * envelope * (.92f * soundscapeDsp::Oscillator::sine(phase) +
                                       .08f * soundscapeDsp::Oscillator::sine(2.f * phase));
    }

    static float chirp(float time)
    {
        // A brief rising leading tone and a longer descending whistle.
        return .48f * sweep(time, .028f, 1940.f, 2730.f) +
               sweep(time - .015f, .129f, 2650.f, 1670.f);
    }

    float elapsed = 0.f;
    bool answer = false;
};
}
