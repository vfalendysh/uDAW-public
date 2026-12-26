#include "KyotoRecording.h"

#include "KyotoAudioData.h"

namespace studio::citySoundscapes
{
tokyoRecording::Sample gardenRecording(GardenRecording sound) noexcept
{
    using namespace KyotoAudioData;
    switch (sound)
    {
        case GardenRecording::bamboo: return {KyotoBamboo_pcm, KyotoBamboo_pcmSize / 2};
        case GardenRecording::water: return {KyotoWater_pcm, KyotoWater_pcmSize / 4, 2};
        case GardenRecording::bowl: return {KyotoBowl_pcm, KyotoBowl_pcmSize / 2};
        case GardenRecording::wind: return {KyotoWind_pcm, KyotoWind_pcmSize / 4, 2};
        case GardenRecording::chatter: return {KyotoChatter_pcm, KyotoChatter_pcmSize / 2};
        case GardenRecording::floor: return {KyotoTempleFloor_pcm, KyotoTempleFloor_pcmSize / 2};
    }
    jassertfalse;
    return {nullptr, 0};
}

juce::String kyotoRecordingCredits()
{
    return juce::String::fromUTF8(KyotoAudioData::KyotoRecordingCredits_txt, KyotoAudioData::KyotoRecordingCredits_txtSize);
}
}
