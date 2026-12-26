#include "MemoryMosaicPresets.h"
#include "MemoryMosaicVisual.h"
#include "../CreativeEditor.h"

namespace studio
{
juce::AudioProcessorEditor* MemoryMosaic::createEditor()
{
    return new CreativeEditor<MemoryMosaic, MemoryMosaicVisual>(*this, "Memory Mosaic", "Live audio mosaic",
        "Memory Mosaic presets", memoryMosaic::factory, memoryMosaic::groups);
}
}
