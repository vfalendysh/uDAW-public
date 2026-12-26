#pragma once

#include "../Shared/Dsp/MusicalKey.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

struct TimeSignature
{
    int numerator = 4, denominator = 4;
    bool isValid() const { return numerator >= 1 && numerator <= 12 && (denominator == 4 || denominator == 8); }
    double beatSeconds(double bpm) const { return 60.0 * 4 / (bpm * denominator); }
    double quartersPerBar() const { return 4.0 * numerator / denominator; }
    juce::String text() const { return juce::String(numerator) + "/" + juce::String(denominator); }
    bool operator==(const TimeSignature&) const = default;
};

struct SectionOverrides
{
    bool inheritTempo = false, inheritMeter = false;
    double endBpm = 0;
    MusicalKey key;
    int swing = 50, clickSubdivision = 1, clickAccents = 1;
    int transpose = 0;

    bool valid() const
    {
        return (endBpm == 0 || (std::isfinite(endBpm) && endBpm >= 30 && endBpm <= 300)) && key.valid() &&
               swing >= 50 && swing <= 75 && clickSubdivision >= 1 && clickSubdivision <= 4 &&
               clickAccents >= 1 && clickAccents < (1 << 12) && (clickAccents & 1) != 0 &&
               transpose >= -24 && transpose <= 24;
    }
    bool operator==(const SectionOverrides&) const = default;
};

struct TempoChange
{
    int bar = 2;
    double bpm = 120;
    TimeSignature meter;
    SectionOverrides overrides;

    static TempoChange inherited(int number)
    {
        TempoChange result;
        result.bar = number;
        result.overrides.inheritTempo = result.overrides.inheritMeter = true;
        return result;
    }
    bool operator==(const TempoChange&) const = default;
};

struct TempoMap
{
    double bpm;
    TimeSignature meter;
    std::span<const TempoChange> changes;

    struct Section
    {
        double seconds, quarter, bar, bpm;
        TimeSignature meter;
        size_t following = 0;
        double slope = 0;
        SectionOverrides overrides;

        double bpmAt(double offset) const { return bpm + slope * offset; }
        double secondsAt(double offset) const
        {
            if (slope == 0 || offset <= 0) return seconds + offset * 60 / bpm;
            return seconds + 60 * std::log1p(slope * offset / bpm) / slope;
        }
        double quartersAt(double time) const
        {
            const auto duration = time - seconds;
            if (slope == 0 || duration <= 0) return duration * bpm / 60;
            return bpm * std::expm1(duration * slope / 60) / slope;
        }
    };

    Section atTime(double seconds) const { return locate(seconds, &Section::seconds); }
    Section atQuarter(double quarter) const { return locate(quarter, &Section::quarter); }
    Section atBar(double bar) const { return locate(bar, &Section::bar); }
    MusicalKey keyAtQuarter(double quarter) const { return atQuarter(quarter).overrides.key; }
    MusicalKey keyAtTime(double seconds) const { return atTime(seconds).overrides.key; }

    double timeAtQuarter(double quarter) const
    {
        const auto section = atQuarter(quarter);
        return section.secondsAt(quarter - section.quarter);
    }

    double quarterAtTime(double seconds) const
    {
        const auto section = atTime(seconds);
        return section.quarter + section.quartersAt(seconds);
    }

    double timeAtBar(double bar) const
    {
        const auto section = atBar(bar);
        return section.secondsAt((bar - section.bar) * section.meter.quartersPerBar());
    }

    double quarterAtBar(double bar) const
    {
        const auto section = atBar(bar);
        return section.quarter + (bar - section.bar) * section.meter.quartersPerBar();
    }

    double barAtTime(double seconds) const
    {
        const auto section = atTime(seconds);
        return section.bar + section.quartersAt(seconds) / section.meter.quartersPerBar();
    }

    double barAtQuarter(double quarter) const
    {
        const auto section = atQuarter(quarter);
        return section.bar + (quarter - section.quarter) / section.meter.quartersPerBar();
    }

    double nextChange(double seconds) const
    {
        const auto section = atTime(seconds);
        return section.following < changes.size() ? next(section).seconds : std::numeric_limits<double>::infinity();
    }

    double bpmAtTime(double seconds) const
    {
        const auto section = atTime(seconds);
        return section.bpmAt(section.quartersAt(seconds));
    }

    double minimumBpm(double begin, double end) const
    {
        auto section = atTime(begin);
        auto minimum = section.bpmAt(section.quartersAt(begin));
        while (section.following < changes.size())
        {
            const auto following = next(section);
            if (following.seconds > end) break;
            minimum = std::min({minimum, section.bpmAt(following.quarter - section.quarter), following.bpm});
            section = following;
        }
        return std::min(minimum, section.bpmAt(section.quartersAt(end)));
    }

    double swingQuarter(double quarter) const { return warp(atQuarter(quarter), quarter, false); }

    double midiTimeAtQuarter(double quarter) const
    {
        const auto section = atQuarter(quarter);
        return section.secondsAt(warp(section, quarter, false) - section.quarter);
    }

    double midiQuarterAtTime(double seconds) const
    {
        const auto section = atTime(seconds);
        return warp(section, section.quarter + section.quartersAt(seconds), true);
    }

    double snap(double seconds, int division) const
    {
        if (division == 0)
            return timeAtBar(std::round(barAtTime(seconds)));
        const auto bar = std::floor(barAtTime(seconds) + 1.0e-9);
        const auto start = quarterAtBar(bar);
        const auto end = quarterAtBar(bar + 1);
        const auto quarter = quarterAtTime(seconds);
        const auto step = 4.0 / division;
        const auto lower = start + std::floor((quarter - start + 1.0e-9) / step) * step;
        const auto upper = std::min(lower + step, end);
        return timeAtQuarter(quarter - lower < upper - quarter ? lower : upper);
    }

    template<class Callback>
    void eachBeat(double begin, double end, Callback visit) const
    {
        eachPulse(begin, end, false, [&](double time, int bar, int beat, int, const Section& section) {
            visit(time, bar, beat, section);
        });
    }

    template<class Callback>
    void eachClick(double begin, double end, Callback visit) const
    {
        eachPulse(begin, end, true, visit);
    }

private:
    template<class Callback>
    void eachPulse(double begin, double end, bool click, Callback visit) const
    {
        auto section = atTime(begin);
        for (;;)
        {
            const auto following = section.following < changes.size() ? std::optional{next(section)} : std::nullopt;
            const auto subdivision = click ? section.overrides.clickSubdivision : 1;
            const auto step = 4.0 / (section.meter.denominator * subdivision);
            const auto first = static_cast<int>(std::ceil(section.quartersAt(begin) / step - 1.0e-9));
            const auto limit = following ? std::min(end, following->seconds) : end;
            for (auto index = first;; ++index)
            {
                const auto time = section.secondsAt(index * step);
                if (time >= limit - 1.0e-10) break;
                const auto pulses = section.meter.numerator * subdivision;
                const auto inBar = (index % pulses + pulses) % pulses;
                const auto bar = static_cast<int>(section.bar) + (index - inBar) / pulses;
                visit(time, bar, inBar / subdivision, inBar % subdivision, section);
            }
            if (!following || following->seconds >= end) return;
            section = *following;
            begin = section.seconds;
        }
    }

    static double warp(const Section& section, double quarter, bool inverse)
    {
        const auto amount = section.overrides.swing / 100.0;
        const auto offset = quarter - section.quarter;
        if (amount == 0.5 || offset <= 0)
            return quarter;
        const auto bar = section.meter.quartersPerBar();
        const auto inside = std::fmod(offset, bar);
        const auto pair = std::floor(inside);
        if (pair + 1 > bar)
            return quarter;
        const auto position = inside - pair;
        const auto moved = inverse
            ? (position < amount ? 0.5 * position / amount : 0.5 + 0.5 * (position - amount) / (1 - amount))
            : (position < 0.5 ? 2 * amount * position : amount + 2 * (1 - amount) * (position - 0.5));
        return quarter + moved - position;
    }

    Section locate(double value, double Section::*coordinate) const
    {
        Section section {0, 0, 1, bpm, meter};
        if (!changes.empty() && changes.front().bar == 1)
            section = next(section);
        while (section.following < changes.size())
        {
            const auto following = next(section);
            if (value < following.*coordinate - 1.0e-9) break;
            section = following;
        }
        return section;
    }

    Section next(const Section& section) const
    {
        const auto& change = changes[section.following];
        const auto quarters = (change.bar - section.bar) * section.meter.quartersPerBar();
        Section result {section.secondsAt(quarters), section.quarter + quarters, static_cast<double>(change.bar),
                        change.overrides.inheritTempo ? bpm : change.bpm,
                        change.overrides.inheritMeter ? meter : change.meter, section.following + 1, 0, change.overrides};
        if (change.overrides.endBpm != 0 && result.following < changes.size())
            result.slope = (change.overrides.endBpm - result.bpm) /
                           ((changes[result.following].bar - change.bar) * result.meter.quartersPerBar());
        return result;
    }
};

struct TempoDisplay
{
    void update(TempoMap timing)
    {
        bpm = timing.bpm;
        meter = timing.meter;
        changes.assign(timing.changes.begin(), timing.changes.end());
    }

    TempoMap map() const { return {bpm, meter, changes}; }

    double bpm = 120;
    TimeSignature meter;
    std::vector<TempoChange> changes;
};
