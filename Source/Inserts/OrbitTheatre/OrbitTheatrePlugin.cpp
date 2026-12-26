#include "../../Shared/Ui/PluginAbout.h"
#include "OrbitTheatre.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::OrbitTheatre>();
}
