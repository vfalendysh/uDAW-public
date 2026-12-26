#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace WindowsProcessLoopback
{
struct Target
{
    uint32_t pid = 0;
    uint64_t created = 0;
    std::wstring executable;
};
}

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <memory>
#include <optional>

namespace WindowsProcessLoopback
{
bool supported();
bool stillRunning(uint32_t pid, uint64_t created);
std::optional<Target> identify(uint32_t pid);
std::vector<Target> visibleApplications();

struct CloseHandleDeleter
{
    void operator()(HANDLE h) const noexcept { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, CloseHandleDeleter>;

// The worker owns this object from activation until capture stops. The open
// process handle and creation time identify the instance selected by the user.
class Stream
{
public:
    static constexpr int sampleRate = 44100;
    HRESULT open(const Target& selected);
    bool alive() const { return process && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT; }
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Handle packetReady;

private:
    Handle process;
};
}
#endif
