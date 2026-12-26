#pragma once

#include "../../Shared/Dsp/SoundscapeDsp.h"

namespace studio::citySoundscapes
{

class TokyoCrowd
{
public:
    void prepare(float inverseRate)
    {
        step = inverseRate;
        for (size_t i = 0; i < talkers.size(); ++i)
        {
            auto& talker = talkers[i];
            const auto offset = static_cast<float>(i);
            talker.body.prepare(108.f + 12.f * offset, 378.f + 32.f * offset, step);
            talker.middle.prepare(420.f + 39.f * offset, 1010.f + 85.f * offset, step);
            talker.air.prepare(1280.f + 46.f * offset, 2540.f + 95.f * offset, step);
        }
    }

    void reset()
    {
        timing.setSeed(0x569ab982);
        excitation.setSeed(0x2deb41a8);
        shiftIn = 8.1f;
        level = targetLevel = 1.f;
        pan = targetPan = 0.f;
        for (size_t i = 0; i < talkers.size(); ++i)
        {
            auto& talker = talkers[i];
            talker.body.reset();
            talker.middle.reset();
            talker.air.reset();
            talker.phraseIn = .04f + .047f * static_cast<float>(i);
            talker.syllableIn = talker.level = talker.targetLevel = 0.f;
            talker.tone = talker.targetTone = .5f;
            talker.speaking = false;
        }
    }

    void render(float motion, auto&& add)
    {
        shiftIn -= step;
        if (shiftIn <= 0.f)
        {
            targetLevel = .57f + .53f * timing.nextFloat();
            targetPan = .34f * (timing.nextFloat() - .5f);
            shiftIn = (7.f + 22.f * timing.nextFloat()) / (.76f + .52f * motion);
        }
        level += .58f * step * (targetLevel - level);
        pan += .42f * step * (targetPan - pan);
        constexpr std::array positions {-.78f, -.45f, -.16f, .17f, .47f, .76f};
        const auto pace = .78f + .49f * motion;
        for (size_t i = 0; i < talkers.size(); ++i)
        {
            auto& talker = talkers[i];
            talker.phraseIn -= step;
            if (talker.phraseIn <= 0.f)
            {
                talker.speaking = !talker.speaking;
                talker.phraseIn = talker.speaking ? (.72f + 2.1f * timing.nextFloat()) / pace
                                                : (.19f + .88f * timing.nextFloat()) / pace;
                talker.syllableIn = 0.f;
                talker.targetLevel = 0.f;
            }
            talker.syllableIn -= step;
            if (talker.speaking && talker.syllableIn <= 0.f)
            {
                const auto stress = timing.nextFloat();
                talker.targetLevel = .13f + .80f * stress * stress;
                talker.targetTone = timing.nextFloat();
                talker.syllableIn = (.085f + .19f * timing.nextFloat()) / pace;
            }
            talker.level += step * (talker.targetLevel > talker.level ? 43.f : 22.f) * (talker.targetLevel - talker.level);
            talker.tone += step * 19.f * (talker.targetTone - talker.tone);

            // Filter each talker separately and overlap their speech envelopes.
            const auto noise = 2.f * excitation.nextFloat() - 1.f;
            const auto body = talker.body.tick(noise);
            const auto middle = talker.middle.tick(noise);
            const auto air = talker.air.tick(noise);
            const auto texture = body * (.68f - .30f * talker.tone) +
                                 middle * (.18f + .49f * talker.tone) +
                                 air * (.055f + .15f * talker.tone * talker.tone);
            add(.145f * texture * talker.level * level, positions[i] + pan);
        }
    }

private:
    struct Talker
    {
        soundscapeDsp::Band body, middle, air;
        float phraseIn = 0.f, syllableIn = 0.f;
        float level = 0.f, targetLevel = 0.f, tone = .5f, targetTone = .5f;
        bool speaking = false;
    };

    std::array<Talker, 6> talkers;
    juce::Random timing {0x569ab982}, excitation {0x2deb41a8};
    float step = 1.f / 48000.f, shiftIn = 0.f;
    float level = 1.f, targetLevel = 1.f, pan = 0.f, targetPan = 0.f;
};
}
