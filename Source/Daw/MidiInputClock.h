#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

class MidiInputClock
{
public:
    double toHostTime(const juce::String& device, double packetTime, double receivedAt)
    {
        if (packetTime <= 0 || !std::isfinite(packetTime))
            return receivedAt;

        const std::scoped_lock lock(mutex);
        const auto observedOffset = receivedAt - packetTime;
        auto [entry, inserted] = offsets.try_emplace(device, observedOffset);
        auto& offset = entry->second;
        // Keep the established clock offset through a delayed burst. Resync if
        // the driver restarts its clock or starts delivering data sooner.
        if (!inserted && (std::abs(observedOffset - offset) > 0.25 || observedOffset < offset - 0.002))
            offset = observedOffset;
        return std::min(receivedAt, packetTime + offset);
    }

private:
    std::mutex mutex;
    std::map<juce::String, double> offsets;
};
