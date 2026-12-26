#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <set>

struct Arrangement;

namespace studio
{
struct VcaGroup
{
    std::set<juce::Uuid> members;
    float decibels = 0;
    bool muted = false;
    bool operator==(const VcaGroup&) const = default;
};

using VcaBank = std::array<VcaGroup, 8>;
float vcaGain(const VcaBank&, const juce::Uuid&);
juce::String vcaMembership(const VcaBank&, const juce::Uuid&);
void saveVcaGroups(juce::DynamicObject&, const VcaBank&);
bool loadVcaGroups(const juce::var&, Arrangement&);
}
