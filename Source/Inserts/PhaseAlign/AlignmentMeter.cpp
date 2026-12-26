#include "AlignmentMeter.h"

namespace studio
{
void AlignmentMeter::reset()
{
    cursor = 0;
    ready.store(false, std::memory_order_release);
}

void AlignmentMeter::push(float left, float right)
{
    input.left[static_cast<size_t>(cursor)] = left;
    input.right[static_cast<size_t>(cursor)] = right;
    if (++cursor < length) return;
    cursor = 0;

    // Drop a display update if the UI is copying the last window. The
    // audio path never waits, allocates or performs the lag search.
    const juce::SpinLock::ScopedTryLockType lock(guard);
    if (!lock.isLocked()) return;
    snapshot = input;
    ready.store(true, std::memory_order_release);
}

AlignmentMeter::Result AlignmentMeter::measure(int range) const
{
    Result result;
    Window data;
    {
        const juce::SpinLock::ScopedLockType lock(guard);
        if (!ready.load(std::memory_order_acquire)) return result;
        data = snapshot;
    }

    // Compare the overlapping samples only. Subtract each channel's DC
    // component before normalizing, so level differences do not bias lag.
    range = std::clamp(range, 1, radius);
    for (int lag = -range; lag <= range; ++lag)
    {
        const auto* l = data.left.data() + std::max(0, -lag);
        const auto* r = data.right.data() + std::max(0, lag);
        const int count = length - std::abs(lag);
        double left = 0, right = 0, ll = 0, rr = 0, lr = 0;
        for (int i = 0; i < count; ++i)
        {
            const double x = l[i], y = r[i];
            left += x;
            right += y;
            ll += x * x;
            rr += y * y;
            lr += x * y;
        }
        ll -= left * left / count;
        rr -= right * right / count;
        if (ll < 1.e-10 || rr < 1.e-10) continue;
        const auto coefficient = (lr - left * right / count) / std::sqrt(ll * rr);
        if (!std::isfinite(coefficient)) continue;
        const auto value = static_cast<float>(std::clamp(coefficient, -1., 1.));
        result.signal = true;
        result.correlation[static_cast<size_t>(lag + radius)] = value;
        if (std::abs(value) > std::abs(result.peak) ||
            (std::abs(value) == std::abs(result.peak) && std::abs(lag) < std::abs(result.delay)))
        {
            result.peak = value;
            result.delay = lag;
        }
    }

    // A periodic signal can have several equally plausible alignments.
    for (int lag = -range; lag <= range; ++lag)
        if (std::abs(lag - result.delay) > 2 &&
            std::abs(result.correlation[static_cast<size_t>(lag + radius)]) > std::abs(result.peak) - .002f)
            result.ambiguous = true;
    return result;
}
}
