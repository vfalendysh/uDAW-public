#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/BuiltIn/ModularSynth.h"
#include "../../../Inserts/PulseGrid/PulseGrid.h"
#include <cmath>

namespace plugin_tests
{
int PluginCases::testPluginState()
{
    {
        using Synth = studio::ModularSynth;
        const auto description = Synth::description();
        PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error, true);
        if (!slot.live) return 1510;
        auto& synth = static_cast<Synth&>(*slot.live->instance);
        std::array<float, 512> left {}, right {};
        juce::MidiBuffer midi;
        const auto audition = [&](bool run, std::vector<float>& trace) {
            slot.live->reset();
            synth.setRunning(run);
            trace.clear();
            double energy = 0;
            for (int offset = 0; offset < 24576; offset += 512)
            {
                left.fill(0);
                right.fill(0);
                slot.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}}, &midi, {}, nullptr, nullptr, false);
                for (auto sample : left) energy += sample * sample;
                trace.insert(trace.end(), left.begin(), left.end());
            }
            return energy;
        };
        std::vector<float> dry, modulated;
        if (audition(false, dry) != 0 || audition(true, dry) < 0.5 || synth.playingStep() < 3) return 1511;
        synth.connect(2, 1);
        const auto patchedEnergy = audition(true, modulated);
        double difference = 0;
        for (size_t i = 0; i < dry.size(); ++i)
        {
            const auto delta = dry[i] - modulated[i];
            difference += delta * delta;
        }
        if (!std::isfinite(patchedEnergy) || difference < 0.05) return 1512;
        synth.setStep(0, {48, true, true, true});
        synth.setStep(4, {36, false, false, false});
        const auto selected = synth.step(0);
        slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
        const auto recalled = PluginRuntime::load(slot, 48000, false, error, true);
        if (!recalled || recalled->captureState() != *slot.savedState) return 1513;
        const auto& reopened = static_cast<const Synth&>(*recalled->instance);
        if (reopened.isRunning() || reopened.step(0) != selected || reopened.step(4).enabled || reopened.connection(2) != 1)
            return 1513;
        {
            auto editor = slot.live->createEditor();
            if (!editor) return 4531;
            synth.setRunning(true);
            synth.audition(48);
        }
        if (synth.isRunning()) return 4532;
        {
            auto editor = slot.live->createEditor();
            if (!editor || synth.isRunning()) return 4533;
        }
        slot.live->reset();
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(100)), 0);
        slot.live->process(left.data(), right.data(), 512, 12000, 48000, {120, {}, {}}, &midi, {}, nullptr, nullptr, true);
        if (synth.playingStep() != 2 || synth.level() < 0.001f) return 1514;
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
        slot.live->process(left.data(), right.data(), 512, 12512, 48000, {120, {}, {}}, &midi, {}, nullptr, nullptr, true);
        if (synth.playingStep() != -1) return 1514;
    }
    {
        using DrumMachine = studio::PulseGrid;
        const auto preview = [](int blockSize, bool mono) {
            DrumMachine drum;
            auto layout = drum.getBusesLayout();
            if (mono) layout.outputBuses.set(0, juce::AudioChannelSet::mono());
            if (!drum.setBusesLayout(layout)) return std::vector<float>{};
            constexpr int rate = 8192;
            drum.prepareToPlay(rate, blockSize);
            *drum.tempo = 120;
            *drum.swing = 0;
            *drum.patternOrder = 2;
            drum.clearPattern(0);
            drum.clearPattern(1);
            drum.setStep(0, 1, 0, true);
            drum.setRunning(true);
            juce::AudioBuffer<float> audio(mono ? 1 : 2, blockSize);
            juce::MidiBuffer midi;
            std::vector<float> result;
            // The first complete two-bank cycle ends at frame 32768.
            constexpr int frames = 32768 + 1024;
            result.reserve(frames);
            for (int start = 0; start < frames;)
            {
                const auto count = std::min(blockSize, frames - start);
                juce::AudioBuffer<float> buffer(audio.getArrayOfWritePointers(), audio.getNumChannels(), count);
                drum.processBlock(buffer, midi);
                for (int i = 0; i < count; ++i)
                    result.push_back(mono ? buffer.getSample(0, i)
                                          : .5f * (buffer.getSample(0, i) + buffer.getSample(1, i)));
                start += count;
            }
            return result;
        };
        const auto aligned = preview(512, false);
        if (aligned.empty() || std::none_of(aligned.begin() + 32768, aligned.end(), [](float x) { return x != 0; }) ||
            aligned != preview(511, false) || aligned != preview(511, true)) return 1577;

        // Some hosts report transport and tempo without PPQ position. Silent
        // callbacks must still advance the fallback clock before a gate opens.
        struct NoPpqPlayHead final : juce::AudioPlayHead
        {
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo position;
                position.setIsPlaying(true);
                position.setBpm(120.0);
                return position;
            }
        } playhead;
        for (const bool gated : {false, true})
        {
            DrumMachine drums;
            drums.prepareToPlay(48000, 1024);
            drums.setPlayHead(&playhead);
            drums.clearPattern(0);
            drums.setStep(0, 0, 0, true);
            *drums.patternOrder = 0;
            juce::AudioBuffer<float> audio(2, 1024);
            juce::MidiBuffer hits;
            const auto note = gated ? DrumMachine::gateNote : 36;
            hits.addEvent(juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(100)), 0);
            if (gated) hits.addEvent(juce::MidiMessage::noteOn(2, note, static_cast<juce::uint8>(100)), 0);
            hits.addEvent(juce::MidiMessage::allSoundOff(2), 128);
            hits.addEvent(juce::MidiMessage::allSoundOff(1), 512);
            drums.processBlock(audio, hits);
            if (audio.getMagnitude(0, 128, 384) < 0.001f || audio.getMagnitude(0, 512, 512) != 0) return 1579;
        }
        DrumMachine fallback;
        fallback.setPlayHead(&playhead);
        fallback.prepareToPlay(8192, 512);
        *fallback.swing = 0;
        *fallback.patternOrder = 0;
        fallback.clearPattern(0);
        fallback.clearPattern(1);
        fallback.setStep(0, 0, 2, true);
        juce::AudioBuffer<float> silent(2, 512);
        juce::MidiBuffer events;
        for (int i = 0; i < 4; ++i)
        {
            silent.clear();
            fallback.processBlock(silent, events);
            if (silent.getMagnitude(0, 512) != 0 || fallback.playingStep() != -1) return 1578;
        }
        events.addEvent(juce::MidiMessage::noteOn(1, DrumMachine::gateNote, static_cast<juce::uint8>(100)), 0);
        silent.clear();
        fallback.processBlock(silent, events);
        if (fallback.playingStep() != 2 || silent.getMagnitude(0, 512) < 0.001f) return 1578;

        auto slot = dspFixture(std::make_unique<DrumMachine>());
        auto& drum = static_cast<DrumMachine&>(*slot.live->instance);
        drum.clearPattern(0);
        drum.clearPattern(1);
        drum.setStep(0, 0, 1, true);
        drum.setStep(0, DrumMachine::accentLane, 1, true);
        drum.setStep(1, 1, 0, true);
        *drum.swing = 75;
        *drum.patternOrder = 2;
        std::array<float, 251> left {}, right {};
        juce::MidiBuffer midi;
        const auto render = [&](int offset, bool playing) {
            slot.live->process(left.data(), right.data(), static_cast<int>(left.size()), offset, 48000,
                               {120, {}, {}}, &midi, {}, nullptr, nullptr, playing);
        };
        render(0, true);
        if (std::any_of(left.begin(), left.end(), [](float signal) { return signal != 0; })) return 1572;
        midi.addEvent(juce::MidiMessage::noteOn(1, DrumMachine::gateNote, static_cast<juce::uint8>(100)), 0);
        int first = -1, second = -1;
        for (int offset = 0; offset < 99000; offset += static_cast<int>(left.size()))
        {
            render(offset, true);
            midi.clear();
            for (size_t i = 0; i < left.size(); ++i)
            {
                const auto at = offset + static_cast<int>(i);
                if (std::abs(left[i]) > 0.001f && first < 0) first = at;
                if (at > 90000 && std::abs(left[i]) > 0.001f && second < 0) second = at;
            }
        }
        if (first < 9000 || first > 9030 || second < 96000 || second > 96030) return 1572;
        slot.live->reset();
        midi.addEvent(juce::MidiMessage::noteOn(1, DrumMachine::gateNote, static_cast<juce::uint8>(100)), 0);
        render(9500, true);
        if (drum.playingStep() != 1 ||
            std::any_of(left.begin(), left.end(), [](float signal) { return signal != 0; })) return 1575;
        midi.clear();
        slot.live->reset();
        midi.addEvent(juce::MidiMessage::noteOn(10, 46, static_cast<juce::uint8>(100)), 19);
        render(0, false);
        if (std::any_of(left.begin(), left.begin() + 19, [](float signal) { return signal != 0; }) ||
            std::none_of(left.begin() + 19, left.end(), [](float signal) { return std::abs(signal) > 0.001f; })) return 1573;
        auto session = std::make_unique<Session>();
        Arrangement project;
        auto& track = project.tracks.emplace_back();
        track.isMidi = true;
        track.instrument = slot;
        auto gate = std::make_shared<MidiPattern>();
        gate->beats = 8;
        gate->notes.push_back({0, 2, DrumMachine::gateNote, 100, 1});
        gate->notes.push_back({0.5, 7.5, DrumMachine::gateNote, 100, 1});
        project.midiClips.push_back({juce::Uuid{}, track.id, "Drum sequence", 0, 8, std::move(gate)});
        std::vector<juce::Uuid> added;
        Files files;
        auto restored = std::make_unique<Session>();
        if (session->pasteTracks(std::move(project), {}, added).isNotEmpty() ||
            session->saveProject(files.project).isNotEmpty() || restored->openProject(files.project).isNotEmpty() ||
            restored->exportWav(files.wet.getFile(), 48000, 32).isNotEmpty()) return 1574;
        const auto reopened = restored->arrangement().tracks.front().instrument;
        if (!reopened || !reopened->live || !containsComponentState(reopened->live->captureState(), slot.live->captureState())) return 1574;
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(files.wet.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> output(2, 512);
        if (!reader || !reader->read(&output, 0, output.getNumSamples(), 9000, true, true) || output.getMagnitude(0, output.getNumSamples()) < 0.01f)
            return 1574;
        // The second trigger must carry the sequencer into bank B after the first note ends.
        if (!reader->read(&output, 0, output.getNumSamples(), 96000, true, true) || output.getMagnitude(0, output.getNumSamples()) < 0.01f)
            return 1576;
    }
    return 0;
}
}
