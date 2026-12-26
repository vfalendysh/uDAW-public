#include "GuitarPedalboardEditor.h"

namespace studio
{
juce::AudioProcessorEditor* GuitarPedalboard::createEditor() { return new GuitarPedalboardEditor(*this); }

juce::AudioProcessorEditor* SoundMeadow::createEditor()
{
    return new GuitarPedalboardEditor(*this, userWorkspace::root().getChildFile("Ivory Coast Favorites.json"), true);
}
}
