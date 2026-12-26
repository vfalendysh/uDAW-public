#include "Bounce.h"
#include "Mixer.h"
#include "PluginHost.h"
#include "SidechainRender.h"
#include <limits>

double studio::channelPrerollSeconds(const Track& channel)
{
    if (channel.frozen) return 0;
    double seconds = 0;
    if (channel.isMidi)
    {
        if (channel.instrument && channel.instrument->live && !channel.instrument->bypassed)
            seconds = channel.instrument->live->tailSeconds();
        else if (const auto& sampler = channel.sampleInstrument)
        {
            if (sampler->padBank) seconds = sampler->padBank->longestVoiceSeconds();
            else if (sampler->keyboard) seconds = sampler->keyboard->envelope.releaseMs * 0.001;
            else if (sampler->slices > 0) seconds = (sampler->out - sampler->in) / sampler->slices;
        }
    }
    // Serial inserts can extend the instrument decay. Bound the total warm-up as for a single long effect.
    if (channel.mix.effectsEnabled)
        for (const auto& slot : channel.plugins)
            if (!slot.bypassed && slot.live) seconds += slot.live->tailSeconds();
    return std::min(60.0, seconds);
}

juce::String Session::prepareInstrumentBounce(const juce::Uuid& id, bool muteSource, InstrumentBounce& request) const
{
    int64_t budget = 0;
    {
        const std::scoped_lock guard(mutex);
        const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == id; });
        if (!takes.empty() || track == state.tracks.end() || !track->isMidi || state.tracks.size() >= 64)
            return "Choose an instrument track and make room for another track before bouncing.";
        if (studio::requiresHardwarePrint(state)) return studio::hardwareOfflineMessage;
        request.rate = rate;
        request.revision = state.revision;
        request.instrument = id;
        request.muteSource = muteSource;
        request.renderProject.vcaGroups = state.vcaGroups;
        request.renderProject.bpm = state.bpm;
        request.renderProject.signature = state.signature;
        request.renderProject.tempoChanges = state.tempoChanges;
        request.renderProject.hostModulation = state.hostModulation;
        request.renderProject.tracks.push_back(*track);
        for (const auto& clip : state.midiClips)
            if (clip.track == id && clip.takeLane == 0 && !clip.muted && (!clip.pattern->notes.empty() || !clip.pattern->controls.empty()))
                request.renderProject.midiClips.push_back(clip);
        if (std::none_of(request.renderProject.midiClips.begin(), request.renderProject.midiClips.end(),
                         [](const MidiClip& clip) { return !clip.pattern->notes.empty(); }))
            return "This track has no audible MIDI notes to bounce.";
        request.firstFrame = static_cast<int64_t>(std::floor(state.timing().midiTimeAtQuarter(
            std::min_element(request.renderProject.midiClips.begin(), request.renderProject.midiClips.end(),
                [](const MidiClip& a, const MidiClip& b) { return a.beat < b.beat; })->beat) * rate));
        request.renderProject.tracks.front().outputGroup = juce::Uuid::null();
        studio::includeSidechainRenderSources(request.renderProject, state);
        budget = availableMemory();
    }
    auto& track = request.renderProject.tracks.front();
    track.mix.muted = track.mix.solo = false;
    // The bounced track feeds the project return after its channel render.
    track.mix.sharedReverbSend = 0;
    track.mix.sharedDelaySend = 0;
    if (track.instrument && (!track.instrument->live || !track.instrument->live->canProcess()))
        return "Load " + track.instrument->name + " before bouncing this track.";
    for (const auto& slot : track.plugins)
        if (track.mix.effectsEnabled && !slot.bypassed && (!slot.live || !slot.live->canProcess()))
            return "Load or bypass " + slot.name + " before bouncing this track.";
    if (const auto error = Drummer::prepareBacking(request.renderProject, request.rate, juce::Uuid::null()); error.isNotEmpty())
        return "Could not prepare the instrument render. " + error;
    const auto last = std::min<int64_t>(static_cast<int64_t>(maxTime * request.rate), Mixer::endFrame(request.renderProject, request.rate));
    const auto length = last - request.firstFrame;
    if (length <= 0 || length > std::numeric_limits<int>::max() || length > budget / static_cast<int64_t>(2 * sizeof(float)))
        return "The bounced audio would exceed the project audio memory budget.";
    request.frameCount = static_cast<int>(length);
    return {};
}

void InstrumentBounce::render()
{
    const auto finished = juce::ScopeGuard{[this] { ready.store(true, std::memory_order_release); }};
    try
    {
        auto audio = std::make_shared<AudioSource>();
        audio->name = rangeName.isNotEmpty() ? rangeName :
            mergedTracks.empty() ? renderProject.tracks.front().name.substring(0, 110) + " Bounce" : "Merged tracks";
        audio->rate = rate;
        audio->format = "Rendered WAV";
        audio->bitDepth = 32;
        audio->floatingPoint = true;
        audio->samples.setSize(channels, frameCount);
        Mixer mixer(rate, renderProject.tracks.size(), false);
        mixer.prepareSelectedRender(renderProject);
        std::array<float, 4096> scratchLeft {}, scratchRight {};
        for (auto at = firstFrame - preroll; at < firstFrame;)
        {
            if (cancelled.load(std::memory_order_relaxed)) return;
            const auto count = static_cast<int>(std::min<int64_t>(4096, firstFrame - at));
            float* outputs[] {scratchLeft.data(), scratchRight.data()};
            mixer.render(renderProject, outputs, 2, count, at);
            if ((error = mixer.mediaReadError()).isNotEmpty()) return;
            at += count;
        }
        for (int offset = 0; offset < frameCount; offset += 4096)
        {
            if (cancelled.load(std::memory_order_relaxed))
                return;
            float* outputs[] {audio->samples.getWritePointer(0, offset),
                channels == 2 ? audio->samples.getWritePointer(1, offset) : scratchRight.data()};
            mixer.render(renderProject, outputs, 2, std::min(4096, frameCount - offset), firstFrame + offset);
            if ((error = mixer.mediaReadError()).isNotEmpty()) return;
        }
        if (cancelled.load(std::memory_order_relaxed)) return;
        if (outputFile != juce::File{})
        {
            error = writeWav(*audio);
            if (error.isNotEmpty()) return;
        }
        else Session::buildPeaks(*audio);
        source = std::move(audio);
    }
    catch (const std::exception&)
    {
        error = rangeName.isNotEmpty() ? "Could not render the selected audio range." : "Could not render the instrument audio.";
    }
}

juce::String Session::prepareRangeBounce(TimeRange range, const std::vector<juce::Uuid>& ids, bool processed,
                                         InstrumentBounce& request) const
{
    if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) ||
        range.start < 0 || range.end > maxTime || ids.empty())
        return "Select tracks and a time range to bounce.";
    int64_t budget;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || state.tracks.size() >= 64) return "Stop recording and make room for a new audio track.";
        if (processed && studio::requiresHardwarePrint(state)) return studio::hardwareOfflineMessage;
        request.renderProject = state;
        request.revision = state.revision;
        request.rate = rate;
        budget = availableMemory();
    }
    auto& project = request.renderProject;
    const auto original = project;
    if (!processed) project.vcaGroups = {};
    if (!processed) project.hostModulation.reset();
    project.master = Track{};
    project.master.mix.effectsEnabled = false;
    const auto selected = [&](const Track& track) {
        return !track.isGroup && std::find(ids.begin(), ids.end(), track.id) != ids.end();
    };
    const auto first = std::find_if(project.tracks.begin(), project.tracks.end(), selected);
    if (first == project.tracks.end()) return "Select audio or instrument tracks to bounce.";
    const auto label = std::count_if(project.tracks.begin(), project.tracks.end(), selected) == 1
        ? first->name.substring(0, 90) : juce::String("Track range");
    request.rangeName = label + (processed ? " (Processed)" : " (Dry)");
    request.muteSource = false;
    request.channels = processed ? 2 : 1;
    auto preroll = processed ? 3.0 : 0.0;
    for (auto& track : project.tracks)
    {
        const auto include = selected(track);
        track.outputGroup = juce::Uuid::null();
        track.sends = {};
        track.mix.solo = false;
        track.mix.sharedReverbSend = track.mix.sharedDelaySend = 0;
        if (!include || !processed || track.frozen) track.plugins.clear();
        if (!include || !processed)
        {
            track.mix = {};
            track.mix.effectsEnabled = false;
            track.automation = {};
            track.automationLanes = {};
            track.automationVisibility.reset();
            track.hiddenAutomationLanes = 0;
            track.dynamicsKey = juce::Uuid::null();
        }
        track.mix.muted = !include;
        if (!include || track.frozen)
        {
            track.instrument.reset();
            track.synth.reset();
            track.sampleInstrument.reset();
            track.drumKit = false;
        }
        if (!include) continue;
        request.mergedTracks.push_back(track.id);
        if (track.isMidi && !track.frozen)
        {
            request.channels = 2;
            preroll = std::max(preroll, 2.0);
            if (track.instrument && (!track.instrument->live || !track.instrument->live->canProcess()))
                return "Load " + track.instrument->name + " before bouncing this track.";
        }
        for (const auto& slot : track.plugins)
            if (track.mix.effectsEnabled && !slot.bypassed)
            {
                if (!slot.live || !slot.live->canProcess()) return "Load or bypass " + slot.name + " before bouncing this track.";
            }
        preroll = std::max(preroll, studio::channelPrerollSeconds(track));
    }
    const auto timing = project.timing();
    const auto containsAudio = std::any_of(project.clips.begin(), project.clips.end(), [&](const Clip& clip) {
        const auto& track = project.tracks[static_cast<size_t>(clip.track)];
        return selected(track) && !clip.muted && clip.lane == (track.frozen ? Clip::frozenLane : 0) &&
            clip.start < range.end && clip.end() > std::max(0.0, range.start - preroll);
    });
    const auto containsMidi = std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
        return !clip.muted && clip.takeLane == 0 && timing.midiTimeAtQuarter(clip.beat) < range.end &&
            timing.midiTimeAtQuarter(clip.end()) > std::max(0.0, range.start - preroll) &&
            std::find(request.mergedTracks.begin(), request.mergedTracks.end(), clip.track) != request.mergedTracks.end();
    });
    if (!containsAudio && !containsMidi) return "The selected range has no audio or MIDI to bounce.";
    if (request.channels == 1 && std::any_of(project.clips.begin(), project.clips.end(), [&](const Clip& clip) {
            const auto& track = project.tracks[static_cast<size_t>(clip.track)];
            return selected(track) && clip.lane == (track.frozen ? Clip::frozenLane : 0) && !clip.muted &&
                clip.start < range.end && clip.end() > range.start && (clip.compound || clip.source->channels() == 2);
        }))
        request.channels = 2;
    request.firstFrame = std::llround(range.start * request.rate);
    request.preroll = std::min<int64_t>(request.firstFrame, std::llround(preroll * request.rate));
    const auto length = std::llround(range.end * request.rate) - request.firstFrame;
    if (length <= 0 || length > std::numeric_limits<int>::max() ||
        length > budget / static_cast<int64_t>(request.channels * sizeof(float)))
        return "The bounced audio would exceed the project audio memory budget.";
    request.frameCount = static_cast<int>(length);
    std::array<int, 64> rows;
    rows.fill(-1);
    std::vector<Track> retained;
    for (size_t row = 0; row < project.tracks.size(); ++row)
        if (selected(project.tracks[row]))
        {
            rows[row] = static_cast<int>(retained.size());
            retained.push_back(std::move(project.tracks[row]));
        }
    project.tracks = std::move(retained);
    for (auto& clip : project.clips)
        clip.track = rows[static_cast<size_t>(clip.track)];
    std::erase_if(project.clips, [](const Clip& clip) { return clip.track < 0; });
    std::erase_if(project.midiClips, [&](const MidiClip& clip) {
        return std::find(request.mergedTracks.begin(), request.mergedTracks.end(), clip.track) == request.mergedTracks.end();
    });
    if (processed) studio::includeSidechainRenderSources(project, original);
    return Drummer::prepareBacking(project, request.rate, juce::Uuid::null());
}

juce::String Session::prepareTrackMerge(const std::vector<juce::Uuid>& ids, bool muteSources, InstrumentBounce& request) const
{
    int64_t budget = 0;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || ids.size() < 2 || state.tracks.size() >= 64)
            return "Choose at least two tracks and make room for the merged track.";
        if (studio::requiresHardwarePrint(state)) return studio::hardwareOfflineMessage;
        auto& project = request.renderProject;
        request.rate = rate;
        request.revision = state.revision;
        request.muteSource = muteSources;
        project.vcaGroups = state.vcaGroups;
        project.bpm = state.bpm;
        project.signature = state.signature;
        project.tempoChanges = state.tempoChanges;
        project.hostModulation = state.hostModulation;
        auto earliest = maxTime;
        const auto timing = state.timing();
        for (int row = 0; row < static_cast<int>(state.tracks.size()); ++row)
        {
            const auto& track = state.tracks[static_cast<size_t>(row)];
            if (track.isGroup || std::find(ids.begin(), ids.end(), track.id) == ids.end())
                continue;
            const auto index = static_cast<int>(project.tracks.size());
            if (index == 0)
                request.outputGroup = track.outputGroup;
            else if (track.outputGroup != request.outputGroup)
                return "Route the selected tracks to the same output before merging.";
            auto renderTrack = track;
            renderTrack.outputGroup = juce::Uuid::null();
            renderTrack.mix.muted = renderTrack.mix.solo = false;
            renderTrack.mix.sharedReverbSend = renderTrack.mix.sharedDelaySend = 0;
            if (renderTrack.frozen) renderTrack.plugins.clear();
            project.tracks.push_back(std::move(renderTrack));
            request.mergedTracks.push_back(track.id);
            for (auto clip : state.clips)
                if (clip.track == row && !clip.muted && clip.lane == (track.frozen ? Clip::frozenLane : 0))
                {
                    earliest = std::min(earliest, clip.start);
                    clip.track = index;
                    project.clips.push_back(std::move(clip));
                }
            for (const auto& clip : state.midiClips)
                if (clip.track == track.id && clip.takeLane == 0 && !clip.muted &&
                    (!clip.pattern->notes.empty() || !clip.pattern->controls.empty()))
                {
                    earliest = std::min(earliest, timing.midiTimeAtQuarter(clip.beat));
                    project.midiClips.push_back(clip);
                }
        }
        if (project.tracks.size() != ids.size())
            return "Choose audio or instrument tracks to merge.";
        if (project.clips.empty() && project.midiClips.empty())
            return "The selected tracks have no audible clips.";
        studio::includeSidechainRenderSources(project, state);
        request.firstFrame = static_cast<int64_t>(std::floor(earliest * rate));
        budget = availableMemory();
    }
    for (size_t row = 0; row < request.renderProject.tracks.size(); ++row)
    {
        if (request.renderProject.sidechainOnly.test(row)) continue;
        const auto& track = request.renderProject.tracks[row];
        if (track.instrument && (!track.instrument->live || !track.instrument->live->canProcess()))
            return "Load " + track.instrument->name + " before merging its track.";
        for (const auto& slot : track.plugins)
            if (!track.frozen && track.mix.effectsEnabled && !slot.bypassed && (!slot.live || !slot.live->canProcess()))
                return "Load or bypass " + slot.name + " before merging.";
    }
    if (const auto error = Drummer::prepareBacking(request.renderProject, request.rate, juce::Uuid::null()); error.isNotEmpty())
        return error;
    const auto last = std::min<int64_t>(static_cast<int64_t>(maxTime * request.rate),
                                       Mixer::endFrame(request.renderProject, request.rate));
    const auto length = last - request.firstFrame;
    if (length <= 0 || length > std::numeric_limits<int>::max() ||
        length > std::min<int64_t>(budget, (1LL << 30) - 4096) / static_cast<int64_t>(2 * sizeof(float)))
        return "The merged audio would exceed the project audio limit.";
    request.frameCount = static_cast<int>(length);
    return {};
}

juce::String Session::finishTrackMerge(const InstrumentBounce& request, int& destination)
{
    if (request.error.isNotEmpty())
        return request.error;
    const std::scoped_lock guard(mutex);
    if (!request.source || !takes.empty() || state.revision != request.revision || rate != request.rate || state.tracks.size() >= 64)
        return "The project changed while the tracks were rendering.";
    if (request.exportOnly) return "Master processing is available as a WAV export.";
    if (request.cancelled.load(std::memory_order_relaxed)) return "Render cancelled.";
    if (std::any_of(request.pluginVersions.begin(), request.pluginVersions.end(), [](const auto& device) {
            return device.first->changes() != device.second;
        }))
        return "An insert changed while the selected paths were rendering.";
    if (availableMemory() < static_cast<int64_t>(request.frameCount) * static_cast<int64_t>(request.channels * sizeof(float)))
        return "There is no room for the merged audio.";
    state.tracks.reserve(state.tracks.size() + 1);
    state.clips.reserve(state.clips.size() + 1);
    checkpoint();
    Track track;
    track.name = request.source->name;
    track.badge = TrackBadge::waveform;
    track.outputGroup = request.outputGroup;
    track.mix.muted = request.renderProject.selectedRender && !request.muteSource;
    track.colourIndex = static_cast<int>(state.tracks.size());
    if (request.muteSource)
        for (auto& source : state.tracks)
            if (std::find(request.mergedTracks.begin(), request.mergedTracks.end(), source.id) != request.mergedTracks.end())
            {
                track.mix.solo |= source.mix.solo;
                source.mix.muted = true;
                source.mix.solo = false;
            }
    destination = static_cast<int>(state.tracks.size());
    state.tracks.push_back(std::move(track));
    state.clips.push_back({request.source, request.firstFrame / request.rate, 0, request.source->duration(), 1, false, destination});
    auditionTrack = -1;
    resetMixer();
    return {};
}

juce::String Session::finishInstrumentBounce(const InstrumentBounce& request, int& destination)
{
    if (!request.error.isEmpty())
        return request.error;
    if (!request.source)
        return "The instrument bounce did not finish.";
    const std::scoped_lock guard(mutex);
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == request.instrument; });
    if (!takes.empty() || state.revision != request.revision || track == state.tracks.end() || state.tracks.size() >= 64 ||
        rate != request.rate)
        return "The project changed while the instrument was rendering.";
    if (availableMemory() < static_cast<int64_t>(request.frameCount) * static_cast<int64_t>(2 * sizeof(float)))
        return "There is no room for the bounced audio.";
    destination = 1 + static_cast<int>(track - state.tracks.begin());
    Track audio;
    audio.name = request.source->name;
    audio.badge = TrackBadge::waveform;
    audio.outputGroup = track->outputGroup;
    audio.colourIndex = track->colourIndex;
    audio.colourPreset = track->colourPreset;
    audio.mix.solo = track->mix.solo;
    audio.mix.sharedReverbSend = track->mix.effectsEnabled ? track->mix.sharedReverbSend : 0.0f;
    audio.mix.sharedDelaySend = track->mix.effectsEnabled ? track->mix.sharedDelaySend : 0.0f;
    if (!request.muteSource && track->mix.muted)
        audio.mix.muted = true;
    checkpoint();
    if (request.muteSource)
    {
        track->mix.muted = true;
        track->mix.solo = false;
    }
    state.tracks.insert(state.tracks.begin() + destination, std::move(audio));
    for (auto& clip : state.clips)
        if (clip.track >= destination)
            ++clip.track;
    state.clips.push_back({request.source, request.firstFrame / request.rate, 0, request.source->duration(), 1, false, destination});
    auditionTrack = -1;
    resetMixer();
    return {};
}
