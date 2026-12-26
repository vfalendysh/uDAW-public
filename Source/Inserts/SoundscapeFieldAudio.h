#pragma once

#include "../Shared/Dsp/RecordedScene.h"
#include "SoundscapeFieldAudioData.h"

namespace studio::soundscapeFieldAudio
{
#if !defined(UDAW_CITY_KYOTO) && !defined(UDAW_COAST)
inline std::array<fieldRecording::Clip, 20> tokyoRail {
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail1_adpcm, SoundscapeFieldAudioData::Rail1_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail2_adpcm, SoundscapeFieldAudioData::Rail2_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail3_adpcm, SoundscapeFieldAudioData::Rail3_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail4_adpcm, SoundscapeFieldAudioData::Rail4_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail5_adpcm, SoundscapeFieldAudioData::Rail5_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail6_adpcm, SoundscapeFieldAudioData::Rail6_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail7_adpcm, SoundscapeFieldAudioData::Rail7_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail8_adpcm, SoundscapeFieldAudioData::Rail8_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail9_adpcm, SoundscapeFieldAudioData::Rail9_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail10_adpcm, SoundscapeFieldAudioData::Rail10_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail11_adpcm, SoundscapeFieldAudioData::Rail11_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail12_adpcm, SoundscapeFieldAudioData::Rail12_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail13_adpcm, SoundscapeFieldAudioData::Rail13_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail14_adpcm, SoundscapeFieldAudioData::Rail14_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail15_adpcm, SoundscapeFieldAudioData::Rail15_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail16_adpcm, SoundscapeFieldAudioData::Rail16_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail17_adpcm, SoundscapeFieldAudioData::Rail17_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail18_adpcm, SoundscapeFieldAudioData::Rail18_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail19_adpcm, SoundscapeFieldAudioData::Rail19_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Rail20_adpcm, SoundscapeFieldAudioData::Rail20_adpcmSize},
};

inline std::array<fieldRecording::Clip, 20> tokyoStreet {
    fieldRecording::Clip{SoundscapeFieldAudioData::Street21_adpcm, SoundscapeFieldAudioData::Street21_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street22_adpcm, SoundscapeFieldAudioData::Street22_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street23_adpcm, SoundscapeFieldAudioData::Street23_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street24_adpcm, SoundscapeFieldAudioData::Street24_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street25_adpcm, SoundscapeFieldAudioData::Street25_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street26_adpcm, SoundscapeFieldAudioData::Street26_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street27_adpcm, SoundscapeFieldAudioData::Street27_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street28_adpcm, SoundscapeFieldAudioData::Street28_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street29_adpcm, SoundscapeFieldAudioData::Street29_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street30_adpcm, SoundscapeFieldAudioData::Street30_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street31_adpcm, SoundscapeFieldAudioData::Street31_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street32_adpcm, SoundscapeFieldAudioData::Street32_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street33_adpcm, SoundscapeFieldAudioData::Street33_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street34_adpcm, SoundscapeFieldAudioData::Street34_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street35_adpcm, SoundscapeFieldAudioData::Street35_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street36_adpcm, SoundscapeFieldAudioData::Street36_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street37_adpcm, SoundscapeFieldAudioData::Street37_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street38_adpcm, SoundscapeFieldAudioData::Street38_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street39_adpcm, SoundscapeFieldAudioData::Street39_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Street40_adpcm, SoundscapeFieldAudioData::Street40_adpcmSize},
};

inline std::array<fieldRecording::Clip, 8> tokyoPeople {
    fieldRecording::Clip{SoundscapeFieldAudioData::People41_adpcm, SoundscapeFieldAudioData::People41_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People42_adpcm, SoundscapeFieldAudioData::People42_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People43_adpcm, SoundscapeFieldAudioData::People43_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People44_adpcm, SoundscapeFieldAudioData::People44_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People45_adpcm, SoundscapeFieldAudioData::People45_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People46_adpcm, SoundscapeFieldAudioData::People46_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People47_adpcm, SoundscapeFieldAudioData::People47_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::People48_adpcm, SoundscapeFieldAudioData::People48_adpcmSize},
};

inline std::array<fieldRecording::Clip, 1> tokyoWeather {
    fieldRecording::Clip{SoundscapeFieldAudioData::Weather49_adpcm, SoundscapeFieldAudioData::Weather49_adpcmSize},
};

#endif

#if !defined(UDAW_CITY_TOKYO) && !defined(UDAW_COAST)
inline std::array<fieldRecording::Clip, 2> kyotoWater {
    fieldRecording::Clip{SoundscapeFieldAudioData::Water50_adpcm, SoundscapeFieldAudioData::Water50_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Water51_adpcm, SoundscapeFieldAudioData::Water51_adpcmSize},
};

inline std::array<fieldRecording::Clip, 1> kyotoBirds {
    fieldRecording::Clip{SoundscapeFieldAudioData::Birds54_adpcm, SoundscapeFieldAudioData::Birds54_adpcmSize},
};

inline std::array<fieldRecording::Clip, 2> kyotoBell {
    fieldRecording::Clip{SoundscapeFieldAudioData::Bell55_adpcm, SoundscapeFieldAudioData::Bell55_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Bell56_adpcm, SoundscapeFieldAudioData::Bell56_adpcmSize},
};

inline std::array<fieldRecording::Clip, 3> kyotoAir {
    fieldRecording::Clip{SoundscapeFieldAudioData::Air52_adpcm, SoundscapeFieldAudioData::Air52_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Air53_adpcm, SoundscapeFieldAudioData::Air53_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Air62_adpcm, SoundscapeFieldAudioData::Air62_adpcmSize},
};

#endif

#if !defined(UDAW_CITY_KYOTO) && !defined(UDAW_CITY_TOKYO)
inline std::array<fieldRecording::Clip, 3> coastFalls {
    fieldRecording::Clip{SoundscapeFieldAudioData::Falls57_adpcm, SoundscapeFieldAudioData::Falls57_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Falls58_adpcm, SoundscapeFieldAudioData::Falls58_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Falls59_adpcm, SoundscapeFieldAudioData::Falls59_adpcmSize},
};

inline std::array<fieldRecording::Clip, 1> coastWind {
    fieldRecording::Clip{SoundscapeFieldAudioData::Wind63_adpcm, SoundscapeFieldAudioData::Wind63_adpcmSize},
};

inline std::array<fieldRecording::Clip, 2> coastSurf {
    fieldRecording::Clip{SoundscapeFieldAudioData::Surf61_adpcm, SoundscapeFieldAudioData::Surf61_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Surf64_adpcm, SoundscapeFieldAudioData::Surf64_adpcmSize},
};

inline std::array<fieldRecording::Clip, 2> coastDrops {
    fieldRecording::Clip{SoundscapeFieldAudioData::Drops60_adpcm, SoundscapeFieldAudioData::Drops60_adpcmSize},
    fieldRecording::Clip{SoundscapeFieldAudioData::Drops65_adpcm, SoundscapeFieldAudioData::Drops65_adpcmSize},
};

#endif

}
