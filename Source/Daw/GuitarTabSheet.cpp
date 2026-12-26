#include "GuitarTabSheet.h"

namespace studio::guitartab
{
namespace
{
constexpr size_t columnsPerLine = 24;
struct Attack
{
    double position;
    Column column;
};

// Keep the sixteenth-note grid in sparse beats. Expand a beat for fast
// attacks instead of silently overwriting two frets in the same cell.
void appendBeat(Sheet& sheet, int bar, TimeSignature meter, int beat, const std::vector<Attack>& attacks)
{
    size_t divisions = 16 / meter.denominator;
    const auto slotFor = [&](const Attack& attack) {
        const auto target = std::round(attack.position * static_cast<double>(divisions));
        return std::min(divisions - 1, static_cast<size_t>(target));
    };
    const auto crowded = [&](const Attack& a, const Attack& b) { return slotFor(a) == slotFor(b); };
    while (divisions < 16 && std::adjacent_find(attacks.begin(), attacks.end(), crowded) != attacks.end())
        divisions *= 2;

    // If a burst is still too dense, extend the grid at the burst rather
    // than pulling the attacks backwards into the silence before it.
    std::vector<Column> columns;
    for (const auto& attack : attacks)
    {
        columns.resize(std::max(columns.size(), slotFor(attack)));
        columns.push_back(attack.column);
    }
    columns.resize(std::max(divisions, columns.size()));
    if (sheet.rows.empty() || sheet.rows.back().bar != bar ||
        sheet.rows.back().columns.size() + columns.size() > columnsPerLine)
        sheet.rows.push_back({bar, meter, {}});

    columns.front().beat = beat;
    for (auto& column : columns)
    {
        if (sheet.rows.back().columns.size() == columnsPerLine)
        {
            sheet.rows.push_back({bar, meter, {}});
            column.beat = beat;
        }
        sheet.rows.back().columns.push_back(column);
    }
}
}

Sheet makeSheet(const Result& fingering, TempoMap timing, const std::atomic<bool>& cancel)
{
    Sheet sheet;
    sheet.placed = static_cast<int>(fingering.hits.size());
    sheet.outside = fingering.outside;
    sheet.conflicts = fingering.conflicts;
    std::vector<Attack> attacks;
    auto current = fingering.hits.begin();
    while (current != fingering.hits.end())
    {
        if (cancel.load(std::memory_order_relaxed)) return {};
        // Bars are one-based in the arrangement. Skip unoccupied bars without
        // renumbering later phrases, even when the meter changes in a gap.
        const auto bar = static_cast<int>(std::floor(timing.barAtQuarter(current->start + 1.0e-8)));
        const auto origin = timing.quarterAtBar(bar);
        const auto meter = timing.atBar(bar).meter;
        const auto unit = 4.0 / meter.denominator;
        for (int beat = 1; beat <= meter.numerator; ++beat)
        {
            attacks.clear();
            const auto start = origin + (beat - 1) * unit;
            const auto end = start + unit;
            while (current != fingering.hits.end() && current->start + 1.0e-8 < end)
            {
                // Keep simultaneous notes together even when one string
                // was struck just before this chord.
                const auto onset = current->start;
                const auto position = std::max(0.0, (onset - start) / unit);
                bool merge = !attacks.empty() && (position - attacks.back().position) * unit <= .025;
                auto first = current;
                do
                {
                    const auto s = static_cast<size_t>(current->string);
                    if (merge && attacks.back().column.fret[s] >= 0) merge = false;
                    ++current;
                }
                while (current != fingering.hits.end() && current->start == onset);
                if (!merge) attacks.push_back({position, {}});
                for (; first != current; ++first)
                    attacks.back().column.fret[static_cast<size_t>(first->string)] = first->fret;
            }
            appendBeat(sheet, bar, meter, beat, attacks);
        }
    }
    return sheet;
}

juce::String plainText(const Sheet& sheet, const Strings& names, const juce::String& barLabel,
                       const std::atomic<bool>* cancel)
{
    juce::MemoryOutputStream out;
    out << "\r\n";
    for (const auto& row : sheet.rows)
    {
        if (cancel && cancel->load(std::memory_order_relaxed)) return {};
        out << "\r\n" << barLabel << " " << row.bar << "   " << row.meter.text() << "\r\n     ";
        for (const auto& slot : row.columns)
            out << (slot.beat ? juce::String(slot.beat).paddedLeft(' ', 2) : juce::String("  ")) << " ";
        out << "\r\n";
        for (size_t s = names.size(); s-- > 0;)
        {
            out << names[s].paddedLeft(' ', 3) << " |";
            for (const auto& slot : row.columns)
                out << (slot.fret[s] < 0 ? juce::String("--") : juce::String(slot.fret[s]).paddedLeft('-', 2)) << "-";
            out << "|\r\n";
        }
    }
    return out.toUTF8();
}

bool saveTabs(const juce::File& file, const juce::String& content)
{
    if (content.isEmpty() || file.isDirectory()) return false;
    juce::TemporaryFile temporary(file);
    const auto bytes = content.getNumBytesAsUTF8();
    {
        juce::FileOutputStream out(temporary.getFile());
        if (!out.openedOk() || !out.write(content.toRawUTF8(), bytes)) return false;
        out.flush();
        if (out.getStatus().failed() || temporary.getFile().getSize() != static_cast<juce::int64>(bytes)) return false;
    }
    return temporary.overwriteTargetFileWithTemporary();
}
}
