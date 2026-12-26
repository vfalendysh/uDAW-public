#pragma once

#include "../Session.h"
#include "../Mixer.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace SessionDetail
{
inline int64_t toFrame(double time, double rate)
{
    return static_cast<int64_t>(std::llround(time * rate));
}

inline int recordingLookAhead(double rate) { return std::max(4 * Mixer::blockSize, static_cast<int>(rate * 0.15)); }

inline int64_t autoLooperContinuationFrames(double performanceEnd, int64_t span, double rate)
{
    return (toFrame(performanceEnd, rate) + span - 1) / span * span;
}

inline bool fitsTempoMap(const Arrangement& project, TempoMap timing)
{
    const auto end = timing.quarterAtTime(Session::maxTime);
    return (timing.changes.empty() || timing.timeAtBar(timing.changes.back().bar) < Session::maxTime) &&
           (project.chords.empty() || project.chords.back().beat < end) &&
           std::none_of(project.midiClips.begin(), project.midiClips.end(), [end](const MidiClip& clip) { return clip.end() > end; });
}

inline int nextTrackColour(const std::vector<Track>& tracks)
{
    std::array<bool, 64> inUse {};
    for (const auto& track : tracks)
        inUse[static_cast<size_t>(track.colourIndex)] = true;
    return static_cast<int>(std::find(inUse.begin(), inUse.end(), false) - inUse.begin());
}

template <size_t Capacity = 2>
std::array<float*, Capacity> outputWindow(float* const* outputs, int channels, int offset)
{
    std::array<float*, Capacity> result {};
    for (int i = 0; i < std::min(channels, static_cast<int>(Capacity)); ++i)
        if (outputs[i] != nullptr) result[static_cast<size_t>(i)] = outputs[i] + offset;
    return result;
}

inline bool sameChannelSettings(const Track& track, const Track& edited)
{
    return track.name == edited.name && track.mix == edited.mix && track.inputDevice == edited.inputDevice &&
        track.internalInputSource == edited.internalInputSource &&
        track.inputChannel == edited.inputChannel && track.stereoInput == edited.stereoInput &&
        track.duplicateInput == edited.duplicateInput && track.sends == edited.sends && track.dynamicsKey == edited.dynamicsKey &&
        track.dynamicsKeyTap == edited.dynamicsKeyTap &&
        track.plugins == edited.plugins && track.badge == edited.badge &&
        track.monitor == edited.monitor && track.recordingOffset == edited.recordingOffset &&
        track.inputEffect == edited.inputEffect && track.printInputEffect == edited.printInputEffect &&
        track.midiInput == edited.midiInput && track.midiInputName == edited.midiInputName &&
        track.midiProcessors == edited.midiProcessors && track.midiScaleLock == edited.midiScaleLock &&
        track.instrument == edited.instrument && track.synth == edited.synth && track.drumKit == edited.drumKit &&
        track.sampleInstrument == edited.sampleInstrument && track.guitarRig == edited.guitarRig && track.patchMacros == edited.patchMacros &&
        track.hostMacros == edited.hostMacros;
}
}
