#include "GuitarTabFingering.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <tuple>

namespace studio::guitartab
{
namespace
{
constexpr int lastFret = 24;
constexpr double strumWindow = 1.0 / 16.0;
constexpr std::size_t maxPaths = 32;

struct Step
{
    std::uint8_t from;
    std::int8_t string;
};

struct Path
{
    std::array<const Note*, 6> held {};
    // All index-finger positions that still cover this run without moving.
    int first = 1, last = lastFret;
    int lastString = -1, missed = 0;
    std::int64_t effort = 0;
    Step step {};
};

// Keep alternatives across attacks. For example a ringing note may need
// to move to a lower string to leave the treble string free for the melody.
void consider(std::vector<Path>& paths, const Path& candidate)
{
    const auto better = [](const Path& a, const Path& b) {
        return std::tie(a.missed, a.effort) < std::tie(b.missed, b.effort);
    };
    if (paths.size() == maxPaths && !better(candidate, paths.back())) return;
    const auto same = std::find_if(paths.begin(), paths.end(), [&](const Path& path) {
        return path.lastString == candidate.lastString && path.first == candidate.first
            && path.last == candidate.last
            && path.held == candidate.held;
    });
    if (same != paths.end())
    {
        if (!better(candidate, *same)) return;
        paths.erase(same);
    }
    if (paths.size() == maxPaths) paths.pop_back();
    paths.insert(std::upper_bound(paths.begin(), paths.end(), candidate, better), candidate);
}

bool place(Path& path, const Note& note, int string, const std::array<int, 6>& open,
           bool strumming, int preferredPosition)
{
    const int fret = note.pitch - open[string];
    path.held[string] = &note;
    int low = lastFret, high = 0, fingers = 0, gaps = 0, previous = -1;
    unsigned barres = 0;
    for (int i = 0; i < 6; ++i)
    {
        const auto* n = path.held[i];
        if (!n) continue;
        if (previous >= 0) gaps += i - previous - 1;
        previous = i;
        const int f = n->pitch - open[i];
        if (f == 0)
        {
            barres = 0;
            continue;
        }
        low = std::min(low, f);
        high = std::max(high, f);
        // A finger can barre across muted strings or higher frets. A
        // sounding lower fret (including an open string) breaks the barre.
        const unsigned bit = 1u << f;
        if ((barres & bit) == 0) ++fingers;
        barres = (barres & (bit - 1)) | bit;
    }
    const int span = std::max(0, high - low);
    if (span > 4 || fingers > 4) return false;

    // A single fret can be covered by any of four fingers. Intersect the
    // possible positions across attacks instead of guessing the first finger
    // from the first note. A five-fret grip needs one stretch.
    if (high > 0)
    {
        const int first = std::min(low, std::max(1, high - 3));
        const int shift = std::max({0, first - path.last, path.first - low});
        path.first = std::clamp(path.first, first, low);
        path.last = std::clamp(path.last, first, low);
        path.effort += 8 * shift;
    }

    // A step onto a neighboring string is as easy as staying on this one.
    // Prefer a compact grip and penalize string skips and wide stretches.
    if (!strumming && path.lastString >= 0)
        path.effort += 2 * std::max(0, std::abs(string - path.lastString) - 1);
    path.effort += 3 * std::max(0, fingers - 1) + 2 * gaps + 2 * span * span;

    // Starting near the middle of the neck leaves room in either direction.
    // A chosen position has a narrower home range. Always keep playable
    // alternatives, including open strings and shifts beyond this range.
    const int home = preferredPosition > 0 ? preferredPosition : 4;
    const int top = preferredPosition > 0 ? preferredPosition + 3 : 9;
    const int distance = std::abs(fret - std::clamp(fret, home, top));
    path.effort += preferredPosition > 0 ? 5 * distance : distance;
    path.lastString = string;
    path.step.string = static_cast<std::int8_t>(string);
    return true;
}
}

Result assign(const std::vector<Note>& notes, const std::array<int, 6>& tuning, int capo,
              const std::atomic<bool>* cancel, int preferredPosition)
{
    const auto cancelled = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (cancelled()) return {};
    Result result;
    capo = std::clamp(capo, 0, lastFret);
    preferredPosition = std::clamp(preferredPosition, 0, std::min(21, lastFret - capo));
    auto open = tuning;
    for (auto& pitch : open) pitch = pitch >= 0 && pitch <= 127 ? pitch + capo : 128;
    const auto reachable = [&](int pitch, int base) {
        return pitch >= base && pitch <= base + lastFret - capo;
    };
    std::vector<Note> ordered;
    ordered.reserve(notes.size());
    for (const auto& note : notes)
    {
        if (note.pitch < 0 || note.pitch > 127 ||
            std::none_of(open.begin(), open.end(), [&](int base) { return reachable(note.pitch, base); }))
            ++result.outside;
        else if (!std::isfinite(note.start) || !std::isfinite(note.length) || note.length < 0)
            ++result.conflicts;
        else
            ordered.push_back(note);
    }
    if (cancelled()) return {};
    std::sort(ordered.begin(), ordered.end(), [](const Note& a, const Note& b) {
        return std::tie(a.start, a.pitch, a.length) < std::tie(b.start, b.pitch, b.length);
    });

    // Store two bytes of history per path per note. Even a dense chord adds
    // at most six string choices and one skip per retained path per note.
    std::vector<std::array<Step, maxPaths>> history(ordered.size());
    std::vector<Path> paths(1), next;
    paths.reserve(maxPaths);
    next.reserve(maxPaths);
    double attack = 0, release = 0;
    for (std::size_t index = 0; index < ordered.size(); ++index)
    {
        if (cancelled()) return {};
        const auto& note = ordered[index];
        if (index == 0 || note.start - attack > strumWindow) attack = note.start;
        // After a quarter-note rest, the hand can start a fresh phrase
        // anywhere. Keep the previous hand position while any note rings.
        const bool newPhrase = index > 0 && note.start - release >= 1.0;
        release = index == 0 ? note.start + note.length : std::max(release, note.start + note.length);
        next.clear();
        for (std::size_t p = 0; p < paths.size(); ++p)
        {
            auto path = paths[p];
            if (newPhrase)
            {
                path.first = 1;
                path.last = lastFret;
                path.lastString = -1;
            }
            path.step = { static_cast<std::uint8_t>(p), -1 };
            bool strumming = false;
            for (auto& held : path.held)
            {
                if (!held) continue;
                // Allow rounding at a shared note-off/note-on boundary.
                if (held->start < note.start && held->start + held->length <= note.start + 1.0e-9)
                    held = nullptr;
                else if (held->start >= attack)
                    strumming = true;
            }
            for (int string = 0; string < 6; ++string)
                if (!path.held[string] && reachable(note.pitch, open[string]))
                {
                    auto candidate = path;
                    if (place(candidate, note, string, open, strumming, preferredPosition)) consider(next, candidate);
                }
            ++path.missed;
            consider(next, path);
        }
        paths.swap(next);
        for (std::size_t p = 0; p < paths.size(); ++p) history[index][p] = paths[p].step;
    }

    result.conflicts += paths.front().missed;
    result.hits.reserve(ordered.size() - static_cast<std::size_t>(paths.front().missed));
    std::size_t path = 0;
    for (std::size_t i = ordered.size(); i > 0; --i)
    {
        const auto [from, string] = history[i - 1][path];
        const auto& n = ordered[i - 1];
        if (string >= 0) result.hits.push_back({n.start, n.length, string, n.pitch - open[string], n.pitch});
        path = from;
    }
    std::reverse(result.hits.begin(), result.hits.end());
    if (cancelled()) return {};
    return result;
}
}
