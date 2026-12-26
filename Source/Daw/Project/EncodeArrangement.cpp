#include "ProjectInternal.h"
#include "../HostModulation.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include <algorithm>

namespace udaw::project
{
static void encodeAutomation(const Track& track, juce::DynamicObject& data, size_t lanes)
{
    if (track.mix.gainAutomationReference != 1)
        data.setProperty("gainAutomationReference", track.mix.gainAutomationReference);
    for (size_t lane = 0; lane < lanes; ++lane)
    {
        juce::Array<juce::var> points;
        for (const auto& point : track.automation[lane])
            points.add(juce::var(juce::Array<juce::var>{point.time, static_cast<double>(point.value)}));
        if (!points.isEmpty())
            data.setProperty(automationFields[lane].property, juce::var(points));
    }
    if (track.automationVisibility)
        data.setProperty("automationVisibility", static_cast<int>(*track.automationVisibility));
    if (const auto hidden = track.hiddenAutomationLanes & ((1u << lanes) - 1u); hidden != 0)
        data.setProperty("hiddenAutomationLanes", static_cast<int>(hidden));
    juce::Array<juce::var> laneSettings;
    for (size_t lane = 0; lane < lanes; ++lane)
    {
        const auto& settings = track.automationLanes[lane];
        if (settings != AutomationLaneSettings{})
            laneSettings.add(juce::Array<juce::var>{static_cast<int>(lane), settings.height, settings.compact,
                settings.bypassed, static_cast<int>(settings.shape)});
    }
    if (!laneSettings.isEmpty())
        data.setProperty("automationLaneSettings", laneSettings);
}

juce::String encodeArrangement(const Arrangement& project, const AssetPathResolver& assetPath, PluginStateAssets& states, juce::var& result)
{
    juce::Array<juce::var> rows, tracks, markers;
    for (const auto& track : project.tracks)
    {
        const auto& mix = track.mix;
        juce::Array<juce::var> chain;
        if (const auto error = encodeInserts(track, chain, &states); error.isNotEmpty())
            return error;
        const auto extendedBadge = track.badge >= TrackBadge::loop;
        auto row = object({{"name", track.name}, {"gain", mix.gain}, {"pan", mix.pan},
                           {"eq", mix.eq}, {"compression", mix.compression}, {"reverb", mix.reverb},
                           {"muted", mix.muted}, {"solo", mix.solo}, {"input", track.inputDevice},
                           {"channel", track.inputChannel}, {"plugins", juce::var(chain)},
                           {"effectsEnabled", mix.effectsEnabled}, {"colour", track.colourIndex},
                           {"id", track.id.toString()}, {"badge", static_cast<int>(extendedBadge ? TrackBadge::initial : track.badge)},
                           {"monitor", track.monitor}, {"recordOffset", track.recordingOffset}, {"frozen", track.frozen},
                           {"colourPreset", track.colourPreset}});
        auto* data = row.getDynamicObject();
        // Older readers validate the original badge field against the first 25 icons.
        if (extendedBadge) data->setProperty("extendedBadge", static_cast<int>(track.badge));
        if (track.isGroup)
            data->setProperty("group", true);
        if (track.autoScore)
        {
            juce::Array<juce::var> notes;
            for (const auto& note : *track.autoScore)
                notes.add(juce::Array<juce::var>{note.start, note.end, note.pitch});
            data->setProperty("autoScore", object({{"notes", notes}, {"visible", track.autoScoreVisible}}));
        }
        if (!track.outputGroup.isNull())
            data->setProperty("outputGroup", track.outputGroup.toString());
        juce::Array<juce::var> sends;
        for (size_t slot = 0; slot < track.sends.size(); ++slot)
            if (const auto& send = track.sends[slot]; !send.bus.isNull())
            {
                juce::Array<juce::var> attributes {static_cast<int>(slot), send.bus.toString(), static_cast<double>(send.gain)};
                if (send.point != BusSend::Point::postPan) attributes.add(static_cast<int>(send.point));
                sends.add(juce::var(std::move(attributes)));
            }
        if (!sends.isEmpty()) data->setProperty("busSends", std::move(sends));
        if (track.cueSends != CueSends{})
        {
            juce::Array<juce::var> values;
            for (const auto& send : track.cueSends)
                values.add(juce::Array<juce::var>{send.level, send.pan});
            data->setProperty("cueSends", values);
        }
        if (!track.dynamicsKey.isNull())
        {
            data->setProperty("dynamicsKey", track.dynamicsKey.toString());
            if (track.dynamicsKeyTap != studio::SidechainTap::preEffects)
                data->setProperty("dynamicsKeyTap", static_cast<int>(track.dynamicsKeyTap));
        }
        if (!track.editGroup.isNull())
            data->setProperty("editGroup", track.editGroup.toString());
        if (track.editLock != EditLock::none)
            data->setProperty("editLock", static_cast<int>(track.editLock));
        encodeGraphicEq(*data, mix.graphicEq);
        encodeDynamics(*data, mix.dynamics);
        if (track.stereoInput)
            data->setProperty("stereoInput", true);
        if (track.hasInternalInput())
            data->setProperty("internalInputSource", track.internalInputSource.toString());
        if (track.duplicateInput)
            data->setProperty("duplicateInput", true);
        if (mix.sharedReverbSend != 0)
            data->setProperty("sharedReverbSend", mix.sharedReverbSend);
        if (mix.sharedDelaySend != 0)
            data->setProperty("sharedDelaySend", mix.sharedDelaySend);
        if (track.inputEffect != InputEffect::none)
        {
            data->setProperty("inputEffect", static_cast<int>(track.inputEffect));
            data->setProperty("printInputEffect", track.printInputEffect);
        }
        if (track.guitarRig)
        {
            const auto& rig = *track.guitarRig;
            data->setProperty("guitarRig", object({
                {"models", encodeNumbers(std::array{rig.amp, rig.cabinet, rig.microphone, rig.pedals})},
                {"levels", encodeNumbers(std::array{rig.gain, rig.tone, rig.level})},
                {"order", encodeNumbers(rig.order)}, {"amounts", encodeNumbers(rig.amounts)}
            }));
        }
        if (track.hostMacros) data->setProperty("hostMacros", studio::encodeHostMacros(*track.hostMacros));
        if (track.patchMacros)
        {
            const auto& patch = *track.patchMacros;
            juce::Array<juce::var> corners;
            for (const auto& corner : patch.corners) corners.add(encodeNumbers(corner));
            data->setProperty("macros", object({{"values", encodeNumbers(patch.values)},
                {"corners", corners}, {"position", encodeNumbers(std::array{patch.x, patch.y})}}));
        }
        if (track.isMidi)
        {
            data->setProperty("midiInput", track.midiInput);
            data->setProperty("midiInputName", track.midiInputName);
            if (track.midiScaleLock != studio::ScaleLockMode::highlight)
                data->setProperty("midiScaleLock", static_cast<int>(track.midiScaleLock));
            if (!track.midiProcessors.slots.empty() || track.midiProcessors.tap != studio::MidiProcessorSettings::Tap::raw)
            {
                juce::Array<juce::var> processors;
                for (const auto& slot : track.midiProcessors.slots)
                    processors.add(object({{"id", slot.id.toString()}, {"type", slot.type},
                                           {"bypassed", slot.bypassed}, {"state", slot.state}}));
                data->setProperty("midiProcessing", object({{"slots", processors},
                    {"recordProcessed", track.midiProcessors.tap == studio::MidiProcessorSettings::Tap::processed}}));
            }
            if (track.followSectionTranspose)
                data->setProperty("followSectionTranspose", true);
            if (track.instrument)
            {
                juce::var instrument;
                if (const auto error = encodePlugin(*track.instrument, instrument, &states); error.isNotEmpty())
                    return error;
                data->setProperty("instrument", std::move(instrument));
            }
            if (track.synth)
                data->setProperty("synth", encodeSynth(*track.synth));
            if (track.sampleInstrument)
                data->setProperty("sampler", encodeSampler(*track.sampleInstrument, assetPath));
            if (usesDrums(track))
                data->setProperty("drummer", object({{"kit", track.drumKit}, {"follow", track.drummerFollow}, {"style", track.drummerStyle}}));
        }
        encodeAutomation(track, *data, track.automation.size());
        tracks.add(std::move(row));
    }
    for (const auto& clip : project.clips)
    {
        const auto& source = *clip.source;
        const auto id = source.id.toString();
        auto row = object({{"source", id}, {"name", source.name}, {"start", clip.start}, {"in", clip.in},
                           {"out", clip.out}, {"gain", static_cast<double>(clip.gain)}, {"muted", clip.muted},
                           {"track", clip.track}, {"fadeIn", clip.fadeIn}, {"fadeOut", clip.fadeOut}, {"lane", clip.lane}});
        if (source.disk) row.getDynamicObject()->setProperty("diskAudio", true);
        encodeTakeMetadata(*row.getDynamicObject(), clip.starred, clip.compSource);
        if (clip.fadeInOffset > 0)
            row.getDynamicObject()->setProperty("fadeInOffset", clip.fadeInOffset);
        if (clip.fadeOutOffset > 0)
            row.getDynamicObject()->setProperty("fadeOutOffset", clip.fadeOutOffset);
        if (clip.name.isNotEmpty())
            row.getDynamicObject()->setProperty("clipName", clip.name);
        if (!clip.launcherSource.isNull())
            row.getDynamicObject()->setProperty("launcherSource", clip.launcherSource.toString());
        if (clip.syncPoint)
            row.getDynamicObject()->setProperty("syncPoint", *clip.syncPoint);
        if (!clip.clipGroup.isNull())
            row.getDynamicObject()->setProperty("clipGroup", clip.clipGroup.toString());
        if (clip.editLock != EditLock::none)
            row.getDynamicObject()->setProperty("editLock", static_cast<int>(clip.editLock));
        if (clip.loop)
        {
            const auto loop = object({{"begin", clip.loop->begin}, {"end", clip.loop->end}});
            if (clip.loop->followsTempo()) loop.getDynamicObject()->setProperty("cycleBeats", clip.loop->cycleBeats);
            row.getDynamicObject()->setProperty("audioLoop", loop);
        }
        if (!clip.gainEnvelope.empty())
        {
            juce::Array<juce::var> points;
            for (const auto& point : clip.gainEnvelope)
                points.add(juce::Array<juce::var>{point.time, static_cast<double>(point.value)});
            row.getDynamicObject()->setProperty("gainEnvelope", points);
        }
        if (clip.offlineFx)
        {
            Arrangement isolated;
            isolated.tracks.push_back({"Dry audio", {}, {}, 0, {}});
            auto dry = clip.offlineFx->dry;
            dry.track = dry.lane = 0;
            dry.offlineFx.reset();
            dry.compound.reset();
            isolated.clips.push_back(std::move(dry));
            if (clip.offlineFx->beforeEdit)
                isolated.clips.push_back({clip.offlineFx->beforeEdit, 0, clip.in, clip.out});
            juce::var dryData;
            if (const auto error = encodeArrangement(isolated, assetPath, states, dryData); error.isNotEmpty()) return error;
            juce::Array<juce::var> chain;
            for (const auto& slot : clip.offlineFx->chain)
            {
                juce::var encoded;
                if (const auto error = encodePlugin(slot, encoded, &states); error.isNotEmpty()) return error;
                chain.add(std::move(encoded));
            }
            row.getDynamicObject()->setProperty("offlineFx", object({{"dry", dryData}, {"plugins", chain}}));
        }
        if (clip.hasProcessHistory())
        {
            const auto& history = *clip.processHistory;
            const auto& raw = *history.original;
            const auto& path = assetPath(raw);
            auto original = object({{"source", raw.id.toString()}, {"name", raw.name}});
            if (path.external != juce::File{}) original.getDynamicObject()->setProperty("externalAudio", path.external.getFullPathName());
            else original.getDynamicObject()->setProperty("asset", path.name);
            juce::Array<juce::var> steps;
            for (const auto& step : history.steps)
            {
                auto item = object({{"kind", static_cast<int>(step.kind)}, {"enabled", step.enabled}, {"in", step.first}, {"out", step.last}});
                auto& data = *item.getDynamicObject();
                if (step.kind == studio::ClipProcessKind::cleanup)
                {
                    data.setProperty("profileStart", step.cleanup.profileStart);
                    data.setProperty("profileLength", step.cleanup.profileLength);
                    data.setProperty("reduction", static_cast<double>(step.cleanup.reduction));
                    data.setProperty("hum", step.cleanup.hum);
                    data.setProperty("clicks", step.cleanup.clicks);
                }
                else if (step.kind == studio::ClipProcessKind::pitchEnvelope)
                {
                    juce::Array<juce::var> points;
                    for (const auto& point : step.pitchEnvelope)
                        points.add(juce::Array<juce::var>{point.position, static_cast<double>(point.semitones)});
                    data.setProperty("pitchEnvelope", std::move(points));
                }
                else
                {
                    data.setProperty("semitones", static_cast<double>(step.semitones));
                    if (const auto& detail = step.noteDetail)
                        data.setProperty("noteDetail", object({{"midi", detail->midi},
                            {"cents", static_cast<double>(detail->cents)}, {"strength", static_cast<double>(detail->strength)},
                            {"drift", static_cast<double>(detail->drift)}, {"vibrato", static_cast<double>(detail->vibrato)},
                            {"preserveTransitions", detail->preserveTransitions}}));
                }
                steps.add(std::move(item));
            }
            row.getDynamicObject()->setProperty("processHistory", object({{"original", original}, {"steps", steps}}));
        }
        if (clip.compound)
        {
            Arrangement isolated;
            isolated.tracks.push_back({"Compound events", {}, {}, 0, {}});
            isolated.clips = clip.compound->events;
            for (auto& event : isolated.clips) event.track = event.lane = 0;
            juce::var events;
            if (const auto error = encodeArrangement(isolated, assetPath, states, events); error.isNotEmpty()) return error;
            row.getDynamicObject()->setProperty("compoundAudio", object({{"origin", clip.compound->origin}, {"events", events}}));
        }
        if (clip.hasCustomFadeOrPolarity())
            row.getDynamicObject()->setProperty("clipOverrides", object({
                {"fadeInShape", static_cast<int>(clip.fadeInShape)}, {"fadeOutShape", static_cast<int>(clip.fadeOutShape)},
                {"invertedPolarity", clip.invertedPolarity}
            }));
        const auto& path = assetPath(source);
        if (path.external != juce::File{})
            row.getDynamicObject()->setProperty(path.external.hasFileExtension("wav") ? "externalWav" : "externalAudio",
                                                path.external.getFullPathName());
        else
            row.getDynamicObject()->setProperty("asset", path.name);
        rows.add(std::move(row));
    }
    for (const auto& marker : project.markers)
    {
        auto value = object({{"name", marker.name}, {"time", marker.time}});
        if (marker.end) value.getDynamicObject()->setProperty("end", *marker.end);
        markers.add(std::move(value));
    }

    juce::Array<juce::var> masterChain;
    if (const auto error = encodeInserts(project.master, masterChain, &states); error.isNotEmpty())
        return error;
    const auto& master = project.master.mix;
    const auto masterEffects = object({{"eq", master.eq}, {"compression", master.compression}, {"reverb", master.reverb},
                                       {"effectsEnabled", master.effectsEnabled}, {"plugins", juce::var(masterChain)}});
    encodeGraphicEq(*masterEffects.getDynamicObject(), master.graphicEq);
    encodeDynamics(*masterEffects.getDynamicObject(), master.dynamics);
    encodeAutomation(project.master, *masterEffects.getDynamicObject(), masterAutomationLaneCount);
    if (master.sharedReverbReturn != 1)
        masterEffects.getDynamicObject()->setProperty("sharedReverbReturn", master.sharedReverbReturn);
    if (master.sharedDelayReturn != 1)
        masterEffects.getDynamicObject()->setProperty("sharedDelayReturn", master.sharedDelayReturn);
    result = object({{"clips", juce::var(rows)},
                                  {"tracks", juce::var(tracks)}, {"master", master.gain}, {"bpm", project.bpm},
                                  {"beatsPerBar", project.signature.numerator}, {"beatUnit", project.signature.denominator},
                                  {"masterBalance", master.pan}, {"masterMuted", master.muted}, {"masterEffects", masterEffects},
                                  {"rangeStart", project.range.start}, {"rangeEnd", project.range.end}, {"markers", juce::var(markers)}});
    studio::saveVcaGroups(*result.getDynamicObject(), project.vcaGroups);
    if (project.hostModulation)
        result.getDynamicObject()->setProperty("hostModulation", studio::encodeHostModulation(*project.hostModulation));
    if (project.clipLauncher)
        result.getDynamicObject()->setProperty("clipLauncher", encodeClipLauncher(*project.clipLauncher, assetPath));
    if (project.master.colourPreset >= 0)
        result.getDynamicObject()->setProperty("masterColourPreset", project.master.colourPreset);
    if (project.cueMasters != defaultCueMasters)
        result.getDynamicObject()->setProperty("cueMasters", juce::Array<juce::var>{project.cueMasters[0], project.cueMasters[1]});
    if (!project.hardwareInsert.track.isNull())
        result.getDynamicObject()->setProperty("hardwareInsert", encodeHardwareInsert(project.hardwareInsert));
    if (project.outputControl != OutputControl{})
    {
        const auto& control = project.outputControl;
        juce::Array<juce::var> mixes;
        for (const auto& mix : control.mixes)
        {
            juce::Array<juce::var> sources;
            for (const auto& source : mix.sources)
                sources.add(object({{"track", source.track.toString()}, {"point", static_cast<int>(source.point)},
                                    {"level", source.level}, {"pan", source.pan}}));
            mixes.add(object({{"channel", mix.firstChannel}, {"level", mix.level}, {"click", mix.click}, {"sources", sources}}));
        }
        result.getDynamicObject()->setProperty("outputControl",
            object({{"enabled", control.enabled}, {"device", control.device}, {"mixes", mixes}}));
    }
    if (!project.tempoChanges.empty())
    {
        juce::Array<juce::var> changes;
        for (const auto& change : project.tempoChanges)
        {
            const auto encoded = object({{"bar", change.bar}, {"bpm", change.bpm},
                {"beatsPerBar", change.meter.numerator}, {"beatUnit", change.meter.denominator}});
            const auto& section = change.overrides;
            if (section != SectionOverrides{})
                encoded.getDynamicObject()->setProperty("overrides", object({
                    {"inheritTempo", section.inheritTempo}, {"inheritMeter", section.inheritMeter}, {"endBpm", section.endBpm},
                    {"key", section.key.root}, {"scale", section.key.scale}, {"swing", section.swing},
                    {"clickSubdivision", section.clickSubdivision}, {"clickAccents", section.clickAccents},
                    {"transpose", section.transpose}
                }));
            changes.add(encoded);
        }
        result.getDynamicObject()->setProperty("tempoChanges", juce::var(changes));
    }
    if (!project.midiClips.empty())
    {
        juce::Array<juce::var> midiClips;
        for (const auto& clip : project.midiClips)
            midiClips.add(encodeMidiClip(clip));
        result.getDynamicObject()->setProperty("midiClips", juce::var(midiClips));
    }
    if (!project.chords.empty())
    {
        juce::Array<juce::var> chords;
        for (const auto& chord : project.chords)
            chords.add(juce::Array<juce::var>{chord.beat, chord.root, chord.quality});
        result.getDynamicObject()->setProperty("chords", juce::var(chords));
    }
    if (!project.trackAlternatives.empty())
    {
        juce::Array<juce::var> alternatives;
        for (const auto& [id, choices] : project.trackAlternatives)
        {
            const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& row) { return row.id == id; });
            if (track == project.tracks.end()) return "A track alternative is missing its track.";
            juce::Array<juce::var> stored;
            for (const auto& choice : choices.stored)
            {
                Arrangement isolated;
                isolated.bpm = 300;
                isolated.tracks.emplace_back();
                isolated.tracks.front().id = id;
                isolated.tracks.front().name = track->name;
                isolated.tracks.front().isMidi = track->isMidi;
                isolated.clips = choice.content->audio;
                isolated.midiClips = choice.content->midi;
                juce::var content;
                if (const auto error = encodeArrangement(isolated, assetPath, states, content); error.isNotEmpty()) return error;
                auto entry = object({{"name", choice.name}, {"content", content}});
                if (!choice.compGroup.isNull()) entry.getDynamicObject()->setProperty("compGroup", choice.compGroup.toString());
                stored.add(std::move(entry));
            }
            auto entry = object({{"track", id.toString()}, {"active", choices.activeName}, {"stored", stored}});
            if (choices.lastRecordingTake > 0) entry.getDynamicObject()->setProperty("lastRecordingTake", choices.lastRecordingTake);
            alternatives.add(std::move(entry));
        }
        result.getDynamicObject()->setProperty("trackAlternatives", alternatives);
    }
    if (project.folderHistory)
    {
        ProjectView view;
        view.trackFolders = *project.folderHistory;
        const auto encoded = encodeProjectView(view);
        result.getDynamicObject()->setProperty("folderHistory", encoded.getProperty("trackFolders", {}));
    }
    return {};
}
}
