#pragma once

#include <array>
#include <cmath>

enum class DynamicsProcessor { gate, compressor, limiter };

struct DynamicsParameters
{
    float threshold = -18, ratio = 4, attack = 8, release = 120, makeup = 0;

    bool isValid() const
    {
        const auto within = [](float value, float low, float high) {
            return std::isfinite(value) && value >= low && value <= high;
        };
        return within(threshold, -60, 0) && within(ratio, 1, 20) && within(attack, 1, 150) &&
            within(release, 5, 1000) && within(makeup, 0, 18);
    }

    bool operator==(const DynamicsParameters&) const = default;
};

struct DynamicsSettings
{
    struct Processor
    {
        bool enabled = false;
        DynamicsParameters parameters;
        bool operator==(const Processor&) const = default;
    };

    inline static constexpr std::array names {"Gate", "Compressor", "Limiter"};
    inline static constexpr std::array defaultOrder {DynamicsProcessor::gate, DynamicsProcessor::compressor,
                                                      DynamicsProcessor::limiter};
    std::array<Processor, names.size()> processors {{{}, {true, {}}, {}}};
    std::array<DynamicsProcessor, names.size()> order = defaultOrder;
    bool quick = true;

    static constexpr size_t index(DynamicsProcessor kind) { return static_cast<size_t>(kind); }
    Processor& operator[](DynamicsProcessor kind) { return processors[index(kind)]; }
    const Processor& operator[](DynamicsProcessor kind) const { return processors[index(kind)]; }
    bool usesQuickCompression() const { return quick && (*this)[DynamicsProcessor::compressor].enabled; }

    const char* caption() const
    {
        const char* name = nullptr;
        for (const auto kind : order)
            if ((*this)[kind].enabled)
            {
                if (name != nullptr) return "Dynamics";
                name = kind == DynamicsProcessor::compressor && quick ? "Quick Comp." : names[index(kind)];
            }
        return name ? name : "Off";
    }

    bool isValid() const
    {
        std::array<bool, names.size()> seen {};
        for (const auto kind : order)
        {
            const auto slot = index(kind);
            if (slot >= seen.size() || seen[slot] || !processors[slot].parameters.isValid()) return false;
            seen[slot] = true;
        }
        return true;
    }

    bool operator==(const DynamicsSettings&) const = default;
};
