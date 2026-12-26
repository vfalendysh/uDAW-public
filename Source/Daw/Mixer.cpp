#include "DiskRecording.h"
#include "../Shared/Ui/UiLanguage.h"
#include "Mixer.h"
#include "LauncherPlayback.h"
#include "MidiPlayback.h"
#include "LoopTempoClock.h"
#include "GroupRouting.h"
#include "InternalRecording.h"
#include "SelectedRender.h"
#include "PluginHost.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
constexpr double reverbTail = 2.0;
constexpr float delayFeedback = 0.35f;
constexpr int delayTailBeats = 8;
constexpr int compensationCapacity = 3 * PluginRuntime::maxChainLatency + 1;

int instrumentLatency(const Track& track)
{
    const auto runtime = track.instrument && !track.instrument->bypassed ? track.instrument->live.get() : nullptr;
    const auto delay = runtime ? runtime->latencySamples() : 0;
    return delay <= PluginRuntime::maxChainLatency ? delay : 0;
}

template<class Process>
int visitInserts(const Track& track, Process process, uint16_t skipped = 0, int budget = std::numeric_limits<int>::max(),
                 uint16_t* deferred = nullptr)
{
    static_assert(PluginRuntime::maxSlots <= 16);
    auto latency = instrumentLatency(track);
    if (track.mix.effectsEnabled && !track.frozen)
        for (size_t i = 0; i < track.plugins.size(); ++i)
        {
            const auto& slot = track.plugins[i];
            const auto* runtime = slot.live.get();
            const auto delay = runtime ? runtime->latencySamples() : 0;
            const auto bit = static_cast<uint16_t>(1u << i);
            if ((skipped & bit) || slot.bypassed || !runtime || delay > PluginRuntime::maxChainLatency - latency)
                continue;
            if (delay > 0 && delay > budget - latency)
            {
                if (deferred != nullptr) *deferred |= bit;
                continue;
            }
            process(slot, latency);
            latency += delay;
        }
    return latency;
}

void prepareReverb(juce::Reverb& reverb, double rate)
{
    juce::Reverb::Parameters params;
    params.roomSize = 0.43f;
    params.damping = 0.56f;
    params.wetLevel = 1.0f / 3.0f;
    params.dryLevel = 0;
    reverb.setParameters(params);
    reverb.setSampleRate(rate);
}

float sharedReturn(const MixSettings& master)
{
    return master.effectsEnabled && !master.muted ? master.sharedReverbReturn : 0.0f;
}

using DelayTails = std::array<double, PluginRuntime::maxSlots>;

DelayTails delayTailsFor(const Track& track, bool realtime)
{
    DelayTails tails {};
    if (!track.frozen && track.mix.effectsEnabled)
        for (size_t i = 0; i < track.plugins.size(); ++i)
            if (const auto& slot = track.plugins[i]; !slot.bypassed && slot.live && slot.live->isTempoDelay())
                tails[i] = slot.live->tempoDelayTailSeconds(slot.automation, realtime);
    return tails;
}

double effectsTail(const Track& track, const TempoMap& timing, double lastSample, const DelayTails& delayTails)
{
    if (track.frozen || !track.mix.effectsEnabled)
        return 0;
    const auto& wet = track.activeAutomation(AutomationParameter::reverb);
    const auto hasReverb = (track.mix.reverb > 0 && (wet.empty() || lastSample < wet.front().time)) ||
        std::any_of(wet.begin(), wet.end(), [](const AutomationPoint& point) { return point.value > 0; });
    double tail = hasReverb || (track.patchMacros && track.patchMacros->values[2] > 0.5f) ? reverbTail : 0;
    for (const auto stage : {AutomationStage::preFx, AutomationStage::postFx})
    {
        const auto& points = track.activeAutomation(automationParameter(stage, AutomationParameter::reverb));
        if (std::any_of(points.begin(), points.end(), [](const auto& point) { return point.value > 0; })) tail += reverbTail;
    }
    if (track.guitarRig && (track.guitarRig->pedals & (1 << GuitarRig::delay)) != 0)
        tail += 2.9;
    const auto tempo = timing.bpmAtTime(lastSample);
    double extended = 0;
    for (size_t i = 0; i < track.plugins.size(); ++i)
        if (const auto& slot = track.plugins[i]; !slot.bypassed && slot.live && slot.live->canProcess())
        {
            if (slot.live->allowsExtendedTail())
                extended += slot.live->reflectionTailSeconds(timing, lastSample, std::min(30.0, tail) + extended);
            else if (slot.live->isTempoDelay())
                extended += delayTails[i];
            else
                tail += slot.live->tailSeconds(tempo);
        }
    return std::min(30.0, tail) + extended;
}

struct EnvelopeReader
{
    const Envelope& points;
    float fallback;
    AutomationShape shape;
    size_t next = 0;

    EnvelopeReader(const Track& track, AutomationParameter lane, float value, double start)
        : EnvelopeReader(track.activeAutomation(lane), value, start, track.automationLanes[static_cast<size_t>(lane)].shape)
    {
    }

    EnvelopeReader(const Envelope& envelope, float value, double start, AutomationShape curve = AutomationShape::linear)
        : points(envelope), fallback(value), shape(curve)
    {
        next = static_cast<size_t>(std::upper_bound(points.begin(), points.end(), start,
            [](double time, const AutomationPoint& point) { return time < point.time; }) - points.begin());
    }

    float at(double time)
    {
        if (points.empty()) return fallback;
        while (next < points.size() && time >= points[next].time) ++next;
        if (next == 0) return points.front().value;
        if (next == points.size()) return points.back().value;
        const auto& a = points[next - 1];
        const auto& b = points[next];
        return juce::jmap(automationFraction(static_cast<float>((time - a.time) / (b.time - a.time)), shape), a.value, b.value);
    }
};

void mixClip(const Clip& clip, float* left, float* right, int count, int64_t start, double rate, TempoMap timing,
             juce::AudioBuffer<float>* scratch = nullptr, bool realtime = false, const AudioSource** unreadable = nullptr)
{
    if (clip.muted)
        return;
    const auto first = std::llround(clip.start * rate);
    const auto end = std::llround(clip.end() * rate);
    const auto begin = std::max<int64_t>(first, start);
    const auto limit = std::min<int64_t>(end, start + count);
    if (begin >= limit) return;
    std::optional<LoopTempoClock> clock;
    if (clip.loop && clip.loop->followsTempo())
        clock.emplace(timing, clip.start, clip.start + (begin - first) / rate, clip.start + (limit - first - 1) / rate);
    const auto& source = *clip.source;
    const auto last = source.frameCount() - 1;
    if (last < 0) return;
    const auto rightChannel = source.channels() - 1;
    const auto* a = source.disk ? nullptr : source.samples.getReadPointer(0);
    const auto* b = source.disk ? nullptr : source.samples.getReadPointer(rightChannel);
    juce::AudioBuffer<float> offlineScratch;
    if (source.disk && !scratch)
    {
        offlineScratch.setSize(2, 2048);
        scratch = &offlineScratch;
    }
    int windowStart = -1, windowEnd = -1;
    const auto readDiskSample = [&](int frame) {
        if (frame < windowStart || frame >= windowEnd)
        {
            windowStart = frame;
            const auto size = std::min(scratch->getNumSamples(), last - frame + 1);
            windowEnd = windowStart + size;
            if (realtime)
                source.disk->readBuffered(*scratch, windowStart, size);
            else if (!source.readSamples(*scratch, 0, windowStart, size))
            {
                if (unreadable != nullptr && *unreadable == nullptr) *unreadable = &source;
                scratch->clear();
            }
        }
        return std::array<float, 2> {scratch->getSample(0, frame - windowStart),
                                     scratch->getSample(rightChannel, frame - windowStart)};
    };
    const auto fadeIn = clip.fadeIn * rate;
    const auto fadeOut = clip.fadeOut * rate;
    const auto fadeStart = first - clip.fadeInOffset * rate;
    const auto fadeEnd = first + (clip.duration() + clip.fadeOutOffset) * rate;
    EnvelopeReader clipGain(clip.gainEnvelope, 1.0f, (begin - first) / rate);
    for (auto i = begin; i < limit; ++i)
    {
        const auto offset = std::min(static_cast<double>(last), clip.in * source.rate + (i - first) * source.rate / rate);
        const auto base = static_cast<int>(offset);
        const auto elapsed = (i - first) / rate;
        const auto loopOffset = clock ? clock->sinceStart(clip.start + elapsed) * clip.loop->sourceSecondsPerBeat() : elapsed;
        const auto [lower, upper, fraction] = clip.loop ? clip.loop->samplePoint(clip.in + loopOffset, source.rate, last) :
            AudioLoop::SamplePoint{base, std::min(last, base + 1), static_cast<float>(offset - base)};
        auto gain = clip.invertedPolarity ? -clip.gain : clip.gain;
        gain *= clipGain.at(elapsed);
        if (fadeIn > 0 && i - fadeStart < fadeIn)
            gain *= fadeAmplitude(clip.fadeInShape, static_cast<float>((i - fadeStart) / fadeIn));
        if (fadeOut > 0 && fadeEnd - i < fadeOut)
            gain *= fadeAmplitude(clip.fadeOutShape, static_cast<float>((fadeEnd - i) / fadeOut));
        if (source.disk)
        {
            const auto dry = readDiskSample(lower);
            const auto next = readDiskSample(upper);
            left[i - start] += gain * (dry[0] + (next[0] - dry[0]) * fraction);
            right[i - start] += gain * (dry[1] + (next[1] - dry[1]) * fraction);
        }
        else
        {
            left[i - start] += gain * (a[lower] + (a[upper] - a[lower]) * fraction);
            right[i - start] += gain * (b[lower] + (b[upper] - b[lower]) * fraction);
        }
    }
}

void scheduleMidi(const Arrangement& state, const Track& track, juce::MidiBuffer& events, juce::MidiBuffer& noteOns,
                  MidiControllerChase& chase, std::span<const MidiClip* const> orderedClips,
                  int64_t start, int count, double rate, bool catchHeld, int lane, bool restoreControls = true)
{
    const auto timing = state.timing();
    const auto first = timing.midiQuarterAtTime((start - 0.5) / rate);
    const auto last = timing.midiQuarterAtTime((start + count - 0.5) / rate);
    const auto delay = track.midiProcessors.maximumDelay();
    const auto earliest = delay > 0 ? timing.midiQuarterAtTime((start - 0.5) / rate - delay) : first;
    noteOns.clear();
    const auto frameAt = [&](double beat) { return std::llround(timing.midiTimeAtQuarter(beat) * rate); };
    const auto enqueue = [&](juce::MidiBuffer& buffer, const juce::MidiMessage& message, int64_t frame) {
        const auto offset = frame - start;
        if (offset >= 0 && offset < count)
            buffer.addEvent(message, static_cast<int>(offset));
    };
    const auto firstClip = std::lower_bound(orderedClips.begin(), orderedClips.end(), track.id,
        [](const MidiClip* clip, const juce::Uuid& id) { return clip->track < id; });
    std::array<int64_t, 16> lastSoundOff;
    lastSoundOff.fill(-1);
    if (catchHeld)
    {
        if (restoreControls) chase.clear();
        const auto firstFrameEnd = timing.midiQuarterAtTime((start + 0.5) / rate);
        struct LastProgram
        {
            double beat = -1;
            std::ptrdiff_t clip = -1;
            size_t control = 0;
        };
        std::array<LastProgram, 16> programs {};
        bool hasBank = false;
        for (auto entry = firstClip; entry != orderedClips.end() && (*entry)->track == track.id; ++entry)
        {
            const auto& clip = **entry;
            if (clip.takeLane != lane || firstFrameEnd <= clip.beat) continue;
            const auto& pattern = *clip.pattern;
            const auto boundary = std::min(first, clip.end());
            const auto repeat = std::floor((boundary - clip.beat) / pattern.beats);
            const auto beat = clip.beat + repeat * pattern.beats;
            const auto panicBoundary = std::min(firstFrameEnd, clip.end());
            const auto panicRepeat = std::floor((panicBoundary - clip.beat) / pattern.beats);
            const auto panicBeat = clip.beat + panicRepeat * pattern.beats;
            for (size_t i = 0; i < pattern.controls.size(); ++i)
            {
                auto control = pattern.controls[i];
                if ((control.status & 0xf0) == 0xb0 && control.first == 120)
                {
                    auto at = panicBeat + control.beat;
                    if (at >= panicBoundary)
                    {
                        if (panicRepeat <= 0) continue;
                        at = clip.beat + (panicRepeat - 1) * pattern.beats + control.beat;
                    }
                    auto& frame = lastSoundOff[control.status & 0xf];
                    frame = std::max(frame, frameAt(at));
                    continue;
                }
                if (!restoreControls || first <= clip.beat) continue;
                const auto persistent = control.isProgramChange() || control.isBankSelect();
                if (!persistent && first >= clip.end()) continue;
                const auto at = beat + control.beat;
                if (at < boundary)
                    control.beat = at;
                else if (persistent && repeat > 0)
                    control.beat += clip.beat + (repeat - 1) * pattern.beats;
                else
                    continue;
                if (control.isProgramChange())
                {
                    auto& last = programs[control.status & 0xf];
                    if (last.clip < 0 || control.beat >= last.beat) last = {control.beat, entry - firstClip, i};
                }
                hasBank |= control.isBankSelect();
                chase.add(control);
            }
        }
        if (hasBank)
        {
            // Clips overlap and may repeat past a program change on a different clip.
            // Find the bank in effect at that program as well as the pending bank at the seek.
            chase.clearProgramBanks();
            for (auto entry = firstClip; entry != orderedClips.end() && (*entry)->track == track.id; ++entry)
            {
                const auto& clip = **entry;
                if (clip.takeLane != lane) continue;
                const auto& pattern = *clip.pattern;
                for (size_t i = 0; i < pattern.controls.size(); ++i)
                {
                    auto control = pattern.controls[i];
                    if (!control.isBankSelect()) continue;
                    const auto& program = programs[control.status & 0xf];
                    if (program.clip < 0 || program.beat < clip.beat) continue;
                    const auto boundary = std::min(program.beat, clip.end());
                    const auto repeat = std::floor((boundary - clip.beat) / pattern.beats);
                    auto at = clip.beat + repeat * pattern.beats + control.beat;
                    const bool beforeAtSameBeat = entry - firstClip < program.clip || (entry - firstClip == program.clip && i < program.control);
                    if (at > boundary || (at == boundary && (at == clip.end() || !beforeAtSameBeat)))
                    {
                        if (repeat <= 0) continue;
                        at = clip.beat + (repeat - 1) * pattern.beats + control.beat;
                    }
                    control.beat = at;
                    chase.rememberProgramBank(control);
                }
            }
        }
    }
    for (auto entry = firstClip; entry != orderedClips.end() && (*entry)->track == track.id; ++entry)
    {
        const auto& clip = **entry;
        if (clip.takeLane != lane || clip.end() < first || clip.beat >= last) continue;
        const auto& pattern = *clip.pattern;
        const auto firstRepeat = std::max(0, static_cast<int>(std::floor((first - clip.beat) / pattern.beats)) - 1);
        for (auto repeat = firstRepeat;; ++repeat)
        {
            const auto beat = clip.beat + repeat * pattern.beats;
            if (beat >= clip.end() || beat >= last)
                break;
            const auto end = std::min(clip.end(), beat + pattern.beats);
            if (end < first)
                continue;
            const auto scheduleControls = [&](bool afterNoteOffs) {
                double releaseBeat = -1;
                double checkedBeat = -1;
                bool hasDeferred = false;
                for (auto entry = pattern.controls.begin(); entry != pattern.controls.end(); ++entry)
                {
                    const auto& control = *entry;
                    const auto at = beat + control.beat;
                    if (at > end || (at == end && !control.isSustainRelease()))
                        continue;
                    const auto frame = frameAt(at);
                    if (frame < start || frame >= start + count)
                        continue;
                    const auto deferred = control.beat == releaseBeat;
                    hasDeferred |= deferred;
                    if (control.isSustainRelease() && control.beat != checkedBeat)
                    {
                        checkedBeat = control.beat;
                        for (auto next = std::next(entry); next != pattern.controls.end() && next->beat == control.beat; ++next)
                            if ((next->status & 0xf0) == 0xb0 && next->first == 64 && next->second >= 64)
                            {
                                releaseBeat = control.beat;
                                break;
                            }
                    }
                    if (deferred != afterNoteOffs)
                        continue;
                    enqueue(events, control.message(), frame);
                }
                return hasDeferred;
            };
            // At a joined boundary, release the pedal and ending notes before the incoming controls.
            const auto deferredControls = scheduleControls(false);
            std::array<std::optional<double>, 16> chasedPedal;
            if (catchHeld && beat < first)
            {
                std::array<std::pair<double, size_t>, 16> lastRelease;
                lastRelease.fill({-1, 0});
                for (size_t i = 0; i < pattern.controls.size(); ++i)
                {
                    const auto& control = pattern.controls[i];
                    const auto at = beat + control.beat;
                    if (at >= first) continue;
                    const auto channel = static_cast<size_t>(control.status & 0x0f);
                    if (control.isSustainRelease() ||
                        ((control.status & 0xf0) == 0xb0 && (control.first == 120 || control.first == 121)))
                        lastRelease[channel] = std::max(lastRelease[channel], std::pair{at, i});
                }
                for (size_t i = 0; i < pattern.controls.size(); ++i)
                {
                    const auto& control = pattern.controls[i];
                    const auto at = beat + control.beat;
                    if (at >= first || (control.status & 0xf0) != 0xb0 || control.first != 64 || control.second < 64)
                        continue;
                    const auto channel = static_cast<size_t>(control.status & 0x0f);
                    auto& down = chasedPedal[channel];
                    if (std::pair{at, i} > lastRelease[channel] && (!down || at < *down))
                        down = at;
                }
            }
            const auto endFrame = frameAt(end);
            if (endFrame >= start && endFrame < start + count && !pattern.controls.empty())
            {
                const auto sustained = pattern.sustainedChannelsAt(end - beat);
                for (size_t channel = 0; channel < sustained.size(); ++channel)
                    if (sustained.test(channel))
                        enqueue(events, juce::MidiMessage::controllerEvent(static_cast<int>(channel) + 1, 64, 0), endFrame);
            }
            for (const auto& note : pattern.notes)
            {
                if (!playsMidiNote(note, static_cast<uint32_t>(clip.chanceRepeatOffset) + repeat)) continue;
                const auto sourceOn = beat + note.beat;
                if (sourceOn >= end || sourceOn >= last) continue;
                const auto sourceOff = std::min(end, sourceOn + note.length);
                if (sourceOff < earliest && !chasedPedal[static_cast<size_t>(note.channel - 1)]) continue;
                studio::visitMidiNotes(track, clip, timing, note, sourceOn, sourceOff, end, [&](const auto& placed) {
                    const auto& [voice, on, off] = placed;
                    if (off <= on || !juce::isPositiveAndBelow(voice.key, 128)) return;
                    const auto sourceFrame = frameAt(on);
                    const auto channel = static_cast<size_t>(voice.channel - 1);
                    // An earlier note killed by All Sound Off must stay silent on chase.
                    // Controls at the same sample are delivered before actual note-ons.
                    if (catchHeld && sourceFrame < lastSoundOff[channel]) return;
                    const auto offFrame = frameAt(off);
                    const auto& down = chasedPedal[channel];
                    if (down && on < first && offFrame <= start && off >= *down && first < end)
                    {
                        // Restore the sustained voice while keeping its key released.
                        enqueue(noteOns, juce::MidiMessage::noteOn(voice.channel, voice.key, static_cast<juce::uint8>(voice.velocity)), start);
                        enqueue(noteOns, juce::MidiMessage::noteOff(voice.channel, voice.key), start);
                        return;
                    }
                    const auto onFrame = catchHeld && on < first && first < off ? start : sourceFrame;
                    if (onFrame < offFrame && offFrame >= start && onFrame < start + count)
                    {
                        enqueue(noteOns, juce::MidiMessage::noteOn(voice.channel, voice.key, static_cast<juce::uint8>(voice.velocity)), onFrame);
                        enqueue(events, juce::MidiMessage::noteOff(voice.channel, voice.key), offFrame);
                    }
                });
            }
            if (deferredControls)
                scheduleControls(true);
        }
    }
    // JUCE inserts events after existing events at the same sample. End old notes before retriggering them.
    events.addEvents(noteOns, 0, count, 0);
    if (catchHeld && restoreControls)
        chase.prependTo(events);
}
}

#if defined(UDAW_ENABLE_TESTS)
bool testMidiControllerChase()
{
    Arrangement project;
    const auto& track = project.tracks.emplace_back();
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 8;
    for (int i = 0; i < 30000; ++i)
        pattern->controls.push_back({i / 10000.0, 0xb0, 1, i % 128});
    pattern->controls.insert(pattern->controls.end(),
        {{3.1, 0xb0, 121, 0}, {3.2, 0xb0, 64, 127}, {3.3, 0xb0, 1, 42}, {3.4, 0xe0, 0, 81}});
    const std::array parameterChanges {MidiControl{3.5, 0xb0, 101, 0}, MidiControl{3.51, 0xb0, 100, 0},
        MidiControl{3.52, 0xb0, 6, 12}, MidiControl{3.53, 0xb0, 101, 0}, MidiControl{3.54, 0xb0, 100, 1},
        MidiControl{3.55, 0xb0, 6, 65}, MidiControl{3.551, 0xb0, 38, 12}, MidiControl{3.552, 0xb0, 96, 0},
        MidiControl{3.553, 0xb0, 97, 0}, MidiControl{3.56, 0xb0, 99, 7}, MidiControl{3.57, 0xb0, 98, 8},
        MidiControl{3.58, 0xb0, 96, 0}, MidiControl{3.59, 0xb0, 97, 0}};
    pattern->controls.insert(pattern->controls.end(), parameterChanges.rbegin(), parameterChanges.rend());
    pattern->notes.push_back({3.25, 0.5, 60, 100, 1});
    const MidiClip clip {juce::Uuid{}, track.id, "Controller chase", 0, pattern->beats, pattern};
    const std::array clips {&clip};
    juce::MidiBuffer events, noteOns;
    MidiControllerChase chase;
    scheduleMidi(project, track, events, noteOns, chase, clips, 96000, 512, 48000, true, 0);
    juce::MidiBuffer expected;
    for (const auto control : {MidiControl{0, 0xb0, 121, 0}, MidiControl{0, 0xb0, 64, 127},
                               MidiControl{0, 0xb0, 1, 42}, MidiControl{0, 0xe0, 0, 81}})
        expected.addEvent(juce::MidiMessage(control.status, control.first, control.second), 0);
    for (const auto& control : std::span(parameterChanges).first(parameterChanges.size() - 2))
        expected.addEvent(juce::MidiMessage(control.status, control.first, control.second), 0);
    expected.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
    expected.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    if (events.data != expected.data) return false;

    // Seek into the second repetition. The previous clip was cut short and only
    // its channel 10 program should survive. CC 121 must not reset the program.
    auto history = std::make_shared<MidiPattern>();
    history->beats = 2;
    history->controls = {{0.125, 0xb9, 0, 17}, {0.25, 0xc9, 127}, {0.25, 0xb9, 0, 31}, {0.5, 0xb9, 64, 127}, {1.5, 0xc9, 89}, {1.75, 0xc0, 64}};
    const MidiClip previous {juce::Uuid{}, track.id, "Previous programs", 0, 3.25, history};
    auto loop = std::make_shared<MidiPattern>();
    loop->beats = 0.5;
    loop->controls = {{0.0625, 0xb0, 121, 0}, {0.125, 0xe0, 0, 81}, {0.25, 0xc0, 120}, {0.375, 0xc0, 0}};
    loop->notes = {{0.25, 0.125, 62, 93, 1}};
    const MidiClip current {juce::Uuid{}, track.id, "Repeat programs", 3.25, 2, loop};
    const std::array programClips {&previous, &current};
    expected.clear();
    expected.addEvent(juce::MidiMessage::controllerEvent(10, 0, 17), 0);
    expected.addEvent(juce::MidiMessage::programChange(10, 127), 0);
    expected.addEvent(juce::MidiMessage::controllerEvent(10, 0, 31), 0);
    expected.addEvent(juce::MidiMessage::programChange(1, 0), 0);
    expected.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    expected.addEvent(juce::MidiMessage::pitchWheel(1, 81 * 128), 0);
    expected.addEvent(juce::MidiMessage::programChange(1, 120), 0);
    expected.addEvent(juce::MidiMessage::noteOn(1, 62, static_cast<juce::uint8>(93)), 0);
    for (int frame = 95999; frame <= 96001; ++frame)
    {
        events.clear();
        scheduleMidi(project, track, events, noteOns, chase, programClips, frame, 1, 48000, frame == 96000, 0);
        if (frame == 96000 ? events.data != expected.data : !events.isEmpty()) return false;
    }

    // A completed overlapping clip can have silenced older sounding notes.
    // A note beginning on the panic sample starts after the controller.
    auto notes = std::make_shared<MidiPattern>();
    notes->beats = 4;
    notes->notes = {{0, 2, 60, 100, 1}, {0, 2, 62, 100, 2}, {0.625, 1, 64, 100, 1}};
    auto panic = std::make_shared<MidiPattern>();
    panic->beats = .25;
    panic->controls = {{.125, 0xb0, 120, 0}};
    const MidiClip heldNotes {juce::Uuid{}, track.id, "Held notes", 0, 4, notes};
    const MidiClip panicClip {juce::Uuid{}, track.id, "Channel silence", .5, .25, panic};
    const std::array panicClips {&heldNotes, &panicClip};
    for (const auto frame : {15000, 19200})
        for (const bool restore : {false, true})
        {
            events.clear();
            expected.clear();
            scheduleMidi(project, track, events, noteOns, chase, panicClips, frame, 1, 48000, true, 0, restore);
            if (frame == 15000) expected.addEvent(juce::MidiMessage::allSoundOff(1), 0);
            expected.addEvent(juce::MidiMessage::noteOn(2, 62, static_cast<juce::uint8>(100)), 0);
            expected.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)), 0);
            if (events.data != expected.data) return false;
        }

    chase.clear();
    chase.add({0, 0xb0, 101, 0});
    chase.add({0, 0xb0, 100, 4});
    for (size_t i = 2; i < MidiPattern::maxEvents; ++i)
        chase.add({2, 0xb0, 6, 12});
    // Out-of-order clips can write to the same channel or to their own channels.
    chase.add({1, 0xb1, 101, 0});
    chase.add({1, 0xb1, 100, 2});
    chase.add({1, 0xb1, 6, 42});
    const std::array latestWrites {MidiControl{3, 0xb0, 99, 7}, MidiControl{3, 0xb0, 98, 8}, MidiControl{3, 0xb0, 6, 65}};
    for (auto control : latestWrites) chase.add(control);
    const auto overflow = chase.collect();
    const std::array prefix {MidiControl{0, 0xb0, 101, 0}, MidiControl{0, 0xb0, 100, 4},
        MidiControl{1, 0xb1, 101, 0}, MidiControl{1, 0xb1, 100, 2}, MidiControl{1, 0xb1, 6, 42}};
    return overflow.size() == 2048 + prefix.size() &&
        std::ranges::equal(overflow.first(prefix.size()), prefix) &&
        std::ranges::equal(overflow.last(latestWrites.size()), latestWrites);
}
#endif


namespace
{
juce::String mediaError(const AudioSource* source)
{
    if (source == nullptr) return {};
    return source->name.isEmpty() ? juce::String("Could not read all recorded audio during rendering.")
                                  : "Could not read all recorded audio during rendering: " + source->name;
}
}

juce::String Mixer::renderClip(const Clip& clip, float* left, float* right, int frames, int64_t start, double rate, TempoMap timing)
{
    const AudioSource* unreadable = nullptr;
    mixClip(clip, left, right, frames, start, rate, timing, nullptr, false, &unreadable);
    return mediaError(unreadable);
}

void Mixer::checkOfflinePlugin(const PluginSlot& slot)
{
    if (!realtimeDisk && failedPlugin.isEmpty() && (slot.live->quarantined() || slot.live->hasInvalidAudio()))
        failedPlugin = slot.name.isNotEmpty() ? slot.name : studio::tr("Unnamed plug-in");
}

juce::String Mixer::mediaReadError() const
{
    if (failedPlugin.isNotEmpty()) return studio::trf("Could not render audio from {0}.", {failedPlugin});
    return mediaError(unreadableMedia);
}

Mixer::Mixer(double sampleRate, size_t trackCount, bool limit)
    : rate(sampleRate), limitOutput(limit), toneCoefficient(static_cast<float>(1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * 1100 / rate))),
      attack(static_cast<float>(std::exp(-1.0 / (0.008 * rate)))),
      release(static_cast<float>(std::exp(-1.0 / (0.120 * rate)))), clipMix(trackCount), masterStrip(rate)
{
    prepareReverb(sharedReverb, rate);
    // Reserve the full controller chase, ordinary events and the host's sample-zero prefix.
    scheduledMidiEvents.ensureSize(chasedControllers.maxBufferBytes() + PluginRuntime::deferredControlBufferBytes() + 32768 + 8192 + liveCapacity * 9);
    scheduledNoteOns.ensureSize(8192);
    scheduledMidiClips.reserve(4096);
    pendingMidiScratch.ensureSize(16);
    for (auto& line : delayLine)
        line.resize(static_cast<size_t>(std::ceil(2 * rate)) + 1);
    for (size_t i = 0; i < trackCount; ++i)
        strips.push_back(std::make_unique<Channel>(rate));
}

Mixer::NativeEffects::NativeEffects(double rate)
{
    prepareReverb(reverb, rate);
}

void Mixer::NativeEffects::reset()
{
    low[0] = low[1] = 0;
    dynamics = {};
    dynamicsOrder = DynamicsSettings::defaultOrder;
    quick = true;
    usedReverb = false;
    reverb.reset();
}

Mixer::Channel::Channel(double rate) : mixerEffects(rate), preEffects(rate), postEffects(rate), guitar(rate)
{
    pendingMidi.reserve(liveCapacity);
}

std::array<float, 2> Mixer::CompensationDelay::Sample::at(BusSend::Point point) const
{
    if (point == BusSend::Point::preFader) return {left, right};
    if (point == BusSend::Point::postFader) return {left * gain, right * gain};
    return {left * gain * (1.0f - std::max(0.0f, pan)), right * gain * (1.0f + std::min(0.0f, pan))};
}

Mixer::CompensationDelay::CompensationDelay() : samples(compensationCapacity + blockSize) {}

void Mixer::CompensationDelay::push(Sample sample)
{
    samples[static_cast<size_t>(cursor)] = sample;
    const auto size = static_cast<int>(samples.size());
    if (++cursor == size) cursor = 0;
    ready = std::min(ready + 1, size);
}

std::array<float, 2> Mixer::CompensationDelay::tap(int delay, BusSend::Point point) const
{
    if (delay < 0 || delay >= ready) return {};
    const auto size = static_cast<int>(samples.size());
    const auto index = static_cast<size_t>((cursor - delay - 1 + size) % size);
    return samples[index].at(point);
}

Mixer::KeyDelay::KeyDelay() : samples(compensationCapacity + blockSize) {}

void Mixer::KeyDelay::push(float left, float right)
{
    const auto capacity = static_cast<int>(samples.size());
    samples[static_cast<size_t>(cursor)] = {left, right};
    if (++cursor == capacity) cursor = 0;
    ready = std::min(ready + 1, capacity);
}

float Mixer::KeyDelay::tap(int delay) const
{
    const auto values = read(delay);
    return std::max(std::abs(values[0]), std::abs(values[1]));
}

std::array<float, 2> Mixer::KeyDelay::read(int delay) const
{
    const auto capacity = static_cast<int>(samples.size());
    if (delay >= ready || delay < 0) return {};
    const auto index = static_cast<size_t>((cursor - delay - 1 + capacity) % capacity);
    return samples[index];
}

std::array<float, 2> Mixer::KeySignal::read(int delay) const
{
    if (raw) return raw->read(delay - arrival);
    if (processed) return processed->tap(delay - arrival, point);
    return {};
}

float Mixer::KeySignal::tap(int delay) const
{
    const auto sample = read(delay);
    return std::max(std::abs(sample[0]), std::abs(sample[1]));
}

void Mixer::Channel::reset(bool keepPendingMidi, bool keepLoudness)
{
    if (spectrum) spectrum->clear();
    if (analysis) analysis->clear(keepLoudness);
    mixerEffects.reset();
    preEffects.reset();
    postEffects.reset();
    peaks = {};
    usedGraphicEq = false;
    equalizer.reset();
    voices.reset();
    analog.reset();
    drums.reset();
    sampler.reset();
    guitar.reset();
    if (!keepPendingMidi)
    {
        pendingMidi.clear();
        liveMidi.clear();
        releasePendingInput = false;
    }
    nextMidiFrame = -1;
    idleSynthFrame = 0;
    synthArpRate = -1;
    compensation.reset();
    key.reset();
    program.reset();
    previousKey = juce::Uuid::null();
    previousKeyTap = studio::SidechainTap::preEffects;
}

void Mixer::reset(bool keepPendingMidi, bool keepLoudness)
{
    hostModulation->reset();
    for (const auto& strip : strips)
        strip->reset(keepPendingMidi, keepLoudness);
    masterStrip.reset(false, keepLoudness);
    sharedReverb.reset();
    usedSharedReverb = false;
    delayLength = delayPosition = delayFilled = 0;
    nextOutputFrame = -1;
    clearOutput();
}

void Mixer::resetMidi()
{
    for (size_t track = 0; track < strips.size(); ++track) resetTrackMidi(track);
}

void Mixer::resetTrackMidi(size_t track, bool preserveControls)
{
    auto& strip = *strips[track];
    strip.voices.reset();
    strip.analog.reset();
    strip.drums.reset();
    strip.sampler.reset();
    if (preserveControls)
        releaseLiveMidi(track);
    else
    {
        strip.pendingMidi.clear();
        strip.liveMidi.clear();
        strip.releasePendingInput = false;
    }
    strip.nextMidiFrame = -1;
    strip.idleSynthFrame = 0;
    strip.synthArpRate = -1;
}

void Mixer::enableTrackSpectrum(size_t track, bool enabled)
{
    auto& tap = strips[track]->spectrum;
    if (enabled && !tap) tap = std::make_unique<MasterSpectrum>();
    else if (!enabled) tap.reset();
}

MasterSpectrum::Snapshot Mixer::trackSpectrum(size_t track) const
{
    const auto& tap = strips[track]->spectrum;
    return tap ? tap->snapshot(rate) : MasterSpectrum::Snapshot{};
}

void Mixer::enableTrackAnalysis(int track, bool enabled)
{
    auto& tap = track < 0 ? masterStrip.analysis : strips[static_cast<size_t>(track)]->analysis;
    if (enabled && !tap) tap = std::make_unique<studio::TrackAnalysis>(rate);
    else if (!enabled) tap.reset();
}

void Mixer::readTrackAnalysis(int track, studio::TrackAnalysisSnapshot& snapshot)
{
    auto& tap = track < 0 ? masterStrip.analysis : strips[static_cast<size_t>(track)]->analysis;
    if (tap) tap->read(snapshot);
    else snapshot = {};
}

void Mixer::resetTrackAnalysis(int track)
{
    auto& tap = track < 0 ? masterStrip.analysis : strips[static_cast<size_t>(track)]->analysis;
    if (tap) tap->clear();
}

void Mixer::releaseLiveMidi(size_t track)
{
    auto& strip = *strips[track];
    strip.liveMidi.clear();
    std::erase_if(strip.pendingMidi, [](const PendingEvent& event) { return event.note(); });
    strip.releasePendingInput = true;
    strip.nextMidiFrame = -1;
}

std::optional<studio::LiveMidiEvent> Mixer::processLiveMidi(size_t track, const studio::MidiProcessorSettings& settings,
                                                         studio::MidiProcessorTime time, const juce::MidiMessage& message,
                                                         bool monitor)
{
    auto& strip = *strips[track];
    if (monitor && (message.isAllNotesOff() || message.isAllSoundOff()))
    {
        std::erase_if(strip.pendingMidi, [&](const PendingEvent& event) {
            return event.note() && (event.data[0] & 15) + 1 == message.getChannel();
        });
    }
    const auto result = strip.liveMidi.process(settings, time, message);
    if (monitor && result)
        enqueueMidi(static_cast<int>(track), result->message, juce::roundToInt(std::max(0.0, result->delay * rate - time.elapsedFrames)));
    return result;
}

bool Mixer::acceptsLiveMidi(size_t track, const juce::MidiMessage& message, size_t count)
{
    auto& pending = strips[track]->pendingMidi;
    const auto release = message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff() ||
        message.isControllerOfType(121) || (message.isControllerOfType(64) && message.getControllerValue() < 64);
    if (pending.size() + count <= MidiPattern::maxEvents) return true;
    midiOverload = true;
    if (!release) return false;
    if (pending.size() + count <= liveCapacity) return true;
    // Even the reserve is exhausted. A panic supersedes every pending note.
    pending.clear();
    releaseLiveMidi(track);
    return true;
}

void Mixer::enqueueMidi(int track, const juce::MidiMessage& message, int sampleOffset)
{
    const auto index = static_cast<size_t>(track);
    if (message.getRawDataSize() > 3 || !acceptsLiveMidi(index, message)) return;
    auto& pending = strips[index]->pendingMidi;
    PendingEvent event{sampleOffset, {}, static_cast<juce::uint8>(message.getRawDataSize())};
    std::copy_n(message.getRawData(), event.size, event.data.begin());
    if (pending.empty() || pending.back().frame <= sampleOffset)
        pending.push_back(event);
    else
        pending.insert(std::upper_bound(pending.begin(), pending.end(), sampleOffset,
            [](int frame, const PendingEvent& item) { return frame < item.frame; }), event);
}

void Mixer::moveTrack(int from, int to)
{
    std::rotate(strips.begin() + std::min(from, to), strips.begin() + (from < to ? from + 1 : from),
                strips.begin() + std::max(from, to) + 1);
    nextOutputFrame = -1;
}

void Mixer::removeTrack(int index)
{
    strips.erase(strips.begin() + index);
    nextOutputFrame = -1;
}

void Mixer::clearPeak() { clipped = false; }

void Mixer::clearOutput()
{
    outputPeaks = {};
}

void Mixer::idle(int frames)
{
    const auto decay = static_cast<float>(std::exp(-frames / (0.22 * rate)));
    for (auto& peak : outputPeaks)
        peak *= decay;
    for (const auto& strip : strips)
        for (auto& peak : strip->peaks)
            peak *= decay;
}

Meters Mixer::levels() const
{
    Meters result;
    result.tracks.resize(strips.size());
    copyLevels(result.tracks, result.master, result.clipped);
    return result;
}

void Mixer::copyLevels(std::span<TrackLevels> tracks, TrackLevels& master, bool& isClipped) const
{
    master.peaks = outputPeaks;
    isClipped = clipped;
    for (size_t i = 0; i < tracks.size(); ++i)
        tracks[i].peaks = strips[i]->peaks;
}

namespace
{
template<class Visitor>
void visitOutputSources(const Arrangement& state, const HardwareOutputLayout& layout, int channels, Visitor visit)
{
    for (const auto& mix : state.outputControl.mixes)
    {
        const auto output = layout.outputFor(mix.firstChannel, channels);
        if (output < 0 || mix.level <= 0.f) continue;
        for (const auto& source : mix.sources)
        {
            if (source.level <= 0.f) continue;
            auto index = GroupRouting::masterKeys;
            if (!source.track.isNull())
            {
                const auto track = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const Track& item) { return item.id == source.track; });
                if (track == state.tracks.end()) continue;
                index = static_cast<size_t>(track - state.tracks.begin());
            }
            visit(index, output, source, mix.level * source.level);
        }
    }
}

BusSend::Point busTap(OutputControl::Point point)
{
    if (point == OutputControl::Point::preFader) return BusSend::Point::preFader;
    if (point == OutputControl::Point::postFader) return BusSend::Point::postFader;
    return BusSend::Point::postPan;
}
}

int64_t Mixer::endFrame(const Arrangement& state, double sampleRate, int auditionTrack, int auditionLane,
                        int outputChannels, bool realtime, const HardwareOutputLayout* layout, bool extendContinuousScenes)
{
    const auto advanced = layout && layout->uses(state.outputControl);
    std::bitset<64> sources;
    if (advanced)
        visitOutputSources(state, *layout, outputChannels, [&](size_t index, int, const auto&, float) {
            if (index < sources.size()) sources.set(index);
        });
    const GroupRouting routing(state, outputChannels, advanced ? &sources : nullptr);
    if (extendContinuousScenes)
        for (size_t index = 0; index < state.tracks.size(); ++index)
        {
            const auto& track = state.tracks[index];
            if (track.isMidi && !track.frozen && routing.processes(index) &&
                (!state.master.mix.muted || routing.cue[index]) && track.instrument &&
                !track.instrument->bypassed && track.instrument->live && track.instrument->live->playsContinuousScene())
                return std::llround(Session::maxTime * sampleRate);
        }
    const auto returnLevel = sharedReturn(state.master.mix);
    const auto delayActive = !state.master.mix.muted && state.master.mix.effectsEnabled && state.master.mix.sharedDelayReturn > 0;
    const auto timing = state.timing();
    std::array<DelayTails, GroupRouting::masterKeys> delayTails;
    for (size_t i = 0; i < state.tracks.size(); ++i) delayTails[i] = delayTailsFor(state.tracks[i], realtime);
    const auto lastSampleAt = [&](double end) { return std::max(0.0, end - 0.5 / sampleRate); };
    const auto sharedEnd = [&](const Track& track, double end) {
        if (!track.mix.effectsEnabled)
            return end;
        const auto reverb = returnLevel > 0 && track.mix.sharedReverbSend > 0 ? reverbTail : 0.0;
        double delay = 0;
        if (delayActive && track.mix.sharedDelaySend > 0)
        {
            constexpr auto longestTail = delayTailBeats * 60.0 / 30.0;
            delay = delayTailBeats * 60 / timing.minimumBpm(lastSampleAt(end), end + longestTail);
        }
        return end + std::max(reverb, delay);
    };
    const auto channelEnd = [&](size_t index, double end) {
        const auto& track = state.tracks[index];
        return sharedEnd(track, end + effectsTail(track, timing, lastSampleAt(end), delayTails[index]));
    };
    const auto routedEnd = [&](size_t index, double end) {
        const auto destination = routing.destination[index];
        const auto& track = state.tracks[index];
        const auto sourceEnd = end + effectsTail(track, timing, lastSampleAt(end), delayTails[index]);
        auto result = end;
        if (routing.audible[index])
        {
            const auto dryEnd = sharedEnd(track, sourceEnd);
            result = destination < 0 || routing.directDry[index] ? dryEnd : channelEnd(static_cast<size_t>(destination), dryEnd);
        }
        for (const auto bus : routing.sendTargets[index])
            if (bus >= 0 && routing.audible[static_cast<size_t>(bus)])
                result = std::max(result, channelEnd(static_cast<size_t>(bus), sourceEnd));
        return result;
    };
    double end = 0, audibleEnd = 0, cueEnd = 0;
    const auto extend = [&](size_t index, double sourceEnd) {
        if (state.sidechainOnly.test(index)) return;
        if (routing.audible[index] || routing.hasSends[index])
            audibleEnd = std::max(audibleEnd, routedEnd(index, sourceEnd));
        if (routing.cue[index])
            cueEnd = std::max(cueEnd, sourceEnd + effectsTail(state.tracks[index], timing, lastSampleAt(sourceEnd), delayTails[index]));
    };
    for (const auto& clip : state.clips)
    {
        const auto clipEnd = state.selectedRender ? std::min(clip.end(), state.selectedRender->end) : clip.end();
        if (clip.start >= clipEnd) continue;
        const auto& track = state.tracks[static_cast<size_t>(clip.track)];
        const auto lane = track.frozen ? Clip::frozenLane : clip.track == auditionTrack ? auditionLane : 0;
        if (clip.lane != lane)
            continue;
        if (!clip.muted)
            extend(static_cast<size_t>(clip.track), clipEnd);
        if (!state.sidechainOnly.test(static_cast<size_t>(clip.track)))
            end = std::max(end, clipEnd);
    }
    std::array<std::optional<double>, 64> padTails;
    for (const auto& clip : state.midiClips)
    {
        const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& value) { return value.id == clip.track; });
        if (track == state.tracks.end())
            continue;
        const auto index = static_cast<size_t>(track - state.tracks.begin());
        if (clip.takeLane != (static_cast<int>(index) == auditionTrack ? auditionLane : 0)) continue;
        const auto clipEnd = timing.midiTimeAtQuarter(clip.end());
        if (!state.sidechainOnly.test(index)) end = std::max(end, clipEnd);
        if (routing.processes(index) && !clip.muted && !clip.pattern->notes.empty())
        {
            const auto tail = track->instrument && track->instrument->live ? std::max(0.12, track->instrument->live->tailSeconds())
                            : track->synth ? std::clamp(track->synth->release *
                                (track->patchMacros ? 0.35f + 1.3f * track->patchMacros->values[2] : 1.0f), 3.0f, 2000.0f)
                                / 1000.0 + 0.08
                            : track->drumKit ? DrumKit::tailSeconds
                            : track->sampleInstrument && track->sampleInstrument->keyboard
                                ? std::max(0.12, track->sampleInstrument->keyboard->envelope.releaseMs * 0.001)
                            : track->sampleInstrument && track->sampleInstrument->slices > 0
                                ? (track->sampleInstrument->out - track->sampleInstrument->in) / track->sampleInstrument->slices
                                : 0.12;
            if (track->sampleInstrument && track->sampleInstrument->padBank)
            {
                auto& padTail = padTails[index];
                if (!padTail) padTail = track->sampleInstrument->padBank->longestVoiceSeconds();
                extend(index, clipEnd + *padTail);
            }
            else
                extend(index, clipEnd + tail);
        }
    }
    const auto masterTail = !state.master.mix.muted && audibleEnd > 0 ?
        effectsTail(state.master, timing, lastSampleAt(audibleEnd), delayTailsFor(state.master, realtime)) : 0.0;
    end = std::max({end, audibleEnd + masterTail, cueEnd});
    return std::llround(end * sampleRate);
}

void Mixer::silence(float* const* outputs, int channels, int count)
{
    for (int channel = 0; channel < channels; ++channel)
        if (auto* output = outputs[channel])
            juce::FloatVectorOperations::clear(output, count);
}

int Mixer::keyArrival(const Arrangement& state, const LatencyPlan& plan, studio::SidechainRoute route)
{
    if (route.track < 0) return 0;
    const auto index = static_cast<size_t>(route.track);
    if (route.tap != studio::SidechainTap::preEffects) return plan.input[index] + plan.channel[index];
    return state.tracks[index].isGroup ? plan.input[index] : 0;
}

Mixer::KeySignal Mixer::keySignal(const Arrangement& state, const LatencyPlan& plan, studio::SidechainRoute route) const
{
    if (route.track < 0) return {};
    const auto row = static_cast<size_t>(route.track);
    const auto& strip = selectedKeyBuses[row] ? *selectedKeyBuses[row] : *strips[row];
    const auto early = route.tap == studio::SidechainTap::preEffects;
    const auto point = route.tap == studio::SidechainTap::postFader ? BusSend::Point::postFader : BusSend::Point::preFader;
    return {early ? &strip.key : nullptr, early ? nullptr : &strip.compensation, point, keyArrival(state, plan, route)};
}

Mixer::LatencyPlan Mixer::latencyPlan(const Arrangement& state, const GroupRouting& routing, bool align,
                                     const LowLatencyRouting& low, const studio::HardwareInsertBlock* hardware)
{
    const auto ignore = [](const PluginSlot&, int) {};
    LatencyPlan plan;
    std::bitset<64> paths;
    for (size_t i = 0; i < state.tracks.size(); ++i) plan.processedKeys.set(i, routing.processedKey[i]);
    if (low.budgetSamples >= 0 && !state.master.mix.muted)
        for (size_t index = 0; index < state.tracks.size(); ++index)
            if (low.monitored.test(index) && routing.processes(index))
            {
                paths.set(index);
                if (const auto group = routing.destination[index]; group >= 0) paths.set(static_cast<size_t>(group));
                for (const auto bus : routing.sendTargets[index])
                    if (bus >= 0) paths.set(static_cast<size_t>(bus));
            }
    const auto lowActive = paths.any();
    if (lowActive && align)
        for (size_t index = 0; index < state.tracks.size(); ++index)
            if (routing.processes(index)) paths.set(index);
    constexpr int unbounded = std::numeric_limits<int>::max();
    plan.skippedMaster = routing.unavailableKeys[GroupRouting::masterKeys];
    for (size_t i = 0; i < state.tracks.size(); ++i) plan.skipped[i] = routing.unavailableKeys[i];
    plan.master = visitInserts(state.master, ignore, plan.skippedMaster, lowActive ? low.budgetSamples : unbounded, &plan.skippedMaster);
    const auto channelBudget = low.budgetSamples - plan.master;
    for (size_t index = 0; index < state.tracks.size(); ++index)
        if (state.tracks[index].isGroup)
            plan.channel[index] = visitInserts(state.tracks[index], ignore, plan.skipped[index], paths.test(index) ? channelBudget : unbounded,
                                               &plan.skipped[index]);
    for (size_t index = 0; index < state.tracks.size(); ++index)
    {
        if (state.tracks[index].isGroup) continue;
        const auto group = routing.destination[index];
        auto busLatency = group < 0 ? 0 : plan.channel[static_cast<size_t>(group)];
        for (const auto bus : routing.sendTargets[index])
            if (bus >= 0) busLatency = std::max(busLatency, plan.channel[static_cast<size_t>(bus)]);
        const auto remaining = channelBudget - busLatency;
        plan.channel[index] = visitInserts(state.tracks[index], ignore, plan.skipped[index], paths.test(index) ? remaining : unbounded,
                                           &plan.skipped[index]);

    }
    if (hardware && juce::isPositiveAndBelow(hardware->row, static_cast<int>(state.tracks.size())) &&
        state.tracks[static_cast<size_t>(hardware->row)].id == hardware->track)
        plan.channel[static_cast<size_t>(hardware->row)] += hardware->roundTrip;
    const auto dependentKey = [&] {
        for (size_t i = 0; i < state.tracks.size(); ++i)
            if (routing.processedKey[i] || (routing.suppliesKey[i] && state.tracks[i].isGroup)) return true;
        return false;
    }();
    if (!align && !dependentKey)
        return plan;
    for (size_t row = 0; row < state.tracks.size(); ++row)
    {
        const auto index = routing.order[row];
        const auto& track = state.tracks[index];
        auto& arrival = plan.input[index];
        const auto fit = [&](studio::SidechainRoute route, int previous) {
            if (route.track >= 0) arrival = std::max(arrival, keyArrival(state, plan, route) - previous);
        };
        fit(routing.keySource[index], track.hasStagedAutomation() ? plan.channel[index] : instrumentLatency(track));
        visitInserts(track, [&](const PluginSlot& slot, int previous) {
            fit(routing.pluginKeys[index][static_cast<size_t>(&slot - track.plugins.data())], previous);
        }, plan.skipped[index]);
        arrival = std::min(arrival, compensationCapacity - 1 - plan.master - plan.channel[index]);
        const auto output = arrival + plan.channel[index];
        if (const auto bus = routing.destination[index]; bus >= 0 && routing.dryFeed[index])
            plan.input[static_cast<size_t>(bus)] = std::max(plan.input[static_cast<size_t>(bus)], output);
        for (const auto bus : routing.sendTargets[index])
            if (bus >= 0) plan.input[static_cast<size_t>(bus)] = std::max(plan.input[static_cast<size_t>(bus)], output);
        if (const auto bus = routing.keyDestination[index]; bus >= 0)
            plan.input[static_cast<size_t>(bus)] = std::max(plan.input[static_cast<size_t>(bus)], output);
        for (const auto bus : routing.keySendTargets[index])
            if (bus >= 0) plan.input[static_cast<size_t>(bus)] = std::max(plan.input[static_cast<size_t>(bus)], output);
    }
    for (size_t index = 0; index < state.tracks.size(); ++index)
        if ((routing.destination[index] < 0 || routing.directDry[index]) &&
            !state.sidechainOnly.test(index) && (!lowActive || routing.audible[index]))
            plan.mix = std::max(plan.mix, plan.channel[index] + plan.input[index]);
        else if (routing.cue[index])
            plan.mix = std::max(plan.mix, plan.channel[index] + plan.input[index]);
    visitInserts(state.master, [&](const PluginSlot& slot, int previous) {
        const auto route = routing.pluginKeys[GroupRouting::masterKeys][static_cast<size_t>(&slot - state.master.plugins.data())];
        if (route.track >= 0) plan.mix = std::max(plan.mix, keyArrival(state, plan, route) - previous);
    }, plan.skippedMaster);
    for (size_t index = 0; index < state.tracks.size(); ++index)
    {
        const auto group = routing.destination[index];
        const auto output = plan.channel[index] + plan.input[index];
        if (routing.cue[index]) plan.cueDelay[index] = std::max(0, plan.mix + plan.master - output);
        plan.sendDelay[index] = std::max(0, plan.mix - output);
        plan.dryDelay[index] = group < 0 ? plan.sendDelay[index] : std::max(0, plan.input[static_cast<size_t>(group)] - output);
        if (const auto bus = routing.keyDestination[index]; bus >= 0)
            plan.keyDryDelay[index] = std::max(0, plan.input[static_cast<size_t>(bus)] - output);
        for (size_t slot = 0; slot < BusSend::maxSlots; ++slot)
        {
            if (const auto bus = routing.sendTargets[index][slot]; bus >= 0)
                plan.auxiliaryDelay[index][slot] = std::max(0, plan.input[static_cast<size_t>(bus)] - output);
            if (const auto bus = routing.keySendTargets[index][slot]; bus >= 0)
                plan.keyAuxiliaryDelay[index][slot] = std::max(0, plan.input[static_cast<size_t>(bus)] - output);
        }
    }
    return plan;
}

bool Mixer::prefetchRecordings(const Arrangement& state, int channels, int64_t firstFrame, int count,
                              int selectedTrack, int selectedLane) const
{
    const auto usesDisk = [](const Clip& clip) { return !clip.muted && clip.source && clip.source->disk; };
    if (std::none_of(state.clips.begin(), state.clips.end(), usesDisk)) return true;
    const auto advanced = hardwareOutputs.uses(state.outputControl);
    std::bitset<64> sources;
    if (advanced)
        visitOutputSources(state, hardwareOutputs, channels, [&](size_t index, int, const auto&, float) {
            if (index < sources.size()) sources.set(index);
        });
    const GroupRouting routing(state, channels, advanced ? &sources : nullptr);
    const auto latency = latencyPlan(state, routing, true, lowLatency);
    const auto limit = firstFrame + latency.mix + latency.master + count;
    const auto timing = state.timing();
    bool ready = true;
    for (const auto& clip : state.clips)
    {
        const auto track = static_cast<size_t>(clip.track);
        if (track >= state.tracks.size() || !usesDisk(clip)) continue;
        const auto& channel = state.tracks[track];
        const auto lane = channel.frozen ? Clip::frozenLane : clip.track == selectedTrack ? selectedLane : 0;
        const auto audible = clip.lane == lane && routing.processes(track) && !channel.isMidi && !channel.isGroup;
        const auto key = clip.lane == 0 && routing.suppliesKey[track];
        if (!audible && !key) continue;

        ready &= prefetchClip(clip, firstFrame, limit, rate, timing);
    }
    return ready;
}

bool Mixer::prefetchClip(const Clip& clip, int64_t firstFrame, int64_t limit, double rate, TempoMap timing)
{
    if (clip.muted || !clip.source || !clip.source->disk) return true;
    const auto start = std::llround(clip.start * rate);
    const auto begin = std::max<int64_t>(start, firstFrame);
    const auto end = std::min<int64_t>(std::llround(clip.end() * rate), limit);
    if (begin >= end) return true;
    const auto& source = *clip.source;
    const auto last = source.frameCount() - 1;
    if (last < 0) return true;
    const auto sourceIndex = [&](double seconds) {
        return static_cast<int>(std::clamp(seconds * source.rate, 0.0, static_cast<double>(last)));
    };
    const auto firstOffset = clip.sourceOffset((begin - start) / rate, timing);
    const auto lastOffset = clip.sourceOffset((end - start - 1) / rate, timing);
    const auto& disk = *source.disk;
    if (!clip.loop)
        return disk.prepareRange(sourceIndex(firstOffset), sourceIndex(lastOffset + 1.0 / source.rate));
    bool ready = true;
    const auto& loop = *clip.loop;
    const auto first = loop.samplePoint(firstOffset, source.rate, last);
    const auto final = loop.samplePoint(lastOffset, source.rate, last);
    if (lastOffset - firstOffset >= loop.length())
    {
        ready &= disk.prepareRange(first.lower, sourceIndex(loop.end));
        ready &= disk.prepareRange(sourceIndex(loop.begin), first.lower);
    }
    else if (std::floor(firstOffset / loop.length()) != std::floor(lastOffset / loop.length()))
    {
        ready &= disk.prepareRange(first.lower, sourceIndex(loop.end));
        ready &= disk.prepareRange(sourceIndex(loop.begin), std::max(final.lower, final.upper));
    }
    else
        ready &= disk.prepareRange(first.lower, std::max(final.lower, final.upper));
    if (final.upper < final.lower) ready &= disk.prepareRange(final.upper, final.upper);
    return ready;
}

std::pair<int, int> Mixer::monitorLatency(const Arrangement& state, int track, bool timeline, const LowLatencyRouting& low)
{
    const GroupRouting routing(state);
    const auto plan = latencyPlan(state, routing, timeline, low);
    const auto group = routing.destination[static_cast<size_t>(track)];
    const auto trackLatency = plan.channel[static_cast<size_t>(track)];
    auto busLatency = group < 0 ? 0 : plan.channel[static_cast<size_t>(group)];
    for (const auto bus : routing.sendTargets[static_cast<size_t>(track)])
        if (bus >= 0) busLatency = std::max(busLatency, plan.channel[static_cast<size_t>(bus)]);
    const auto inserts = plan.master + trackLatency + busLatency;
    return {inserts, std::max(0, plan.master + plan.mix - inserts)};
}

Mixer::MonitorBypass Mixer::monitorBypass(const Arrangement& state, bool align, const LowLatencyRouting& low)
{
    if (low.budgetSamples < 0 || !low.monitored.any()) return {};
    const GroupRouting routing(state);
    auto plan = latencyPlan(state, routing, align, low);
    for (size_t i = 0; i < state.tracks.size(); ++i) plan.skipped[i] &= ~routing.unavailableKeys[i];
    plan.skippedMaster &= ~routing.unavailableKeys[GroupRouting::masterKeys];
    return {plan.skipped, plan.skippedMaster};
}

juce::StringArray Mixer::bypassedMonitorInserts(const Arrangement& state, bool align, const LowLatencyRouting& low)
{
    const auto bypass = monitorBypass(state, align, low);
    juce::StringArray names;
    const auto add = [&](const Track& track, uint16_t mask) {
        for (size_t i = 0; i < track.plugins.size(); ++i)
            if ((mask & (1u << i)) != 0) names.add(track.name + " / " + track.plugins[i].name);
    };
    add(state.master, bypass.master);
    for (size_t index = 0; index < state.tracks.size(); ++index) add(state.tracks[index], bypass.tracks[index]);
    return names;
}

int Mixer::renderedInputLatency(const Arrangement& state, int track) const
{
    const auto group = GroupRouting(state).destination[static_cast<size_t>(track)];
    return previousLatency.master + previousLatency.channel[static_cast<size_t>(track)] +
        (group < 0 ? 0 : previousLatency.channel[static_cast<size_t>(group)]);
}

void Mixer::setHardwareOutputs(const HardwareOutputLayout& layout)
{
    hardwareOutputs = layout;
    if (layout.device.isNotEmpty() && !outputTaps)
        outputTaps = std::make_unique<std::array<OutputTaps, 65>>();
}

void Mixer::prepareOutputTaps(const Arrangement& state, int channels)
{
    for (auto& taps : *outputTaps) taps.size = 0;
    visitOutputSources(state, hardwareOutputs, channels, [&](size_t index, int output, const auto& source, float gain) {
        auto& taps = (*outputTaps)[index];
        taps.values[taps.size++] = {output, source.point, gain * (1.f - std::max(0.f, source.pan)),
                                   gain * (1.f + std::min(0.f, source.pan))};
    });
}

void Mixer::mixOutputTaps(const OutputTaps& taps, float* const* outputs, int frame,
                          const CompensationDelay::Sample& signal, const std::array<float, 2>& beforeEffects) const
{
    for (size_t i = 0; i < taps.size; ++i)
    {
        const auto& tap = taps.values[i];
        const auto sample = tap.point == OutputControl::Point::preMasterEffects ? beforeEffects : signal.at(busTap(tap.point));
        if (auto* left = outputs[tap.firstChannel]) left[frame] += sample[0] * tap.leftGain;
        if (auto* right = outputs[tap.firstChannel + 1]) right[frame] += sample[1] * tap.rightGain;
    }
}

void Mixer::render(const Arrangement& state, float* const* outputs, int channels, int count, int64_t start, bool timeline,
                   MixerInput* input, int inputOffset, MixerTimelineInput* timelineInput, bool liveTransport,
                   const std::bitset<64>& silentClips, bool standardStereo, const studio::LauncherMixSources* launcher,
                   studio::MixerInternalCapture* capture, juce::Range<int64_t> loop)
{
    juce::ScopedNoDenormals guard;
    unreadableMedia = nullptr;
    failedPlugin.clear();
    hostMacros->prepare(state);
    hostModulation->prepare(state, rate);
    if (keyModulation)
    {
        keyModulation->prepare(state, rate);
        if (timeline && nextOutputFrame != start) keyModulation->reset();
    }
    if (timeline && nextOutputFrame != start) hostModulation->reset();
    const auto wasAdvanced = std::exchange(advancedOutput, !standardStereo && hardwareOutputs.uses(state.outputControl));
    std::bitset<64> sources;
    if (advancedOutput)
    {
        prepareOutputTaps(state, channels);
        for (size_t i = 0; i < state.tracks.size(); ++i) sources.set(i, (*outputTaps)[i].size != 0);
    }
    const GroupRouting routing(state, channels, advancedOutput ? &sources : nullptr);
    // At rest there is no recorded timeline to align with the live inputs.
    const auto* hardware = timeline ? hardwareInsert : nullptr;
    const auto latency = latencyPlan(state, routing, timeline || !input || !input->audible, lowLatency, hardware);
    const auto offsetFrames = timeline && !hardware ? latency.master + latency.mix : 0;
    const auto timing = state.timing();
    loopFrames = loop;
    loopPoints.reset();
    if (!loopFrames.isEmpty())
        loopPoints = juce::AudioPlayHead::LoopPoints{timing.quarterAtTime(loopFrames.getStart() / rate),
                                                     timing.quarterAtTime(loopFrames.getEnd() / rate)};
    const auto hasAutomation = [](const Track& track) {
        const auto active = [](const PluginSlot& slot) { return !slot.bypassed && !slot.automation.empty(); };
        return !track.frozen && ((track.instrument && active(*track.instrument)) ||
            (track.mix.effectsEnabled && std::any_of(track.plugins.begin(), track.plugins.end(), active)));
    };
    const auto automate = timeline && (hasAutomation(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), hasAutomation));
    const auto blockAt = [&](int64_t rawFrame, int wanted) {
        wanted = hostModulation->limitBlock(rawFrame, wanted);
        if (!automate && timing.changes.empty()) return wanted;
        const auto limit = [&](int64_t logicalFrame, double value) {
            if (std::isfinite(value))
                wanted = static_cast<int>(std::clamp<int64_t>(std::llround(value * rate) - logicalFrame, 1, wanted));
        };
        const auto removeAt = [&](int64_t logicalFrame) {
            if (!timing.changes.empty()) limit(logicalFrame, timing.nextChange((logicalFrame + 0.5) / rate));
        };
        const auto splitAt = [&](const PluginSlot& slot, int64_t sample) {
            removeAt(sample);
            if (!automate) return;
            for (const auto& lane : slot.automation)
                if (lane.enabled)
                {
                    const auto next = std::upper_bound(lane.points.begin(), lane.points.end(), (sample + 0.5) / rate,
                        [](double time, const auto& point) { return time < point.time; });
                    if (next != lane.points.end()) limit(sample, next->time);
                }
        };
        removeAt(rawFrame);
        removeAt(rawFrame - latency.mix);
        visitInserts(state.master, [&](const PluginSlot& slot, int previous) { splitAt(slot, rawFrame - latency.mix - previous); }, latency.skippedMaster);
        for (size_t i = 0; i < state.tracks.size(); ++i)
        {
            const auto& track = state.tracks[i];
            const auto input = rawFrame - latency.input[i];
            const auto instrumentInput = input - instrumentLatency(track);
            if (track.instrument && !track.instrument->bypassed) splitAt(*track.instrument, instrumentInput);
            else removeAt(instrumentInput);
            visitInserts(track, [&](const PluginSlot& slot, int previous) { splitAt(slot, input - previous); }, latency.skipped[i]);
        }
        return wanted;
    };
    const auto changed = latency != previousLatency;
    if (changed)
    {
        const auto restore = [](const Track& track, uint16_t mask) {
            for (size_t i = 0; i < track.plugins.size(); ++i)
                if ((mask & (1u << i)) != 0 && track.plugins[i].live) track.plugins[i].live->requestReset();
        };
        restore(state.master, previousLatency.skippedMaster & ~latency.skippedMaster);
        for (size_t i = 0; i < state.tracks.size(); ++i)
            restore(state.tracks[i], previousLatency.skipped[i] & ~latency.skipped[i]);
    }
    if (wasAdvanced != advancedOutput || changed || (timeline && offsetFrames != 0 && nextOutputFrame != start))
    {
        masterStrip.key.reset();
        for (const auto& strip : strips)
        {
            strip->compensation.reset();
            strip->key.reset();
            strip->program.reset();
        }
        if (state.selectedRender)
            for (const auto& keyBus : selectedKeyBuses)
                if (keyBus)
                {
                    keyBus->compensation.reset();
                    keyBus->key.reset();
                }
        int warmed = 0;
        while (warmed < offsetFrames)
        {
            const auto size = blockAt(start + warmed, std::min(blockSize, offsetFrames - warmed));
            renderBlock(state, routing, latency, nullptr, 0, size, start + warmed, true, -1, nullptr, timelineInput, true, silentClips, launcher, nullptr);
            warmed += size;
        }
    }
    previousLatency = latency;
    nextOutputFrame = timeline ? start + count : -1;
    silence(outputs, channels, count);
    for (int offset = 0; offset < count;)
    {
        float* block[OutputControl::maxChannels] {};
        const auto activeOutputs = std::min(OutputControl::maxChannels, channels);
        for (int channel = 0; channel < activeOutputs; ++channel)
            if (outputs[channel] != nullptr)
                block[channel] = outputs[channel] + offset;
        const auto frame = start + offsetFrames + offset;
        const auto size = blockAt(frame, std::min(blockSize, count - offset));
        MixerInput::Tracks sources {};
        if (input)
            input->read(sources, inputOffset + offset, size);
        renderBlock(state, routing, latency, block, activeOutputs, size, frame, timeline, offset,
                    input ? &sources : nullptr, timelineInput, timeline || liveTransport, silentClips, launcher, capture,
                    hardware ? inputOffset + offset : -1);
        offset += size;
    }
    for (const auto& strip : strips)
    {
        auto& pending = strip->pendingMidi;
        const auto remaining = std::lower_bound(pending.begin(), pending.end(), count,
            [](const PendingEvent& event, int frame) { return event.frame < frame; });
        pending.erase(pending.begin(), remaining);
        for (auto& event : pending) event.frame -= count;
    }
}

void Mixer::processNativeEffects(NativeEffects& strip, const Track& track, const MixSettings& mix, AutomationStage stage,
                                Block& left, Block& right, int count, int64_t start, const KeySignal* key,
                                int keyDelay, int macroChannel)
{
    const auto toneOffset = hostMacros->mixerOffset(macroChannel, AutomationParameter::tone) +
        hostModulation->mixerOffset(macroChannel, AutomationParameter::tone, start);
    const auto compressionOffset = hostMacros->mixerOffset(macroChannel, AutomationParameter::compression) +
        hostModulation->mixerOffset(macroChannel, AutomationParameter::compression, start);
    const auto reverbOffset = hostMacros->mixerOffset(macroChannel, AutomationParameter::reverb) +
        hostModulation->mixerOffset(macroChannel, AutomationParameter::reverb, start);
    const auto* macros = stage == AutomationStage::mixer && mix.effectsEnabled && track.patchMacros
        ? &track.patchMacros->values : nullptr;
    const auto brightness = macros ? ((*macros)[0] - 0.5f) * 10.0f : 0.0f;
    const auto ambience = macros ? ((*macros)[2] - 0.5f) * 0.75f : 0.0f;
    const auto punch = macros ? ((*macros)[3] - 0.5f) * 0.85f : 0.0f;
    const auto graphic = mix.effectsEnabled && mix.graphicEq.enabled;
    auto eq = mix.effectsEnabled && !graphic ? std::clamp(mix.eq + brightness, -12.0f, 12.0f) : 0.0f;
    auto compression = mix.effectsEnabled ? std::clamp(mix.compression + punch, 0.0f, 1.0f) : 0.0f;
    const auto& dynamics = mix.dynamics;
    if (strip.dynamicsOrder != dynamics.order)
    {
        strip.dynamicsOrder = dynamics.order;
        strip.dynamics = {};
    }
    if (strip.quick != dynamics.quick)
    {
        strip.quick = dynamics.quick;
        strip.dynamics[DynamicsSettings::index(DynamicsProcessor::compressor)] = {};
    }
    const auto reverb = mix.effectsEnabled ? studio::applyHostMixerOffset(AutomationParameter::reverb,
        std::clamp(mix.reverb + ambience, 0.0f, 1.0f), reverbOffset) : 0.0f;
    if (mix.effectsEnabled && !graphic) eq = studio::applyHostMixerOffset(AutomationParameter::tone, eq, toneOffset);
    if (mix.effectsEnabled && dynamics.usesQuickCompression())
        compression = studio::applyHostMixerOffset(AutomationParameter::compression, compression, compressionOffset);
    const auto startTime = start / rate;
    EnvelopeReader toneAutomation(track, automationParameter(stage, AutomationParameter::tone), eq, startTime);
    EnvelopeReader compAutomation(track, automationParameter(stage, AutomationParameter::compression), compression, startTime);
    EnvelopeReader reverbAutomation(track, automationParameter(stage, AutomationParameter::reverb), reverb, startTime);
    const auto automatedTone = mix.effectsEnabled && !graphic && !toneAutomation.points.empty();
    const auto automatedComp = dynamics.usesQuickCompression() && !compAutomation.points.empty();
    const auto automatedReverb = mix.effectsEnabled && !reverbAutomation.points.empty();
    auto lowGain = std::pow(10.0f, -eq * 0.05f);
    auto highGain = std::pow(10.0f, eq * 0.05f);
    for (int i = 0; i < count; ++i)
    {
        auto& l = left[static_cast<size_t>(i)];
        auto& r = right[static_cast<size_t>(i)];
        if (automatedTone)
        {
            const auto value = toneAutomation.points.front().time <= startTime + i / rate
                ? studio::applyHostMixerOffset(AutomationParameter::tone,
                    std::clamp(toneAutomation.at(startTime + i / rate) + brightness, -12.0f, 12.0f), toneOffset) : eq;
            if (value != eq)
            {
                eq = value;
                highGain = std::pow(10.0f, eq * 0.05f);
                lowGain = 1.0f / highGain;
            }
        }
        strip.low[0] += toneCoefficient * (l - strip.low[0]);
        strip.low[1] += toneCoefficient * (r - strip.low[1]);
        if (eq != 0)
        {
            l = lowGain * strip.low[0] + highGain * (l - strip.low[0]);
            r = lowGain * strip.low[1] + highGain * (r - strip.low[1]);
        }
    }
    for (const auto processor : dynamics.order)
    {
        auto& state = strip.dynamics[DynamicsSettings::index(processor)];
        const auto& settings = dynamics[processor];
        if (!mix.effectsEnabled || !settings.enabled)
        {
            state = {};
            continue;
        }
        const auto& params = settings.parameters;
        const auto compressor = processor == DynamicsProcessor::compressor;
        const auto quick = compressor && dynamics.quick;
        auto threshold = juce::Decibels::decibelsToGain(quick ? -9.0f - 21.0f * compression : params.threshold);
        auto reduction = 1.0f / (quick ? 1.0f + 5.0f * compression : params.ratio) - 1.0f;
        const auto attackCoefficient = quick ? attack : DynamicsProcessorState::coefficient(params.attack, rate);
        const auto releaseCoefficient = quick ? release : DynamicsProcessorState::coefficient(params.release, rate);
        const auto makeup = compressor && !quick ? juce::Decibels::decibelsToGain(params.makeup) : 1.0f;
        for (int i = 0; i < count; ++i)
        {
            const auto sample = static_cast<size_t>(i);
            if (quick && automatedComp && compAutomation.points.front().time <= startTime + i / rate)
            {
                const auto value = studio::applyHostMixerOffset(AutomationParameter::compression,
                    std::clamp(compAutomation.at(startTime + i / rate) + punch, 0.0f, 1.0f), compressionOffset);
                if (value != compression)
                {
                    compression = value;
                    threshold = std::pow(10.0f, (-9.0f - 21.0f * compression) * 0.05f);
                    reduction = 1.0f / (1.0f + 5.0f * compression) - 1.0f;
                }
            }
            const auto detector = key && processor != DynamicsProcessor::limiter
                ? key->tap(keyDelay + count - 1 - i)
                : std::max(std::abs(left[sample]), std::abs(right[sample]));
            const auto gain = state.gain(processor, detector, threshold, reduction, makeup,
                                         attackCoefficient, releaseCoefficient);
            left[sample] *= gain;
            right[sample] *= gain;
        }
    }
    if (reverb > 0 || automatedReverb)
    {
        auto wetLeft = left;
        auto wetRight = right;
        strip.reverb.processStereo(wetLeft.data(), wetRight.data(), count);
        for (int i = 0; i < count; ++i)
        {
            const auto sample = static_cast<size_t>(i);
            const auto amount = automatedReverb && reverbAutomation.points.front().time <= startTime + i / rate
                ? studio::applyHostMixerOffset(AutomationParameter::reverb,
                    std::clamp(reverbAutomation.at(startTime + i / rate) + ambience, 0.0f, 1.0f), reverbOffset) : reverb;
            const auto dry = 1.0f - 0.32f * amount;
            left[sample] = dry * left[sample] + amount * wetLeft[sample];
            right[sample] = dry * right[sample] + amount * wetRight[sample];
        }
        strip.usedReverb = true;
    }
    else if (strip.usedReverb)
    {
        strip.reverb.reset();
        strip.usedReverb = false;
    }
}

void Mixer::processAutomationStage(NativeEffects& effects, const Track& track, AutomationStage stage,
                                   Block& left, Block& right, int count, int64_t start)
{
    const auto parameter = [stage](AutomationParameter field) { return automationParameter(stage, field); };
    const auto startTime = start / rate;
    EnvelopeReader gain(track, parameter(AutomationParameter::gain), 1.0f, startTime);
    EnvelopeReader balance(track, parameter(AutomationParameter::balance), 0.0f, startTime);
    if (!gain.points.empty() || !balance.points.empty())
        for (int i = 0; i < count; ++i)
        {
            const auto time = startTime + i / rate;
            const auto level = gain.at(time);
            const auto pan = balance.at(time);
            const auto sample = static_cast<size_t>(i);
            left[sample] *= level * (1.0f - std::max(0.0f, pan));
            right[sample] *= level * (1.0f + std::min(0.0f, pan));
        }

    if (track.mix.effectsEnabled &&
        (!track.activeAutomation(parameter(AutomationParameter::tone)).empty() ||
         !track.activeAutomation(parameter(AutomationParameter::compression)).empty() ||
         !track.activeAutomation(parameter(AutomationParameter::reverb)).empty()))
        processNativeEffects(effects, track, MixSettings{}, stage, left, right, count, start);
    else if (effects.usedReverb || effects.dynamics[DynamicsSettings::index(DynamicsProcessor::compressor)].envelope != 0 ||
             effects.low[0] != 0 || effects.low[1] != 0)
        effects.reset();
}

void Mixer::processEffects(Channel& strip, const Track& track, const Arrangement& state, Block& left, Block& right,
                           int count, int64_t start, uint16_t skipped, bool timeline, bool transportPlaying,
                           const GroupRouting& routing, const LatencyPlan& latency, size_t trackIndex,
                           const KeySignal* key, int keyDelay)
{
    if (strip.previousKey != track.dynamicsKey || strip.previousKeyTap != track.dynamicsKeyTap)
    {
        strip.mixerEffects.dynamics = {};
        strip.previousKey = track.dynamicsKey;
        strip.previousKeyTap = track.dynamicsKeyTap;
    }
    const auto macroChannel = trackIndex == GroupRouting::masterKeys ? -1 : static_cast<int>(trackIndex);
    const auto staged = track.hasStagedAutomation();
    if (staged) processAutomationStage(strip.preEffects, track, AutomationStage::preFx, left, right, count, start);
    strip.guitar.render(track.guitarRig, track.mix.effectsEnabled, left.data(), right.data(), count);
    const auto processMixerEffects = [&](int delay) {
        const auto graphic = track.mix.effectsEnabled && track.mix.graphicEq.enabled;
        if (graphic)
            strip.equalizer.process(track.mix.graphicEq, rate, left.data(), right.data(), count);
        else if (strip.usedGraphicEq)
            strip.equalizer.reset();
        strip.usedGraphicEq = graphic;
        processNativeEffects(strip.mixerEffects, track, track.mix, AutomationStage::mixer, left, right, count,
                             start - delay, key, keyDelay + delay, macroChannel);
    };
    if (!staged) processMixerEffects(0);
    const auto instrument = instrumentLatency(track);
    Block sideLeft, sideRight;
    const auto delay = visitInserts(track, [&](const PluginSlot& slot, int previous) {
        if (trackIndex == GroupRouting::masterKeys && slot.live->isReferenceMonitor()) return;
        const auto index = static_cast<size_t>(&slot - track.plugins.data());
        const auto route = routing.pluginKeys[trackIndex][index];
        if (route.track >= 0)
        {
            const auto sidechain = keySignal(state, latency, route);
            const auto delay = keyDelay + previous - instrument;
            for (int i = 0; i < count; ++i)
            {
                const auto sample = sidechain.read(delay + count - 1 - i);
                sideLeft[static_cast<size_t>(i)] = sample[0];
                sideRight[static_cast<size_t>(i)] = sample[1];
            }
        }
        auto frame = start - (previous - instrument);
        int offset = 0, frames = count;
        if (loopPoints && slot.live->continuesAcrossLoops())
        {
            // Compensation warms the chain before playback and looks ahead past the end.
            // Process each audible frame once so the effect sees the exact cycle boundary.
            const auto span = loopFrames.getIntersectionWith({frame, frame + count});
            if (span.isEmpty()) return;
            offset = static_cast<int>(span.getStart() - frame);
            frame = span.getStart();
            frames = static_cast<int>(span.getLength());
        }
        const auto offsets = hostModulation->device(macroChannel, static_cast<int>(index), frame,
            hostMacros->device(macroChannel, static_cast<int>(index)));
        slot.live->process(left.data() + offset, right.data() + offset, frames, frame, rate, state.timing(),
                           nullptr, timeline ? std::span<const PluginAutomation>(slot.automation) : std::span<const PluginAutomation>{},
                           route.track >= 0 ? sideLeft.data() + offset : nullptr, route.track >= 0 ? sideRight.data() + offset : nullptr,
                           transportPlaying, false, false, offsets, loopPoints);
        checkOfflinePlugin(slot);
    }, skipped) - instrument;
    if (staged)
    {
        processAutomationStage(strip.postEffects, track, AutomationStage::postFx, left, right, count, start - delay);
        processMixerEffects(delay);
    }
}

void Mixer::renderBlock(const Arrangement& state, const GroupRouting& routing, const LatencyPlan& latency,
                        float* const* outputs, int channels, int count, int64_t start, bool timeline, int midiOffset,
                        const MixerInput::Tracks* inputs, MixerTimelineInput* timelineInput, bool transportPlaying,
                        const std::bitset<64>& silentClips, const studio::LauncherMixSources* launcher, studio::MixerInternalCapture* capture, int hardwareOffset)
{
    hostModulation->beginBlock(start, timeline);
    if (keyModulation) keyModulation->beginBlock(start, timeline);
    Block left {}, right {}, sumLeft {}, sumRight {}, wetLeft {}, wetRight {};
    Block delayLeft {}, delayRight {};
    const auto& master = state.master.mix;
    const auto returnLevel = sharedReturn(master);
    const auto delayReturn = !master.muted && master.effectsEnabled ? master.sharedDelayReturn : 0.0f;
    bool sending = false;
    bool sendingDelay = false;
    const auto decay = static_cast<float>(std::exp(-count / (0.22 * rate)));
    MixerInput::Tracks timelineSources {};
    const auto timelineFrames = timelineInput ? timelineInput->read(timelineSources, start, count) : 0;
    scheduledMidiClips.clear();
    if (timeline)
    {
        for (auto& track : clipMix)
            for (auto& mix : track)
            {
                std::fill_n(mix.left.begin(), count, 0.0f);
                std::fill_n(mix.right.begin(), count, 0.0f);
            }
        const auto timing = state.timing();
        const auto audioCount = state.selectedRender
            ? static_cast<int>(std::clamp<int64_t>(std::llround(state.selectedRender->end * rate) - start, 0, count))
            : count;
        const auto mixAudio = [&](const Clip& clip, size_t track, int lane) {
            const auto& channel = state.tracks[track];
            const bool normal = clip.lane == 0 && routing.suppliesKey[track];
            const bool audible = clip.lane == lane && routing.processes(track) && !channel.isMidi && !channel.isGroup;
            if ((!normal && !audible) || audioCount == 0) return;
            auto& mix = clipMix[track][audible && lane != 0 ? 1 : 0];
            mixClip(clip, mix.left.data(), mix.right.data(), audioCount, start, rate, timing, diskScratch.get(), realtimeDisk, &unreadableMedia);
        };
        for (const auto& clip : state.clips)
        {
            const auto track = static_cast<size_t>(clip.track);
            if (track >= state.tracks.size() || silentClips[track] || (launcher && launcher->audio[track])) continue;
            const auto& channel = state.tracks[track];
            const auto lane = channel.frozen ? Clip::frozenLane : clip.track == auditionTrack ? auditionLane : 0;
            mixAudio(clip, track, lane);
        }
        if (launcher)
            for (size_t track = 0; track < state.tracks.size(); ++track)
                if (const auto* clip = launcher->audio[track]; clip && !silentClips[track])
                    mixAudio(*clip, track, 0);

        const auto beginBeat = timing.midiQuarterAtTime((start - 0.5) / rate);
        const auto endBeat = timing.midiQuarterAtTime((start + count - 0.5) / rate);
        // Historical clips are only needed after a discontinuity. Keep the continuous
        // playback path bounded to the clips intersecting this block.
        bool chasePrograms = false;
        for (size_t i = 0; i < state.tracks.size(); ++i)
        {
            const auto& track = state.tracks[i];
            if (!track.isMidi) continue;
            const bool recovery = track.instrument && !track.instrument->bypassed &&
                track.instrument->live && track.instrument->live->needsMidiChase();
            if (strips[i]->nextMidiFrame != start || recovery)
            {
                chasePrograms = true;
                break;
            }
        }
        for (const auto& clip : state.midiClips)
            if (!clip.muted && (chasePrograms || clip.end() >= beginBeat) && clip.beat < endBeat)
                scheduledMidiClips.push_back(&clip);
        // JUCE preserves insertion order at one sample, so schedule outgoing clips first.
        std::sort(scheduledMidiClips.begin(), scheduledMidiClips.end(), [](const MidiClip* a, const MidiClip* b) {
            if (a->track != b->track) return a->track < b->track;
            return a->beat == b->beat ? a < b : a->beat < b->beat;
        });
    }
    for (size_t track = 0; track < state.tracks.size(); ++track)
    {
        auto& key = strips[track]->key;
        if (!routing.suppliesKey[track])
        {
            if (key.ready != 0) key.reset();
            continue;
        }
        if (state.tracks[track].isGroup) continue;
        left.fill(0);
        right.fill(0);
        if (timeline && !silentClips[track])
        {
            const auto& clips = clipMix[track][0];
            std::copy_n(clips.left.begin(), count, left.begin());
            std::copy_n(clips.right.begin(), count, right.begin());
            const auto& samples = timelineSources[track];
            if (samples[0])
            {
                juce::FloatVectorOperations::add(left.data(), samples[0], timelineFrames);
                juce::FloatVectorOperations::add(right.data(), samples[1], timelineFrames);
            }
        }
        if (inputs && (*inputs)[track][0])
        {
            juce::FloatVectorOperations::add(left.data(), (*inputs)[track][0], count);
            juce::FloatVectorOperations::add(right.data(), (*inputs)[track][1], count);
        }
        for (int i = 0; i < count; ++i)
            key.push(left[static_cast<size_t>(i)], right[static_cast<size_t>(i)]);
    }
    for (size_t track = 0; track < state.tracks.size(); ++track)
        if (state.tracks[track].isGroup)
        {
            std::fill_n(strips[track]->groupLeft.begin(), count, 0.0f);
            std::fill_n(strips[track]->groupRight.begin(), count, 0.0f);
        }
    if (state.selectedRender)
        for (const auto& keyBus : selectedKeyBuses)
            if (keyBus)
            {
                std::fill_n(keyBus->groupLeft.begin(), count, 0.0f);
                std::fill_n(keyBus->groupRight.begin(), count, 0.0f);
            }
    Block shadowLeft, shadowRight;
    for (size_t row = 0; row < state.tracks.size(); ++row)
    {
        const auto track = routing.order[row];
        const auto& channel = state.tracks[track];
        const auto& mix = channel.mix;
        auto& strip = *strips[track];
        const auto hearsTrack = routing.audible[track];
        const auto processesTrack = routing.processes(track);
        auto* shadow = selectedKeyBuses[track].get();
        if (shadow) processSelectedKeyBus(state, routing, latency, track, shadowLeft, shadowRight, count, start, timeline, transportPlaying);
        const auto lane = channel.frozen ? Clip::frozenLane : static_cast<int>(track) == auditionTrack ? auditionLane : 0;
        for (auto& peak : strip.peaks)
            peak *= decay;
        const auto* live = inputs && (*inputs)[track][0] && channel.acceptsAudio() && !channel.frozen
            ? &(*inputs)[track] : nullptr;
        if (!timeline && !channel.isMidi && !channel.isGroup && !live && !routing.processedKey[track])
            continue;
        left.fill(0);
        right.fill(0);
        if (channel.isGroup)
        {
            std::copy_n(strip.groupLeft.begin(), count, left.begin());
            std::copy_n(strip.groupRight.begin(), count, right.begin());
        }
        else if (channel.isMidi)
        {
            const auto* patch = channel.synth ? &*channel.synth : nullptr;
            if (patch && synthPreview && synthPreview->first == channel.id)
                patch = &synthPreview->second;
            SynthSettings morphed;
            if (patch && channel.patchMacros)
            {
                morphed = *patch;
                const auto& controls = channel.patchMacros->values;
                morphed.cutoff = std::clamp(patch->cutoff * std::exp2(4 * (controls[0] - 0.5f)), 50.0f, 12000.0f);
                morphed.resonance = std::clamp(patch->resonance + 34 * (controls[0] - 0.5f), 0.0f, 100.0f);
                morphed.lfoDepth = std::clamp(patch->lfoDepth + 100 * (controls[1] - 0.5f), 0.0f, 100.0f);
                morphed.release = std::clamp(patch->release * (0.35f + 1.3f * controls[2]), 3.0f, 2000.0f);
                morphed.attack = std::clamp(patch->attack * (1.65f - 1.3f * controls[3]), 3.0f, 2000.0f);
                patch = &morphed;
            }
            const auto synthArpRate = patch ? patch->arpRate : -1;
            auto& events = scheduledMidiEvents;
            events.clear();
            if (midiOffset >= 0)
            {
                if (std::exchange(strip.releasePendingInput, false))
                    for (int channel = 1; channel <= 16; ++channel)
                    {
                        events.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), 0);
                        events.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
                    }
                // Already sorted. Append JUCE's packed events without a quadratic
                // scan through preceding events in a dense controller burst.
                const auto& pending = strip.pendingMidi;
                auto item = std::lower_bound(pending.begin(), pending.end(), midiOffset,
                    [](const PendingEvent& event, int frame) { return event.frame < frame; });
                for (; item != pending.end() && item->frame < midiOffset + count; ++item)
                {
                    pendingMidiScratch.clear();
                    pendingMidiScratch.addEvent(item->data.data(), item->size, item->frame - midiOffset);
                    events.data.addArray(pendingMidiScratch.data);
                }
            }
            const auto playMidiClips = timeline && !silentClips[track];
            const auto recoveringMidi = playMidiClips && channel.instrument && !channel.instrument->bypassed &&
                channel.instrument->live && channel.instrument->live->needsMidiChase();
            const auto retainedMissedMidi = recoveringMidi && channel.instrument->live->hasCurrentMidiChase();
            const auto delayMidiRecovery = retainedMissedMidi && !channel.instrument->live->canChaseMidi();
            if (playMidiClips)
            {
                const auto* cell = launcher ? launcher->midi[track] : nullptr;
                const auto clips = cell ? std::span<const MidiClip* const>{&cell, 1}
                                        : std::span<const MidiClip* const>{scheduledMidiClips};
                scheduleMidi(state, channel, events, scheduledNoteOns, chasedControllers, clips, start, count, rate,
                             !delayMidiRecovery && (recoveringMidi || strip.nextMidiFrame != start || strip.synthArpRate != synthArpRate),
                             cell ? 0 : lane, !retainedMissedMidi);
            }
            strip.nextMidiFrame = timeline && !delayMidiRecovery ? start + count : -1;
            strip.synthArpRate = synthArpRate;
            if (channel.instrument)
            {
                if (channel.instrument->live && !channel.instrument->bypassed)
                {
                    const auto offsets = hostModulation->device(static_cast<int>(track), -1, start,
                        hostMacros->device(static_cast<int>(track), -1));
                    channel.instrument->live->process(left.data(), right.data(), count, start, rate, state.timing(), &events,
                        timeline ? std::span<const PluginAutomation>(channel.instrument->automation) : std::span<const PluginAutomation>{},
                         nullptr, nullptr, transportPlaying, delayMidiRecovery, true,
                         offsets, loopPoints);
                    checkOfflinePlugin(*channel.instrument);
                }
            }
            else if (patch)
            {
                const auto synthFrame = timeline ? start : (strip.idleSynthFrame == 0 ? start : strip.idleSynthFrame);
                const auto timing = state.timing();
                const auto bpm = timing.bpmAtTime((start + 0.5) / rate);
                strip.analog.render(*patch, events, left.data(), right.data(), count, rate, synthFrame, bpm,
                                    timing.quarterAtTime(synthFrame / rate));
                strip.idleSynthFrame = synthFrame + count;
            }
            else if (channel.drumKit)
                strip.drums.render(events, left.data(), right.data(), count, rate);
            else if (channel.sampleInstrument)
                strip.sampler.render(*channel.sampleInstrument, events, left.data(), right.data(), count, rate);
            else
                strip.voices.render(events, left.data(), right.data(), count, rate);
        }
        else if (timeline && processesTrack && !silentClips[track])
        {
            const auto& clips = clipMix[track][lane == 0 || (launcher && launcher->audio[track]) ? 0 : 1];
            std::copy_n(clips.left.begin(), count, left.begin());
            std::copy_n(clips.right.begin(), count, right.begin());
            const auto& samples = timelineSources[track];
            if (!channel.frozen && samples[0])
            {
                juce::FloatVectorOperations::add(left.data(), samples[0], timelineFrames);
                juce::FloatVectorOperations::add(right.data(), samples[1], timelineFrames);
            }
        }

        if (live && processesTrack)
        {
            for (int side = 0; side < 2; ++side)
            {
                auto* destination = side == 0 ? left.data() : right.data();
                const auto* samples = (*live)[side];
                if (channel.inputEffect == InputEffect::none)
                    juce::FloatVectorOperations::add(destination, samples, count);
                else
                    for (int i = 0; i < count; ++i)
                        destination[i] += applyInputEffect(channel.inputEffect, samples[i]);
            }
        }
        if (channel.isGroup && routing.suppliesKey[track] && !shadow)
            for (int i = 0; i < count; ++i)
                strip.key.push(left[static_cast<size_t>(i)], right[static_cast<size_t>(i)]);
        if (!channel.isGroup && latency.input[track] > 0)
            for (int i = 0; i < count; ++i)
            {
                const auto frame = static_cast<size_t>(i);
                strip.program.push(left[frame], right[frame]);
                const auto sample = strip.program.read(latency.input[track]);
                left[frame] = sample[0];
                right[frame] = sample[1];
            }
        hostModulation->observe(static_cast<int>(track), left.data(), right.data(), count);
        if (!channel.frozen && (!shadow || hearsTrack))
        {
            const auto route = routing.keySource[track];
            const auto source = keySignal(state, latency, route);
            const auto delay = latency.input[track] + instrumentLatency(channel);
            processEffects(strip, channel, state, left, right, count,
                           start - delay, latency.skipped[track], timeline, transportPlaying, routing, latency, track,
                           route.track < 0 ? nullptr : &source, delay);
        }

        if (hardwareOffset >= 0 && static_cast<int>(track) == hardwareInsert->row && channel.id == hardwareInsert->track)
            hardwareInsert->process(left.data(), right.data(), hardwareOffset, count,
                                    start - latency.input[track] - latency.channel[track]);

        if (strip.spectrum && timeline)
        {
            if (processesTrack)
            {
                float* samples[] {left.data(), right.data()};
                strip.spectrum->append(samples, 2, count);
            }
            else
                strip.spectrum->clear();
        }

        const auto send = returnLevel > 0 && mix.effectsEnabled ? mix.sharedReverbSend : 0.0f;
        const auto delaySend = delayReturn > 0 && mix.effectsEnabled ? mix.sharedDelaySend : 0.0f;
        sending |= hearsTrack && send > 0;
        sendingDelay |= hearsTrack && delaySend > 0;
        const auto startTime = (start - latency.input[track] - latency.channel[track]) / rate;
        const auto destination = routing.destination[track];
        auto& destinationLeft = destination < 0 ? sumLeft : strips[static_cast<size_t>(destination)]->groupLeft;
        auto& destinationRight = destination < 0 ? sumRight : strips[static_cast<size_t>(destination)]->groupRight;
        EnvelopeReader gainEnvelope(channel, AutomationParameter::gain, mix.gainAutomationReference, startTime);
        const auto faderGain = mix.gain / mix.gainAutomationReference;
        const auto groupTrim = studio::vcaGain(state.vcaGroups, channel.id);
        EnvelopeReader panEnvelope(channel, AutomationParameter::balance, mix.pan, startTime);
        const auto gainOffset = hostMacros->mixerOffset(static_cast<int>(track), AutomationParameter::gain) +
            hostModulation->mixerOffset(static_cast<int>(track), AutomationParameter::gain,
                start - latency.input[track] - latency.channel[track]);
        const auto panOffset = hostMacros->mixerOffset(static_cast<int>(track), AutomationParameter::balance) +
            hostModulation->mixerOffset(static_cast<int>(track), AutomationParameter::balance,
                start - latency.input[track] - latency.channel[track]);
        const auto separateKey = shadow && keyModulation && keyModulation->follows(static_cast<int>(track));
        const auto keyOffset = [&](AutomationParameter field) {
            return hostMacros->mixerOffset(static_cast<int>(track), field) +
                keyModulation->mixerOffset(static_cast<int>(track), field, start - latency.input[track] - latency.channel[track]);
        };
        const auto keyGain = separateKey ? keyOffset(AutomationParameter::gain) : gainOffset;
        const auto keyPan = separateKey ? keyOffset(AutomationParameter::balance) : panOffset;
        struct SendTap { Channel* target; float gain; int delay; BusSend::Point point; };
        std::array<SendTap, 2 * BusSend::maxSlots> taps;
        size_t tapCount = 0;
        for (size_t slot = 0; slot < BusSend::maxSlots; ++slot)
            if (const auto bus = routing.sendTargets[track][slot]; bus >= 0)
                taps[tapCount++] = {strips[static_cast<size_t>(bus)].get(), channel.sends[slot].gain,
                                     latency.auxiliaryDelay[track][slot], channel.sends[slot].point};
        for (size_t slot = 0; slot < channel.sends.size(); ++slot)
            if (const auto bus = routing.keySendTargets[track][slot]; bus >= 0)
                taps[tapCount++] = {selectedKeyBuses[static_cast<size_t>(bus)].get(), channel.sends[slot].gain,
                                     latency.keyAuxiliaryDelay[track][slot], channel.sends[slot].point};
        const auto keyDestination = routing.keyDestination[track];
        const auto keyDryDelay = latency.keyDryDelay[track];
        const auto delayedSend = std::any_of(taps.begin(), taps.begin() + static_cast<std::ptrdiff_t>(tapCount),
                                             [](const SendTap& route) { return route.delay > 0; });
        const auto* record = capture && capture->sources[track][0] ? &capture->sources[track] : nullptr;
        const auto recordDelay = record ? std::max(0, latency.master + latency.mix - latency.channel[track] - latency.input[track]) : 0;
        const auto recordOffset = record ? capture->offset + midiOffset : 0;
        const auto cue = routing.cue[track];
        const auto cueDelay = timeline ? latency.cueDelay[track] : 0;
        std::array<float, CueSend::pairCount * 2> cueGains {};
        if (cue && !advancedOutput)
            for (size_t pair = 0; pair < channel.cueSends.size(); ++pair)
            {
                const auto& send = channel.cueSends[pair];
                const auto level = send.level * state.cueMasters[pair];
                cueGains[pair * 2] = level * (1 - std::max(0.0f, send.pan));
                cueGains[pair * 2 + 1] = level * (1 + std::min(0.0f, send.pan));
            }
        for (int i = 0; i < count; ++i)
        {
            const auto time = startTime + i / rate;
            const auto sample = static_cast<size_t>(i);
            const auto baseGain = processesTrack ? gainEnvelope.at(time) * faderGain : 0.f;
            const auto basePan = processesTrack ? panEnvelope.at(time) : 0.f;
            const auto signal = processesTrack
                ? CompensationDelay::Sample{left[sample], right[sample],
                    groupTrim * studio::applyHostMixerOffset(AutomationParameter::gain, baseGain, gainOffset),
                    studio::applyHostMixerOffset(AutomationParameter::balance, basePan, panOffset)}
                : CompensationDelay::Sample{};
            const auto dryDelay = latency.dryDelay[track];
            const auto busDelay = latency.sendDelay[track];
            if (std::max({dryDelay, busDelay, cueDelay, keyDryDelay, recordDelay}) > 0 || delayedSend ||
                (routing.processedKey[track] && !shadow))
                strip.compensation.push(signal);
            if (record)
            {
                const auto value = hearsTrack || routing.hasSends[track]
                    ? (recordDelay > 0 ? strip.compensation.tap(recordDelay) : signal.at(BusSend::Point::postPan))
                    : std::array<float, 2>{};
                (*record)[0][recordOffset + i] = value[0];
                (*record)[1][recordOffset + i] = value[1];
            }
            if (shadow && routing.processedKey[track])
                shadow->compensation.push({shadowLeft[sample], shadowRight[sample],
                    groupTrim * studio::applyHostMixerOffset(AutomationParameter::gain, baseGain, keyGain),
                    studio::applyHostMixerOffset(AutomationParameter::balance, basePan, keyPan)});
            if (cue && advancedOutput && channels > 0)
            {
                const auto& taps = (*outputTaps)[track];
                if (cueDelay == 0)
                    mixOutputTaps(taps, outputs, i, signal);
                else
                    for (size_t index = 0; index < taps.size; ++index)
                    {
                        const auto& tap = taps.values[index];
                        const auto sample = strip.compensation.tap(cueDelay, busTap(tap.point));
                        if (auto* out = outputs[tap.firstChannel]) out[i] += sample[0] * tap.leftGain;
                        if (auto* out = outputs[tap.firstChannel + 1]) out[i] += sample[1] * tap.rightGain;
                    }
            }
            else if (cue && channels > 2)
            {
                const auto pre = cueDelay > 0 ? strip.compensation.tap(cueDelay, BusSend::Point::preFader) :
                    signal.at(BusSend::Point::preFader);
                const auto cueChannels = std::min(channels, CueSend::maxOutputChannels);
                for (int output = 2; output + 1 < cueChannels; output += 2)
                    for (int side = 0; side < 2; ++side)
                        if (auto* out = outputs[output + side])
                            out[i] += pre[static_cast<size_t>(side)] * cueGains[static_cast<size_t>(output + side - 2)];
            }
            if (!processesTrack)
            {
                if (strip.analysis || analysisTap) left[sample] = right[sample] = 0.0f;
                continue;
            }
            const auto dry = dryDelay > 0 ? strip.compensation.tap(dryDelay) : signal.at(BusSend::Point::postPan);
            if (routing.directDry[track])
            {
                const auto direct = busDelay > 0 ? strip.compensation.tap(busDelay) : signal.at(BusSend::Point::postPan);
                sumLeft[sample] += direct[0];
                sumRight[sample] += direct[1];
            }
            if (routing.dryFeed[track] || (channel.isGroup && hearsTrack))
            {
                destinationLeft[sample] += dry[0];
                destinationRight[sample] += dry[1];
            }
            if (hearsTrack)
            {
                const auto wet = busDelay == dryDelay ? dry : strip.compensation.tap(busDelay);
                wetLeft[sample] += wet[0] * send;
                wetRight[sample] += wet[1] * send;
                delayLeft[sample] += wet[0] * delaySend;
                delayRight[sample] += wet[1] * delaySend;
            }
            if (keyDestination >= 0)
            {
                auto& keyBus = *selectedKeyBuses[static_cast<size_t>(keyDestination)];
                const auto value = keyDryDelay > 0 ? strip.compensation.tap(keyDryDelay) : signal.at(BusSend::Point::postPan);
                keyBus.groupLeft[sample] += value[0];
                keyBus.groupRight[sample] += value[1];
            }
            for (size_t tap = 0; tap < tapCount; ++tap)
            {
                const auto& route = taps[tap];
                const auto input = route.delay > 0 ? strip.compensation.tap(route.delay, route.point) : signal.at(route.point);
                route.target->groupLeft[sample] += input[0] * route.gain;
                route.target->groupRight[sample] += input[1] * route.gain;
            }
            strip.peaks[0] = std::max(strip.peaks[0], std::abs(dry[0]));
            strip.peaks[1] = std::max(strip.peaks[1], std::abs(dry[1]));
            // Reuse the block once its sample has been consumed.
            if (strip.analysis || analysisTap)
            {
                left[sample] = hearsTrack ? dry[0] : 0.0f;
                right[sample] = hearsTrack ? dry[1] : 0.0f;
            }
        }
        // Latency warmup is discarded and must not advance the live meter.
        if (strip.analysis && timeline && midiOffset >= 0)
            strip.analysis->add(left.data(), right.data(), count, start - latency.input[track] - latency.channel[track] - latency.dryDelay[track]);
        if (analysisTap && timeline)
            analysisTap(static_cast<int>(track), std::llround((startTime - latency.dryDelay[track] / rate) * rate),
                        left.data(), right.data(), count);
    }
    for (auto& peak : outputPeaks)
        peak *= decay;
    if (sending)
    {
        sharedReverb.processStereo(wetLeft.data(), wetRight.data(), count);
        juce::FloatVectorOperations::addWithMultiply(sumLeft.data(), wetLeft.data(), returnLevel, count);
        juce::FloatVectorOperations::addWithMultiply(sumRight.data(), wetRight.data(), returnLevel, count);
    }
    else if (usedSharedReverb)
        sharedReverb.reset();
    usedSharedReverb = sending;
    if (sendingDelay)
    {
        const auto seconds = (start - latency.mix + 0.5) / rate;
        const auto section = state.timing().atTime(seconds);
        const auto bpm = section.bpmAt(section.quartersAt(seconds));
        const auto size = static_cast<int>(delayLine[0].size());
        const auto ramping = section.slope != 0;
        const auto delay = rate * 60 / bpm;
        const auto length = std::clamp(ramping ? delay : std::round(delay), 1.0, static_cast<double>(size));
        if (delayLength == 0)
        {
            delayLength = length;
            delayPosition = delayFilled = 0;
        }
        const auto lengthStep = (length - delayLength) / count;
        for (int i = 0; i < count; ++i)
        {
            const auto tap = delayLength + (i + 1) * lengthStep;
            const auto whole = static_cast<int>(tap);
            const auto mix = static_cast<float>(tap - whole);
            const auto newer = static_cast<size_t>((delayPosition + size - whole) % size);
            const auto older = static_cast<size_t>((delayPosition + 2 * size - whole - 1) % size);
            const auto read = [&](int lane) {
                if (delayFilled < whole) return 0.0f;
                const auto& line = delayLine[static_cast<size_t>(lane)];
                return juce::jmap(mix, line[newer], delayFilled > whole ? line[older] : 0.0f);
            };
            const auto delayedL = read(0), delayedR = read(1);
            auto& storedLeft = delayLine[0][static_cast<size_t>(delayPosition)];
            auto& storedRight = delayLine[1][static_cast<size_t>(delayPosition)];
            storedLeft = delayLeft[static_cast<size_t>(i)] + delayedL * delayFeedback;
            storedRight = delayRight[static_cast<size_t>(i)] + delayedR * delayFeedback;
            sumLeft[static_cast<size_t>(i)] += delayedL * delayReturn;
            sumRight[static_cast<size_t>(i)] += delayedR * delayReturn;
            delayPosition = (delayPosition + 1) % size;
            delayFilled = std::min(delayFilled + 1, size);
        }
        delayLength = length;
    }
    else
        delayLength = 0;
    if (advancedOutput)
        for (int i = 0; i < count; ++i)
            masterStrip.key.push(sumLeft[static_cast<size_t>(i)], sumRight[static_cast<size_t>(i)]);
    hostModulation->observe(-1, sumLeft.data(), sumRight.data(), count);
    processEffects(masterStrip, state.master, state, sumLeft, sumRight, count, start - latency.mix, latency.skippedMaster,
                   timeline, transportPlaying, routing, latency, GroupRouting::masterKeys, nullptr, latency.mix);
    const auto masterTime = (start - latency.mix - latency.master) / rate;
    EnvelopeReader masterGain(state.master, AutomationParameter::gain, master.gainAutomationReference, masterTime);
    const auto masterFaderGain = master.gain / master.gainAutomationReference;
    EnvelopeReader masterPan(state.master, AutomationParameter::balance, master.pan, masterTime);
    const auto masterGainOffset = hostMacros->mixerOffset(-1, AutomationParameter::gain) +
        hostModulation->mixerOffset(-1, AutomationParameter::gain, start - latency.mix - latency.master);
    const auto masterPanOffset = hostMacros->mixerOffset(-1, AutomationParameter::balance) +
        hostModulation->mixerOffset(-1, AutomationParameter::balance, start - latency.mix - latency.master);
    for (int i = 0; i < count; ++i)
    {
        const auto time = masterTime + i / rate;
        const auto gain = master.muted ? 0.0f : studio::applyHostMixerOffset(AutomationParameter::gain,
            timeline ? masterGain.at(time) * masterFaderGain : master.gain, masterGainOffset);
        const auto pan = studio::applyHostMixerOffset(AutomationParameter::balance,
            timeline ? masterPan.at(time) : master.pan, masterPanOffset);
        const auto leftGain = gain * (1.0f - std::max(0.0f, pan));
        const auto rightGain = gain * (1.0f + std::min(0.0f, pan));
        const auto l = sumLeft[static_cast<size_t>(i)] * leftGain;
        const auto r = sumRight[static_cast<size_t>(i)] * rightGain;
        if (masterStrip.analysis || analysisTap)
        {
            left[static_cast<size_t>(i)] = l;
            right[static_cast<size_t>(i)] = r;
        }
        outputPeaks[0] = std::max(outputPeaks[0], std::abs(l));
        outputPeaks[1] = std::max(outputPeaks[1], std::abs(r));
        clipped = clipped || std::abs(l) > 1.0f || std::abs(r) > 1.0f;
        if (advancedOutput)
        {
            if (channels > 0)
            {
                const CompensationDelay::Sample tap {sumLeft[static_cast<size_t>(i)], sumRight[static_cast<size_t>(i)], gain, pan};
                const auto beforeEffects = masterStrip.key.read(count - 1 - i + (timeline ? latency.master : 0));
                mixOutputTaps((*outputTaps)[GroupRouting::masterKeys], outputs, i, tap, beforeEffects);
            }
            continue;
        }
        const std::array<float, 2> signal {limitOutput ? juce::jlimit(-1.0f, 1.0f, l) : l,
                                           limitOutput ? juce::jlimit(-1.0f, 1.0f, r) : r};
        if (channels == 1 && outputs[0] != nullptr)
            outputs[0][i] = juce::jlimit(-1.0f, 1.0f, 0.5f * (l + r));
        if (channels >= 2)
        {
            if (outputs[0] != nullptr) outputs[0][i] = signal[0];
            if (outputs[1] != nullptr) outputs[1][i] = signal[1];
        }
    }
    if (masterStrip.analysis && timeline && midiOffset >= 0)
        masterStrip.analysis->add(left.data(), right.data(), count, start - latency.mix - latency.master);
    if (analysisTap && timeline)
        analysisTap(-1, std::llround(masterTime * rate), left.data(), right.data(), count);
    if (limitOutput)
        for (int channel = advancedOutput ? 0 : 2; channel < channels; ++channel)
            if (outputs[channel] != nullptr)
                for (int i = 0; i < count; ++i)
                    outputs[channel][i] = std::clamp(outputs[channel][i], -1.0f, 1.0f);
}

StereoWaveform StereoWaveform::render(const Arrangement& project, double rate, const std::atomic<bool>& cancelled)
{
    StereoWaveform waveform;
    const auto end = Mixer::endFrame(project, rate);
    if (end <= 0)
        return waveform;
    const auto framesPerPoint = std::max(1, juce::roundToInt(rate * 0.004));
    waveform.duration = end / rate;
    waveform.secondsPerPoint = framesPerPoint / rate;
    waveform.points.resize(static_cast<size_t>((end + framesPerPoint - 1) / framesPerPoint));
    Mixer mixer(rate, project.tracks.size());
    juce::AudioBuffer<float> block(2, 4096);
    for (int64_t start = 0; start < end; start += block.getNumSamples())
    {
        if (cancelled.load(std::memory_order_relaxed))
            return {};
        const auto count = static_cast<int>(std::min<int64_t>(block.getNumSamples(), end - start));
        mixer.render(project, block.getArrayOfWritePointers(), 2, count, start);
        for (int offset = 0; offset < count;)
        {
            const auto frame = start + offset;
            const auto size = std::min(count - offset, framesPerPoint - static_cast<int>(frame % framesPerPoint));
            waveform.points[static_cast<size_t>(frame / framesPerPoint)].include(block, offset, size);
            offset += size;
        }
    }
    return waveform;
}
