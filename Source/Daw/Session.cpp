#include "Session.h"
#include "Mixer.h"
#include "PluginHost.h"
#include "RateBridge.h"
#include "DeviceTouchState.h"
#include "LauncherPlayback.h"
#include "LauncherCapture.h"
#include "HardwareInsertEngine.h"

Session::Session(Purpose purpose) : looperOnly(purpose == Purpose::autoLooper),
    mixer(std::make_unique<Mixer>(48000, 0)), deviceBridge(std::make_unique<RateBridge>()),
    launcherPlayback(std::make_unique<studio::LauncherPlayback>()),
    launcherCapture(std::make_unique<studio::LauncherCapture>()),
    hardwareInsert(std::make_unique<studio::HardwareInsertEngine>())
{
    mixer->useRealtimeDiskReads();
}
Session::~Session() = default;

void Session::resetMixer() { resetMixer({}); }

void Session::resetMixer(std::unique_ptr<Mixer> prepared)
{
    resetHardwareInsert();
    const auto ready = prepared != nullptr;
    mixer = ready ? std::move(prepared) : std::make_unique<Mixer>(rate, state.tracks.size());
    mixer->setHardwareOutputs(hardwareOutputs);
    playbackEnd = {};
    mixer->useRealtimeDiskReads();
    mixer->reserveMidiClips(playbackArrangement().midiClips.size());
    meterModesValid = false;
    meterRefreshNeeded.store(true, std::memory_order_relaxed);
    mixer->setAudition(auditionTrack, auditionLane);
    for (size_t i = 0; i < state.tracks.size(); ++i)
    {
        if (trackSpectrumTargets.contains(state.tracks[i].id)) mixer->enableTrackSpectrum(i, true);
        if (analysisTargets.contains(state.tracks[i].id)) mixer->enableTrackAnalysis(static_cast<int>(i), true);
    }
    if (masterAnalysisTarget) mixer->enableTrackAnalysis(-1, true);
    if (!trackSpectrumTargets.empty() || !publishedAnalysis.empty())
    {
        const std::scoped_lock reader(trackSpectrumReadMutex);
        for (auto& entry : publishedTrackSpectra) entry.second.rate = 0;
        for (auto& entry : publishedAnalysis) entry.second = {};
        trackSpectrumFrames = 0;
    }
    const auto prepare = [this, ready](Track& track) {
        if (ready)
        {
            if (track.instrument && track.instrument->live) track.instrument->live->requestReset();
            for (const auto& slot : track.plugins)
                if (slot.live) slot.live->requestReset();
            return;
        }
        if (!skipSavedPlugins) PluginRuntime::loadStockInserts(track, rate);
        if (track.instrument && track.instrument->live)
        {
            track.instrument->live->prepare(rate);
            track.instrument->live->reset();
        }
        for (const auto& slot : track.plugins)
            if (slot.live)
                slot.live->prepare(rate);
    };
    for (auto& track : state.tracks)
        prepare(track);
    prepare(state.master);
}

std::vector<Clip> Session::snapshot() const
{
    const std::scoped_lock guard(mutex);
    return state.clips;
}

Arrangement Session::arrangement() const
{
    const std::scoped_lock guard(mutex);
    return state;
}

Session::SurfaceFeedback::Channel Session::surfaceChannel(const Track& track)
{
    return {track.id, track.mix.gain, track.mix.pan, track.mix.muted, track.mix.solo};
}

Session::SurfaceFeedback Session::surfaceFeedback(int bank, int selectedTrack) const
{
    const auto read = [&](size_t size, float masterGain, bool taking, bool looping, const auto& channel) {
        SurfaceFeedback feedback;
        const auto trackCount = static_cast<int>(size);
        feedback.lastBank = std::max(0, trackCount - 1) / 8 * 8;
        feedback.firstTrack = std::clamp(bank, 0, feedback.lastBank);
        for (int slot = 0; slot < 8 && feedback.firstTrack + slot < trackCount; ++slot)
            feedback.bank[static_cast<size_t>(slot)] = channel(static_cast<size_t>(feedback.firstTrack + slot));
        if (juce::isPositiveAndBelow(selectedTrack, trackCount)) feedback.selected = channel(static_cast<size_t>(selectedTrack));
        feedback.masterGain = masterGain;
        feedback.playing = playing.load(std::memory_order_relaxed);
        feedback.taking = taking;
        feedback.looping = looping && taking;
        return feedback;
    };
    // Neither publishing nor reading this shared pointer runs on the audio thread.
    if (captureClockActive.load(std::memory_order_acquire))
        if (const auto surface = recordingSurface.load(std::memory_order_acquire))
            return read(surface->channels.size(), surface->masterGain, true, surface->looping,
                        [&](size_t index) { return surface->channels[index]; });
    const std::scoped_lock guard(mutex);
    return read(state.tracks.size(), state.master.mix.gain, !takes.empty(), loopOverdub,
                [&](size_t index) { return surfaceChannel(state.tracks[index]); });
}

uint64_t Session::revision() const
{
    const std::scoped_lock guard(mutex);
    return state.revision;
}
