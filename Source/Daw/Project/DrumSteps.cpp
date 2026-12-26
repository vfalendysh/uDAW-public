#include "ProjectInternal.h"
#include <bitset>

namespace udaw::project
{
juce::var encodeDrumSteps(const DrumSteps& steps)
{
    juce::Array<juce::var> cells, lanes;
    for (size_t row = 0; row < steps.rows.size(); ++row)
    {
        const auto& lane = steps.lanes[row];
        if (lane != DrumLane{})
            lanes.add(encodeNumbers(std::array{static_cast<int>(row), lane.count, lane.phase, static_cast<int>(lane.direction)}));
        for (int column = 0; column < DrumSteps::maximum; ++column)
        {
            const auto& hit = steps.rows[row][static_cast<size_t>(column)];
            if (hit == DrumStep{}) continue;
            if (hit.gate == 0 && hit.shift == 0)
                cells.add(encodeNumbers(std::array{static_cast<int>(row), column, hit.velocity, hit.repeats, hit.chance}));
            else
                cells.add(encodeNumbers(std::array{static_cast<int>(row), column, hit.velocity, hit.repeats,
                                                   hit.chance, hit.gate, hit.shift}));
        }
    }
    auto result = object({{"columns", steps.columns}, {"beats", steps.beats}, {"cells", cells}});
    if (!lanes.isEmpty()) result.getDynamicObject()->setProperty("lanes", lanes);
    return result;
}

std::shared_ptr<const DrumSteps> decodeDrumSteps(const juce::var& value)
{
    const auto* data = value.getDynamicObject();
    if (!data || !data->getProperty("columns").isInt()) return {};
    auto steps = std::make_shared<DrumSteps>();
    steps->columns = static_cast<int>(data->getProperty("columns"));
    const auto* cells = data->getProperty("cells").getArray();
    if (!readNumber(*data, "beats", steps->beats) || !cells || cells->size() > DrumSteps::maximumGroup) return {};
    constexpr auto rows = static_cast<int>(drumNotes.size());
    if (data->hasProperty("lanes"))
    {
        const auto* lanes = data->getProperty("lanes").getArray();
        if (!lanes || lanes->size() > rows) return {};
        std::bitset<rows> seen;
        for (const auto& lane : *lanes)
        {
            std::array<int, 4> fields {};
            if (!decodeNumbers(lane, fields) || !juce::isPositiveAndBelow(fields[0], rows) ||
                fields[3] < DrumLane::forward || fields[3] > DrumLane::pingPong) return {};
            const auto row = static_cast<size_t>(fields[0]);
            if (seen.test(row)) return {};
            seen.set(row);
            steps->lanes[row] = {fields[1], fields[2], static_cast<DrumLane::Direction>(fields[3])};
        }
    }
    std::bitset<DrumSteps::maximumGroup> seen;
    for (const auto& cell : *cells)
    {
        std::array<int, 7> fields {};
        if (!decodeNumbers(cell, fields))
        {
            std::array<int, 5> legacy {};
            if (!decodeNumbers(cell, legacy)) return {};
            std::copy(legacy.begin(), legacy.end(), fields.begin());
        }
        if (!juce::isPositiveAndBelow(fields[0], rows) || !juce::isPositiveAndBelow(fields[1], DrumSteps::maximum))
            return {};
        const auto row = static_cast<size_t>(fields[0]), column = static_cast<size_t>(fields[1]);
        const auto index = row * DrumSteps::maximum + column;
        if (seen.test(index)) return {};
        seen.set(index);
        steps->rows[row][column] = {fields[2], fields[3], fields[4], fields[5], fields[6]};
    }
    return steps->valid() ? steps : nullptr;
}
}
