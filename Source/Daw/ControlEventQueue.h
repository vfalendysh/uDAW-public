#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <vector>

enum class ControlEventKind { continuous, normal, critical };

template <typename Event, size_t ordinaryLimit, size_t criticalKeys>
class ControlEventQueue
{
public:
    void clear()
    {
        used = dropped = 0;
    }

    void push(const Event& event, ControlEventKind kind, size_t key)
    {
        if (kind == ControlEventKind::continuous)
        {
            // Transport, selection and bank changes separate fader gestures.
            for (auto i = used; i > 0 && entries[i - 1].kind == ControlEventKind::continuous; --i)
                if (entries[i - 1].key == key)
                {
                    entries[i - 1].event = event;
                    return;
                }
        }
        if (kind == ControlEventKind::critical && used != 0 &&
            entries[used - 1].kind == kind && entries[used - 1].key == key)
        {
            entries[used - 1].event = event;
            return;
        }
        if (kind != ControlEventKind::critical && used >= ordinaryLimit)
        {
            ++dropped;
            return;
        }
        if (used == entries.size())
        {
            // Prefer an ordinary event. A queue filled with critical events
            // necessarily has a repeated key, so keep its latest state.
            size_t replace = 0;
            while (replace < used && entries[replace].kind == ControlEventKind::critical) ++replace;
            if (replace == used)
            {
                std::bitset<criticalKeys> seen;
                while (replace > 0)
                {
                    const auto candidate = entries[--replace].key;
                    if (seen.test(candidate)) break;
                    seen.set(candidate);
                }
            }
            for (auto i = replace + 1; i < used; ++i) entries[i - 1] = entries[i];
            --used;
            ++dropped;
        }
        entries[used++] = {event, kind, key};
    }

    std::vector<Event> take(size_t* overflow = nullptr)
    {
        std::vector<Event> result;
        result.reserve(used);
        for (size_t i = 0; i < used; ++i) result.push_back(entries[i].event);
        if (overflow) *overflow = dropped;
        clear();
        return result;
    }

private:
    struct Entry
    {
        Event event;
        ControlEventKind kind;
        size_t key;
    };
    std::array<Entry, ordinaryLimit + criticalKeys> entries {};
    size_t used = 0, dropped = 0;
};
