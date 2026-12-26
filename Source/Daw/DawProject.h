#pragma once

#include "Session.h"

namespace dawProject
{
inline constexpr auto extension = ".dawproject";
inline constexpr auto filter = "*.dawproject";

struct Export
{
    Arrangement project;
    SongMetadata metadata;
    juce::String title;
};

Export prepareExport(const Session&, juce::String title);
juce::String write(const Export&, const juce::File&, juce::StringArray& warnings);
}

int runDawProjectTest(const juce::File& = {}, const juce::File& exported = {});
