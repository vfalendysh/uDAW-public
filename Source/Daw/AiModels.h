#pragma once

#include "AiSettings.h"

namespace ai
{
struct ModelList
{
    juce::StringArray names;
    juce::String error;
};

const char* keyPage(Provider);
void fetchModels(Provider, juce::String key, std::function<void(ModelList)> finished);
bool testModelCatalog();
}
