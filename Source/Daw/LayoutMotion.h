#pragma once

#include <juce_events/juce_events.h>
#include <functional>

namespace studio
{
struct LayoutMotion
{
    double from, to, started;
    static constexpr double durationMs = 180.0;

    double valueAt(double time) const
    {
        const auto progress = juce::jlimit(0.0, 1.0, (time - started) / durationMs);
        const auto eased = progress * progress * (3.0 - 2.0 * progress);
        return from + (to - from) * eased;
    }

    bool finished(double time) const { return time - started >= durationMs; }
};

class LayoutMotionTimer final : private juce::Timer
{
public:
    std::function<void(double)> frame;
    void start() { if (!isTimerRunning()) startTimerHz(60); }
    void stop() { stopTimer(); }

private:
    void timerCallback() override { if (frame) frame(juce::Time::getMillisecondCounterHiRes()); }
};
}
