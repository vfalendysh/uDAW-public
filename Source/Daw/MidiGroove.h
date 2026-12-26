#pragma once

#include "MidiPattern.h"
#include <algorithm>
#include <set>

namespace studio
{
struct MidiGroove
{
    double step = 0.25;
    std::vector<std::optional<double>> offsets;

    bool valid() const
    {
        return std::isfinite(step) && step >= 1.0 / 64 && step <= 4 &&
            !offsets.empty() && offsets.size() <= 4096 &&
            std::any_of(offsets.begin(), offsets.end(), [](const auto& offset) { return offset.has_value(); }) &&
            std::all_of(offsets.begin(), offsets.end(), [&](const auto& offset) {
                return !offset || (std::isfinite(*offset) && std::abs(*offset) <= step * 0.5 + 1e-8);
            });
    }

    static std::optional<MidiGroove> capture(const MidiPattern& pattern, const std::set<int>& selected, double step)
    {
        if (!std::isfinite(step) || step < 1.0 / 64 || step > 4 || !pattern.valid()) return {};
        const auto cells = std::ceil(pattern.beats / step - 1.0e-8);
        if (cells < 1 || cells > 4096) return {};
        const auto count = static_cast<int>(cells);
        MidiGroove result {step, std::vector<std::optional<double>>(static_cast<size_t>(count))};
        std::vector<double> sums(static_cast<size_t>(count));
        std::vector<int> hits(static_cast<size_t>(count));
        for (size_t i = 0; i < pattern.notes.size(); ++i)
        {
            if (!selected.empty() && !selected.contains(static_cast<int>(i))) continue;
            const auto& note = pattern.notes[i];
            const auto ordinal = std::llround(note.beat / step);
            const auto slot = static_cast<size_t>(ordinal % count);
            sums[slot] += note.beat - ordinal * step;
            ++hits[slot];
        }
        for (size_t i = 0; i < result.offsets.size(); ++i)
            if (hits[i] != 0) result.offsets[i] = sums[i] / hits[i];
        return result.valid() ? std::optional{std::move(result)} : std::nullopt;
    }

    void apply(MidiPattern& pattern, const std::set<int>& selected, double strength) const
    {
        if (!valid() || !std::isfinite(strength)) return;
        strength = std::clamp(strength, 0.0, 1.0);
        for (size_t i = 0; i < pattern.notes.size(); ++i)
        {
            if (!selected.empty() && !selected.contains(static_cast<int>(i))) continue;
            auto& note = pattern.notes[i];
            const auto ordinal = std::llround(note.beat / step);
            const auto offset = offsets[static_cast<size_t>(ordinal) % offsets.size()];
            if (!offset) continue;
            const auto target = ordinal * step + *offset;
            note.beat = std::clamp(note.beat + (target - note.beat) * strength, 0.0, std::max(0.0, pattern.beats - note.length));
        }
    }

    bool save(const juce::File& file) const
    {
        if (!valid()) return false;
        juce::DynamicObject::Ptr document = new juce::DynamicObject();
        document->setProperty("version", 1);
        document->setProperty("step", step);
        juce::Array<juce::var> values;
        for (const auto& offset : offsets) values.add(offset ? juce::var(*offset) : juce::var{});
        document->setProperty("offsets", values);
        const juce::TemporaryFile temporary(file);
        return temporary.getFile().replaceWithText(juce::JSON::toString(juce::var(document.get()))) &&
            temporary.overwriteTargetFileWithTemporary();
    }

    static std::optional<MidiGroove> load(const juce::File& file)
    {
        if (!file.existsAsFile() || !juce::isPositiveAndBelow(file.getSize(), 256 * 1024)) return {};
        const auto json = juce::JSON::parse(file);
        const auto* data = json.getDynamicObject();
        if (!data || data->getProperty("version") != juce::var(1)) return {};
        const auto& step = data->getProperty("step");
        const auto* entries = data->getProperty("offsets").getArray();
        if (!(step.isDouble() || step.isInt()) || !entries || entries->size() > 4096) return {};
        MidiGroove result;
        result.step = static_cast<double>(step);
        for (const auto& value : *entries)
        {
            if (value.isVoid()) result.offsets.emplace_back();
            else if (value.isDouble() || value.isInt()) result.offsets.emplace_back(static_cast<double>(value));
            else return {};
        }
        return result.valid() ? std::optional{std::move(result)} : std::nullopt;
    }
};
}
