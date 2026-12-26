#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "SessionDetail.h"

juce::String Session::startHardwarePrint(TimeRange range) try
{
    constexpr double maxPrintSeconds = 30;
    if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) ||
        range.start < 0 || range.end > maxTime || range.end - range.start > maxPrintSeconds)
        return "Select a ruler range up to 30 seconds for Hardware Print.";
    const auto snapshot = hardwareInsertSnapshot();
    if (snapshot.status != studio::HardwareStatus::armed || snapshot.latency <= 0)
        return "Arm the verified hardware insert before printing.";
    const auto sampleRate = static_cast<double>(snapshot.rate);
    const auto first = SessionDetail::toFrame(range.start, sampleRate);
    const auto last = SessionDetail::toFrame(range.end, sampleRate);
    if (last <= first) return "The print range needs at least one audio frame.";
    auto media = std::make_shared<AudioSource>();
    media->name = "Hardware Print";
    media->rate = sampleRate;
    media->samples.setSize(2, static_cast<int>(last - first));
    const std::scoped_lock guard(mutex);
    auto& engine = *hardwareInsert;
    if (!engine.armed || engine.armedRevision != state.revision || state.hardwareInsert != snapshot.settings ||
        playing || state.tracks.size() >= 64 || sampleRate != rate)
        return "Stop playback and make room for an audio track.";
    const auto source = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& track) {
        return track.id == state.hardwareInsert.track;
    });
    if (source == state.tracks.end() || std::none_of(state.clips.begin(), state.clips.end(), [&](const Clip& clip) {
        return clip.track == source - state.tracks.begin() && clip.lane == 0 && !clip.muted &&
               clip.start < range.end && clip.end() > range.start;
    }))
        return "Select a range that contains audio on the hardware track.";
    media->name = source->name.substring(0, 80) + " (Hardware Print)";
    engine.print = std::move(media);
    engine.printRevision = state.revision;
    engine.printFirst = first;
    engine.printFrames = 0;
    engine.printing = true;
    engine.printReady = false;
    engine.expectedFrame = -1;
    engine.warm = snapshot.latency;
    frame = first;
    beginPlayback({first / rate, last / rate});
    return {};
}
catch (const std::bad_alloc&) { return "There is insufficient memory for the hardware print."; }

juce::String Session::finishHardwarePrint(int& track) try
{
    std::shared_ptr<AudioSource> media;
    uint64_t revision = 0;
    int64_t first = 0;
    {
        const std::scoped_lock guard(mutex);
        if (!hardwareInsert->printReady) return "The hardware print is incomplete.";
        media = hardwareInsert->print;
        revision = hardwareInsert->printRevision;
        first = hardwareInsert->printFirst;
    }
    buildPeaks(*media);
    const std::scoped_lock guard(mutex);
    if (!hardwareInsert->printReady || hardwareInsert->print != media || state.revision != revision ||
        !takes.empty() || playing || state.tracks.size() >= 64)
        return "The project changed before the hardware print could be added.";
    state.tracks.reserve(state.tracks.size() + 1);
    state.clips.reserve(state.clips.size() + 1);
    checkpoint();
    track = appendTrack({}, false, false, false);
    state.tracks[static_cast<size_t>(track)].name = media->name;
    Clip clip;
    clip.source = media;
    clip.start = first / rate;
    clip.out = media->duration();
    clip.track = track;
    clip.name = media->name;
    state.clips.push_back(std::move(clip));
    resetMixer();
    return {};
}
catch (const std::bad_alloc&) { return "There is insufficient memory to place the hardware print."; }
