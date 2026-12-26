#include "AmpStudioEditor.h"

namespace studio
{
juce::AudioProcessorEditor* AmpStudio::createEditor() { return new AmpStudioEditor(*this); }

juce::AudioProcessorEditor* SoundMeadowAmpStudio::createEditor()
{
    return new AmpStudioEditor(*this, userWorkspace::root().getChildFile("Sound Meadow Amp Studio Favorites.json"), name);
}
}
