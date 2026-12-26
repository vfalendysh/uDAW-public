#include "HardwareInsert.h"
#include "Session.h"
#include <cmath>

namespace studio
{
bool requiresHardwarePrint(const Arrangement& project)
{
    return project.hardwareInsert.enabled && std::any_of(project.tracks.begin(), project.tracks.end(),
        [&](const auto& track) { return track.id == project.hardwareInsert.track; });
}

bool HardwareProfile::valid() const
{
    return rate >= 8000 && rate <= 192000 && buffer > 0 && buffer <= 4096 &&
           frames >= buffer && frames <= hardwareMaximumDelay;
}

bool HardwareInsertSettings::valid() const
{
    if (track.isNull())
        return device.isEmpty() && send == -1 && input == -1 && !enabled && profiles.empty();
    if (device.isEmpty() || device.length() > 1024 || send < 0 || input < 0 ||
        send >= OutputControl::maxChannels - 1 || input >= OutputControl::maxChannels - 1 ||
        send % 2 != 0 || input % 2 != 0 || profiles.size() > hardwareProfileLimit)
        return false;
    for (size_t i = 0; i < profiles.size(); ++i)
    {
        const auto& profile = profiles[i];
        if (!profile.valid() || std::any_of(profiles.begin(), profiles.begin() + static_cast<std::ptrdiff_t>(i),
            [&](const auto& other) { return other.matches(profile.rate, profile.buffer); }))
            return false;
    }
    return true;
}

namespace
{
constexpr std::array<std::array<float, HardwareProbe::patternLength>, 2> patterns {{
    {{1, 1, -1, 1, -1, -1, 1, 1, 1, -1, -1, 1, -1, 1, 1, 1, -1}},
    {{1, -1, -1, -1, 1, -1, 1, 1, -1, -1, -1, 1, 1, -1, 1, -1, -1}}
}};
}

HardwareProbe::HardwareProbe(HardwareProfile configuration) : profile(configuration), returns(2, length) {}

float HardwareProbe::sample(int lane, int frame)
{
    const auto position = frame % spacing - (lane + 1) * laneSpacing;
    return juce::isPositiveAndBelow(position, patternLength)
        ? hardwareProbeLevel * patterns[static_cast<size_t>(lane)][static_cast<size_t>(position)] : 0.f;
}

std::optional<int> HardwareProbe::measure() const
{
    if (frames != length) return {};
    int earliest = hardwareMaximumDelay, latest = 0;
    for (int lane = 0; lane < 2; ++lane)
    {
        const auto* signal = returns.getReadPointer(lane);
        if (std::any_of(signal, signal + frames, [](float value) { return !std::isfinite(value) || std::abs(value) >= .95f; }))
            return {};
        const auto& pattern = patterns[static_cast<size_t>(lane)];
        for (int pulse = 0; pulse < 3; ++pulse)
        {
            const auto first = pulse * spacing + (lane + 1) * laneSpacing;
            float best = 0.f, second = 0.f;
            int offset = 0;
            for (int delay = profile.buffer; delay <= hardwareMaximumDelay; ++delay)
            {
                float sum = 0.f, power = 0.f;
                for (int i = 0; i < patternLength; ++i)
                {
                    const auto sample = signal[first + delay + i];
                    sum += sample * pattern[static_cast<size_t>(i)];
                    power += sample * sample;
                }
                if (power < 1.e-7f) continue;
                const auto correlation = std::abs(sum) / std::sqrt(power * patternLength);
                if (correlation > best)
                {
                    second = best;
                    best = correlation;
                    offset = delay;
                }
                else second = std::max(second, correlation);
            }
            if (best < .85f || second > best * .9f) return {};
            earliest = std::min(earliest, offset);
            latest = std::max(latest, offset);
        }
    }
    return latest - earliest <= 1 ? std::optional{latest} : std::nullopt;
}
}
