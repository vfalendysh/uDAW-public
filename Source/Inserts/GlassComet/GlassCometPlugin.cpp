#include "../../Shared/Ui/PluginAbout.h"
#include "GlassComet.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::GlassComet>();
}
