#pragma once

#include <stdexcept>
#include <vector>

namespace nam
{
class WeightCursor
{
public:
    explicit WeightCursor(const std::vector<float>& weights) : values(weights) {}

    float peek() const { return values.at(position); }
    float next() { return values.at(position++); }
    bool exhausted() const { return position == values.size(); }

private:
    const std::vector<float>& values;
    std::size_t position = 0;
};
}
