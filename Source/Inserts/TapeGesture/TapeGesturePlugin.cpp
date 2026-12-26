#include "../../Shared/Ui/PluginAbout.h"
#include "TapeGesture.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::TapeGesture>();
}
