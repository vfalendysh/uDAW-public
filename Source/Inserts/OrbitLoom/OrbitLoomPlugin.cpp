#include "../../Shared/Ui/PluginAbout.h"
#include "OrbitLoom.h"
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::OrbitLoom>();
}
