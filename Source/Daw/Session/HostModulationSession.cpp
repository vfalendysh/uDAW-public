#include "../HostModulation.h"
#include "../Session.h"

bool Session::setHostModulation(studio::HostModulationGraph graph, uint64_t revision)
{
    if (!graph.valid()) return false;
    auto next = graph.sources.empty() ? nullptr : std::make_shared<const studio::HostModulationGraph>(std::move(graph));
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != revision) return false;
    if (next == state.hostModulation || (next && state.hostModulation && *next == *state.hostModulation)) return true;
    checkpoint();
    state.hostModulation = std::move(next);
    return true;
}
