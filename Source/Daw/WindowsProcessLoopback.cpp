#include "WindowsProcessLoopback.h"
#ifdef _WIN32
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <wrl/implements.h>
#include <algorithm>
#include <map>
#include <set>

namespace WindowsProcessLoopback
{
namespace
{
using namespace Microsoft::WRL;
using Parents = std::map<DWORD, DWORD>;

std::set<DWORD> ancestors()
{
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.get() == INVALID_HANDLE_VALUE) { snapshot.release(); return {}; }
    PROCESSENTRY32W entry {sizeof(entry)};
    if (!Process32FirstW(snapshot.get(), &entry)) return {};
    Parents parents;
    do { parents.emplace(entry.th32ProcessID, entry.th32ParentProcessID); }
    while (Process32NextW(snapshot.get(), &entry));
    if (GetLastError() != ERROR_NO_MORE_FILES || !parents.count(GetCurrentProcessId())) return {};
    std::set<DWORD> excluded;
    for (DWORD pid = GetCurrentProcessId(); pid && excluded.insert(pid).second;)
    {
        const auto it = parents.find(pid);
        if (it == parents.end()) break;
        pid = it->second;
    }
    return excluded;
}

uint64_t creationTime(HANDLE process)
{
    FILETIME start {}, exit {}, kernel {}, user {};
    if (!GetProcessTimes(process, &start, &exit, &kernel, &user)) return 0;
    return (static_cast<uint64_t>(start.dwHighDateTime) << 32) | start.dwLowDateTime;
}

Handle openProcess(DWORD pid, const std::set<DWORD>& excluded)
{
    if (!pid || excluded.empty() || excluded.count(pid)) return {};
    DWORD targetSession = 0, currentSession = 0;
    if (!ProcessIdToSessionId(pid, &targetSession) || !ProcessIdToSessionId(GetCurrentProcessId(), &currentSession) ||
        targetSession != currentSession) return {};
    return Handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
}

std::optional<Target> describe(DWORD pid, const std::set<DWORD>& excluded)
{
    const auto handle = openProcess(pid, excluded);
    if (!handle) return {};
    const auto created = creationTime(handle.get());
    wchar_t path[32768];
    DWORD length = static_cast<DWORD>(std::size(path));
    if (!created || !QueryFullProcessImageNameW(handle.get(), 0, path, &length) ||
        WaitForSingleObject(handle.get(), 0) != WAIT_TIMEOUT) return {};
    const std::wstring full(path, length);
    return Target{pid, created, full.substr(full.find_last_of(L"\\/") + 1)};
}

// AUDIOCLIENT_ACTIVATION_PARAMS was added after the project's Windows SDK
// 19041. These are its three 32-bit fields for INCLUDE_TARGET_PROCESS_TREE.
struct ActivationParams { DWORD type = 1, pid = 0, mode = 0; };
static_assert(sizeof(ActivationParams) == 12);

class Completion final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IActivateAudioInterfaceCompletionHandler, FtmBase>
{
public:
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override
    {
        ComPtr<IUnknown> result;
        HRESULT activation = E_FAIL;
        status = operation->GetActivateResult(&activation, result.GetAddressOf());
        if (SUCCEEDED(status)) status = activation;
        if (SUCCEEDED(status)) status = result ? result.As(&client) : E_NOINTERFACE;
        SetEvent(done.get());
        return S_OK;
    }
    Handle done {CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    ActivationParams params;
    PROPVARIANT blob {};
    HRESULT status = E_PENDING;
    ComPtr<IAudioClient> client;
};
}

bool supported()
{
    // VerifyVersionInfo depends on the application's compatibility manifest.
    using Version = LONG (WINAPI*)(OSVERSIONINFOW*);
    const auto version = reinterpret_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW os {sizeof(os)};
    return version && version(&os) == 0 && os.dwBuildNumber >= 20348;
}

bool stillRunning(uint32_t pid, uint64_t created)
{
    const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    return process && created && creationTime(process.get()) == created && WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT;
}

std::optional<Target> identify(uint32_t pid) { return describe(pid, ancestors()); }

std::vector<Target> visibleApplications()
{
    std::vector<Target> result;
    if (!supported()) return result;
    std::set<DWORD> pids;
    EnumWindows([](HWND window, LPARAM context) -> BOOL {
        if (IsWindowVisible(window) && !GetWindow(window, GW_OWNER) &&
            !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            reinterpret_cast<std::set<DWORD>*>(context)->insert(pid);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&pids));
    const auto excluded = ancestors();
    for (const auto pid : pids)
        if (auto target = describe(pid, excluded)) result.push_back(std::move(*target));
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.executable < b.executable || (a.executable == b.executable && a.pid < b.pid);
    });
    return result;
}

HRESULT Stream::open(const Target& selected)
{
    if (!supported()) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    process = openProcess(selected.pid, ancestors());
    if (!process || !selected.created || creationTime(process.get()) != selected.created || !alive())
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    auto completion = Make<Completion>();
    if (!completion || !completion->done) return E_OUTOFMEMORY;
    completion->params.pid = selected.pid;
    completion->blob.vt = VT_BLOB;
    completion->blob.blob.cbSize = sizeof(completion->params);
    completion->blob.blob.pBlobData = reinterpret_cast<BYTE*>(&completion->params);
    ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
    auto hr = ActivateAudioInterfaceAsync(L"VAD\\Process_Loopback", __uuidof(IAudioClient), &completion->blob,
                                          completion.Get(), operation.GetAddressOf());
    if (FAILED(hr)) return hr;
    if (WaitForSingleObject(completion->done.get(), 1200) != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    if (FAILED(completion->status)) return completion->status;
    if (!alive()) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    client = completion->client;
    WAVEFORMATEX format {WAVE_FORMAT_PCM, 2, sampleRate, sampleRate * 4, 4, 16, 0};
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 0, 0, &format, nullptr);
    if (FAILED(hr)) return hr;
    packetReady.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!packetReady) return HRESULT_FROM_WIN32(GetLastError());
    return client->SetEventHandle(packetReady.get());
}
}
#endif
