#include "AudioFileFormats.h"
#include "DiskRecording.h"
#include <opusfile.h>
#include <cstdio>
#include <cmath>
#include <limits>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <propvarutil.h>
 #include <wrl/client.h>
#endif

namespace
{
constexpr auto extensions = "wav;wave;bwf;aif;aiff;aifc;flac;ogg;oga;opus;mp3;m4a;aac;adts";
constexpr auto timelineLimitError = "The audio source exceeds the one-hour limit.";
constexpr auto memoryLimitError = "The project's 4 GiB decoded-audio budget is full. Audio kept in undo and redo counts toward this budget.";

void writeInterleaved(AudioSource& source, const float* interleaved, int offset, int frames)
{
    const auto channels = source.samples.getNumChannels();
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* destination = source.samples.getWritePointer(channel, offset);
        for (int frame = 0; frame < frames; ++frame)
            destination[frame] = interleaved[static_cast<size_t>(frame) * channels + static_cast<size_t>(channel)];
    }
}

juce::String decodeOpus(const juce::File& file, int64_t available, AudioSource& source, int previewSeconds)
{
    const auto failure = "Could not decode the Ogg Opus audio in " + file.getFileName() + ".";
    auto input = file.createInputStream();
    if (!input)
        return failure;
    const OpusFileCallbacks callbacks {
        [](void* stream, unsigned char* destination, int count) {
            return static_cast<juce::FileInputStream*>(stream)->read(destination, count);
        },
        [](void* stream, opus_int64 offset, int whence) {
            auto& fileStream = *static_cast<juce::FileInputStream*>(stream);
            const auto length = fileStream.getTotalLength();
            const auto base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? fileStream.getPosition() : length;
            if (offset < -base || offset > length - base)
                return -1;
            return fileStream.setPosition(base + offset) ? 0 : -1;
        },
        [](void* stream) -> opus_int64 { return static_cast<juce::FileInputStream*>(stream)->getPosition(); },
        nullptr
    };
    const std::unique_ptr<OggOpusFile, decltype(&op_free)> decoder(
        op_open_callbacks(input.get(), &callbacks, nullptr, 0, nullptr), &op_free);
    if (!decoder)
        return failure;
    constexpr double rate = 48000;
    const auto fullLength = op_pcm_total(decoder.get(), -1);
    const auto frames = previewSeconds > 0 ? std::min(fullLength, static_cast<ogg_int64_t>(previewSeconds * rate)) : fullLength;
    const auto channels = op_channel_count(decoder.get(), 0);
    for (int link = 0; link < op_link_count(decoder.get()); ++link)
        if (op_channel_count(decoder.get(), link) != channels)
            return "The channel count changes within " + file.getFileName() + ".";
    if (const auto error = AudioFileFormats::validateLength(frames, rate, channels, available); error.isNotEmpty())
        return error;

    source.rate = rate;
    source.format = "Ogg Opus";
    source.bitDepth = 0;
    source.samples.setSize(channels, static_cast<int>(frames));
    std::array<float, 5760 * 2> interleaved;
    int written = 0;
    while (written < frames)
    {
        const auto samples = static_cast<int>(std::min<int64_t>(interleaved.size(), (frames - written) * channels));
        const auto count = op_read_float(decoder.get(), interleaved.data(), samples, nullptr);
        if (count <= 0 || count > frames - written)
            return failure;
        writeInterleaved(source, interleaved.data(), written, count);
        written += count;
    }
    return {};
}

juce::String decodeWindowsMedia(const juce::File& file, int64_t available, AudioSource& source, int previewSeconds)
{
    const auto name = file.getFileName();
    const auto failure = "Windows could not decode " + name + " as a supported audio file.";
   #if JUCE_WINDOWS
    using Microsoft::WRL::ComPtr;
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com) && com != RPC_E_CHANGED_MODE)
        return failure;
    const juce::ScopeGuard uninitialize{[com] { if (SUCCEEDED(com)) CoUninitialize(); }};
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
        return "Windows media codecs are unavailable for " + name + ".";
    const juce::ScopeGuard shutdown{[] { MFShutdown(); }};

    ComPtr<IMFSourceReader> reader;
    constexpr auto stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    if (FAILED(MFCreateSourceReaderFromURL(file.getFullPathName().toWideCharPointer(), nullptr, &reader)) ||
        FAILED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE)) ||
        FAILED(reader->SetStreamSelection(stream, TRUE)))
        return failure;

    ComPtr<IMFMediaType> native, output;
    if (FAILED(reader->GetNativeMediaType(stream, 0, &native)) || FAILED(MFCreateMediaType(&output)) ||
        FAILED(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(output->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float)))
        return failure;
    const auto channels = MFGetAttributeUINT32(native.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
    if (channels > 2)
        return "Choose a mono or stereo audio file.";
    if (channels == 0 || FAILED(reader->SetCurrentMediaType(stream, nullptr, output.Get())))
        return failure;

    ComPtr<IMFMediaType> decoded;
    if (FAILED(reader->GetCurrentMediaType(stream, &decoded)))
        return failure;
    const auto rate = MFGetAttributeUINT32(decoded.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
    if (rate == 0 || MFGetAttributeUINT32(decoded.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0) != channels)
        return failure;
    const auto frameBytes = static_cast<DWORD>(channels * sizeof(float));
    const auto timelineLimit = static_cast<int64_t>((previewSeconds > 0 ? previewSeconds : Session::maxTime) * rate);
    const auto memoryFrames = available / frameBytes;
    const auto limit = std::min({timelineLimit, memoryFrames, int64_t{std::numeric_limits<int>::max()}});
    const auto limitMessage = timelineLimit <= memoryFrames ? timelineLimitError : memoryLimitError;
    if (limit <= 0)
        return limitMessage;

    PROPVARIANT duration;
    PropVariantInit(&duration);
    const juce::ScopeGuard clearDuration{[&duration] { PropVariantClear(&duration); }};
    int64_t expected = 0;
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration)) &&
        duration.vt == VT_UI8)
    {
        const auto estimate = std::ceil(static_cast<double>(duration.uhVal.QuadPart) * rate / 10000000.0);
        if (previewSeconds == 0 && estimate > static_cast<double>(limit) + rate)
            return limitMessage;
        expected = static_cast<int64_t>(std::min(estimate, static_cast<double>(limit)));
    }

    const auto numChannels = static_cast<int>(channels);
    source.rate = rate;
    GUID originalSubtype {};
    const auto alac = SUCCEEDED(native->GetGUID(MF_MT_SUBTYPE, &originalSubtype)) && originalSubtype == MFAudioFormat_ALAC;
    source.format = alac ? "ALAC" : file.hasFileExtension("mp3") ? "MP3" : "AAC";
    source.bitDepth = alac ? static_cast<int>(MFGetAttributeUINT32(native.Get(), MF_MT_AUDIO_BITS_PER_SAMPLE, 0)) : 0;
    source.floatingPoint = false;
    if (expected > 0)
        source.samples.setSize(numChannels, static_cast<int>(expected));
    int written = 0;
    for (;;)
    {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &sample)) ||
            (flags & MF_SOURCE_READERF_ERROR) != 0)
            return failure;
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
        {
            ComPtr<IMFMediaType> current;
            GUID subtype {};
            if (FAILED(reader->GetCurrentMediaType(stream, &current)) ||
                FAILED(current->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFAudioFormat_Float ||
                MFGetAttributeUINT32(current.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0) != channels ||
                MFGetAttributeUINT32(current.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0) != rate)
                return "The audio format changes within " + name + ".";
        }
        if (sample)
        {
            ComPtr<IMFMediaBuffer> buffer;
            BYTE* audio = nullptr;
            DWORD bytes = 0;
            if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&audio, nullptr, &bytes)))
                return failure;
            const juce::ScopeGuard unlock{[&buffer] { buffer->Unlock(); }};
            if (bytes % frameBytes != 0)
                return failure;
            const auto offered = static_cast<int64_t>(bytes / frameBytes);
            const auto frames = static_cast<int>(previewSeconds > 0 ? std::min(offered, limit - written) : offered);
            const auto required = static_cast<int64_t>(written) + frames;
            if (required > limit)
                return limitMessage;
            if (required > source.samples.getNumSamples())
            {
                const auto growth = std::max<int64_t>(rate / 2, source.samples.getNumSamples() / 8);
                const auto capacity = static_cast<int>(std::min(limit, required + growth));
                source.samples.setSize(numChannels, capacity, true);
            }
            if (frames > 0)
                writeInterleaved(source, reinterpret_cast<const float*>(audio), written, frames);
            written += frames;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 || (previewSeconds > 0 && written >= limit))
            break;
    }
    if (written == 0)
        return failure;
    source.samples.setSize(numChannels, written, true);
    return {};
   #else
    juce::ignoreUnused(available, source, previewSeconds);
    return failure;
   #endif
}
}

bool AudioFileFormats::canImport(const juce::File& file)
{
    return file.hasFileExtension(extensions);
}

juce::String AudioFileFormats::fileFilter()
{
    return "*." + juce::String(extensions).replace(";", ";*.");
}

juce::String AudioFileFormats::validateLength(int64_t frames, double rate, int channels, int64_t available)
{
    if (frames <= 0 || !std::isfinite(rate) || rate <= 0 || channels < 1 || channels > 2)
        return "Choose a readable mono or stereo audio file.";
    if (frames / rate > Session::maxTime)
        return timelineLimitError;
    const auto bytesPerFrame = channels * static_cast<int64_t>(sizeof(float));
    if (frames > available / bytesPerFrame || frames > std::numeric_limits<int>::max())
        return memoryLimitError;
    return {};
}

bool AudioFileFormats::finishWav(std::unique_ptr<juce::AudioFormatWriter>& writer, juce::FileOutputStream& stream, int64_t frames)
{
    if (!writer->flush()) return false;
    stream.flush();
    if (stream.getStatus().failed()) return false;

    const auto file = stream.getFile();
    const auto rate = writer->getSampleRate();
    const auto channels = static_cast<unsigned>(writer->getNumChannels());
    const auto bits = static_cast<unsigned>(writer->getBitsPerSample());
    writer.reset();
    const auto check = DiskRecording::CheckedReader::open(file);
    return check && check->length() == frames && check->sampleRate() == rate &&
           check->channels() == channels && check->bitDepth() == bits && check->hasLastFrame();
}

juce::String AudioFileFormats::decodeFallback(const juce::File& file, int64_t available, AudioSource& source, int previewSeconds)
{
    if (file.hasFileExtension("opus;ogg;oga"))
        return decodeOpus(file, available, source, previewSeconds);
    if (file.hasFileExtension("mp3;m4a;aac;adts"))
        return decodeWindowsMedia(file, available, source, previewSeconds);
    return "Could not decode " + file.getFileName() + ".";
}

juce::String AudioFileFormats::readPreview(const juce::File& file, double playbackRate, AudioSource& source)
{
    constexpr int seconds = 20;
    constexpr int64_t memory = 32 * 1024 * 1024;
    if (!canImport(file) || !file.existsAsFile())
        return "Choose a readable audio file in a supported format.";
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file.createInputStream()));
    if (reader)
    {
        if (!std::isfinite(reader->sampleRate) || reader->sampleRate <= 0 || reader->sampleRate > 384000)
            return "The audio preview uses an unsupported sample rate.";
        const auto channels = static_cast<int>(reader->numChannels);
        const auto frames = std::min({reader->lengthInSamples, static_cast<int64_t>(seconds * reader->sampleRate),
                                     memory / (std::max(1, channels) * static_cast<int64_t>(sizeof(float)))});
        if (const auto error = validateLength(frames, reader->sampleRate, channels, memory); error.isNotEmpty())
            return error;
        source.rate = reader->sampleRate;
        source.samples.setSize(channels, static_cast<int>(frames));
        if (!reader->read(&source.samples, 0, static_cast<int>(frames), 0, true, true))
            return "Could not decode the audio preview.";
    }
    else if (const auto error = decodeFallback(file, memory, source, seconds); error.isNotEmpty())
        return error;

    if (source.rate != playbackRate || source.samples.getNumChannels() != 2)
    {
        const auto frames = std::max(1, juce::roundToInt(source.duration() * playbackRate));
        juce::AudioBuffer<float> stereo(2, frames);
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto* input = source.samples.getReadPointer(std::min(channel, source.samples.getNumChannels() - 1));
            if (source.rate == playbackRate)
                stereo.copyFrom(channel, 0, input, frames);
            else
            {
                juce::LagrangeInterpolator interpolator;
                interpolator.process(source.rate / playbackRate, input, stereo.getWritePointer(channel), frames,
                                     source.samples.getNumSamples(), 0);
            }
        }
        source.samples = std::move(stereo);
        source.rate = playbackRate;
    }
    return {};
}
