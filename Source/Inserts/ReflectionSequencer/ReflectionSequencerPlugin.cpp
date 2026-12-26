#include "ReflectionSequencer.h"
#include "../../Shared/Ui/PluginAbout.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::ReflectionSequencer>();
}
