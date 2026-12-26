#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <memory>
#include <set>
#include <vector>

struct OutputControl
{
    static constexpr int maxChannels = 256;
    enum class Point { preFader, postFader, postPan, preMasterEffects };
    struct Source
    {
        juce::Uuid track = juce::Uuid::null(); // Null selects Master.
        Point point = Point::postPan;
        float level = 1.0f, pan = 0.0f;
        bool operator==(const Source&) const = default;
    };

    struct Mix
    {
        int firstChannel = 0; // Physical zero-based left channel of the stereo pair.
        float level = 1.0f;
        bool click = false;
        std::vector<Source> sources;
        bool operator==(const Mix&) const = default;
    };

    bool enabled = false;
    juce::String device;
    std::vector<Mix> mixes;
    bool operator==(const OutputControl&) const = default;

    bool valid() const
    {
        if (mixes.size() > maxChannels / 2 || device.length() > 1024 ||
            ((enabled || !mixes.empty()) && device.isEmpty()))
            return false;
        const auto level = [](float value) { return std::isfinite(value) && value >= 0.f && value <= 1.f; };
        std::bitset<maxChannels / 2> used;
        for (const auto& mix : mixes)
        {
            if (mix.firstChannel < 0 || mix.firstChannel >= maxChannels || mix.firstChannel % 2 != 0 ||
                !level(mix.level) || mix.sources.size() > 65)
                return false;
            const auto index = static_cast<size_t>(mix.firstChannel / 2);
            if (used.test(index)) return false;
            used.set(index);
            std::set<juce::Uuid> sources;
            for (const auto& source : mix.sources)
                if (!level(source.level) || !std::isfinite(source.pan) || std::abs(source.pan) > 1.f ||
                    source.point < Point::preFader || source.point > Point::preMasterEffects ||
                    (source.point == Point::preMasterEffects && !source.track.isNull()) ||
                    !sources.insert(source.track).second)
                    return false;
        }
        return true;
    }
};

struct HardwareOutputLayout
{
    static juce::String key(const juce::AudioIODevice& device)
    {
        return device.getTypeName() + "\n" + device.getName();
    }

    void set(juce::String deviceKey, const juce::BigInteger& active)
    {
        device = std::move(deviceKey);
        auto mapping = std::make_shared<Channels>();
        mapping->fill(-1);
        int destination = 0;
        for (int channel = active.findNextSetBit(0); channel >= 0 && channel < OutputControl::maxChannels;
             channel = active.findNextSetBit(channel + 1))
            (*mapping)[static_cast<size_t>(channel)] = destination++;
        packed = std::move(mapping);
    }

    bool uses(const OutputControl& control) const
    {
        return control.enabled && device.isNotEmpty() && control.device == device;
    }

    int outputFor(int firstChannel, int outputCount) const
    {
        if (!packed || firstChannel < 0 || firstChannel >= OutputControl::maxChannels - 1) return -1;
        const auto first = (*packed)[static_cast<size_t>(firstChannel)];
        const auto second = (*packed)[static_cast<size_t>(firstChannel + 1)];
        return first >= 0 && second == first + 1 && second < outputCount ? first : -1;
    }

    int physicalFor(int output) const
    {
        if (!packed || output < 0) return -1;
        const auto found = std::find(packed->begin(), packed->end(), output);
        return found == packed->end() ? -1 : static_cast<int>(found - packed->begin());
    }

    juce::String device;

private:
    using Channels = std::array<int, OutputControl::maxChannels>;
    std::shared_ptr<const Channels> packed;
};
