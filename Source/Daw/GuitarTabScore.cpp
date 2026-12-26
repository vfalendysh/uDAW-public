#include "GuitarTabScore.h"
#include "AutoScoreLane.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <limits>

namespace studio::guitartab
{
namespace
{
using scoreLane::staffTop;
using scoreLane::staffBottom;
using scoreLane::lineGap;
using scoreLane::step;
using scoreLane::WrittenPitch;
constexpr double epsilon = 1.0e-8;

void staffLines(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(text.withAlpha(.42f));
    for (int line = 0; line < 5; ++line)
        g.drawHorizontalLine(area.getY() + staffTop + line * lineGap,
                             static_cast<float>(area.getX()), static_cast<float>(area.getRight()));
}

// Written an octave above sounding pitch. Keep low alternate tunings
// and the upper frets on ledger lines before using octave signs.
WrittenPitch spelling(int pitch)
{
    auto placed = pitch;
    int octaves = 0;
    if (placed < 36) // Allow room underneath for the octave sign.
        while (placed < 40) { placed += 12; --octaves; }
    while (placed > 76) { placed -= 12; ++octaves; }
    const auto written = scoreLane::staffPitch(placed + 12);
    return {written - scoreLane::staffPitch(64), octaves, written == scoreLane::staffPitch(placed + 11)};
}

struct Head
{
    WrittenPitch pitch;
    int accidental;
};

void paintChord(juce::Graphics& g, std::span<Head> heads, float x, float top, double quarters)
{
    std::sort(heads.begin(), heads.end(), [](const Head& a, const Head& b) {
        return a.pitch.relative < b.pitch.relative;
    });
    const auto low = heads.front().pitch.relative, high = heads.back().pitch.relative;
    const bool up = low + high < 8;
    const auto baseline = top + staffBottom;
    const auto stem = x + (up ? 4.1f : -4.1f);
    const auto tip = std::clamp(baseline - (up ? high : low) * step + (up ? -23.f : 23.f),
                                top + 7.f, top + scoreLane::height - 7.f);
    const auto ledger = [&](int line) {
        g.drawLine(x - 7.f, baseline - line * step, x + 7.f, baseline - line * step, 1.f);
    };
    for (int line = -2; line >= low; line -= 2) ledger(line);
    for (int line = 10; line <= high; line += 2) ledger(line);

    // One stem for a simultaneous attack. Put seconds on alternating sides
    // of it and move nearby accidentals into separate columns.
    if (quarters < 3.5)
    {
        g.drawLine(stem, baseline - (up ? low : high) * step, stem, tip, 1.2f);
        const int flags = quarters < .1875 ? 3 : quarters < .4375 ? 2 : quarters < .875 ? 1 : 0;
        const auto dir = up ? 1.f : -1.f;
        for (int i = 0; i < flags; ++i)
        {
            const auto y = tip + dir * i * 4.f;
            juce::Path hook;
            hook.startNewSubPath(stem, y);
            hook.cubicTo(stem + 1, y + dir * 4, stem + 9, y + dir * 5, stem + 6, y + dir * 11);
            g.strokePath(hook, juce::PathStrokeType(1.2f));
        }
    }
    if (!up) std::reverse(heads.begin(), heads.end());
    int previous = -100, octave = 0;
    bool displaced = false;
    std::array<int, 4> altered {-100, -100, -100, -100};
    for (const auto& head : heads)
    {
        const auto pitch = head.pitch;
        displaced = !displaced && std::abs(previous - pitch.relative) <= 1;
        previous = pitch.relative;
        const auto cx = displaced ? x + (up ? 8.2f : -8.2f) : x;
        const auto y = baseline - pitch.relative * step;
        const juce::Rectangle<float> oval(cx - 4.75f, y - 3.15f, 9.5f, 6.3f);
        if (quarters >= 1.75)
        {
            g.setColour(panel);
            g.fillEllipse(oval);
            g.setColour(text);
            g.drawEllipse(oval, 1.25f);
        }
        else g.fillEllipse(oval);
        if (head.accidental)
        {
            size_t col = 0;
            while (col + 1 < altered.size() && std::abs(altered[col] - pitch.relative) < 3) ++col;
            altered[col] = pitch.relative;
            g.setFont(juce::FontOptions("Segoe UI Symbol", 13.f, juce::Font::plain));
            g.drawText(juce::String::charToString(head.accidental > 0 ? 0x266f : 0x266e),
                       juce::roundToInt(x) - (up ? 15 : 23) - static_cast<int>(col) * 7, juce::roundToInt(y) - 7,
                       9, 14, juce::Justification::centred);
        }
        if (pitch.octaves && pitch.octaves != octave)
        {
            g.setFont(juce::FontOptions(10.f));
            g.drawText(juce::String(std::abs(pitch.octaves) * 7 + 1) + (pitch.octaves > 0 ? "va" : "vb"),
                       juce::roundToInt(x) + 15, juce::roundToInt(y) - 6, 24, 12, juce::Justification::centredLeft);
        }
        octave = pitch.octaves;
    }
}
}

void paintStaff(juce::Graphics& g, juce::Rectangle<int> area, TempoMap timing, double pixelsPerSecond,
                const AutoScore& score)
{
    const auto visible = area.getIntersection(g.getClipBounds());
    if (visible.isEmpty() || pixelsPerSecond <= 0) return;
    const juce::Graphics::ScopedSaveState restore(g);
    g.reduceClipRegion(visible);
    staffLines(g, area);
    const auto top = static_cast<float>(area.getY());
    const auto xAt = [&](double seconds) {
        return area.getX() + juce::roundToInt(seconds * pixelsPerSecond);
    };
    // Include the overhang of ledger lines, accidentals and octave signs
    // even when only a sliver at the playback cursor is being repainted.
    const auto from = std::max(0., (visible.getX() - area.getX() - 48) / pixelsPerSecond);
    const auto to = (visible.getRight() - area.getX() + 48) / pixelsPerSecond;
    timing.eachBeat(from, to, [&](double time, int, int beat, const TempoMap::Section&) {
        if (beat == 0) g.drawVerticalLine(xAt(time), top + staffTop, top + staffBottom);
    });

    // Carry sharps and cancellations from the start of the first visible
    // measure. No pass over the preceding song is needed when scrolling.
    const auto bar = std::floor(timing.barAtTime(from));
    const auto begin = timing.timeAtBar(bar) - epsilon;
    auto nextBar = timing.timeAtBar(bar + 1);
    auto cursor = std::lower_bound(score.begin(), score.end(), begin,
        [](const ScoreNote& note, double time) { return note.start < time; });
    std::array<bool, scoreLane::staffPitch(139) + 1> altered {};
    std::array<Head, 128> heads;
    g.setColour(text);
    while (cursor != score.end() && cursor->start <= to)
    {
        const auto start = cursor->start;
        if (start >= nextBar - epsilon)
        {
            nextBar = timing.timeAtBar(std::floor(timing.barAtTime(start) + epsilon) + 1);
            altered.fill(false);
        }
        std::bitset<128> seen;
        size_t count = 0;
        int accidentals = 0;
        bool octaveMark = false;
        double end = std::numeric_limits<double>::infinity();
        do
        {
            const auto& note = *cursor++;
            if (!juce::isPositiveAndBelow(note.pitch, 128) || !std::isfinite(note.end) || note.end <= start) continue;
            const auto index = static_cast<size_t>(note.pitch);
            if (seen[index]) continue;
            seen[index] = true;
            const auto pitch = spelling(note.pitch);
            auto& sharp = altered[static_cast<size_t>(scoreLane::staffPitch(note.pitch + 12))];
            const int sign = pitch.sharp == sharp ? 0 : pitch.sharp ? 1 : -1;
            sharp = pitch.sharp;
            if (sign) ++accidentals;
            if (pitch.octaves) octaveMark = true;
            heads[count++] = {pitch, sign};
            end = std::min(end, note.end);
        } while (cursor != score.end() && cursor->start - start < epsilon);

        if (!count || start < from) continue;
        const auto margin = count == 1 ? (accidentals ? 16 : octaveMark ? 11 : 6)
                                       : 14 + std::min(4, accidentals) * 8;
        const auto x = std::max(area.getX() + margin, xAt(start));
        const auto extent = count == 1 ? 13 : octaveMark ? 39 : 15;
        if (cursor != score.end() && xAt(cursor->start) - x < extent + 6)
        {
            // Keep attacks at their actual time when the zoom is too low
            // for full engraving, as in the six-string tablature below.
            for (size_t i = 0; i < count; ++i)
                g.fillRect(xAt(start), area.getY() + staffBottom - heads[i].pitch.relative * step - 1, 2, 3);
            continue;
        }
        // Chord attacks share the shortest duration. Decode project swing
        // for the glyph while retaining the played time for its position.
        const auto quarters = timing.midiQuarterAtTime(end) - timing.midiQuarterAtTime(start);
        if (count == 1)
            scoreLane::drawNote(g, heads[0].pitch, heads[0].accidental, static_cast<float>(x), top, quarters, panel);
        else
            paintChord(g, {heads.data(), count}, static_cast<float>(x), top, quarters);
    }
}

void paintClef(juce::Graphics& g, juce::Rectangle<int> header)
{
    const juce::Graphics::ScopedSaveState restore(g);
    auto strip = header.removeFromRight(43).withTrimmedRight(1);
    if (!g.reduceClipRegion(strip)) return;
    staffLines(g, strip);

    // A vector G clef stays available on machines without a music font.
    // Its spiral surrounds the second staff line from the bottom.
    const auto x = static_cast<float>(strip.getCentreX());
    const auto y = static_cast<float>(strip.getY() + staffBottom - lineGap);
    juce::Path clef;
    clef.startNewSubPath(1.f, -39.f);
    clef.cubicTo(10.f, -27.f, 3.f, -20.f, -5.f, -11.f);
    clef.cubicTo(-14.f, -2.f, -10.f, 8.f, -1.f, 9.f);
    clef.cubicTo(13.f, 11.f, 11.f, -6.f, 1.f, -5.f);
    clef.cubicTo(-5.f, -5.f, -6.f, 1.f, -2.f, 5.f);
    clef.cubicTo(-10.f, 2.f, -8.f, -8.f, 1.f, -8.f);
    clef.cubicTo(14.f, -9.f, 16.f, 13.f, -1.f, 11.f);
    clef.cubicTo(-12.f, 10.f, -17.f, -3.f, -9.f, -13.f);
    clef.cubicTo(-4.f, -19.f, 7.f, -26.f, 1.f, -35.f);
    clef.cubicTo(-7.f, -26.f, 3.f, -5.f, 4.f, 13.f);
    clef.cubicTo(5.f, 24.f, -9.f, 23.f, -8.f, 16.f);
    clef.lineTo(-6.f, 16.f);
    clef.cubicTo(-6.f, 21.f, 3.f, 22.f, 2.5f, 13.f);
    clef.cubicTo(1.f, -5.f, -10.f, -27.f, 1.f, -39.f);
    clef.closeSubPath();
    g.setColour(text);
    g.fillPath(clef, juce::AffineTransform::translation(x, y));
    g.fillEllipse(x - 8.f, y + 12.f, 6.f, 6.f);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    g.drawText("8", strip.withY(juce::roundToInt(y) + 22).withHeight(15), juce::Justification::centred);
}
}
