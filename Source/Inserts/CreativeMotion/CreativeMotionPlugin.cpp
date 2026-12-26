#include "../../Shared/Ui/PluginAbout.h"
#if defined(UDAW_CREATIVE_ICE_RELAY)
 #include "IceRelay.h"
#elif defined(UDAW_CREATIVE_SIGNAL_WEATHER)
 #include "SignalWeather.h"
#elif defined(UDAW_CREATIVE_SWITCHYARD)
 #include "Switchyard.h"
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
#if defined(UDAW_CREATIVE_ICE_RELAY)
    return new studio::ExternalPlugin<studio::IceRelay>();
#elif defined(UDAW_CREATIVE_SIGNAL_WEATHER)
    return new studio::ExternalPlugin<studio::SignalWeather>();
#elif defined(UDAW_CREATIVE_SWITCHYARD)
    return new studio::ExternalPlugin<studio::Switchyard>();
#else
 #error A creative insert must be selected
#endif
}
