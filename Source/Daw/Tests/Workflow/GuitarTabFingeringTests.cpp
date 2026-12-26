#include "../../GuitarTabFingering.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace studio::guitartab
{
bool testFingeringPositions()
{
    constexpr std::array<int, 6> standard {40, 45, 50, 55, 59, 64};
    constexpr std::array<int, 8> pitches {60, 62, 64, 65, 67, 69, 71, 72};
    const auto checkRun = [&](int position, int capo, bool descending, int low, int high) {
        std::vector<Note> run;
        for (std::size_t i = 0; i < pitches.size(); ++i)
            run.push_back({i * .5, .5, pitches[descending ? pitches.size() - i - 1 : i] + capo});
        const auto tab = assign(run, standard, capo, nullptr, position);
        if (tab.conflicts || tab.outside || tab.hits.size() != run.size()) return false;
        int crossings = 0;
        for (std::size_t i = 0; i < run.size(); ++i)
        {
            const auto& hit = tab.hits[i];
            if (hit.fret < low || hit.fret > high || hit.pitch != run[i].pitch ||
                standard[hit.string] + capo + hit.fret != hit.pitch) return false;
            if (i == 0) continue;
            const int step = hit.string - tab.hits[i - 1].string;
            if (step == 0) continue;
            if (step != (descending ? -1 : 1)) return false;
            ++crossings;
        }
        return crossings >= 2;
    };
    for (const bool descending : {false, true})
        if (!checkRun(0, 0, descending, 4, 9) || !checkRun(5, 0, descending, 5, 8) ||
            !checkRun(5, 2, descending, 5, 8) || !checkRun(12, 0, descending, 12, 15)) return false;

    // A preferred position must not suppress playable notes at either end.
    const auto extremes = assign({{0, .5, 40}, {.5, .5, 88}, {2, .5, 60}}, standard, 0, nullptr, 5);
    if (extremes.hits.size() != 3 || extremes.hits[0].fret != 0 || extremes.hits[1].fret != 24 ||
        extremes.hits[2].fret != 5 || extremes.outside || extremes.conflicts) return false;
    const auto highCapo = assign({{0, .5, 51}, {1, .5, 88}, {2, .5, 89}}, standard, 12, nullptr, 21);
    if (highCapo.outside != 2 || highCapo.hits.size() != 1 || highCapo.hits[0].fret != 12) return false;

    // The sustained C occupies one string throughout both later attacks.
    const std::vector<Note> sustained {{0, 2, 60}, {.5, .5, 62}, {1, .5, 64}};
    const auto held = assign(sustained, standard, 0, nullptr, 5);
    if (held.hits.size() != 3 || held.hits.front().length != 2) return false;
    for (std::size_t i = 1; i < held.hits.size(); ++i)
    {
        const auto& anchor = held.hits.front();
        const auto& hit = held.hits[i];
        if (hit.string == anchor.string ||
            (anchor.fret && hit.fret && std::abs(hit.fret - anchor.fret) > 4)) return false;
    }

    std::vector<Note> chord;
    for (int pitch : standard) chord.push_back({0, 1, pitch});
    const auto open = assign(chord, standard, 0, nullptr, 21);
    if (open.hits.size() != 6 ||
        std::any_of(open.hits.begin(), open.hits.end(), [](const Hit& hit) { return hit.fret != 0; })) return false;
    const std::atomic<bool> stop {true};
    const auto aborted = assign(chord, standard, 0, &stop, 5);
    return aborted.hits.empty() && !aborted.outside && !aborted.conflicts;
}
}
