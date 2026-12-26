#include "TokyoRailRecording.h"
#include "TokyoRailAudioData.h"

namespace studio::citySoundscapes::tokyoRecording
{
juce::String credits()
{
    return juce::String::fromUTF8(TokyoRailAudioData::TokyoRailCredits_txt, TokyoRailAudioData::TokyoRailCredits_txtSize);
}

Sample crosswalkCrowd() noexcept
{
    return {TokyoRailAudioData::TokyoCrosswalkCrowd_pcm, TokyoRailAudioData::TokyoCrosswalkCrowd_pcmSize / 4, 2};
}

Sample crossingSignal(bool cuckoo) noexcept
{
    using namespace TokyoRailAudioData;
    if (cuckoo) return {TokyoCrosswalkCuckoo_pcm, TokyoCrosswalkCuckoo_pcmSize / 4, 2};
    return {TokyoCrosswalkPiyo_pcm, TokyoCrosswalkPiyo_pcmSize / 4, 2};
}

Sample streetTraffic() noexcept
{
    return {TokyoRailAudioData::TokyoStreetTraffic_pcm, TokyoRailAudioData::TokyoStreetTraffic_pcmSize / 4, 2};
}

Sample impact(int index) noexcept
{
    return {TokyoRailAudioData::TokyoRailJoints_pcm + index * impactFrames * 2, impactFrames};
}

Sample rolling(bool express) noexcept
{
    if (express) return {TokyoRailAudioData::TokyoRailExpress_pcm, TokyoRailAudioData::TokyoRailExpress_pcmSize / 2};
    return {TokyoRailAudioData::TokyoRailLocal_pcm, TokyoRailAudioData::TokyoRailLocal_pcmSize / 2};
}
}
