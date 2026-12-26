#include "../../Shared/Ui/PluginAbout.h"
#include "RadioWave.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::RadioWave>();
}
