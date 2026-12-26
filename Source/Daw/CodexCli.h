#pragma once

#include "AiCommand.h"
#include "../Shared/Ui/UiLanguage.h"

#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace ai
{
#if JUCE_WINDOWS
inline juce::File findCodexCli()
{
    const auto appData = juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA", {});
    if (juce::File::isAbsolutePath(appData))
    {
        const auto installed = juce::File(appData).getChildFile("Programs/OpenAI/Codex/bin/codex.exe");
        if (installed.existsAsFile()) return installed;
    }
    const auto folders = juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("PATH", {}), ";", "\"");
    for (const auto& entry : folders)
    {
        const auto folder = entry.trim().unquoted();
        if (!juce::File::isAbsolutePath(folder)) continue;
        const auto program = juce::File(folder).getChildFile("codex.exe");
        if (program.existsAsFile()) return program;
    }
    return {};
}

// Quote one argument according to the Windows C runtime command-line rules.
inline juce::String codexArgument(const juce::String& value)
{
    juce::String quoted = "\"";
    int slashes = 0;
    for (const auto character : value)
    {
        if (character == '\\')
        {
            ++slashes;
            continue;
        }
        quoted += juce::String::repeatedString("\\", character == '"' ? 2 * slashes + 1 : slashes);
        quoted += juce::String::charToString(character);
        slashes = 0;
    }
    return quoted + juce::String::repeatedString("\\", 2 * slashes) + "\"";
}
#endif

inline Reply sendCodexCli(const Settings& settings, const juce::String& prompt, bool test)
{
#if JUCE_WINDOWS
    if (settings.model().isNotEmpty() && !validModel(settings.model()))
        return {{}, "Enter a valid model ID in the AI tab."};
    if (prompt.getNumBytesAsUTF8() > 256 * 1024)
        return {{}, "This project has too many track and clip details for a single command."};
    const auto program = findCodexCli();
    if (!program.existsAsFile())
        return {{}, "Codex CLI was not found. Install codex.exe and add it to PATH."};

    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("uDAW Codex " + juce::Uuid{}.toString());
    if (directory.createDirectory().failed()) return {{}, "Could not start the Codex CLI request."};
    const juce::ScopeGuard cleanup {[&] { directory.deleteRecursively(); }};
    const auto input = directory.getChildFile("prompt.txt");
    const auto output = directory.getChildFile("reply.txt");
    if (!input.replaceWithText("Use the supplied DAW context only. Return only the requested response. "
                              "Do not inspect files or use tools.\n\n" + prompt))
        return {{}, "Could not prepare the Codex CLI request."};

    struct Handle
    {
        HANDLE value = INVALID_HANDLE_VALUE;
        ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
        explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }
    };
    SECURITY_ATTRIBUTES inheritable {sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle stdinFile {CreateFileW(input.getFullPathName().toWideCharPointer(), GENERIC_READ, FILE_SHARE_READ,
                                &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    Handle nullOutput {CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &inheritable, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!stdinFile || !nullOutput) return {{}, "Could not prepare the Codex CLI request."};

    SIZE_T attributeBytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
    juce::MemoryBlock attributes(attributeBytes);
    auto* attributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.getData());
    if (!InitializeProcThreadAttributeList(attributeList, 1, 0, &attributeBytes))
        return {{}, "Could not start the Codex CLI request."};
    const juce::ScopeGuard freeAttributes {[&] { DeleteProcThreadAttributeList(attributeList); }};
    std::array handles {stdinFile.value, nullOutput.value};
    if (!UpdateProcThreadAttribute(attributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(),
                                   sizeof(handles), nullptr, nullptr))
        return {{}, "Could not start the Codex CLI request."};

    // Run with the existing login, in an empty temporary workspace with a read-only sandbox.
    juce::StringArray args {program.getFullPathName(), "exec", "-c", "approval_policy=\"never\"", "--sandbox", "read-only",
        "--skip-git-repo-check", "--ignore-user-config", "--ephemeral", "--cd", directory.getFullPathName(),
        "--output-last-message", output.getFullPathName()};
    if (settings.model().isNotEmpty()) args.addArray({"--model", settings.model()});
    args.add("-");
    juce::StringArray quoted;
    for (const auto& arg : args) quoted.add(codexArgument(arg));
    auto command = std::wstring(quoted.joinIntoString(" ").toWideCharPointer());
    STARTUPINFOEXW startup {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = stdinFile.value;
    startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = nullOutput.value;
    startup.lpAttributeList = attributeList;
    PROCESS_INFORMATION launched {};
    if (!CreateProcessW(program.getFullPathName().toWideCharPointer(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, directory.getFullPathName().toWideCharPointer(),
                        &startup.StartupInfo, &launched))
        return {{}, "Could not start the Codex CLI request."};
    Handle process {launched.hProcess}, thread {launched.hThread};
    if (WaitForSingleObject(process.value, test ? 60000 : 240000) != WAIT_OBJECT_0)
    {
        TerminateProcess(process.value, 1);
        WaitForSingleObject(process.value, 1000);
        return {{}, "The Codex CLI request timed out."};
    }
    DWORD exit = 1;
    GetExitCodeProcess(process.value, &exit);
    if (exit != 0)
        return {{}, "Codex CLI failed. Check codex login status and that codex exec runs on this computer."};
    if (output.getSize() > 256 * 1024) return {{}, "The Codex CLI reply exceeded the size limit."};
    const auto reply = output.loadFileAsString().trim();
    if (reply.isEmpty()) return {{}, "Codex CLI returned no reply."};
    if (test && reply != "OK") return {{}, "Codex CLI returned an unexpected connection test reply."};
    Reply result {reply, {}};
    if (settings.debugMode && !test) result.trace = ApiTrace{prompt, reply, 0};
    return result;
#else
    juce::ignoreUnused(settings, prompt, test);
    return {{}, "Codex CLI is available in the Windows build."};
#endif
}
}
