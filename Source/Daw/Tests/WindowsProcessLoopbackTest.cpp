// Opt-in Windows process-loopback integration check. Only the two renderer
// children launched by this executable can be selected. No audio is saved.
#include "../WindowsProcessLoopback.h"
#include <mmdeviceapi.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
using namespace WindowsProcessLoopback;
using Microsoft::WRL::ComPtr;
constexpr double tau = 6.283185307179586;
constexpr std::array tones {437., 853.};
constexpr int rate = Stream::sampleRate;

int renderTone(int index, HANDLE stop, HANDLE ready)
{
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> output;
    ComPtr<IAudioClient> audio;
    ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX fmt {WAVE_FORMAT_PCM, 2, rate, rate * 4, 4, 16, 0};
    UINT32 capacity = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &output)) ||
        FAILED(output->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**>(audio.GetAddressOf()))) ||
        FAILED(audio->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 500000, 0, &fmt, nullptr)) ||
        FAILED(audio->GetBufferSize(&capacity)) || FAILED(audio->GetService(IID_PPV_ARGS(&render))) ||
        FAILED(audio->Start())) return 10;
    uint64_t frame = 0;
    const auto deadline = GetTickCount64() + 15000;
    while (GetTickCount64() < deadline && WaitForSingleObject(stop, 0) == WAIT_TIMEOUT)
    {
        UINT32 queued = 0;
        if (FAILED(audio->GetCurrentPadding(&queued)) || queued > capacity) return 11;
        const auto available = capacity - queued;
        if (available)
        {
            BYTE* raw = nullptr;
            if (FAILED(render->GetBuffer(available, &raw))) return 12;
            auto* out = reinterpret_cast<int16_t*>(raw);
            for (UINT32 i = 0; i < available; ++i, ++frame)
            {
                // About -42 dBFS. Leave endpoint and session volume untouched.
                const auto sample = static_cast<int16_t>(std::lround(256 * std::sin(tau * tones[index] * frame / rate)));
                out[2 * i] = out[2 * i + 1] = sample;
            }
            if (FAILED(render->ReleaseBuffer(available, 0))) return 13;
            if (frame >= rate / 10) SetEvent(ready);
        }
        Sleep(3);
    }
    audio->Stop();
    return 0;
}

struct Child
{
    Handle process, ready;
    DWORD pid = 0;
    bool launch(int index, HANDLE stop, bool silent)
    {
        SECURITY_ATTRIBUTES security {sizeof(security), nullptr, TRUE};
        ready.reset(CreateEventW(&security, TRUE, FALSE, nullptr));
        wchar_t path[32768];
        const auto count = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!ready || !count || count >= std::size(path)) return false;
        std::wstring command = L"\"" + std::wstring(path) + L"\" " + (silent ? L"--idle " : L"--tone ") +
            std::to_wstring(index) + L" " + std::to_wstring(reinterpret_cast<uintptr_t>(stop)) + L" " +
            std::to_wstring(reinterpret_cast<uintptr_t>(ready.get()));
        STARTUPINFOW startup {sizeof(startup)};
        PROCESS_INFORMATION child {};
        if (!CreateProcessW(path, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child))
            return false;
        CloseHandle(child.hThread);
        process.reset(child.hProcess);
        pid = child.dwProcessId;
        return WaitForSingleObject(ready.get(), 5000) == WAIT_OBJECT_0;
    }
};

bool measure(const Target& selected, int expected)
{
    Stream stream;
    const auto hr = stream.open(selected);
    if (FAILED(hr))
    {
        std::fprintf(stderr, "Process activation failed 0x%08lx\n", static_cast<unsigned long>(hr));
        return false;
    }
    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(stream.client->GetService(IID_PPV_ARGS(&capture))) || FAILED(stream.client->Start())) return false;
    std::array<double, 2> sine {}, cosine {};
    int frames = 0;
    const auto until = GetTickCount64() + 3500;
    while (frames < rate && GetTickCount64() < until && stream.alive())
    {
        WaitForSingleObject(stream.packetReady.get(), 20);
        UINT32 packet = 0;
        if (FAILED(capture->GetNextPacketSize(&packet))) return false;
        while (packet && frames < rate)
        {
            BYTE* raw = nullptr;
            UINT32 count = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&raw, &count, &flags, nullptr, nullptr))) return false;
            const auto n = std::min(count, static_cast<UINT32>(rate - frames));
            for (UINT32 i = 0; i < n; ++i, ++frames)
            {
                const auto sample = flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0.0 : reinterpret_cast<int16_t*>(raw)[i * 2] / 32768.;
                for (size_t band = 0; band < tones.size(); ++band)
                {
                    const auto angle = tau * tones[band] * frames / rate;
                    sine[band] += sample * std::sin(angle);
                    cosine[band] += sample * std::cos(angle);
                }
            }
            if (FAILED(capture->ReleaseBuffer(count)) || FAILED(capture->GetNextPacketSize(&packet))) return false;
        }
    }
    stream.client->Stop();
    const auto wanted = 2 * std::hypot(sine[expected], cosine[expected]) / rate;
    const auto sibling = 2 * std::hypot(sine[1 - expected], cosine[1 - expected]) / rate;
    std::printf("Synthetic renderer %d: %d frames, selected %.7f, sibling %.7f\n", expected + 1, frames, wanted, sibling);
    return frames == rate && wanted > 0.00004 && sibling < wanted * 0.02;
}

int verify(bool isolate)
{
    if (!supported()) return 77;
    SECURITY_ATTRIBUTES security {sizeof(security), nullptr, TRUE};
    Handle stop(CreateEventW(&security, TRUE, FALSE, nullptr));
    if (!stop || identify(GetCurrentProcessId())) return 1;
    Child a, b;
    struct Finish
    {
        HANDLE stop;
        Child& a;
        Child& b;
        ~Finish()
        {
            SetEvent(stop);
            for (const auto* child : {&a, &b})
                if (child->process) WaitForSingleObject(child->process.get(), 2500);
        }
    } finish {stop.get(), a, b};
    if (!a.launch(0, stop.get(), !isolate) || !b.launch(1, stop.get(), !isolate)) return 2;
    const auto first = identify(a.pid), second = identify(b.pid);
    if (!first || !second) return 3;
    auto stale = *first;
    ++stale.created;
    Stream denied;
    if (!stillRunning(first->pid, first->created) || stillRunning(stale.pid, stale.created)) return 4;
    if (denied.open(stale) != HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || denied.client) return 4;
    if (isolate && (!measure(*first, 0) || !measure(*second, 1))) return 5;
    SetEvent(stop.get());
    if (WaitForSingleObject(a.process.get(), 2500) != WAIT_OBJECT_0 || identify(a.pid) ||
        denied.open(*first) != HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) return 6;
    return 0;
}
}

int wmain(int argc, wchar_t** argv)
{
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) return 7;
    int result = 64;
    if (argc == 2 && std::wstring(argv[1]) == L"--policy") result = verify(false);
    else if (argc == 2 && std::wstring(argv[1]) == L"--isolation") result = verify(true);
    else if (argc == 5 && (std::wstring(argv[1]) == L"--idle" || std::wstring(argv[1]) == L"--tone"))
    {
        const auto index = std::wcstol(argv[2], nullptr, 10);
        auto stop = reinterpret_cast<HANDLE>(std::wcstoull(argv[3], nullptr, 10));
        auto ready = reinterpret_cast<HANDLE>(std::wcstoull(argv[4], nullptr, 10));
        if ((index == 0 || index == 1) && stop && ready)
        {
            if (std::wstring(argv[1]) == L"--idle")
            {
                SetEvent(ready);
                result = WaitForSingleObject(stop, 15000) == WAIT_OBJECT_0 ? 0 : 8;
            }
            else result = renderTone(static_cast<int>(index), stop, ready);
        }
    }
    else std::fprintf(stderr, "Use --policy (silent) or --isolation (two synthetic low-level renderers).\n");
    CoUninitialize();
    return result;
}
