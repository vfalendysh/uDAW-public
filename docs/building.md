# Build uDAW on Windows x64

[Documentation](../README.md#documentation) · [Components and credits](components.md)

These instructions work from a checkout or an extracted source ZIP. Extract into a short path, for example `C:\src\udaw`. Run the commands from the folder containing `CMakeLists.txt`. The CMake targets retain the internal names `MyDaw` and `uDAWTests`. The application is `uDAW.exe`.

## Prerequisites

- Visual Studio 2022 or Build Tools with Desktop development with C++, MSVC x64, Windows SDK and the .NET Framework compiler.
- Git, CMake 3.22 or newer, and Python 3.11 or later on PATH. CMake fetches [the listed dependencies](components.md) on first configuration. Git is needed for these downloads even for an extracted ZIP.
- Use an x64 developer PowerShell. Close any running copy from your build directory before rebuilding. Tests can open temporary native windows.

## Configure, compile and test

Run the commands in order. Stop if a step returns an error. The virtual environment keeps the project exchange dependency local to this build.

```powershell
python -m venv build/exchange
$env:UDAW_PROJECT_EXCHANGE_PYTHON = (Resolve-Path build/exchange/Scripts/python.exe).Path
& $env:UDAW_PROJECT_EXCHANGE_PYTHON -m pip install pyaaf2==1.7.1
cmake -S . -B build/windows -G "Visual Studio 17 2022" -A x64
cmake --build build/windows --config Release --parallel 4 --target MyDaw uDAWTests uDAWSoundscapeDspTest
ctest --test-dir build/windows -C Release --output-on-failure --no-tests=error
```

The first build compiles the application, instruments, effects and test programs. The complete suite covers editing, simulated recording, playback, export, project and plug-in recall, localization, Windows layout, installer-independent update checks and project exchange. The AAF, OpenTimelineIO and Ardour tests require the configured Python interpreter.

For a single-configuration build with Ninja installed, use `cmake -S . -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release` for the configure step in a fresh directory. Run the same build and test commands from the x64 developer shell.

## Stage a runnable folder

```powershell
cmake --install build/windows --config Release --component uDAWPortable --prefix build/portable
& .\build\portable\uDAW.exe
```

Use the install step to collect plug-ins, guides, helper, translations and license notices. Keep test runners and build outputs outside that folder. A build from an archive needs no development Git history or release credentials.

## Maintainer packaging

From a clean Git checkout on `master`, configure the full build and run `./scripts/build-latest.ps1 -BuildDirectory build/windows -Parallel 4`. The script builds, runs CTest, stages the portable component and checks the installed file inventory. It records the source revision and SHA-256 hashes in the package. It refuses to replace an existing version from a different commit. Use the manual install command above for a source ZIP.

## Faster editor iteration

In a separate directory, run `cmake -S . -B build/ui -G Ninja -DCMAKE_BUILD_TYPE=Release -DUDAW_FAST_UI=ON`, then `cmake --build build/ui --target uDAWPreview --parallel 4`. This development target uses the test-enabled host. The packaging script rejects this configuration.
