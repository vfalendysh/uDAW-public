#include "PhaseScope.h"

namespace studio
{
void PhaseScope::update(const Snapshot& a, const Snapshot* b, const juce::String& name, TempoMap timing)
{
    if (name != reference || a.endSample < previousEnd) reset();
    reference = name;
    previousEnd = a.endSample;
    if (!b || a.endSample <= 0 || b->endSample <= 0 || a.rate < 1000 || a.rate != b->rate || name.isEmpty()) return reset();

    constexpr int frames = static_cast<int>(MasterSpectrum::frames);
    const auto end = std::min(a.endSample, b->endSample);
    const auto start = std::max(a.endSample, b->endSample) - frames;
    const auto count = std::clamp(juce::roundToInt(a.rate * duration * .001), 16, frames / 2);
    if (end - start < count) return reset();
    const auto value = [](const Snapshot& signal, int64_t sample) {
        const auto i = static_cast<size_t>(sample - signal.endSample + frames);
        return .5f * (signal.channels[0][i] + signal.channels[1][i]);
    };

    // Leave a little history before the trigger so early arrivals remain visible.
    const auto pre = count / 5;
    if (length && end - triggerSample > a.rate * 2.1) reset();
    auto at = end - count + pre;
    if (beat)
    {
        const auto quarter = std::floor(timing.quarterAtTime((at + .5) / a.rate));
        at = std::llround(timing.timeAtQuarter(quarter) * a.rate);
        if (at - pre < start || at + count - pre > end) return;
    }
    else
    {
        float peak = .0001f;
        for (auto i = start + pre; i <= at; ++i) peak = std::max(peak, std::abs(value(a, i)));
        const auto threshold = peak * .45f;
        while (at >= start + pre && (std::abs(value(a, at)) < threshold ||
               std::abs(value(a, at - 1)) >= threshold)) --at;
        if (at < start + pre) return;
    }
    if (length && triggerSample == at) return;
    length = count;
    triggerSample = at;
    for (int i = 0; i < length; ++i)
    {
        traces[0][i] = value(a, at - pre + i);
        traces[1][i] = value(*b, at - pre + i);
    }
    measure();
}

void PhaseScope::measure()
{
    offset.reset();
    const auto limit = std::min(192, length / 6);
    double powerA = 0, powerB = 0;
    for (int i = 0; i < length; ++i)
    {
        powerA += traces[0][i] * traces[0][i];
        powerB += traces[1][i] * traces[1][i];
    }
    if (std::min(powerA, powerB) < 1.e-9) return;
    auto best = .45 * std::sqrt(powerA * powerB);
    for (int step = 0; step <= 2 * limit; ++step)
    {
        const int delta = (step % 2 ? 1 : -1) * ((step + 1) / 2);
        double product = 0;
        for (int i = std::max(0, -delta); i < std::min(length, length - delta); ++i)
            product += traces[0][i] * traces[1][i + delta];
        if (std::abs(product) <= best) continue;
        best = std::abs(product);
        offset = delta;
        negative = product < 0;
    }
}
}
