#include "TapeTransport.h"

namespace studio::tape
{
namespace
{
constexpr auto turn = juce::MathConstants<double>::twoPi;
constexpr double brakingPart = .85;

float smooth(float x)
{
    const auto t = std::clamp(x, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

std::array<float, 2> crossfade(std::array<float, 2> a, std::array<float, 2> b, float amount)
{
    return {std::lerp(a[0], b[0], amount), std::lerp(a[1], b[1], amount)};
}
}

double speedAt(Gesture gesture, double speed, double fraction)
{
    switch (gesture)
    {
        case Gesture::stop: return std::max(0., 1 - fraction / brakingPart);
        case Gesture::forward: return speed;
        case Gesture::reverse: return -speed;
        case Gesture::scratch: return -speed * std::sin(turn * fraction);
    }
    return 0;
}

void TapeTransport::prepare(double sampleRate)
{
    rate = sampleRate;
    history.prepare(rate, tailSeconds);
    blend.reset(rate, .01);
    discard();
}

void TapeTransport::discard()
{
    history.discard();
    current = {};
    outgoing = {};
}

void TapeTransport::launch(Motion motion)
{
    const int duration = std::max(4, juce::roundToInt(rate * motion.seconds));
    const auto fade = std::clamp(juce::roundToInt(rate * motion.fadeSeconds), 1, duration / 4);
    if (motion.gesture != Gesture::stop)
    {
        // Shorten the travel on a fresh start. Never read unrecorded material.
        if (history.ready() < fade) return;
        const auto extent = motion.gesture == Gesture::scratch ? juce::MathConstants<double>::pi : 1.;
        motion.speed = std::min(motion.speed, extent * (history.ready() - 1) / duration);
    }
    outgoing = current;
    current = {motion.gesture, motion.speed, 0, duration, fade};
}

TapeTransport::Stereo TapeTransport::read(double delay) const
{
    const auto offset = std::max(0., delay);
    if (offset > history.ready() - 1) return {};
    const auto frame = history.wrap(history.head() - 1. - offset);
    // A tiny negative fraction can round to the ring length on addition.
    return history.read(history.wrap(frame));
}

TapeTransport::Stereo TapeTransport::render(Voice& voice, Stereo dry, bool held) const
{
    if (voice.duration == 0) return dry;
    const bool brake = voice.gesture == Gesture::stop;
    if (voice.age >= voice.duration)
    {
        if (brake && held) return {};
        const auto age = voice.age++ - voice.duration;
        if (!brake || age >= voice.fade)
        {
            voice = {};
            return dry;
        }
        return crossfade({}, dry, smooth(static_cast<float>(age) / voice.fade));
    }

    const auto age = voice.age++;
    const auto phase = static_cast<double>(age) / voice.duration;
    const auto speed = speedAt(voice.gesture, voice.speed, phase);
    const auto travel = voice.duration * voice.speed;
    // Integrate the signed velocity to get the source position relative to
    // the launch frame. Both channels use exactly the same read head.
    double position = 0;
    switch (voice.gesture)
    {
        case Gesture::stop:
            if (speed <= 0) return {};
            position = age * (1 + speed) * .5;
            break;
        case Gesture::forward: position = travel * (phase - 1); break;
        case Gesture::reverse: position = -travel * phase; break;
        case Gesture::scratch: position = travel * (std::cos(turn * phase) - 1) / turn; break;
    }

    const auto delay = age - position;
    auto sample = read(delay);
    if (std::abs(speed) > 1.)
    {
        const auto width = .5 * (std::abs(speed) - 1);
        sample = crossfade(read(delay - width), read(delay + width), .5f);
    }
    // Fade low velocities to silence instead of emitting a held DC sample.
    const auto level = smooth(static_cast<float>(std::abs(speed)) * 10.f);
    const auto wet = crossfade({}, sample, level);
    const auto release = brake ? 1.f : smooth(static_cast<float>(voice.duration - age) / voice.fade);
    return crossfade(dry, wet, release);
}

void TapeTransport::process(juce::AudioBuffer<float>& audio, Motion motion, bool fire, bool held, float mix)
{
    if (!history.prepared() || audio.getNumChannels() < 2 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    if (history.ready() == 0) blend.setCurrentAndTargetValue(mix);
    blend.setTargetValue(mix);
    if (fire) launch(motion);
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getWritePointer(1);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const Stereo dry {left[i], right[i]};
        history.push(dry[0], dry[1]);
        const auto fraction = blend.getNextValue();
        if (current.duration == 0) continue;
        const auto attack = smooth(static_cast<float>(current.age) / current.fade);
        auto wet = render(current, dry, held);
        if (attack < 1) wet = crossfade(render(outgoing, dry, false), wet, attack);
        const auto result = crossfade(dry, wet, fraction);
        left[i] = result[0];
        right[i] = result[1];
    }
}

float TapeTransport::progress() const
{
    return current.duration == 0 ? -1.f : std::min(1.f, static_cast<float>(current.age) / current.duration);
}
}
