#pragma once

#include "SidechainTap.h"
#include <juce_core/juce_core.h>
#include <array>
#include <bitset>
#include <span>

struct Track;

namespace studio
{
struct SidechainRoute
{
    int track = -1;
    SidechainTap tap = SidechainTap::preEffects;
};

int sidechainTrack(std::span<const Track>, const juce::Uuid&);

class SidechainGraph
{
public:
    explicit SidechainGraph(std::span<const Track>, const Track* replacement = nullptr);
    bool add(int source, int target);
    bool addKey(std::span<const Track>, SidechainRoute, int target);
    std::array<size_t, 64> order(std::span<const Track>) const;

private:
    std::array<std::bitset<64>, 64> children;
};

bool sidechainRoutingValid(std::span<const Track>, const Track& master, const Track* replacement = nullptr);
}
