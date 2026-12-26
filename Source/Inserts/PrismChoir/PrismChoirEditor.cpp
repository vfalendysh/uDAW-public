#include "PrismChoirPresets.h"
#include "PrismChoirVisual.h"
#include "../CreativeEditor.h"

namespace studio
{
juce::AudioProcessorEditor* PrismChoir::createEditor()
{
    return new CreativeEditor<PrismChoir, PrismChoirVisual>(*this, "Prism Choir", "Adaptive vocal resynthesis",
        "Prism Choir presets", prismChoir::factory, prismChoir::groups);
}
}
