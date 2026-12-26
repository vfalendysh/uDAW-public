#include "../../Shared/Ui/PluginAbout.h"
#include "BandImage.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::BandImage>();
}
