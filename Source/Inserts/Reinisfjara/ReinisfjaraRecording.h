#pragma once

#include "../../Shared/Dsp/FieldRecording.h"
#include "ReinisfjaraAudioData.h"

namespace studio::iceland
{
inline fieldRecording::Sample vikSurf() noexcept
{
    using namespace ReinisfjaraAudioData;
    return {ReynisfjaraVikSurf_pcm, ReynisfjaraVikSurf_pcmSize / 4, 2};
}

inline fieldRecording::Sample beachGust() noexcept
{
    using namespace ReinisfjaraAudioData;
    return {ReynisfjaraBeachGust_pcm, ReynisfjaraBeachGust_pcmSize / 4, 2};
}

inline juce::String recordingCredits()
{
    using namespace ReinisfjaraAudioData;
    return juce::String::fromUTF8(ReynisfjaraRecordingCredits_txt, ReynisfjaraRecordingCredits_txtSize);
}
}
