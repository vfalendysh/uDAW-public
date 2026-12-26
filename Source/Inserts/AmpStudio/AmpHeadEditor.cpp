#include "AmpHeadEditor.h"

namespace studio
{
juce::AudioProcessorEditor* AmpHead::createEditor()
{
    if (collection) return new AmpHeadEditor(*this, false, nullptr, nullptr, {}, nullptr, collectionName);
    return new AmpHeadIvoryEditor(*this);
}
}
