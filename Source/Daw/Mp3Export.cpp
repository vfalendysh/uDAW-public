#include "AudioFileFormats.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <wrl/client.h>
#endif

juce::String AudioFileFormats::encodeMp3(const juce::File& input, const juce::File& output,
                                        const ExportProgress& progress)
{
   #if JUCE_WINDOWS
    using Microsoft::WRL::ComPtr;
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(input.createInputStream().release(), true));
    if (!reader || reader->numChannels != 2 || reader->bitsPerSample != 16 || reader->lengthInSamples <= 0)
        return "Could not read the rendered audio for MP3 encoding.";

    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com) && com != RPC_E_CHANGED_MODE)
        return "Could not initialize the Windows MP3 encoder.";
    const juce::ScopeGuard uninitialize{[com] { if (SUCCEEDED(com)) CoUninitialize(); }};
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
        return "Could not initialize Windows Media Foundation.";
    const juce::ScopeGuard shutdown{[] { MFShutdown(); }};
    const auto rate = static_cast<UINT32>(reader->sampleRate);
    constexpr UINT32 channels = 2, pcmBits = 16, frameBytes = channels * pcmBits / 8;
    constexpr UINT32 mp3BytesPerSecond = 320000 / 8;
    const auto audioType = [rate](ComPtr<IMFMediaType>& type, const GUID& subtype) {
        return SUCCEEDED(MFCreateMediaType(&type)) &&
            SUCCEEDED(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) &&
            SUCCEEDED(type->SetGUID(MF_MT_SUBTYPE, subtype)) &&
            SUCCEEDED(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate)) &&
            SUCCEEDED(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels));
    };
    ComPtr<IMFMediaType> pcm, mp3;
    ComPtr<IMFSinkWriter> writer;
    DWORD outputStream = 0;
    const auto& outputPath = output.getFullPathName();
    if (!audioType(pcm, MFAudioFormat_PCM) || !audioType(mp3, MFAudioFormat_MP3) ||
        FAILED(pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, pcmBits)) ||
        FAILED(pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, frameBytes)) ||
        FAILED(pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * frameBytes)) ||
        FAILED(mp3->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, mp3BytesPerSecond)) ||
        FAILED(MFCreateSinkWriterFromURL(outputPath.toWideCharPointer(), nullptr, nullptr, &writer)) ||
        FAILED(writer->AddStream(mp3.Get(), &outputStream)) ||
        FAILED(writer->SetInputMediaType(outputStream, pcm.Get(), nullptr)) ||
        FAILED(writer->BeginWriting()))
        return "The Windows MP3 encoder could not start. Check that Media Foundation is installed.";

    constexpr int chunk = 4096;
    std::array<int, chunk> left, right;
    int* const planar[] {left.data(), right.data()};
    const auto length = reader->lengthInSamples;
    const auto ticksAt = [rate](int64_t frame) { return frame * 10000000LL / rate; };
    for (int64_t start = 0; start < length;)
    {
        if (progress && !progress(0.75 + 0.24 * static_cast<double>(start) / length, ExportPhase::encoding))
            return "Export cancelled.";
        const auto count = static_cast<int>(std::min<int64_t>(chunk, length - start));
        const auto size = static_cast<DWORD>(count) * frameBytes;
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        BYTE* data = nullptr;
        if (!reader->read(planar, 2, start, count, false) ||
            FAILED(MFCreateMemoryBuffer(size, &buffer)) || FAILED(buffer->Lock(&data, nullptr, nullptr)))
            return "Could not prepare an MP3 audio block.";
        auto* samples = reinterpret_cast<int16_t*>(data);
        for (int i = 0; i < count; ++i)
        {
            samples[2 * i] = static_cast<int16_t>(left[static_cast<size_t>(i)] >> 16);
            samples[2 * i + 1] = static_cast<int16_t>(right[static_cast<size_t>(i)] >> 16);
        }
        if (FAILED(buffer->Unlock()) || FAILED(buffer->SetCurrentLength(size)) ||
            FAILED(MFCreateSample(&sample)) || FAILED(sample->AddBuffer(buffer.Get())) ||
            FAILED(sample->SetSampleTime(ticksAt(start))) ||
            FAILED(sample->SetSampleDuration(ticksAt(start + count) - ticksAt(start))) ||
            FAILED(writer->WriteSample(outputStream, sample.Get())))
            return "Could not encode the complete MP3 file.";
        start += count;
    }
    if (progress && !progress(0.99, ExportPhase::finishing))
        return "Export cancelled.";
    return SUCCEEDED(writer->Finalize()) ? juce::String{} : "Could not finalize the MP3 file.";
   #else
    juce::ignoreUnused(input, output, progress);
    return "MP3 export requires Windows Media Foundation.";
   #endif
}
