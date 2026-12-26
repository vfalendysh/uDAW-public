#include "StemSeparation.h"
#include "AudioFileFormats.h"
#include "Mixer.h"
#include "../Shared/Ui/UiLanguage.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace studio::stemSeparation
{
namespace
{
constexpr auto installPython = R"PY(
import os
import struct
import subprocess
import sys
import venv
from pathlib import Path

target, report = map(Path, sys.argv[1:3])
def stage(value):
    if len(sys.argv) > 3:
        try:
            Path(sys.argv[3]).write_text(value, encoding='ascii')
        except OSError:
            pass  # Progress is optional.

if struct.calcsize('P') != 8 or not (3, 11) <= sys.version_info[:2] <= (3, 13):
    sys.exit(2)
env = {k: v for k, v in os.environ.items() if not k.startswith(('PIP_', 'PYTHON'))}
env['PIP_CONFIG_FILE'] = os.devnull
repair = (target / 'Scripts' / 'python.exe').exists()
venv.EnvBuilder(with_pip=True).create(target)
python = target / 'Scripts' / 'python.exe'
base = [python, '-I', '-B', '-m', 'pip', '--disable-pip-version-check', '--no-input', 'install']
with report.open('wb') as log:
    stage('torch')
    subprocess.run(base + (['--force-reinstall'] if repair else []) +
                   ['--index-url', 'https://download.pytorch.org/whl/cpu',
                           'torch==2.8.0+cpu', 'torchaudio==2.8.0+cpu'],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
    stage('demucs')
    subprocess.run(base + ['--index-url', 'https://pypi.org/simple',
                           'demucs==4.0.1', 'soundfile'],
                   env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
    if repair:
        subprocess.run(base + ['--force-reinstall', '--no-deps', '--index-url', 'https://pypi.org/simple',
                               'demucs==4.0.1', 'soundfile'],
                       env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
)PY";

constexpr auto inspectPython = R"PY(
import importlib
import json
from pathlib import Path
import sys

mode, model, report = sys.argv[1:]
loaded = {}
problems = []
for name in ('demucs', 'torch', 'torchaudio', 'soundfile'):
    try:
        loaded[name] = importlib.import_module(name)
    except Exception as exc:
        problems.append(name + ': ' + str(exc).splitlines()[0][:150])
available = [name in loaded for name in ('demucs', 'torch', 'torchaudio', 'soundfile')]
status = 'dependencies'
if all(available):
    status = 'downloadFailed' if mode == 'download' else 'processing'
    try:
        from demucs import pretrained
        from demucs.repo import ModelLoadingError, check_checksum
        import yaml
        config = yaml.safe_load((pretrained.REMOTE_ROOT / (model + '.yaml')).read_text())
        urls = pretrained._parse_remote_files(pretrained.REMOTE_ROOT / 'files.txt')
        cache = Path(loaded['torch'].hub.get_dir()) / 'checkpoints'
        def cached(weight, checksum):
            try:
                check_checksum(weight, checksum)
                return True
            except (OSError, ModelLoadingError):
                return False

        ready = True
        for key in config['models']:
            url = urls[key]
            weight = cache / url.rsplit('/', 1)[1]
            checksum = weight.stem.rsplit('-', 1)[1]
            if cached(weight, checksum):
                continue
            if mode == 'download':
                cache.mkdir(parents=True, exist_ok=True)
                loaded['torch'].hub.download_url_to_file(url, str(weight), hash_prefix=checksum)
            else:
                ready = False
        from demucs.htdemucs import HTDemucs
        add_safe_globals = getattr(loaded['torch'].serialization, 'add_safe_globals', None)
        if add_safe_globals:
            add_safe_globals([HTDemucs])
        if mode == 'download':
            pretrained.get_model(model)
        status = 'ready' if ready and config['models'] else 'missingModel'
    except Exception as exc:
        problems.append(str(exc).splitlines()[0][:180])
Path(report).write_text(json.dumps({'status': status, 'imports': available, 'detail': '\n'.join(problems)}), encoding='utf-8')
)PY";

constexpr auto separatePython = R"PY(
import runpy
import sys
import torch
from demucs.htdemucs import HTDemucs

add_safe_globals = getattr(torch.serialization, 'add_safe_globals', None)
if add_safe_globals:
    add_safe_globals([HTDemucs])

def offline_model(*args, **kwargs):
    raise RuntimeError('The model is not cached. Run model setup before separating.')
torch.hub.download_url_to_file = offline_model
sys.argv[0] = 'demucs'
runpy.run_module('demucs', run_name='__main__')
)PY";

#if !JUCE_WINDOWS
Execution runPython(const juce::StringArray& args, const std::atomic<bool>& cancelled, const Run& run)
{
    if (cancelled.load(std::memory_order_relaxed)) return Execution::cancelled;
    if (run) return run(args, cancelled);
    juce::ChildProcess process;
    if (!process.start(args, 0)) return Execution::couldNotStart;
    while (!process.waitForProcessToFinish(100))
        if (cancelled.load(std::memory_order_relaxed))
        {
            process.kill();
            process.waitForProcessToFinish(2000);
            return Execution::cancelled;
        }
    if (cancelled.load(std::memory_order_relaxed)) return Execution::cancelled;
    return process.getExitCode() == 0 ? Execution::succeeded : Execution::failed;
}
#else
// Virtual-environment launchers and pip start child processes on Windows.
Execution runPython(const juce::StringArray& args, const std::atomic<bool>& cancelled, const Run& run)
{
    if (cancelled.load(std::memory_order_relaxed)) return Execution::cancelled;
    if (run) return run(args, cancelled);
    const auto job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return Execution::couldNotStart;
    const juce::ScopeGuard closeJob{[&] { CloseHandle(job); }};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return Execution::couldNotStart;

    juce::StringArray quoted;
    for (const auto& arg : args)
    {
        juce::String value = "\"";
        int slashes = 0;
        for (const auto character : arg)
        {
            if (character == '\\')
            {
                ++slashes;
                continue;
            }
            value += juce::String::repeatedString("\\", character == '"' ? 2 * slashes + 1 : slashes);
            value += juce::String::charToString(character);
            slashes = 0;
        }
        quoted.add(value + juce::String::repeatedString("\\", 2 * slashes) + "\"");
    }
    auto command = std::wstring(quoted.joinIntoString(" ").toWideCharPointer());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(args[0].toWideCharPointer(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup, &child))
        return Execution::couldNotStart;
    const juce::ScopeGuard closeChild{[&] { CloseHandle(child.hThread); CloseHandle(child.hProcess); }};
    if (!AssignProcessToJobObject(job, child.hProcess) || ResumeThread(child.hThread) == DWORD(-1))
    {
        TerminateProcess(child.hProcess, 1);
        return Execution::couldNotStart;
    }
    auto state = WaitForSingleObject(child.hProcess, 100);
    while (state == WAIT_TIMEOUT)
    {
        if (cancelled.load(std::memory_order_relaxed))
        {
            TerminateJobObject(job, 1);
            WaitForSingleObject(child.hProcess, 2000);
            return Execution::cancelled;
        }
        state = WaitForSingleObject(child.hProcess, 100);
    }
    DWORD code = 1;
    return state == WAIT_OBJECT_0 && GetExitCodeProcess(child.hProcess, &code) && code == 0
        ? Execution::succeeded : Execution::failed;
}
#endif

int64_t requiredFrames(const Clip& clip) { return static_cast<int64_t>(std::ceil(clip.duration() * outputRate)); }

juce::String writeInput(Clip clip, const juce::File& file, int count, const std::atomic<bool>& cancelled)
{
    clip.start = 0;
    clip.gain = 1;
    clip.gainEnvelope.clear();
    clip.muted = clip.invertedPolarity = false;
    clip.fadeIn = clip.fadeOut = 0;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(outputRate)
        .withNumChannels(2).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!writer) return "Could not prepare audio for stem separation.";
    juce::AudioBuffer<float> block(2, 8192);
    for (int64_t start = 0; start < count; start += block.getNumSamples())
    {
        if (cancelled.load(std::memory_order_relaxed)) return {};
        const auto amount = static_cast<int>(std::min<int64_t>(block.getNumSamples(), count - start));
        block.clear();
        if (const auto error = Mixer::renderClip(clip, block.getWritePointer(0), block.getWritePointer(1),
                                                 amount, start, outputRate); error.isNotEmpty()) return error;
        if (!writer->writeFromAudioSampleBuffer(block, 0, amount)) return "Could not prepare audio for stem separation.";
    }
    return {};
}

Clip derivedClip(const Clip& original, std::shared_ptr<const AudioSource> audio)
{
    Clip clip{std::move(audio), original.start, 0, original.duration(), original.gain};
    clip.fadeIn = original.fadeIn;
    clip.fadeOut = original.fadeOut;
    clip.fadeInOffset = original.fadeInOffset;
    clip.fadeOutOffset = original.fadeOutOffset;
    clip.fadeInShape = original.fadeInShape;
    clip.fadeOutShape = original.fadeOutShape;
    clip.invertedPolarity = original.invertedPolarity;
    clip.gainEnvelope = original.gainEnvelope;
    clip.syncPoint = original.visibleSyncOffset();
    return clip;
}
}

juce::File managedPython()
{
   #if JUCE_WINDOWS
    return juce::File::getSpecialLocation(juce::File::windowsLocalAppData)
        .getChildFile("uDAW/Stem Separation/environment-v1/Scripts/python.exe");
   #else
    return {};
   #endif
}

juce::File findPython()
{
   #if JUCE_WINDOWS
    for (const auto* version : {"3.13", "3.12", "3.11"})
        for (const auto* hive : {"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"})
        {
            const auto registered = juce::WindowsRegistry::getValue(
                juce::String(hive) + "\\Software\\Python\\PythonCore\\" + version + "\\InstallPath\\ExecutablePath");
            if (!juce::File::isAbsolutePath(registered)) continue;
            const juce::File file(registered);
            if (file.existsAsFile()) return file;
        }
    const auto folders = juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("PATH", {}), ";", "\"");
    for (const auto& entry : folders)
    {
        const auto folder = entry.trim().unquoted();
        if (!juce::File::isAbsolutePath(folder) || folder.endsWithIgnoreCase("Microsoft\\WindowsApps")) continue;
        const auto file = juce::File(folder).getChildFile("python.exe");
        if (file.getSize() > 0) return file;
    }
   #endif
    return {};
}

Report installPackages(const juce::File& python, const juce::File& environment, Model model,
                       const std::atomic<bool>& cancelled, const Run& run, const juce::File& progress)
{
   #if JUCE_WINDOWS
    if (cancelled.load(std::memory_order_relaxed)) return {Outcome::cancelled};
    if (!python.existsAsFile())
        return {Outcome::missingPython, "Install 64-bit Python 3.11, 3.12 or 3.13, then check setup again."};
    if (!environment.isDirectory() && environment.createDirectory().failed())
        return {Outcome::installFailed, "Could not create the stem separation environment."};
    juce::InterProcessLock lock("uDAW Stem Separation environment-v1");
    if (!lock.enter(0))
        return {Outcome::installFailed, "Stem separation packages are being installed in another uDAW window."};
    const juce::ScopeGuard releaseLock{[&] { lock.exit(); }};
    juce::TemporaryFile script(".py"), log(".log");
    if (!script.getFile().replaceWithText(installPython))
        return {Outcome::installFailed, "Could not prepare stem separation setup."};
    juce::StringArray args{python.getFullPathName(), "-I", "-B", script.getFile().getFullPathName(),
                          environment.getFullPathName(), log.getFile().getFullPathName()};
    if (progress != juce::File{}) args.add(progress.getFullPathName());
    const auto execution = runPython(args, cancelled, run);
    if (execution == Execution::cancelled || cancelled.load(std::memory_order_relaxed)) return {Outcome::cancelled};
    if (execution != Execution::succeeded)
        return {Outcome::installFailed, "Package setup failed. Use 64-bit Python 3.11–3.13 and check your internet connection."};
    if (progress != juce::File{}) progress.replaceWithText("verify");
    return preflight(environment.getChildFile("Scripts/python.exe"), model, false, cancelled, run);
   #else
    juce::ignoreUnused(python, environment, model, cancelled, run, progress);
    return {Outcome::installFailed, "Choose a Python environment with the required packages installed."};
   #endif
}

bool eligible(const Clip& clip)
{
    return clip.validSourceBounds() && !clip.loop && !clip.compound && clip.lane == 0 &&
        clip.source->channels() >= 1 && clip.source->channels() <= 2 &&
        std::isfinite(clip.source->rate) && clip.source->rate >= 8000 && clip.source->rate <= 384000 &&
        std::isfinite(clip.duration()) && clip.duration() <= Session::maxTime;
}

Report preflight(const juce::File& python, Model model, bool download, const std::atomic<bool>& cancelled, const Run& run)
{
    if (!python.existsAsFile()) return {Outcome::missingPython, "Choose a Python executable."};
    juce::TemporaryFile contents(".json");
    const juce::StringArray args{python.getFullPathName(), "-I", "-B", "-c", inspectPython,
                                download ? "download" : "check", modelSpec(model).id, contents.getFile().getFullPathName()};
    const auto execution = runPython(args, cancelled, run);
    if (execution == Execution::cancelled) return {Outcome::cancelled};
    if (execution == Execution::couldNotStart)
        return {Outcome::missingPython, "Could not run the selected Python executable."};
    const auto data = juce::JSON::parse(contents.getFile());
    const auto* object = data.getDynamicObject();
    const auto* imports = object ? object->getProperty("imports").getArray() : nullptr;
    if (execution != Execution::succeeded || !imports || imports->size() != static_cast<int>(packages.size()))
        return {download ? Outcome::downloadFailed : Outcome::dependencies, "The Python environment check did not return a result."};
    Report result;
    for (size_t i = 0; i < packages.size(); ++i) result.imports[i] = static_cast<bool>((*imports)[static_cast<int>(i)]);
    result.detail = object->getProperty("detail").toString();
    const auto status = object->getProperty("status").toString();
    result.outcome = status == "ready" ? Outcome::ready :
        status == "dependencies" ? Outcome::dependencies :
        status == "missingModel" ? Outcome::missingModel :
        status == "downloadFailed" ? Outcome::downloadFailed : Outcome::processing;
    return result;
}

Report separate(const Clip& clip, const juce::File& python, Model model, int64_t available, const std::atomic<bool>& cancelled,
                Stems& result, const Run& run)
{
    if (!python.existsAsFile()) return {Outcome::missingPython, "Choose a Python executable."};
    if (!eligible(clip)) return {Outcome::processing, "Choose a regular mono or stereo clip."};
    const auto spec = modelSpec(model);
    const auto frames = requiredFrames(clip);
    const auto bytes = frames * 2 * static_cast<int64_t>(sizeof(float)) * static_cast<int64_t>(spec.outputs.size());
    if (frames < 1 || frames >= std::numeric_limits<int>::max() || bytes > available)
        return {Outcome::processing, "The separated stems exceed available project audio memory."};
    juce::TemporaryFile working(".stems");
    const auto folder = working.getFile();
    if (folder.createDirectory().failed()) return {Outcome::processing, "Could not create a folder for stem separation."};
    const juce::ScopeGuard clean{[&] { folder.deleteRecursively(); }};
    const auto input = folder.getChildFile("source.wav");
    if (const auto error = writeInput(clip, input, static_cast<int>(frames), cancelled); error.isNotEmpty())
        return {Outcome::processing, error};
    const juce::StringArray args{python.getFullPathName(), "-I", "-B", "-c", separatePython, "-n", spec.id, "-d", "cpu",
        "-j", "0", "--shifts", "0", "--float32", "--clip-mode", "clamp", "--out", folder.getFullPathName(), input.getFullPathName()};
    const auto execution = runPython(args, cancelled, run);
    if (execution == Execution::cancelled) return {Outcome::cancelled};
    if (execution != Execution::succeeded)
        return {Outcome::processing, "Demucs could not process this clip. Check the setup and try again."};
    Stems separated;
    separated.reserve(spec.outputs.size());
    const auto output = folder.getChildFile(spec.id).getChildFile("source");
    for (const auto& part : spec.outputs)
    {
        if (cancelled.load(std::memory_order_relaxed)) return {Outcome::cancelled};
        juce::WavAudioFormat wav;
        auto stream = output.getChildFile(part.file).createInputStream();
        if (!stream) return {Outcome::processing, "Demucs did not return all the expected aligned stems."};
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(stream.release(), true));
        if (!reader || reader->numChannels != 2 || reader->sampleRate != outputRate || reader->lengthInSamples != frames)
            return {Outcome::processing, "Demucs did not return all the expected aligned stems."};
        auto source = std::make_shared<AudioSource>();
        source->rate = outputRate;
        source->name = clip.displayName().substring(0, 90) + " - " + tr(part.label);
        source->samples.setSize(2, static_cast<int>(frames));
        if (!reader->read(&source->samples, 0, static_cast<int>(frames), 0, true, true))
            return {Outcome::processing, "Could not read the separated stems."};
        Session::buildPeaks(*source);
        separated.push_back(std::move(source));
    }
    if (cancelled.load(std::memory_order_relaxed)) return {Outcome::cancelled};
    result = std::move(separated);
    return {Outcome::ready};
}

Arrangement makeTracks(const Clip& clip, const Track& source, std::span<const std::shared_ptr<const AudioSource>> stems,
                       Commit policy)
{
    Arrangement result;
    auto& bus = result.tracks.emplace_back();
    bus.name = clip.displayName().substring(0, 105) + " - " + tr("Stems");
    bus.isGroup = true;
    bus.badge = TrackBadge::effects;
    bus.mix.gain = source.mix.gain;
    bus.mix.pan = source.mix.pan;
    bus.mix.muted = policy == Commit::keepOriginal;
    const auto busId = bus.id;
    const juce::Uuid group;
    for (const auto& audio : stems)
    {
        auto stem = derivedClip(clip, audio);
        stem.track = static_cast<int>(result.tracks.size());
        stem.clipGroup = group;
        result.clips.push_back(std::move(stem));
        auto& track = result.tracks.emplace_back();
        track.name = audio->name;
        track.badge = TrackBadge::waveform;
        track.outputGroup = busId;
    }
    return result;
}

std::shared_ptr<const AudioSource> audition(const Clip& original, const Track& track,
                                           std::span<const std::shared_ptr<const AudioSource>> stems,
                                           double rate, int64_t budget, const std::atomic<bool>& cancelled)
{
    const auto frames = static_cast<int>(std::llround(std::min(original.duration(), 30.0) * rate));
    if (frames <= 0 || frames * 2 * static_cast<int64_t>(sizeof(float)) > budget) return {};
    auto preview = std::make_shared<AudioSource>();
    preview->rate = rate;
    preview->name = original.displayName();
    preview->samples.setSize(2, frames);
    preview->samples.clear();
    const auto render = [&](Clip clip) {
        clip.start = 0;
        clip.muted = false;
        for (int frame = 0; frame < frames; frame += 4096)
        {
            if (cancelled.load(std::memory_order_relaxed)) return false;
            if (Mixer::renderClip(clip, preview->samples.getWritePointer(0, frame), preview->samples.getWritePointer(1, frame),
                                  std::min(4096, frames - frame), frame, rate).isNotEmpty()) return false;
        }
        return true;
    };
    if (stems.empty())
    {
        if (!render(original)) return {};
    }
    else
        for (const auto& stem : stems)
            if (!render(derivedClip(original, stem))) return {};
    const auto gain = track.mix.gain;
    const auto pan = track.mix.pan;
    preview->samples.applyGain(0, 0, frames, gain * (1 - std::max(0.0f, pan)));
    preview->samples.applyGain(1, 0, frames, gain * (1 + std::min(0.0f, pan)));
    return preview;
}
}
