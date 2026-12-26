#include "../../Shared/Ui/PluginAbout.h"
#include "BeatRepeat.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::BeatRepeat>();
}
