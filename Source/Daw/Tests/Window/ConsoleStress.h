#pragma once

#include "../Studio/StudioFixtures.h"
#include "../../Session.h"
#include "../../PluginHost.h"
#include <chrono>
#include <thread>
#include <cstdio>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app::consoleStress
{
using Clock = std::chrono::steady_clock;
inline double elapsed(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct Resources
{
    double cpuSeconds = 0, residentMiB = 0;
    Resources()
    {
       #if JUCE_WINDOWS
        const auto process = GetCurrentProcess();
        FILETIME created{}, exited{}, user{}, kernel{};
        if (GetProcessTimes(process, &created, &exited, &kernel, &user))
        {
            const auto seconds = [](FILETIME time) {
                return (time.dwHighDateTime * 4294967296.0 + time.dwLowDateTime) * 1.0e-7;
            };
            cpuSeconds = seconds(user) + seconds(kernel);
        }
        PROCESS_MEMORY_COUNTERS memory {};
        if (GetProcessMemoryInfo(process, &memory, sizeof(memory)))
            residentMiB = static_cast<double>(memory.WorkingSetSize) / 1048576.0;
       #endif
    }
};

inline void stats(const char* label, std::vector<double>& times)
{
    if (times.empty()) return;
    std::sort(times.begin(), times.end());
    const auto n = times.size();
    std::fprintf(stderr, "%s count=%zu median_ms=%.3f p95_ms=%.3f p99_ms=%.3f max_ms=%.3f\n",
        label, n, times[n / 2], times[n * 95 / 100], times[n * 99 / 100], times.back());
}

constexpr int rate = 48000, block = 256, seconds = 12;
constexpr size_t gainLane = static_cast<size_t>(AutomationParameter::gain);

inline PreparedProject makeFixture(int groups, const juce::PluginDescription& insert)
{
    PreparedProject project;
    auto& mix = project.arrangement;
    mix.tracks.resize(64);
    // Reuse eight independent diagnostic buffers. Never open a hardware output.
    std::array<std::shared_ptr<AudioSource>, 8> signals;
    juce::Random random(317);
    for (size_t s = 0; s < signals.size(); ++s)
    {
        auto& source = signals[s];
        source = std::make_shared<AudioSource>();
        source->rate = rate;
        source->name = "Probe " + juce::String(static_cast<int>(s + 1));
        source->samples.setSize(2, rate * (seconds + 1));
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* samples = source->samples.getWritePointer(ch);
            for (int n = 0; n < source->samples.getNumSamples(); ++n)
                samples[n] = 0.004f * (random.nextFloat() - 0.5f);
        }
    }
    const auto xml = insert.createXml()->toString();
    for (int i = 0; i < 64; ++i)
    {
        auto& track = mix.tracks[static_cast<size_t>(i)];
        track.isGroup = i >= 64 - groups;
        track.name = juce::String(track.isGroup ? "Bus " : "Audio ") + juce::String(i + 1);
        track.colourIndex = i % 8;
        track.mix.pan = (i % 7 - 3) * 0.2f;
        track.plugins.emplace_back(insert.name, xml);
        if (track.isGroup) continue;
        if (groups) track.outputGroup = mix.tracks[56 + static_cast<size_t>(i % 8)].id;
        track.automation[gainLane] = {{0, 0.2f}, {3, 0.2f}, {6, 0.8f}, {13, 0.8f}};
        auto& source = signals[static_cast<size_t>(i % 8)];
        Clip clip {source, 0, 0, source->duration()};
        clip.track = i;
        mix.clips.push_back(clip);
    }
    return project;
}

inline bool valid(const Arrangement& mix, int groups)
{
    if (mix.tracks.size() != 64 || mix.clips.size() != static_cast<size_t>(64 - groups)) return false;
    for (size_t i = 0; i < 64; ++i)
    {
        const auto& track = mix.tracks[i];
        if (track.plugins.size() != 1 || !track.plugins.front().live ||
            track.plugins.front().live->quarantined() || track.plugins.front().live->hasInvalidAudio() ||
            track.plugins.front().bypassed || !track.mix.effectsEnabled ||
            track.isGroup != (static_cast<int>(i) >= 64 - groups)) return false;
        if (track.isGroup) continue;
        if (track.activeAutomation(AutomationParameter::gain).size() != 4 ||
            (groups && track.outputGroup != mix.tracks[56 + i % 8].id)) return false;
    }
    return true;
}

inline std::unique_ptr<juce::AudioBuffer<float>> render(Session& session, const juce::File& file)
{
    const auto start = Clock::now();
    auto error = session.exportWav(file, rate, 24);
    if (error.isNotEmpty()) { std::fprintf(stderr, "Export: %s\n", error.toRawUTF8()); return {}; }
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
    if (!reader || reader->numChannels != 2 || reader->sampleRate != rate || reader->bitsPerSample != 24 ||
        reader->lengthInSamples < rate * (seconds + 1) || reader->lengthInSamples > rate * (seconds + 31)) return {};
    auto audio = std::make_unique<juce::AudioBuffer<float>>(2, static_cast<int>(reader->lengthInSamples));
    if (!reader->read(audio.get(), 0, audio->getNumSamples(), 0, true, true)) return {};
    const float early = audio->getRMSLevel(0, rate, rate);
    const float late = audio->getRMSLevel(0, 9 * rate, rate);
    std::fprintf(stderr, "export_ms=%.1f frames=%d early_rms=%.7f late_rms=%.7f\n",
                 elapsed(start), audio->getNumSamples(), early, late);
    if (early <= 0.00001f || late < 3.5f * early || late > 4.5f * early) return {};
    return audio;
}

template<class View>
bool playback(Session& session, View& view)
{
    constexpr int count = seconds * rate / block;
    constexpr double budget = block * 1000.0 / rate;
    const auto mix = session.arrangement();
    view.update(mix, false, 0, false);
    auto image = juce::Image(juce::Image::RGB, view.getWidth(), view.getHeight(), true, juce::SoftwareImageType{});
    juce::AudioBuffer<float> out(2, block);
    std::vector<double> callbacks(count), redraw, switches;
    int silent = 0, over = 0;
    bool finite = true;
    std::atomic<bool> finished {false};
    const auto conflicts = session.audioCallbackConflicts();
    view.meters(session.publishedMeterLevels());
    session.togglePlayback();
    const Resources before;
    double peak = before.residentMiB;
    const auto start = Clock::now();
    std::jthread audio([&] {
        for (int i = 0; i < count; ++i)
        {
            std::this_thread::sleep_until(start + std::chrono::microseconds(int64_t(i) * block * 1000000 / rate));
            const auto tick = Clock::now();
            session.audioDeviceIOCallbackWithContext(nullptr, 0, out.getArrayOfWritePointers(), 2, block, {});
            const auto ms = elapsed(tick);
            callbacks[static_cast<size_t>(i)] = ms;
            if (ms > budget) ++over;
            if (out.getMagnitude(0, block) < 1e-8f) ++silent;
            for (int ch = 0; ch < 2; ++ch)
                for (int j = 0; j < block; ++j)
                    if (!std::isfinite(out.getSample(ch, j))) finite = false;
        }
        finished = true;
    });
    std::bitset<64> active;
    int mode = -1;
    while (!finished)
    {
        const auto tick = Clock::now();
        const auto next = static_cast<int>(elapsed(start) / 500.0);
        const bool flip = mode != next;
        if (flip)
        {
            mode = next;
            if (mode % 3 == 0) view.overview.onClick();
            if (mode % 3 == 1) view.narrow.onClick();
            if (mode % 3 == 2) view.normal.onClick();
            view.update(mix, false, (mode * 17) % 64, false);
        }
        const auto meters = session.publishedMeterLevels();
        if (meters.tracks.size() == 64)
            for (size_t i = 0; i < 64; ++i) if (meters.tracks[i].maximum() > 0) active.set(i);
        view.meters(meters);
        {
            juce::Graphics g(image);
            view.paintEntireComponent(g, true);
        }
        (flip ? switches : redraw).push_back(elapsed(tick));
        peak = std::max(peak, Resources().residentMiB);
        std::this_thread::sleep_until(tick + std::chrono::microseconds(33333));
    }
    audio.join();
    const auto ms = elapsed(start);
    const Resources after;
    const auto lost = session.audioCallbackConflicts() - conflicts;
    const auto position = session.position();
    session.stop();
    const auto cores = juce::SystemStats::getNumCpus();
    std::fprintf(stderr, "wall_ms=%.1f position=%.4f cpu_cores=%.3f logical_cpus=%d rss_start_mib=%.1f rss_peak_mib=%.1f rss_end_mib=%.1f\n",
        ms, position, (after.cpuSeconds - before.cpuSeconds) * 1000.0 / ms, cores,
        before.residentMiB, peak, after.residentMiB);
    std::fprintf(stderr, "active=%zu callback_budget_ms=%.3f over_budget=%d conflicts=%llu silent=%d finite=%d\n",
        active.count(), budget, over, static_cast<unsigned long long>(lost), silent, static_cast<int>(finite));
    stats("callback", callbacks);
    stats("redraw", redraw);
    stats("switch_and_redraw", switches);
    std::fflush(stderr);
    // Broad release guardrails for shared CI machines, not device latency targets.
   #if defined(NDEBUG)
    if (callbacks.empty() || redraw.empty() ||
        callbacks[callbacks.size() * 95 / 100] > budget * 2.0 || redraw[redraw.size() * 95 / 100] > 150.0)
        return false;
   #endif
    return active.all() && finite && !silent && !lost && std::abs(position - seconds) < 0.01 &&
           switches.size() >= 3 && !redraw.empty() && valid(session.arrangement(), mix.tracks.back().isGroup ? 8 : 0);
}

template<class View>
bool run()
{
    const auto plugin = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                            .getSiblingFile("Plugins").getChildFile("Inserts/uDAW Stereo Width.vst3");
    const auto descriptions = PluginRuntime::inspectModule(plugin);
    if (descriptions.isEmpty()) { std::fprintf(stderr, "Missing bundled Stereo Width VST3\n"); return false; }
    const auto fail = [](const juce::String& msg) {
        std::fprintf(stderr, "Console stress failed: %s\n", msg.toRawUTF8());
        return false;
    };
    for (const auto groups : {0, 8})
    {
        std::fprintf(stderr, "tracks=64 buses=%d rate=%d block=%d inserts=64 plugin=Stereo Width\n", groups, rate, block);
        const juce::TemporaryFile temp(".udaw-console-check");
        const auto root = temp.getFile();
        const juce::ScopeGuard cleanup([&] { root.deleteRecursively(); });
        if (!root.createDirectory().wasOk()) return fail("scratch directory");
        const auto manifest = root.getChildFile("Project.udaw");
        auto session = std::make_unique<Session>();
        auto error = session->installProject(makeFixture(groups, descriptions.getReference(0)), false);
        if (error.isNotEmpty() || !valid(session->arrangement(), groups)) return fail("install " + error);
        if (session->addTrack() != -1) return fail("track limit");
        const auto save = Clock::now();
        error = session->saveProject(manifest);
        if (error.isNotEmpty()) return fail("save " + error);
        std::fprintf(stderr, "save_ms=%.1f\n", elapsed(save));
        auto original = render(*session, root.getChildFile("Original.wav"));
        if (!original) return fail("baseline audio");
        session.reset();
        studio_tests::TestDevice device(rate);
        auto restored = std::make_unique<Session>();
        restored->audioDeviceAboutToStart(&device);
        const auto open = Clock::now();
        error = restored->openProject(manifest);
        if (error.isNotEmpty() || !valid(restored->arrangement(), groups)) return fail("reopen " + error);
        std::fprintf(stderr, "reopen_ms=%.1f\n", elapsed(open));
        MixerView mixer;
        View view(mixer);
        view.connect = [](auto&, int) {};
        view.setSize(2560, 1358);
        if (!playback(*restored, view)) return fail("playback");
        auto result = render(*restored, root.getChildFile("Reopened.wav"));
        if (!result || original->getNumSamples() != result->getNumSamples()) return fail("export duration");
        float difference = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < result->getNumSamples(); ++i)
            {
                const auto delta = std::abs(original->getSample(ch, i) - result->getSample(ch, i));
                if (!std::isfinite(delta)) return fail("non-finite sample");
                difference = std::max(difference, delta);
            }
        std::fprintf(stderr, "max_sample_difference=%.9f\n", difference);
        if (difference > 0.00001f) return fail("round trip");
        restored->audioDeviceStopped();
    }
    return true;
}
}
