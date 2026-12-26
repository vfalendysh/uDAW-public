#pragma once

#include "MasterSpectrum.h"
#include "TempoMap.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
// Message-thread state of one fixed oscilloscope. Never changes the signal path.
class PhaseScope
{
public:
    using Snapshot = MasterSpectrum::Snapshot;
    void update(const Snapshot& first, const Snapshot* second, const juce::String& name, TempoMap);
    void draw(juce::Graphics&, juce::Rectangle<int>&) const;
    void options(juce::Component& owner);
    bool comparing() const { return reference.isNotEmpty(); }
    void reset() { length = 0; offset.reset(); }
    void configure(int command);
    std::optional<int> sampleOffset() const { return offset; }
    bool inverted() const { return negative; }
    int64_t trigger() const { return triggerSample; }

private:
    void measure();
    juce::String reference;
    std::array<std::array<float, MasterSpectrum::frames>, 2> traces {};
    int length = 0, duration = 20, gain = 1;
    bool beat = false, negative = false;
    int64_t triggerSample = 0, previousEnd = 0;
    std::optional<int> offset;
};
}
