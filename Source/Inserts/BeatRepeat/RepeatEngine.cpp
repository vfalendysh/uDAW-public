#include "RepeatEngine.h"

namespace studio::repeat
{
namespace
{
float taper(float x)
{
    const auto t = std::clamp(x, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
}

void RepeatEngine::prepare(double sampleRate)
{
    rate = sampleRate;
    for (auto& ring : capture) ring.prepare(rate, 2.4);
    blend.reset(rate, .01);
    discard();
}

void RepeatEngine::discard()
{
    for (auto& ring : capture) ring.discard();
    armed = false;
    hit = -1;
    releaseLeft = 0;
    last = {};
}

void RepeatEngine::release()
{
    if (hit >= 0) releaseLeft = fade;
    hit = -1;
    armed = false;
}

void RepeatEngine::startHit(Settings settings, double advance)
{
    if (hit == 7)
    {
        release();
        return;
    }
    if (armed)
    {
        sourceFrames = std::max(1, juce::roundToInt(settings.grid / advance));
        if (capture[write].ready() < sourceFrames)
        {
            // With no pre-roll, let a complete slice pass before repeating it.
            boundary += settings.grid;
            return;
        }
        write = 1 - write;
        capture[write].discard();
        armed = false;
        releaseLeft = 0;
        level = 1;
    }
    else level *= 1.f - settings.decay;

    ++hit;
    age = 0;
    const auto spacing = settings.length(hit);
    fade = juce::roundToInt(std::min(settings.fade * rate, .25 * std::min<double>(sourceFrames, spacing / advance)));
    // Accumulate beats, not rounded frame counts. Changes in the host clock
    // alter the following boundary without changing the recorded slice's pitch.
    boundary += spacing;
}

RepeatEngine::Stereo RepeatEngine::render(Stereo dry, double remaining)
{
    if (hit < 0)
    {
        if (releaseLeft == 0) return dry;
        const auto gain = taper(static_cast<float>(releaseLeft--) / fade);
        return {std::lerp(dry[0], last[0], gain), std::lerp(dry[1], last[1], gain)};
    }

    const auto& frozen = capture[1 - write];
    if (age >= sourceFrames) return last = {};
    const auto sample = frozen.read(frozen.wrap(frozen.head() - sourceFrames + age));
    const auto tail = static_cast<float>(std::min<double>(sourceFrames - age, remaining));
    const auto gain = fade > 0 ? taper(std::min(static_cast<float>(age), tail) / fade) : 1.f;
    const auto onset = hit == 0 && fade > 0 ? taper(static_cast<float>(age) / fade) : 1.f;
    ++age;
    for (size_t ch = 0; ch < last.size(); ++ch)
        last[ch] = dry[ch] * (1 - onset) + sample[ch] * (gain * level);
    return last;
}

void RepeatEngine::process(juce::AudioBuffer<float>& audio, Settings settings, double beat, double advance,
                           bool fire, bool held)
{
    if (!capture[write].prepared() || audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    if (capture[write].ready() == 0) blend.setCurrentAndTargetValue(settings.mix);
    blend.setTargetValue(settings.mix);
    if (fire)
    {
        release();
        oneShot = settings.oneShot;
        armed = true;
        boundary = std::ceil((beat - .5 * advance) / settings.grid) * settings.grid;
    }
    if (!oneShot && !held) release();

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const auto at = beat + i * advance;
        if ((hit >= 0 || armed) && at + advance * .5 >= boundary) startHit(settings, advance);
        const Stereo dry {left[i], right[i]};
        capture[write].push(dry[0], dry[1]);
        const auto wet = render(dry, (boundary - at) / advance);
        const auto fraction = blend.getNextValue();
        left[i] = std::lerp(dry[0], wet[0], fraction);
        right[i] = std::lerp(dry[1], wet[1], fraction);
    }
}
}
