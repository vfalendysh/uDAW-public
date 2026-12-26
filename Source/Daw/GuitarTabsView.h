#pragma once

#include "GuitarTabFingering.h"
#include <juce_gui_basics/juce_gui_basics.h>

struct Arrangement;

namespace studio::guitartab
{
struct Options
{
    int tuning = 0, capo = 0;
    bool chords = false;
    int position = 0;
};

std::unique_ptr<juce::Component> makeView(Arrangement project, int track, Options = {},
                                         std::shared_ptr<const std::vector<Note>> cached = {});
void open(juce::Component& owner, Arrangement project, int track, Options,
          std::shared_ptr<const std::vector<Note>> cached);
}
