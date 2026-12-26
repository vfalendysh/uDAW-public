#pragma once

#include "GroupRouting.h"
#include "InternalRecording.h"
#include "Mixer.h"
#include "InsertActions.h"
#include "RecordingDevices.h"
#include "../Shared/Ui/UiLanguage.h"

namespace studio
{
struct SignalPath
{
    static juce::String arrow() { return juce::String::charToString(0x2192); }
    struct Line
    {
        juce::String text;
        bool dim = false;
        bool operator==(const Line&) const = default;
    };
    struct Stage
    {
        juce::String title;
        std::vector<Line> lines;
        juce::StringArray filePaths;
        bool operator==(const Stage&) const = default;
        void add(juce::String value, bool dim = false) { lines.push_back({std::move(value), dim}); }
    };
    struct Strip
    {
        juce::Uuid id;
        juce::String name;
        std::array<Stage, 4> stages;
        bool master = false, audible = true;
        juce::Uuid group = juce::Uuid::null();
        bool operator==(const Strip&) const = default;
    };
    struct Devices
    {
        juce::String output, channels;
        int volume = 100;
        std::bitset<64> armed;
        std::array<juce::String, 64> inputProblems;
    };

    std::vector<Strip> strips;
    bool operator==(const SignalPath&) const = default;

    static SignalPath build(const Session::SignalInspection& inspection, const Devices& devices)
    {
        SignalPath path;
        const auto& project = inspection.project;
        const GroupRouting routing(project);
        const auto bypass = Mixer::monitorBypass(project, inspection.align, inspection.lowLatency);
        const auto count = project.tracks.size();
        std::array<ClipUsage, 64> clips;
        std::array<juce::StringArray, 64> groupInputs;
        juce::StringArray masterInputs;
        for (const auto& clip : project.clips)
        {
            const auto index = static_cast<size_t>(clip.track);
            if (index >= count || !clip.source) continue;
            const auto lane = project.tracks[index].frozen ? Clip::frozenLane
                : clip.track == inspection.auditionTrack ? inspection.auditionLane : 0;
            if (clip.lane == lane && !clip.muted) clips[index].add(clip);
        }
        bool reverb = false, delay = false;
        bool reverbAssigned = false, delayAssigned = false;
        const auto available = [&](const Track& track, float amount, float level, bool audible) {
            return amount > 0 && level > 0 && audible && track.mix.effectsEnabled &&
                project.master.mix.effectsEnabled && !project.master.mix.muted;
        };
        const auto routeName = [](const Track& track, bool audible) {
            return audible ? track.name : withState(track.name, "Silent");
        };
        for (size_t i = 0; i < count; ++i)
        {
            const auto& track = project.tracks[i];
            const auto bus = routing.destination[i];
            auto& inputs = bus < 0 ? masterInputs : groupInputs[static_cast<size_t>(bus)];
            inputs.add(routeName(track, routing.audible[i]));
            for (size_t slot = 0; slot < BusSend::maxSlots; ++slot)
                if (const auto target = routing.sendTargets[i][slot]; target >= 0)
                    groupInputs[static_cast<size_t>(target)].add(track.name + separator() + tr("Send"));
            reverbAssigned |= track.mix.sharedReverbSend > 0;
            delayAssigned |= track.mix.sharedDelaySend > 0;
            reverb |= available(track, track.mix.sharedReverbSend, project.master.mix.sharedReverbReturn, routing.audible[i]);
            delay |= available(track, track.mix.sharedDelaySend, project.master.mix.sharedDelayReturn, routing.audible[i]);
        }
        for (size_t row = 0; row < count; ++row)
        {
            const auto i = routing.order[row];
            const auto& track = project.tracks[i];
            const auto bus = routing.destination[i];
            Strip strip {track.id, track.name, {}, false, routing.audible[i]};
            if (bus >= 0) strip.group = project.tracks[static_cast<size_t>(bus)].id;
            auto& source = strip.stages[0];
            source.title = tr(track.isGroup ? "Group sum" : track.isMidi ? "MIDI sources" : "Audio sources");
            if (track.isGroup)
                addNames(source, groupInputs[i], "No tracks routed here");
            else if (track.isMidi)
            {
                const auto lane = static_cast<int>(i) == inspection.auditionTrack ? inspection.auditionLane : 0;
                const auto patterns = std::count_if(project.midiClips.begin(), project.midiClips.end(),
                    [&](const MidiClip& clip) { return clip.track == track.id && clip.takeLane == lane && !clip.muted; });
                if (patterns > 0) source.add(trf("MIDI clips ({0})", {juce::String(static_cast<int>(patterns))}));
                if (track.midiInput.isNotEmpty())
                    source.add(track.midiInputName.isEmpty() ? track.midiInput : track.midiInputName,
                               devices.inputProblems[i].isNotEmpty());
                if (inspection.recordings.test(i)) source.add(tr("Recording") + transition() + tr("MIDI clip"));
                if (source.lines.empty()) source.add(tr("No input selected"), true);
            }
            else
                addAudioSource(source, track, clips[i], inspection, devices, i);
            addEffects(strip.stages[1], track, bypass.tracks[i]);
            if (!track.dynamicsKey.isNull())
                if (const auto key = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& source) {
                        return source.id == track.dynamicsKey;
                    }); key != project.tracks.end())
                    strip.stages[1].add(tr("Sidechain source") + separator() + key->name, routing.keySource[i].track < 0);
            addMixer(strip.stages[2], track, routing.audible[i], false);
            auto& output = strip.stages[3];
            output.title = tr("Routing");
            output.add(arrow() + " " + (bus < 0 ? tr("Master") : project.tracks[static_cast<size_t>(bus)].name), !strip.audible);
            if (track.mix.sharedReverbSend > 0)
                output.add(branch() + tr("Reverb send") + " " + percent(track.mix.sharedReverbSend),
                           !available(track, track.mix.sharedReverbSend, project.master.mix.sharedReverbReturn, strip.audible));
            if (track.mix.sharedDelaySend > 0)
                output.add(branch() + tr("Delay send") + " " + percent(track.mix.sharedDelaySend),
                           !available(track, track.mix.sharedDelaySend, project.master.mix.sharedDelayReturn, strip.audible));
            for (size_t slot = 0; slot < BusSend::maxSlots; ++slot)
            {
                const auto& send = track.sends[slot];
                if (send.bus.isNull()) continue;
                const auto target = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& busTrack) {
                    return busTrack.id == send.bus;
                });
                if (target != project.tracks.end())
                    output.add(branch() + target->name + " " + percent(send.gain) + " (" + tr(send.pointName()) + ")",
                               routing.sendTargets[i][slot] < 0);
            }
            path.strips.push_back(std::move(strip));
        }
        const auto& master = project.master;
        Strip strip {master.id, tr("Master"), {}, true, !master.mix.muted};
        auto& sum = strip.stages[0];
        sum.title = tr("Master sum");
        addNames(sum, masterInputs, "No tracks routed here");
        if (reverbAssigned)
            sum.add(branch() + tr("Reverb return") + " " + percent(master.mix.sharedReverbReturn), !reverb);
        if (delayAssigned)
            sum.add(branch() + tr("Delay return") + " " + percent(master.mix.sharedDelayReturn), !delay);
        addEffects(strip.stages[1], master, bypass.master);
        addMixer(strip.stages[2], master, !master.mix.muted, true);
        auto& output = strip.stages[3];
        output.title = tr("Playback device");
        if (devices.output.isEmpty())
            output.add(tr("No playback device"), true);
        else
        {
            output.add(tr("Output clipping"));
            if (inspection.playbackRate != inspection.workingRate)
                output.add(tr("Sample rate") + separator() + juce::String(inspection.workingRate) + transition() +
                           juce::String(inspection.playbackRate) + " Hz");
            output.add(tr("Output volume") + " " + percent(devices.volume / 100.0f), devices.volume == 0);
            output.add(arrow() + " " + devices.output);
            if (devices.channels.isNotEmpty()) output.add(devices.channels);
        }
        path.strips.push_back(std::move(strip));
        return path;
    }

private:
    struct ClipUsage
    {
        int count = 0;
        juce::StringArray files, paths;
        bool trim = false, gain = false, envelope = false, fades = false, polarity = false, loop = false, tempo = false;
        bool offlineFx = false, compound = false;
        void add(const Clip& clip)
        {
            ++count;
            const auto& file = clip.source->backingFile;
            const auto name = file != juce::File{} ? file.getFileName() : clip.displayName();
            if (files.size() < 6) files.addIfNotAlreadyThere(name);
            if (paths.size() < 16 && file != juce::File{}) paths.addIfNotAlreadyThere(file.getFullPathName());
            trim |= clip.in != 0 || clip.out + 1e-6 < clip.source->duration();
            gain |= clip.gain != 1;
            envelope |= !clip.gainEnvelope.empty();
            fades |= clip.fadeIn > 0 || clip.fadeOut > 0;
            polarity |= clip.invertedPolarity;
            loop |= clip.loop.has_value();
            tempo |= clip.loop && clip.loop->followsTempo();
            offlineFx |= clip.offlineFx != nullptr;
            compound |= clip.compound != nullptr;
        }
    };

    static juce::String transition() { return " " + arrow() + " "; }
    static juce::String separator() { return " " + juce::String::charToString(0xb7) + " "; }
    static juce::String branch() { return juce::String::charToString(0x21b3) + " "; }
    static juce::String withState(const juce::String& value, const char* state) { return value + separator() + tr(state); }
    static juce::String percent(float amount) { return juce::String(juce::roundToInt(100 * amount)) + "%"; }
    static juce::String decibels(float db) { return juce::Decibels::toString(db, 1); }

    static void addNames(Stage& stage, const juce::StringArray& names, const char* empty)
    {
        constexpr int shown = 4;
        if (names.isEmpty()) stage.add(tr(empty), true);
        for (int i = 0; i < std::min(shown, names.size()); ++i) stage.add(names[i]);
        if (names.size() > shown) stage.add(trf("{0} more", {juce::String(names.size() - shown)}), true);
        if (names.size() > shown) stage.filePaths.addArray(names);
    }

    static void addAudioSource(Stage& source, const Track& track, const ClipUsage& clips,
                               const Session::SignalInspection& inspection, const Devices& devices, size_t index)
    {
        if (clips.count > 0)
        {
            source.add(trf(track.frozen ? "Frozen audio ({0})" : "Audio clips ({0})", {juce::String(clips.count)}));
            addNames(source, clips.files, "No audio clips");
            source.filePaths.addArray(clips.paths);
            const auto add = [&](bool enabled, const char* name) {
                if (enabled) source.add(tr(name));
            };
            add(clips.tempo, "Tempo follow");
            add(clips.loop && !clips.tempo, "Audio loop");
            add(clips.trim, "Clip trim");
            add(clips.polarity, "Polarity");
            add(clips.gain || clips.envelope, clips.envelope ? "Clip gain and envelope" : "Clip gain");
            add(clips.fades, "Fades");
            add(clips.offlineFx, "Rendered clip effects");
            add(clips.compound, "Compound audio clip");
        }
        if (track.hasInternalInput() && !track.frozen)
        {
            const auto row = internalInputTrack(inspection.project.tracks, track.internalInputSource);
            const auto name = row < 0 ? tr("Internal source unavailable") : inspection.project.tracks[static_cast<size_t>(row)].name;
            source.add(tr("Internal post-pan") + separator() + name, row < 0);
            source.add(tr(inspection.recordings.test(index) ? "Recording" : "Listen through the source mix"),
                       !inspection.recordings.test(index));
        }
        if (!track.inputDevice.isEmpty() && !track.frozen)
        {
            const bool monitor = inspection.monitors.test(index);
            const bool recording = inspection.recordings.test(index);
            const auto& problem = devices.inputProblems[index];
            const auto input = track.inputDevice == RecordingDevices::defaultInput ? tr("Windows default")
                : track.inputDevice == RecordingDevices::loopbackInput ? tr(RecordingDevices::loopbackInput) : track.inputDevice;
            auto channel = tr("Ch") + " " + juce::String(track.inputChannel + 1);
            if (track.usesInputPair()) channel += " + " + juce::String(track.inputChannel + 2);
            if (track.duplicateInput) channel += " (" + tr("L + R") + ")";
            source.add(input + "  /  " + channel, problem.isNotEmpty());
            if (problem.isNotEmpty()) source.add(tr(problem), true);
            const auto* effect = track.inputEffect == InputEffect::peakCap ? "Peak Cap (-3 dB)" : "Soft Drive";
            if (track.inputEffect != InputEffect::none)
                source.add(tr("Input FX") + separator() + tr(effect), !monitor && !recording);
            source.add(tr(monitor ? "Live monitor" : "Monitor inactive"), !monitor);
            if (problem.isEmpty() || recording)
            {
                const auto print = track.recordedInputEffect() != InputEffect::none;
                const auto capture = print ? tr("Input FX") + transition() + "WAV" : tr("Dry WAV");
                source.add(tr(recording ? "Recording" : devices.armed.test(index) ? "Armed" : "Record") + transition() + capture +
                           separator() + juce::String(inspection.recordingRate) + " Hz",
                           !recording && !devices.armed.test(index));
            }
        }
        if (source.lines.empty()) source.add(tr("No audio source"), true);
    }

    static void addEffects(Stage& stage, const Track& track, uint16_t skipped)
    {
        stage.title = tr("Transformers");
        if (track.isMidi)
        {
            const auto* synth = track.synth ? "Synth" : track.drumKit ? "Drum kit"
                : track.sampleInstrument ? "Sampler" : "Built-in instrument";
            if (track.instrument)
            {
                const auto& instrument = *track.instrument;
                stage.add(!instrument.live ? withState(instrument.name, "Unavailable")
                    : instrument.bypassed ? withState(instrument.name, "Bypassed") : instrument.name,
                    !instrument.live || instrument.bypassed);
            }
            else stage.add(tr(synth));
        }
        const auto& mix = track.mix;
        if (track.frozen) stage.add(tr("Frozen track processing"), true);
        else if (!mix.effectsEnabled) stage.add(tr("Channel FX bypassed"), true);
        const bool fx = mix.effectsEnabled && !track.frozen;
        const auto addAutomation = [&](AutomationStage placement) {
            juce::StringArray names;
            for (size_t field = 0; field < automationParameterNames.size(); ++field)
            {
                const auto parameter = automationParameter(placement, static_cast<AutomationParameter>(field));
                if (!track.activeAutomation(parameter).empty() && (field < 2 || fx))
                    names.add(tr(automationParameterNames[field]));
            }
            if (!names.isEmpty())
                stage.add(tr(automationStageNames[static_cast<size_t>(placement)]) + separator() + names.joinIntoString(", "), track.frozen);
        };
        addAutomation(AutomationStage::preFx);
        if (track.guitarRig)
        {
            const auto& rig = *track.guitarRig;
            juce::StringArray chain;
            for (const auto pedal : rig.order)
                if ((rig.pedals & (1 << pedal)) != 0) chain.add(tr(GuitarRig::pedalNames[static_cast<size_t>(pedal)]));
            chain.add(tr(GuitarRig::amps[static_cast<size_t>(rig.amp)]));
            chain.add(tr(GuitarRig::cabinets[static_cast<size_t>(rig.cabinet)]));
            chain.add(tr(GuitarRig::microphones[static_cast<size_t>(rig.microphone)]));
            stage.add(tr("Legacy guitar rig") + separator() + chain.joinIntoString(transition()), !fx);
        }
        const auto addMixerEffects = [&] {
            const auto automated = [&](AutomationParameter field) { return !track.activeAutomation(field).empty(); };
            const auto macro = [&](size_t i) { return track.patchMacros && track.patchMacros->values[i] != 0.5f; };
            if (mix.graphicEq.enabled)
                stage.add(tr("Graphic EQ"), !fx);
            else if (mix.eq != 0 || automated(AutomationParameter::tone) || macro(0))
                stage.add(tr("Tone") + " " + decibels(mix.eq), !fx);
            for (const auto processor : mix.dynamics.order)
            {
                if (!mix.dynamics[processor].enabled) continue;
                const auto quick = processor == DynamicsProcessor::compressor && mix.dynamics.quick;
                if (!quick || mix.compression != 0 || automated(AutomationParameter::compression) || macro(3))
                    stage.add(tr(quick ? "Quick Comp." : DynamicsSettings::names[DynamicsSettings::index(processor)]), !fx);
            }
            if (mix.reverb > 0 || automated(AutomationParameter::reverb) || macro(2))
                stage.add(tr("Reverb") + " " + percent(mix.reverb), !fx);
        };
        const auto staged = track.hasStagedAutomation();
        if (!staged) addMixerEffects();
        for (size_t i = 0; i < track.plugins.size(); ++i)
        {
            const auto& plugin = track.plugins[i];
            const auto* status = !plugin.live ? "Unavailable" : plugin.bypassed || !fx ? "Bypassed"
                : (skipped & (1u << i)) != 0 ? "Skipped for monitoring" : nullptr;
            const auto title = insertDisplayName(plugin);
            stage.add(status ? withState(title, status) : title, status != nullptr);
        }
        if (staged)
        {
            addAutomation(AutomationStage::postFx);
            addMixerEffects();
        }
        if (stage.lines.empty()) stage.add(tr("No active transformers"), true);
    }

    static void addMixer(Stage& stage, const Track& track, bool audible, bool master)
    {
        stage.title = tr(master ? "Master mixer" : track.isGroup ? "Group mixer" : "Track mixer");
        if (track.hasGainAutomation()) stage.add(tr("Gain automation"));
        stage.add(tr("Fader") + " " + decibels(juce::Decibels::gainToDecibels(track.mix.gain)));
        const auto pan = track.mix.pan;
        auto balance = pan == 0 ? tr("Center") : tr(pan < 0 ? "Left" : "Right") + " " + percent(std::abs(pan));
        if (!track.activeAutomation(AutomationParameter::balance).empty())
            balance = withState(balance, "Automation");
        stage.add(tr("Pan / Balance") + separator() + balance);
        if (track.mix.muted) stage.add(tr("Muted"), true);
        else if (!audible) stage.add(tr("Silent"), true);
        if (track.mix.solo) stage.add(tr("Solo"));
    }
};
}
