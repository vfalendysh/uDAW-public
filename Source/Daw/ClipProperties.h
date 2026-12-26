#pragma once

#include "Session.h"

struct ClipProperties
{
    explicit ClipProperties(const Clip& clip)
        : gain(clip.gain), inverted(clip.invertedPolarity), fadeIn(clip.fadeIn), fadeOut(clip.fadeOut),
          fadeInOffset(clip.fadeInOffset), fadeOutOffset(clip.fadeOutOffset), fadeInShape(clip.fadeInShape),
          fadeOutShape(clip.fadeOutShape), envelope(clip.gainEnvelope)
    {
    }

    void apply(Clip& clip) const
    {
        clip.gain = gain;
        clip.invertedPolarity = inverted;
        clip.fadeIn = fadeIn;
        clip.fadeOut = fadeOut;
        clip.fadeInOffset = fadeInOffset;
        clip.fadeOutOffset = fadeOutOffset;
        clip.fadeInShape = fadeInShape;
        clip.fadeOutShape = fadeOutShape;
        clip.gainEnvelope = envelope;
        clip.normalizeFades();
    }

private:
    float gain;
    bool inverted;
    double fadeIn, fadeOut, fadeInOffset, fadeOutOffset;
    FadeShape fadeInShape, fadeOutShape;
    Envelope envelope;
};
