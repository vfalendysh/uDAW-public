#pragma once

#include "CrossingCall.h"

namespace studio::citySoundscapes
{
class TokyoSignals
{
public:
    explicit TokyoSignals(SignalVoice selected = SignalVoice::chimes) : voice(selected) {}

    void reset()
    {
        blockActivity.setSeed(0x64c7a183);
        bell = {};
        resetCalls();
    }

    void choose(SignalVoice next)
    {
        if (voice == next) return;
        voice = next;
        resetCalls();
    }

    void restartCrossing()
    {
        bell = {};
        resetCalls();
    }

    CrossingCall::Output tick(float step, float motion, float cadence)
    {
        if (voice == SignalVoice::chimes)
        {
            nextChime -= step * (waitingForPhrase ? cadence : 1.f);
            if (nextChime <= 0.)
            {
                waitingForPhrase = false;
                constexpr std::array pitches {684.f, 576.f, 768.f};
                constexpr std::array ratios {1.f, 2.05f, 3.42f, 5.09f};
                bell.start(pitches[static_cast<size_t>(pitchIndex)], chimeLevel, .42f, step, ratios);
                pitchIndex = (pitchIndex + 1) % static_cast<int>(pitches.size());
                if (--remainingChimes == 0)
                {
                    waitingForPhrase = true;
                    nextChime = (10.5 + 24.0 * blockActivity.nextDouble()) / (.82 + .38 * motion);
                    remainingChimes = 1 + blockActivity.nextInt(3);
                    pitchIndex = blockActivity.nextInt(3);
                    chimeLevel = .135f + .094f * blockActivity.nextFloat();
                }
                else
                    nextChime = (.36 + .22 * blockActivity.nextDouble()) / (.68 + .59 * motion);
            }
            return {bell.tick(), .44f};
        }

        if (crossingTime <= 0.)
        {
            crossingGap -= step * cadence;
            if (crossingGap > 0.) return {bell.tick(), .44f};
            crossingTime = 2.9 + 5.7 * blockActivity.nextDouble();
            crossingGap = (9.0 + 23.0 * blockActivity.nextDouble()) / (.81 + .40 * motion);
            crossing.reset();
            crossLevel = .63f + .37f * blockActivity.nextFloat();
        }
        crossingTime -= step;
        const auto call = crossing.tick(voice, step, motion);
        const auto fade = std::clamp(static_cast<float>(crossingTime * 5.0), 0.f, 1.f);
        return {crossLevel * fade * call.sample + bell.tick(), call.pan};
    }

private:
    void resetCalls()
    {
        crossing.reset();
        crossingTime = 4.3;
        crossingGap = 13.7;
        crossLevel = 1.f;
        nextChime = .065;
        waitingForPhrase = false;
        remainingChimes = 3;
        pitchIndex = 0;
        chimeLevel = .21f;
    }

    SignalVoice voice;
    juce::Random blockActivity {0x64c7a183};
    soundscapeDsp::ModalStrike bell;
    CrossingCall crossing;
    double crossingTime = 0., crossingGap = 0., nextChime = 0.;
    bool waitingForPhrase = false;
    int remainingChimes = 0, pitchIndex = 0;
    float crossLevel = 1.f, chimeLevel = .21f;
};
}
