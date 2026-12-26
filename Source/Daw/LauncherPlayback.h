#pragma once

#include "Session.h"

namespace studio
{
struct LauncherMixSources
{
    std::array<const Clip*, 64> audio {};
    std::array<const MidiClip*, 64> midi {};
};

struct LauncherPlayback
{
    struct Cell
    {
        juce::Uuid scene, id, source;
        std::variant<Clip, MidiClip> media;
        bool loop;
        double sourceIn = 0, sourceOut = 0;
        int64_t audioStart = 0, audioLength = 0;
    };
    struct Change
    {
        Cell* cell = nullptr;
        Session::SceneQuantize grid;
        int64_t boundary;
        uint64_t revision;
    };
    struct Lane
    {
        juce::Uuid track {juce::Uuid::null()};
        // The control thread owns two stable slots. A transition only changes
        // which cell is audible. Clip vectors never die in the audio callback.
        Cell* active = nullptr;
        std::optional<Change> pending;
        int row = -1;

        Lane() = default;
        Lane(const Lane&) = delete;
        Lane& operator=(const Lane&) = delete;

        void queue(Cell&& cell, Session::SceneQuantize grid, int64_t boundary, uint64_t revision)
        {
            auto& slot = cells[0] && active == &*cells[0] ? cells[1] : cells[0];
            pending = Change{&slot.emplace(std::move(cell)), grid, boundary, revision};
        }

        void activate() noexcept
        {
            active = pending->cell;
            pending.reset();
        }

        void clear() noexcept
        {
            active = nullptr;
            pending.reset();
            track = juce::Uuid::null();
            row = -1;
        }

        void reclaim()
        {
            for (auto& slot : cells)
                if (slot && active != &*slot && (!pending || pending->cell != &*slot))
                    slot.reset();
        }

    private:
        std::array<std::optional<Cell>, 2> cells;
    };

    void reclaim()
    {
        for (auto& lane : lanes) lane.reclaim();
    }

    std::array<Lane, 64> lanes;
    std::optional<uint64_t> revision;
};
}
