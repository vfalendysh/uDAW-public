#pragma once

#include "Session.h"

namespace studio
{
struct SelectedRenderOptions
{
    bool groups = false, sends = false, returns = false, tails = false, muteSources = false, master = false;
};

// Transient render inputs. Indices match the original arrangement for keys and automation.
struct SelectedRender
{
    std::bitset<64> sources, muted;
    std::array<std::shared_ptr<const Track>, 64> keyBuses;
    double end = 0;
    bool groups = false, sends = false;
};
}
