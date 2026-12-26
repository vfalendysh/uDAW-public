#include "Bounce.h"
#include "AudioFileFormats.h"

juce::String InstrumentBounce::writeWav(const AudioSource& audio) const
{
    const juce::TemporaryFile staged(outputFile);
    auto output = std::make_unique<juce::FileOutputStream>(staged.getFile(), 0);
    if (!output->openedOk()) return "Could not create the selected-path WAV.";
    auto* file = output.get();
    std::unique_ptr<juce::OutputStream> stream(std::move(output));
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(channels).withBitsPerSample(32)
        .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!writer) return "Could not prepare the selected-path WAV.";
    for (int from = 0; from < frameCount; from += 4096)
    {
        if (cancelled.load(std::memory_order_relaxed)) return "Render cancelled.";
        if (!writer->writeFromAudioSampleBuffer(audio.samples, from, std::min(4096, frameCount - from)))
            return "Could not write the selected-path WAV.";
    }
    if (!AudioFileFormats::finishWav(writer, *file, frameCount)) return "Could not finish the selected-path WAV.";
    if (cancelled.load(std::memory_order_relaxed)) return "Render cancelled.";
    if (!staged.overwriteTargetFileWithTemporary()) return "Could not replace the destination WAV.";
    return {};
}
