#pragma once

#include "Session.h"

namespace AudioFileFormats
{
    bool canImport(const juce::File&);
    juce::String fileFilter();
    juce::String validateLength(int64_t frames, double rate, int channels, int64_t available);
    juce::String decodeFallback(const juce::File&, int64_t available, AudioSource&, int previewSeconds = 0);
    juce::String readPreview(const juce::File&, double playbackRate, AudioSource&);
    juce::String encodeMp3(const juce::File& input, const juce::File& output, const ExportProgress&);
    bool finishWav(std::unique_ptr<juce::AudioFormatWriter>&, juce::FileOutputStream&, int64_t frames);
    const char* exportExtension(ExportFormat);
    std::unordered_map<juce::String, juce::String> writerMetadata(ExportFormat, const SongMetadata&);
    juce::String writeExportMetadata(const juce::File&, ExportFormat, const SongMetadata&, const ExportProgress&);
}
