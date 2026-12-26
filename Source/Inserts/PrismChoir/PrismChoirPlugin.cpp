#include "../../Shared/Ui/PluginAbout.h"
#include "PrismChoir.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::PrismChoir>();
}
