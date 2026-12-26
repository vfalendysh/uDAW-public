#include "Reinisfjara.h"
#include "../../Shared/Ui/PluginAbout.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::iceland::Reinisfjara, studio::iceland::recordingCredits>();
}
