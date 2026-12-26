#pragma once

#include "DawProject.h"

namespace projectExchange
{
enum class Format { dawproject, aaf, otio, ardour };
const char* name(Format);
const char* extension(Format);
inline constexpr auto filter = "*.dawproject;*.aaf;*.otio;*.ardour";
std::optional<Format> fromFile(const juce::File&);
juce::String write(const dawProject::Export&, const juce::File&, juce::StringArray& warnings,
                   const std::atomic<bool>* cancel = nullptr);
}

int runTimelineExchangeTest(projectExchange::Format);
