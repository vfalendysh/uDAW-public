#include "WindowsLoopback.h"
#include "../Shared/Ui/UiLanguage.h"
#include "WindowsProcessLoopback.h"
#include <cstring>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

namespace
{
using Microsoft::WRL::ComPtr;
constexpr int packetFrames = 256;

struct NativeFormat
{
    int channels = 0, bits = 0, stride = 0, rate = 0;
    bool floating = false;
    bool operator==(const NativeFormat&) const = default;
};

struct MixFormatDeleter
{
    void operator()(WAVEFORMATEX* format) const { CoTaskMemFree(format); }
};

struct NativeStream
{
    ComPtr<IAudioClient> client;
    std::unique_ptr<WAVEFORMATEX, MixFormatDeleter> wave;
    NativeFormat format;

    bool connect()
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> endpoint;
        WAVEFORMATEX* raw = nullptr;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(enumerator.GetAddressOf()))) ||
            FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, endpoint.GetAddressOf())) ||
            FAILED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf()))) ||
            FAILED(client->GetMixFormat(&raw)))
            return false;
        wave.reset(raw);
        if (!wave)
            return false;
        auto type = static_cast<unsigned long>(wave->wFormatTag);
        if (type == WAVE_FORMAT_EXTENSIBLE && wave->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
        {
            const auto& sub = reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(*wave).SubFormat;
            const GUID expected {sub.Data1, 0, 0x0010, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
            if (!IsEqualGUID(sub, expected))
                return false;
            type = sub.Data1;
        }
        const auto bits = wave->wBitsPerSample;
        if ((type != WAVE_FORMAT_IEEE_FLOAT || bits != 32) &&
            (type != WAVE_FORMAT_PCM || (bits != 16 && bits != 24 && bits != 32)))
            return false;
        if (wave->nChannels < 1 || wave->nBlockAlign != wave->nChannels * (bits / 8) ||
            wave->nSamplesPerSec < 8000 || wave->nSamplesPerSec > 384000)
            return false;
        format = {std::min<int>(2, wave->nChannels), bits, wave->nBlockAlign, static_cast<int>(wave->nSamplesPerSec),
                  type == WAVE_FORMAT_IEEE_FLOAT};
        return true;
    }
};

float readSample(const uint8_t* bytes, const NativeFormat& format)
{
    if (format.floating)
    {
        float sample = 0;
        std::memcpy(&sample, bytes, sizeof(sample));
        return std::isfinite(sample) ? sample : 0.0f;
    }
    if (format.bits == 16)
    {
        int16_t sample = 0;
        std::memcpy(&sample, bytes, sizeof(sample));
        return sample / 32768.0f;
    }
    if (format.bits == 24)
    {
        const auto word = (static_cast<int>(bytes[2]) << 16) | (static_cast<int>(bytes[1]) << 8) | bytes[0];
        return (word - ((word & 0x800000) ? 0x1000000 : 0)) / 8388608.0f;
    }
    int32_t sample = 0;
    std::memcpy(&sample, bytes, sizeof(sample));
    return static_cast<float>(sample / 2147483648.0);
}

class LoopbackDevice final : public juce::AudioIODevice, private juce::Thread
{
public:
    explicit LoopbackDevice(const juce::String& name, std::optional<WindowsProcessLoopback::Target> target = {})
        : AudioIODevice(name, "WASAPI loopback"), Thread("uDAW loopback capture"), application(std::move(target))
    {
        if (application)
        {
            format = {2, 16, 4, WindowsProcessLoopback::Stream::sampleRate, false};
            return;
        }
        const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const juce::ScopeGuard finish{[&] { if (SUCCEEDED(com)) CoUninitialize(); }};
        NativeStream stream;
        if ((SUCCEEDED(com) || com == RPC_E_CHANGED_MODE) && stream.connect())
            format = stream.format;
        else
            problem = "The default Windows output is unavailable for shared-mode capture.";
    }
    ~LoopbackDevice() override { close(); }

    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override
    {
        return format.channels == 2 ? juce::StringArray{"Left", "Right"} :
               format.channels == 1 ? juce::StringArray{"Mono"} : juce::StringArray{};
    }
    juce::Array<double> getAvailableSampleRates() override
    {
        return format.rate > 0 ? juce::Array<double>{static_cast<double>(format.rate)} : juce::Array<double>{};
    }
    juce::Array<int> getAvailableBufferSizes() override { return {packetFrames}; }
    int getDefaultBufferSize() override { return packetFrames; }
    juce::String open(const juce::BigInteger& inputs, const juce::BigInteger&, double rate, int) override
    {
        close();
        if (problem.isNotEmpty())
            return problem;
        if (rate != format.rate || inputs.isZero() || inputs.getHighestBit() >= format.channels)
            return "The current Windows output no longer has those channels.";
        active = inputs;
        opened = true;
        return {};
    }
    void close() override { stop(); opened = false; active.clear(); }
    bool isOpen() override { return opened; }
    void start(juce::AudioIODeviceCallback* listener) override
    {
        if (!opened || isThreadRunning() || listener == nullptr)
            return;
        callback = listener;
        ready.reset();
        if (startThread())
            ready.wait(1500);
    }
    void stop() override
    {
        signalThreadShouldExit();
        notify();
        stopThread(1500);
        callback = nullptr;
    }
    bool isPlaying() override { return playing.load(std::memory_order_acquire); }
    juce::String getLastError() override
    {
        const auto hr = applicationError.load();
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return studio::tr("The selected application has closed or restarted. Select it again in Settings.");
        if (FAILED(hr)) return studio::trf("Windows could not capture the selected application (0x{0}).", {juce::String::toHexString(static_cast<int>(hr))});
        return problem;
    }
    int getCurrentBufferSizeSamples() override { return packetFrames; }
    double getCurrentSampleRate() override { return format.rate; }
    int getCurrentBitDepth() override { return format.bits; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return active; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return latency; }

private:
    void run() override
    {
        const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const juce::ScopeGuard notifyReady{[&] {
            ready.signal();
            if (SUCCEEDED(com)) CoUninitialize();
        }};
        NativeStream stream;
        ComPtr<IAudioCaptureClient> capture;
        REFERENCE_TIME delay = 0;
        if (FAILED(com)) return;
        WindowsProcessLoopback::Stream isolated;
        if (application)
        {
            const auto hr = isolated.open(*application);
            applicationError.store(hr);
            if (FAILED(hr)) return;
            stream.client = isolated.client;
        }
        else if (!stream.connect() || stream.format != format ||
                 FAILED(stream.client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000, 0, stream.wave.get(), nullptr)))
            return;
        auto hr = stream.client->GetService(IID_PPV_ARGS(capture.GetAddressOf()));
        if (SUCCEEDED(hr)) hr = stream.client->Start();
        if (FAILED(hr))
        {
            if (application) applicationError.store(hr);
            return;
        }
        if (SUCCEEDED(stream.client->GetStreamLatency(&delay)))
            latency = static_cast<int>(delay * format.rate / 10000000);
        callback->audioDeviceAboutToStart(this);
        playing.store(true, std::memory_order_release);
        ready.signal();
        const juce::ScopeGuard finish{[&] {
            stream.client->Stop();
            callback->audioDeviceStopped();
            playing.store(false, std::memory_order_release);
        }};
        auto lastData = juce::Time::getMillisecondCounterHiRes();
        while (!threadShouldExit())
        {
            if (application && !isolated.alive()) return;
            UINT32 available = 0;
            if (FAILED(capture->GetNextPacketSize(&available)))
                return;
            while (available > 0 && !threadShouldExit())
            {
                BYTE* buffer = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(capture->GetBuffer(&buffer, &frames, &flags, nullptr, nullptr)))
                    return;
                if (application && !isolated.alive())
                {
                    capture->ReleaseBuffer(frames);
                    return;
                }
                deliver((flags & AUDCLNT_BUFFERFLAGS_SILENT) ? nullptr : buffer, frames);
                if (FAILED(capture->ReleaseBuffer(frames)) || FAILED(capture->GetNextPacketSize(&available)))
                    return;
                lastData = juce::Time::getMillisecondCounterHiRes();
            }
            const auto now = juce::Time::getMillisecondCounterHiRes();
            // A quiet render endpoint can stop supplying packets entirely.
            if (now - lastData >= 25)
            {
                deliver(nullptr, static_cast<UINT32>((now - lastData) * format.rate / 1000));
                lastData = now;
            }
            if (application) WaitForSingleObject(isolated.packetReady.get(), 5);
            else wait(4);
        }
    }

    void deliver(const uint8_t* data, UINT32 frames)
    {
        std::array<std::array<float, packetFrames>, 2> lanes {};
        for (UINT32 start = 0; start < frames;)
        {
            const auto count = std::min(static_cast<UINT32>(packetFrames), frames - start);
            std::array<const float*, 2> channels {};
            int packed = 0;
            for (int channel = 0; channel < format.channels; ++channel)
                if (active[channel])
                {
                    auto& lane = lanes[static_cast<size_t>(packed)];
                    for (UINT32 i = 0; i < count; ++i)
                        lane[i] = data ? readSample(data + static_cast<size_t>(start + i) * format.stride + channel * (format.bits / 8), format)
                                       : 0.0f;
                    channels[static_cast<size_t>(packed++)] = lane.data();
                }
            callback->audioDeviceIOCallbackWithContext(channels.data(), packed, nullptr, 0, static_cast<int>(count), {});
            start += count;
        }
    }

    std::optional<WindowsProcessLoopback::Target> application;
    std::atomic<HRESULT> applicationError {S_OK};
    NativeFormat format;
    juce::String problem;
    juce::BigInteger active;
    juce::WaitableEvent ready;
    juce::AudioIODeviceCallback* callback = nullptr;
    std::atomic<bool> playing {false};
    bool opened = false;
    int latency = 0;
};
}
#endif

std::unique_ptr<juce::AudioIODevice> WindowsLoopback::create(const juce::String& name)
{
   #if JUCE_WINDOWS
    return std::make_unique<LoopbackDevice>(name);
   #else
    juce::ignoreUnused(name);
    return {};
   #endif
}

std::unique_ptr<juce::AudioIODevice> WindowsLoopback::createApplication(const juce::String& name, uint32_t pid, uint64_t created)
{
   #if JUCE_WINDOWS
    return std::make_unique<LoopbackDevice>(name, WindowsProcessLoopback::Target{pid, created, {}});
   #else
    juce::ignoreUnused(name, pid, created);
    return {};
   #endif
}
