#include "CitySoundscape.h"
#include "../../Shared/Ui/PluginAbout.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #if defined(UDAW_CITY_TOKYO)
    return new studio::ExternalPlugin<studio::citySoundscapes::DayInTokyo, studio::citySoundscapes::tokyoRecording::credits>();
   #else
    return new studio::ExternalPlugin<studio::citySoundscapes::SpiritOfKyoto, studio::citySoundscapes::kyotoRecordingCredits>();
   #endif
}
