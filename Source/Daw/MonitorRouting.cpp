#include "MonitorRouting.h"
#include "Session.h"
#include "OutputControl.h"

namespace studio
{
namespace
{
bool dedicatedMain(const OutputControl::Mix& bus)
{
    return bus.sources.size() == 1 && bus.sources.front().track.isNull() &&
           bus.sources.front().point == OutputControl::Point::postPan;
}

bool cueUses(const Arrangement& project, int output, bool separateClick)
{
    if (output == 2 && separateClick) return true;
    const auto cue = static_cast<size_t>((output - 2) / 2);
    return cue < CueSend::pairCount && std::any_of(project.tracks.begin(), project.tracks.end(),
        [cue](const Track& track) { return !track.isGroup && track.cueSends[cue].level > 0.f; });
}
}

MonitorRoute resolveMonitorRoute(const Arrangement& project, const HardwareOutputLayout& layout, int channels,
                                 bool separateClick, const MonitorDestinationChoice& choice)
{
    const bool advanced = layout.uses(project.outputControl);
    MonitorRoute route;
    if (advanced)
    {
        for (const auto& bus : project.outputControl.mixes)
        {
            const auto output = layout.outputFor(bus.firstChannel, channels);
            if (output >= 0 && dedicatedMain(bus) && (route.source < 0 || output < route.source))
                route = {output, output, true, false};
        }
    }
    else if (channels > 0)
        route = {0, 0, channels >= 2, false};

    if (choice.firstChannel < 0) return route;
    route.fallback = true;
    if (choice.device != layout.device || choice.firstChannel % 2 != 0) return route;
    const auto output = layout.outputFor(choice.firstChannel, channels);
    if (output < 0 || !route.stereo) return route;

    if (advanced)
    {
        const auto& buses = project.outputControl.mixes;
        const auto found = std::find_if(buses.begin(), buses.end(),
            [&](const auto& bus) { return bus.firstChannel == choice.firstChannel; });
        if (found != buses.end() && !dedicatedMain(*found) && (found->click || !found->sources.empty()))
            return route;
        if (found != buses.end() && dedicatedMain(*found))
            route.source = output;
    }
    else if (output % 2 != 0 || (output >= 2 && cueUses(project, output, separateClick)))
        return route;

    route.output = output;
    route.fallback = false;
    return route;
}

bool isSpareHardwareOutput(const Arrangement& project, const HardwareOutputLayout& layout, int channels,
                           bool separateClick, const MonitorDestinationChoice& monitor, int physicalPair)
{
    const auto output = layout.outputFor(physicalPair, channels);
    if (output < 2) return false;
    const auto listen = resolveMonitorRoute(project, layout, channels, separateClick, monitor);
    const auto overlaps = [output](int pair) { return pair >= 0 && std::abs(pair - output) < 2; };
    if (overlaps(listen.source) || overlaps(listen.output)) return false;
    if (layout.uses(project.outputControl))
        return std::none_of(project.outputControl.mixes.begin(), project.outputControl.mixes.end(),
            [physicalPair](const auto& mix) { return mix.firstChannel == physicalPair && (mix.click || !mix.sources.empty()); });
    if (output < 2 || output % 2 != 0) return false;
    return !cueUses(project, output, separateClick);
}
}
