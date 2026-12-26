#include "HardwareInsertEngine.h"
#include <cmath>

namespace studio
{
void HardwareInsertBlock::process(float* left, float* right, int offset, int count, int64_t timelineFrame) noexcept
{
    if (offset < 0 || count < 0 || offset > frames || count > frames - offset)
    {
        invalid = true;
        return;
    }
    for (int i = 0; i < count; ++i)
    {
        const int sample = offset + i;
        if (!std::isfinite(left[i]) || !std::isfinite(right[i]) ||
            !std::isfinite(input[0][sample]) || !std::isfinite(input[1][sample]) ||
            std::abs(input[0][sample]) >= .995f || std::abs(input[1][sample]) >= .995f)
            invalid = true;
        const auto sendFrame = timelineFrame + i + roundTrip;
        const bool sendInRange = !recorded || (sendFrame >= first && sendFrame < first + recorded->getNumSamples());
        send[0][sample] = invalid || !sendInRange ? 0.f : hardwareSendLevel * std::clamp(left[i], -1.f, 1.f);
        send[1][sample] = invalid || !sendInRange ? 0.f : hardwareSendLevel * std::clamp(right[i], -1.f, 1.f);
        for (size_t lane = 0; lane < send.size(); ++lane)
            peakSend[lane] = std::max(peakSend[lane], std::abs(send[lane][sample]));
        const bool returning = warm == 0 && !invalid;
        if (warm > 0) --warm;
        left[i] = returning ? input[0][sample] : 0.f;
        right[i] = returning ? input[1][sample] : 0.f;
        peakReturn[0] = std::max(peakReturn[0], std::abs(left[i]));
        peakReturn[1] = std::max(peakReturn[1], std::abs(right[i]));
        if (recorded && recordedFrames && returning)
        {
            const auto destination = timelineFrame + i - first;
            if (destination >= 0 && destination < recorded->getNumSamples())
            {
                if (destination != *recordedFrames) invalid = true;
                else
                {
                    recorded->setSample(0, static_cast<int>(destination), left[i]);
                    recorded->setSample(1, static_cast<int>(destination), right[i]);
                    ++*recordedFrames;
                }
            }
        }
    }
}
}
