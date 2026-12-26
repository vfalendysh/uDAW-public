#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>

namespace studio
{
class AlignmentMeter
{
public:
    static constexpr int radius = 256;
    struct Result
    {
        std::array<float, 2 * radius + 1> correlation {};
        int delay = 0;
        float peak = 0;
        bool signal = false, ambiguous = false;
    };

    void reset();
    void push(float left, float right);
    // Called by the editor, never by the audio thread.
    Result measure(int range) const;

private:
    static constexpr int length = 2048;
    struct Window { std::array<float, length> left, right; };
    Window input {}, snapshot {};
    int cursor = 0;
    mutable juce::SpinLock guard;
    std::atomic<bool> ready {false};
};
}
