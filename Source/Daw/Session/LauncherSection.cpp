#include "../ClipLauncher.h"
#include "../Mixer.h"

namespace
{
juce::String sectionAudio(const Arrangement& project, int row, TimeRange range, double rate, int64_t& available,
                          std::optional<studio::LauncherSource>& result)
{
    std::vector<const Clip*> events;
    for (const auto& clip : project.clips)
        if (clip.track == row && clip.lane == 0 && !clip.muted && clip.start < range.end && clip.end() > range.start)
            events.push_back(&clip);
    if (events.empty()) return {};
    if (events.size() == 1 && events.front()->start <= range.start && events.front()->end() >= range.end)
    {
        result = studio::makeLauncherAudio(events.front()->section(range.start, range.end, project.timing()));
        return {};
    }

    const auto first = std::llround(range.start * rate);
    const auto count = std::llround(range.end * rate) - first;
    if (count <= 0 || count > std::numeric_limits<int>::max() || count > available / (2 * static_cast<int64_t>(sizeof(float))))
        return "The section audio exceeds the project's audio memory budget.";
    available -= count * 2 * static_cast<int64_t>(sizeof(float));
    const auto frames = static_cast<int>(count);
    auto source = std::make_shared<AudioSource>();
    source->name = project.tracks[static_cast<size_t>(row)].name + " section";
    source->rate = rate;
    source->samples.setSize(2, frames);
    source->samples.clear();
    auto* left = source->samples.getWritePointer(0);
    auto* right = source->samples.getWritePointer(1);
    for (const auto* event : events)
        if (auto error = Mixer::renderClip(*event, left, right, frames, first, rate, project.timing()); error.isNotEmpty())
            return error;
    Session::buildPeaks(*source);
    result = studio::makeLauncherAudio(Clip{std::move(source), 0, 0, frames / rate});
    return {};
}

juce::String sectionMidi(const Arrangement& project, const Track& track, TimeRange range,
                         std::optional<studio::LauncherSource>& result)
{
    const auto timing = project.timing();
    const auto start = timing.midiQuarterAtTime(range.start);
    const auto end = timing.midiQuarterAtTime(range.end);
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = end - start;
    for (const auto& clip : project.midiClips)
    {
        if (clip.track != track.id || clip.takeLane != 0 || clip.muted) continue;
        const auto begin = std::max(start, clip.beat), finish = std::min(end, clip.end());
        if (finish - begin < MidiPattern::minimumLength) continue;
        const auto part = sliceMidiClip(clip, begin, finish, 0, true, true);
        if (!part || pattern->notes.size() + pattern->controls.size() + part->pattern->notes.size() +
            part->pattern->controls.size() > MidiPattern::maxEvents)
            return "The section contains too many MIDI events for a launcher cell.";
        for (auto note : part->pattern->notes)
        {
            note.key += clip.transpose;
            note.beat += begin - start;
            if (juce::isPositiveAndBelow(note.key, 128)) pattern->notes.push_back(note);
        }
        for (auto control : part->pattern->controls)
        {
            control.beat += begin - start;
            pattern->controls.push_back(control);
        }
    }
    if (pattern->notes.empty() && pattern->controls.empty()) return {};
    if (!pattern->valid()) return "The section cannot be represented as one MIDI cell.";
    const auto byBeat = [](const auto& a, const auto& b) { return a.beat < b.beat; };
    std::stable_sort(pattern->notes.begin(), pattern->notes.end(), byBeat);
    std::stable_sort(pattern->controls.begin(), pattern->controls.end(), byBeat);
    MidiClip clip {juce::Uuid::null(), juce::Uuid::null(), {}, 0, pattern->beats, pattern};
    studio::normalizeLauncherMidi(clip);
    result = std::move(clip);
    return {};
}
}

juce::String Session::createLauncherSceneFromSection(const TimelineMarker& marker, uint64_t expectedRevision, juce::Uuid& result) try
{
    Arrangement project;
    int64_t available = 0;
    double sampleRate = 0;
    {
        const std::scoped_lock lock(mutex);
        if (!takes.empty() || state.revision != expectedRevision ||
            std::find(state.markers.begin(), state.markers.end(), marker) == state.markers.end() || !marker.end)
            return "The selected named section is unavailable.";
        project = state;
        available = availableMemory();
        sampleRate = rate;
    }
    const auto name = marker.name.trim().substring(0, 120);
    const TimeRange range {marker.time, *marker.end};
    if (name.isEmpty() || !range.valid() || range.start < 0 || range.end > maxTime)
        return "Choose a valid named section.";
    auto grid = project.clipLauncher ? std::make_shared<studio::ClipLauncherGrid>(*project.clipLauncher)
                                     : std::make_shared<studio::ClipLauncherGrid>();
    if (grid->scenes.size() >= studio::ClipLauncherGrid::maxScenes) return "The clip launcher supports up to 32 scenes.";
    auto& scene = grid->scenes.emplace_back(studio::LauncherScene{juce::Uuid{}, name, {}});
    for (size_t row = 0; row < project.tracks.size(); ++row)
    {
        const auto& track = project.tracks[row];
        if (!studio::launcherTrackAccepts(track, track.isMidi) || track.editLock != EditLock::none) continue;
        std::optional<studio::LauncherSource> media;
        const auto error = track.isMidi ? sectionMidi(project, track, range, media)
                                        : sectionAudio(project, static_cast<int>(row), range, sampleRate, available, media);
        if (error.isNotEmpty()) return error;
        if (!media) continue;
        bool changed = false;
        if (const auto failure = studio::assignLauncherSource(*grid, scene, track.id, std::move(*media), name, changed); failure.isNotEmpty())
            return failure;
    }
    if (scene.cells.empty()) return "This section has no compatible audio or MIDI clips.";
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != expectedRevision || rate != sampleRate)
        return "The project changed before the scene could be added.";
    auto withScene = state;
    withScene.clipLauncher = grid;
    if (availableMemory(&withScene) < 0) return "The section scene exceeds the project's audio memory budget.";
    checkpoint();
    state.clipLauncher = std::move(grid);
    result = scene.id;
    return {};
}
catch (const std::bad_alloc&)
{
    return "There is not enough memory to build the section scene.";
}
