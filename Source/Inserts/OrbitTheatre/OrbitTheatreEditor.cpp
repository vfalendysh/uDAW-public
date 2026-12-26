#include "OrbitTheatrePresets.h"
#include "OrbitTheatreVisual.h"
#include "../CreativeEditor.h"

namespace studio
{
juce::AudioProcessorEditor* OrbitTheatre::createEditor()
{
    return new CreativeEditor<OrbitTheatre, OrbitTheatreVisual>(*this, "Orbit Theatre", "Responsive spatial motion",
        "Orbit Theatre presets", orbitTheatre::factory, orbitTheatre::groups);
}
}
