#include "../LauncherCapture.h"
#include "../LauncherPlayback.h"

void Session::stopLauncherCapture()
{
    launcherCapture->recording = false;
}

void Session::resetLauncherCapture()
{
    auto& capture = *launcherCapture;
    capture.used = 0;
    capture.recording = false;
    capture.full = false;
    ++capture.generation;
}

juce::String Session::recordLauncherPerformance(bool enabled)
{
    const std::scoped_lock lock(mutex);
    if (!enabled)
    {
        stopLauncherCapture();
        return {};
    }
    if (looperOnly || !takes.empty() || takeAuditionStart || &playbackArrangement() != &state)
        return "Finish recording or previewing before capturing launcher playback.";
    if (launcherCapture->recording) return {};
    if (launcherCapture->used != 0) return "Review or clear the previous capture before starting a new one.";
    resetLauncherCapture();
    launcherCapture->revision = state.revision;
    launcherCapture->rate = rate;
    launcherCapture->recording = true;
    return {};
}

void Session::clearLauncherPerformance()
{
    const std::scoped_lock lock(mutex);
    resetLauncherCapture();
}

Session::LauncherCaptureState Session::launcherCaptureState() const
{
    const std::scoped_lock lock(mutex);
    return {launcherCapture->used, launcherCapture->recording, launcherCapture->full};
}

void Session::captureLauncherFrames(const Arrangement& project, int count)
{
    auto& capture = *launcherCapture;
    if (!capture.recording || count == 0) return;
    if (&project != &state || takeAuditionStart || capture.revision != state.revision || capture.rate != rate)
    {
        capture.recording = false;
        return;
    }

    // The callback records only scalar source positions and IDs. The review
    // resolves the sources against the same project revision on a worker.
    studio::LauncherCapture::Run next;
    next.first = frame;
    next.end = frame + count;
    for (const auto& lane : launcherPlayback->lanes)
    {
        if (!lane.active || lane.row < 0) continue;
        auto& source = next.tracks[static_cast<size_t>(lane.row)];
        source.id = lane.active->source;
        if (const auto* clip = std::get_if<Clip>(&lane.active->media))
        {
            source.start = clip->start;
            source.in = clip->in;
            source.out = clip->out;
        }
        else
            source.start = std::get<MidiClip>(lane.active->media).beat;
    }

    if (capture.used != 0)
    {
        auto& previous = capture.runs[capture.used - 1];
        if (previous.end == next.first && previous.tracks == next.tracks)
        {
            previous.end = next.end;
            return;
        }
    }
    if (capture.used >= capture.capacity)
    {
        capture.recording = false;
        capture.full = true;
        return;
    }
    capture.runs[capture.used++] = next;
}
