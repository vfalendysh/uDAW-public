#include "../../Shared/Ui/PluginAbout.h"
#include "PhaseAlign.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::PhaseAlign>();
}
