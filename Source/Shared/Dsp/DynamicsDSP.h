#pragma once

#include "DynamicsSettings.h"
#include <algorithm>

struct DynamicsProcessorState
{
    float envelope = 0, gateGain = 1;

    static float coefficient(float milliseconds, double rate)
    {
        return static_cast<float>(std::exp(-1000.0 / (rate * milliseconds)));
    }

    float gain(DynamicsProcessor processor, float detector, float threshold, float reduction, float makeup,
               float attack, float release)
    {
        const auto coefficient = detector > envelope ? attack : release;
        envelope = detector + coefficient * (envelope - detector);
        switch (processor)
        {
            case DynamicsProcessor::compressor:
                return envelope > threshold ? makeup * std::pow(envelope / threshold, reduction) : makeup;
            case DynamicsProcessor::limiter:
            {
                const auto peak = std::max(detector, envelope);
                return peak > threshold ? threshold / peak : 1.0f;
            }
            case DynamicsProcessor::gate:
            {
                const auto wanted = envelope >= threshold ? 1.0f : 0.001f;
                const auto speed = wanted > gateGain ? attack : release;
                return gateGain = wanted + speed * (gateGain - wanted);
            }
        }
        return 1.0f;
    }
};
