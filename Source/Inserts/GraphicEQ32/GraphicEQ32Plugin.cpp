#include "../../Shared/Ui/PluginAbout.h"
#include "GraphicEQ32.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::GraphicEQ32>();
}
