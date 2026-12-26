#include "../ClipLauncher.h"
#include "../LauncherCapture.h"
#include "../Mixer.h"

namespace
{
using Source = studio::LauncherCapture::Source;

bool overlaps(double start, double end, TimeRange range)
{
    return start < range.end && end > range.start;
}

juce::String copyAudio(const Clip& original, TimeRange range, double shift, const Arrangement& project,
                       double rate, int64_t& available, const juce::Uuid& launcher,
                       int track, Session::LauncherPerformance& output)
{
    if (!overlaps(original.start, original.end(), range)) return {};
    const auto start = std::max(original.start, range.start), end = std::min(original.end(), range.end);
    const auto timing = project.timing();
    auto part = original.section(start, end, timing);
    if (part.loop && part.loop->followsTempo())
    {
        const auto origin = timing.atTime(start), target = timing.atTime(start + shift);
        const auto beats = part.loop->cycleBeats * timing.bpmAtTime(start + shift) / timing.bpmAtTime(start);
        const auto constant = origin.slope == 0 && target.slope == 0 && timing.nextChange(start) >= end &&
                              timing.nextChange(start + shift) >= end + shift;
        if (constant && beats >= 1.0 / 64 && beats <= 128)
            part.loop->cycleBeats = beats;
        else
        {
            const auto first = std::llround(start * rate);
            const auto frames = std::llround(end * rate) - first;
            if (frames <= 0) return {};
            if (frames > available / (2 * static_cast<int64_t>(sizeof(float))))
                return "There is not enough audio memory to preserve the captured tempo loop.";
            auto audio = std::make_shared<AudioSource>();
            audio->rate = rate;
            audio->name = original.displayName();
            const auto count = static_cast<int>(frames);
            audio->samples.setSize(2, count);
            audio->samples.clear();
            if (auto error = Mixer::renderClip(original, audio->samples.getWritePointer(0), audio->samples.getWritePointer(1),
                                                count, first, rate, timing); error.isNotEmpty())
                return error;
            Session::buildPeaks(*audio);
            available -= frames * 2 * static_cast<int64_t>(sizeof(float));
            part = {std::move(audio), start, 0, frames / rate};
        }
    }
    part.start += shift;
    part.track = track;
    part.lane = 0;
    part.editLock = EditLock::none;
    part.clipGroup = juce::Uuid::null();
    part.compSource.reset();
    part.starred = false;
    if (!launcher.isNull()) part.launcherSource = launcher;
    output.audio.push_back(std::move(part));
    return {};
}

juce::String copyMidi(const MidiClip& original, TimeRange range, double shift, TempoMap timing, const Track& track,
                      const juce::Uuid& launcher, Session::LauncherPerformance& output)
{
    const auto first = std::max(original.beat, timing.midiQuarterAtTime(range.start));
    const auto last = std::min(original.end(), timing.midiQuarterAtTime(range.end));
    if (last - first < MidiPattern::minimumLength) return {};
    auto part = sliceMidiClip(original, first, last, 0, false, true);
    if (!part) return "A captured MIDI slice contains too many events.";
    const auto beat = timing.midiQuarterAtTime(timing.midiTimeAtQuarter(first) + shift);
    const auto remap = [&](double relative) {
        return std::max(0.0, timing.midiQuarterAtTime(timing.midiTimeAtQuarter(first + relative) + shift) - beat);
    };
    auto pattern = std::make_shared<MidiPattern>(*part->pattern);
    pattern->beats = remap(last - first);
    if (pattern->beats < MidiPattern::minimumLength) return {};
    for (auto& note : pattern->notes)
    {
        const auto mapped = std::min(pattern->beats, remap(note.beat));
        const auto end = std::min(pattern->beats, remap(note.beat + note.length));
        if (track.followSectionTranspose)
            note.key += timing.atQuarter(first + note.beat).overrides.transpose -
                        timing.atQuarter(beat + mapped).overrides.transpose;
        note.beat = mapped;
        note.length = end - mapped;
    }
    std::erase_if(pattern->notes, [](const auto& note) {
        return note.length < MidiPattern::minimumLength || !juce::isPositiveAndBelow(note.key, 128);
    });
    for (auto& control : pattern->controls)
        control.beat = std::min(pattern->beats, remap(control.beat));
    if (pattern->notes.empty() && pattern->controls.empty()) return {};
    if (!pattern->valid()) return "A captured MIDI slice exceeds the supported pattern length.";
    part->track = track.id;
    part->beat = beat;
    part->length = pattern->beats;
    part->pattern = std::move(pattern);
    part->takeLane = 0;
    part->clipGroup = juce::Uuid::null();
    part->editLock = EditLock::none;
    part->compSource.reset();
    part->starred = false;
    if (!launcher.isNull()) part->launcherSource = launcher;
    output.midi.push_back(std::move(*part));
    return {};
}

juce::String appendRun(const Arrangement& project, size_t row, TimeRange range, double shift, const Source& capture,
                       double rate, int64_t& available, Session::LauncherPerformance& output)
{
    const auto& track = project.tracks[row];
    if (!capture.id.isNull())
    {
        if (!project.clipLauncher) return "The captured launcher source is unavailable.";
        const auto asset = project.clipLauncher->sources.find(capture.id);
        if (asset == project.clipLauncher->sources.end()) return "The captured launcher source is unavailable.";
        if (const auto* source = std::get_if<studio::LauncherAudio>(asset->second.get()))
        {
            auto clip = source->clip;
            clip.start = capture.start;
            clip.in = capture.in;
            clip.out = capture.out;
            return copyAudio(clip, range, shift, project, rate, available, capture.id, static_cast<int>(row), output);
        }
        auto clip = std::get<MidiClip>(*asset->second);
        clip.beat = capture.start;
        clip.track = track.id;
        clip.name = "Launcher MIDI";
        return copyMidi(clip, range, shift, project.timing(), track, capture.id, output);
    }

    if (track.isMidi)
    {
        for (const auto& clip : project.midiClips)
            if (clip.track == track.id && clip.takeLane == 0 && !clip.muted)
                if (const auto error = copyMidi(clip, range, shift, project.timing(), track, capture.id, output); error.isNotEmpty())
                    return error;
    }
    else
    {
        const auto lane = track.frozen ? Clip::frozenLane : 0;
        for (const auto& clip : project.clips)
            if (clip.track == static_cast<int>(row) && clip.lane == lane && !clip.muted)
                if (const auto error = copyAudio(clip, range, shift, project, rate, available, capture.id, static_cast<int>(row), output);
                    error.isNotEmpty()) return error;
    }
    return {};
}
}

juce::String Session::prepareLauncherPerformance(LauncherPerformance& output) const try
{
    Arrangement project;
    std::vector<studio::LauncherCapture::Run> captured;
    double sampleRate = 0;
    int64_t available = 0;
    LauncherPerformance planned;
    {
        const std::scoped_lock lock(mutex);
        const auto& capture = *launcherCapture;
        if (playing || !takes.empty() || capture.recording) return "Stop playback and finish the capture before reviewing it.";
        if (capture.used == 0) return "Record a launcher performance before reviewing it.";
        if (capture.revision != state.revision || capture.rate != rate)
            return "The project changed. Clear this capture and record it again.";
        planned.revision = capture.revision;
        planned.capture = capture.generation;
        project = state;
        sampleRate = rate;
        available = availableMemory();
        captured.assign(capture.runs.begin(), capture.runs.begin() + static_cast<std::ptrdiff_t>(capture.used));
    }
    int64_t total = 0;
    for (const auto& run : captured) total += run.end - run.first;
    const auto start = std::ceil(scenePerformanceDestination(project, sampleRate) * sampleRate - 1.0e-8) / sampleRate;
    planned.destination = {start, start + total / sampleRate};
    if (!planned.destination.valid() || planned.destination.end > maxTime)
        return "The captured performance would exceed the timeline limit.";

    for (size_t row = 0; row < project.tracks.size(); ++row)
    {
        const auto& track = project.tracks[row];
        if (track.isGroup) continue;
        const auto firstAudio = planned.audio.size(), firstMidi = planned.midi.size();
        int64_t elapsed = 0;
        for (size_t i = 0; i < captured.size();)
        {
            const auto& first = captured[i++];
            auto end = first.end;
            // A switch on another track must not split held notes on this track.
            while (i < captured.size() && captured[i].first == end && captured[i].tracks[row] == first.tracks[row])
                end = captured[i++].end;
            const auto shift = start + (elapsed - first.first) / sampleRate;
            if (const auto error = appendRun(project, row, {first.first / sampleRate, end / sampleRate}, shift,
                                             first.tracks[row], sampleRate, available, planned); error.isNotEmpty())
                return error;
            elapsed += end - first.first;
            if (project.clips.size() + planned.audio.size() > 8192 || project.midiClips.size() + planned.midi.size() > 4096)
                return "The captured performance would exceed the timeline's clip limit.";
        }
        if ((planned.audio.size() != firstAudio || planned.midi.size() != firstMidi) &&
            (track.frozen || track.editLock != EditLock::none))
            return "Unlock and unfreeze the captured tracks before recording the performance.";
    }
    if (planned.audio.empty() && planned.midi.empty())
        return "There are no audio or MIDI clips in the captured performance.";
    output = std::move(planned);
    return {};
}
catch (const std::bad_alloc&)
{
    return "There is not enough memory to prepare the captured performance.";
}

juce::String Session::applyLauncherPerformance(LauncherPerformance planned, TimeRange& inserted) try
{
    const std::scoped_lock lock(mutex);
    inserted = {};
    if (playing || !takes.empty() || launcherCapture->recording || launcherCapture->used == 0 ||
        state.revision != planned.revision || launcherCapture->generation != planned.capture)
        return "The project or capture changed. Review the destination again.";
    if (!planned.destination.valid() || planned.destination.start < 0 || planned.destination.end > maxTime ||
        state.clips.size() + planned.audio.size() > 8192 || state.midiClips.size() + planned.midi.size() > 4096 ||
        (planned.audio.empty() && planned.midi.empty()))
        return "The performance does not fit in the timeline.";
    if (!preparePastedAudio(planned.audio))
        return "The captured audio is unavailable or exceeds the project's audio memory budget.";
    auto result = state;
    result.clips.insert(result.clips.end(), std::make_move_iterator(planned.audio.begin()), std::make_move_iterator(planned.audio.end()));
    result.midiClips.insert(result.midiClips.end(), std::make_move_iterator(planned.midi.begin()), std::make_move_iterator(planned.midi.end()));
    result.range = planned.destination;
    mixer->reserveMidiClips(result.midiClips.size());
    checkpoint();
    result.revision = state.revision;
    state = std::move(result);
    resetScenePlayback();
    resetLauncherCapture();
    inserted = state.range;
    return {};
}
catch (const std::bad_alloc&)
{
    return "There is not enough memory to add the captured performance.";
}
