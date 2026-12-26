#include "../../Shared/Ui/PluginAbout.h"
#include "QuickeningEcho.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::QuickeningEcho>();
}
