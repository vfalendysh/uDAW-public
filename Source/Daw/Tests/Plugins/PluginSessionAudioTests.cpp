#include "../../../Shared/Ui/PluginValueButton.h"
#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../ProjectSaveJob.h"
#include "../../Mixer.h"
#include "../../../Inserts/Pitch/PitchCorrection.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../Window/DispatchWindowMessages.h"
#include <cmath>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testPluginSessionAudio()
{
    {
        struct MidiTrace final : SampleDelayPlugin
        {
            MidiTrace() : SampleDelayPlugin(1) {}
            bool ordered = true, down = false, pedal = false;
            int seen = 0, noteRelease = -1, pedalRelease = -1;
            void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer& input) override
            {
                for (const auto packet : input)
                {
                    const auto m = packet.getMessage();
                    if (m.isControllerOfType(1))
                    {
                        ordered &= m.getControllerValue() == (seen & 127);
                        ++seen;
                    }
                    if (m.isNoteOn()) down = true;
                    if (m.isNoteOff())
                    {
                        down = false;
                        noteRelease = packet.samplePosition;
                    }
                    if (m.isControllerOfType(64))
                    {
                        pedal = m.getControllerValue() >= 64;
                        if (!pedal) pedalRelease = packet.samplePosition;
                    }
                }
            }
        };
        Arrangement project;
        auto& track = project.tracks.emplace_back();
        track.isMidi = true;
        track.instrument = dspFixture(std::make_unique<MidiTrace>(), 48000, true);
        auto& trace = static_cast<MidiTrace&>(*track.instrument->live->instance);
        auto mixer = std::make_unique<Mixer>(48000, 1);
        mixer->enqueueMidi(0, juce::MidiMessage::noteOn(1, 60, 1.f));
        mixer->enqueueMidi(0, juce::MidiMessage::controllerEvent(1, 64, 127));
        for (size_t i = 2; i < MidiPattern::maxEvents; ++i)
            mixer->enqueueMidi(0, juce::MidiMessage::controllerEvent(1, 1, static_cast<int>((i - 2) & 127)));
        // A four-note generated phrase needs eight slots. Admission must reject
        // the entire phrase without consuming the reserve for releases.
        if (mixer->acceptsLiveMidi(0, juce::MidiMessage::noteOn(1, 72, 1.f), 8)) return 4537;
        mixer->enqueueMidi(0, juce::MidiMessage::noteOff(1, 60), 66);
        mixer->enqueueMidi(0, juce::MidiMessage::controllerEvent(1, 64, 0), 81);
        juce::AudioBuffer<float> output(2, 64);
        mixer->render(project, output.getArrayOfWritePointers(), 2, 64, 0, false);
        if (!trace.ordered || trace.seen != MidiPattern::maxEvents - 2 || !trace.down || !trace.pedal ||
            !mixer->takeMidiOverload() || mixer->takeMidiOverload()) return 4529;
        mixer->render(project, output.getArrayOfWritePointers(), 2, 64, 64, false);
        if (trace.down || trace.pedal || trace.noteRelease != 2 || trace.pedalRelease != 17) return 4530;

        // Cross the former 192-event limit between drains and compare the same
        // numbered controls on the monitored instrument and in the recorded take.
        auto session = std::make_unique<Session>();
        if (session->addTrack("Live burst", true) != 0) return 4538;
        auto channel = session->arrangement().tracks.front();
        channel.midiInput = "Burst";
        channel.synth.reset();
        channel.instrument = dspFixture(std::make_unique<MidiTrace>(), 48000, true);
        auto& heard = static_cast<MidiTrace&>(*channel.instrument->live->instance);
        if (!session->setTrackSettings(0, channel)) return 4538;
        session->setMidiMonitorTracks({channel.id}, channel.id);
        if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return 4538;
        const auto drain = [&] {
            session->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 64, {});
        };
        drain();
        constexpr int burst = 240;
        for (int i = 0; i < burst; ++i)
            session->receiveMidi(channel.midiInput, juce::MidiMessage::controllerEvent(1, 1, i & 127));
        drain();
        if (!heard.ordered || heard.seen != burst || session->hasMidiRecordingOverflow()) return 4539;
        std::vector<int> recorded;
        if (session->finishRecording(recorded).isNotEmpty()) return 4540;
        const auto take = session->arrangement();
        if (take.midiClips.size() != 1 || take.midiClips.front().pattern->controls.size() != burst) return 4541;
        for (size_t i = 0; i < burst; ++i)
        {
            const auto& control = take.midiClips.front().pattern->controls[i];
            if (control.first != 1 || control.second != static_cast<int>(i & 127)) return 4542;
        }
    }
    {
        struct HeldVoice final : SampleDelayPlugin
        {
            HeldVoice() : SampleDelayPlugin(1) {}
            bool key = false, pedal = false;
            void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer& input) override
            {
                for (const auto event : input)
                {
                    const auto m = event.getMessage();
                    if (m.isNoteOn()) key = true;
                    if (m.isNoteOff() || m.isAllNotesOff()) key = false;
                    if (m.isControllerOfType(64)) pedal = m.getControllerValue() >= 64;
                }
            }
        };
        auto slot = dspFixture(std::make_unique<HeldVoice>(), 48000, true);
        auto& voice = static_cast<HeldVoice&>(*slot.live->instance);
        std::array<float, 64> left {}, right {};
        juce::MidiBuffer notes;
        const auto block = [&](bool suspended) {
            voice.suspendProcessing(suspended);
            slot.live->process(left.data(), right.data(), 64, 0, 48000, {120, {}, {}}, &notes);
            notes.clear();
        };
        notes.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
        notes.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 1);
        block(false);
        block(true);
        block(false);
        if (!voice.key || !voice.pedal) return 4519;
        notes.addEvent(juce::MidiMessage::noteOff(1, 60), 4);
        notes.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 5);
        block(true);
        if (!voice.key || !voice.pedal || slot.live->canChaseMidi()) return 4520;
        block(false);
        if (voice.key || voice.pedal) return 4521;
        notes.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 0);
        block(true);
        slot.live->requestReset();
        block(false);
        if (voice.key || voice.pedal) return 4522;
    }
    {
        struct ThrowingState final : SampleDelayPlugin
        {
            ThrowingState() : SampleDelayPlugin(1) {}
            void getStateInformation(juce::MemoryBlock&) override { throw 1; }
        };
        auto session = std::make_unique<Session>();
        session->addTrack();
        const juce::TemporaryFile root(".udaw-capture-test");
        const auto folder = root.getFile();
        if (folder.exists() || folder.createDirectory().failed()) return 4523;
        const juce::ScopeGuard cleanup{[&] { folder.deleteRecursively(); }};
        const auto project = folder.getChildFile("Project.udaw");
        if (session->saveProject(project).isNotEmpty()) return 4523;
        const auto original = project.loadFileAsString();
        auto track = session->arrangement().tracks.front();
        track.mix.effectsEnabled = true;
        track.plugins.push_back(dspFixture(std::make_unique<ThrowingState>()));
        if (!session->setTrackSettings(0, track)) return 4515;
        const auto revision = session->revision();
        const auto expected = studio::trf("Could not capture plug-in state for {0}.", {"Test sample delay"});
        if (session->saveProject(project) != expected) return 4524;
        for (auto mode : {ProjectSaveMode::regular, ProjectSaveMode::portable, ProjectSaveMode::recovery})
        {
            const auto result = std::make_shared<juce::String>();
            const auto job = std::make_shared<studio::ScheduledProjectSave>(
                session->snapshotForSave(mode), studio::ProjectSaveResult{project, {}}, true, mode, juce::File{},
                [result](studio::ProjectSaveResult saved) { *result = saved.error; }, [] { return true; });
            job->step();
            if (*result != expected || project.loadFileAsString() != original || session->revision() != revision)
                return 4525;
        }
        Session::PortableArchive archive;
        archive.destination = folder.getChildFile("Project.zip");
        if (archive.collect(*session, project, {}) != expected || archive.destination.exists()) return 4526;
        juce::TemporaryFile target(".wav");
        if (!target.getFile().replaceWithText("original")) return 4516;
        Session::ExportRequest request;
        for (auto destination : {target.getFile(), juce::File{}})
        {
            const auto error = session->prepareExport(request, destination, 48000, 32);
            if (!error.contains("Test sample delay") || !error.contains("capture") ||
                session->revision() != revision || target.getFile().loadFileAsString() != "original") return 4517;
        }
        track.plugins.clear();
        if (!session->setTrackSettings(0, track) ||
            session->prepareExport(request, target.getFile(), 48000, 32).isNotEmpty()) return 4518;
    }
    {
        struct ThrowingInsert final : SampleDelayPlugin
        {
            ThrowingInsert() : SampleDelayPlugin(1) {}
            void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
            {
                ++calls;
                audio.setSample(0, 0, 10.f);
                throw 1;
            }
            int calls = 0;
        };
        auto slot = dspFixture(std::make_unique<ThrowingInsert>());
        auto session = std::make_unique<Session>();
        session->addTrack();
        auto track = session->arrangement().tracks.front();
        track.mix.effectsEnabled = true;
        track.plugins.push_back(slot);
        if (!session->setTrackSettings(0, track)) return 4535;
        std::array<float, 64> left {}, right {};
        right.fill(.75f);
        slot.live->process(left.data(), right.data(), 64, 0, 48000, {120, {}, {}});
        if (!slot.live->quarantined()) return 4513;
        for (size_t i = 0; i < left.size(); ++i)
            if (left[i] != 0 || right[i] != 0) return 4513;
        const auto expected = studio::trf("Processing failed. Reload the disabled plug-in {0}.", {slot.name});
        if (session->refreshPluginTails() != expected || session->refreshPluginTails().isNotEmpty()) return 4536;
        left.fill(.25f);
        slot.live->process(left.data(), right.data(), 64, 64, 48000, {120, {}, {}});
        if (left.front() != .25f || slot.live->takeProcessingFailure() ||
            static_cast<ThrowingInsert&>(*slot.live->instance).calls != 1) return 4514;
    }
    {
        struct InvalidAudio final : SampleDelayPlugin
        {
            InvalidAudio() : SampleDelayPlugin(1) {}
            void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
            {
                if (!std::exchange(first, false)) return;
                audio.setSample(0, 0, std::numeric_limits<float>::quiet_NaN());
                audio.setSample(1, audio.getNumSamples() - 1, std::numeric_limits<float>::infinity());
            }
            bool first = true;
        };
        auto slot = dspFixture(std::make_unique<InvalidAudio>());
        std::array<float, 64> left {}, right {};
        left.fill(1.f);
        slot.live->process(left.data(), right.data(), 64, 0, 48000, {120, {}, {}});
        for (size_t i = 0; i < left.size(); ++i)
            if (left[i] != 0 || right[i] != 0) return 4510;
        if (!slot.live->takeInvalidAudio() || slot.live->takeInvalidAudio() ||
            slot.live->lastProcessedOutput != std::array<float, 2>{}) return 4511;
        left.fill(.5f);
        slot.live->process(left.data(), right.data(), 64, 64, 48000, {120, {}, {}});
        if (left.back() != .5f || slot.live->takeInvalidAudio()) return 4512;

        // Feed the fault through the actual render chain. Check every output,
        // including the cue pair, then force the very next block onto fallback.
        auto fixture = std::make_unique<Session>();
        fixture->addTrack();
        auto track = fixture->arrangement().tracks.front();
        track.mix.effectsEnabled = true;
        auto fault = std::make_unique<InvalidAudio>();
        fault->setLatencySamples(0);
        track.plugins.push_back(dspFixture(std::move(fault)));
        if (!fixture->setTrackSettings(0, track)) return 4531;
        auto project = fixture->arrangement();
        project.tracks.front().cueSends[0].level = .5f;
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, 4800);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), .5f, 4800);
        project.clips.push_back({source, 0, 0, .1});
        auto mixer = std::make_unique<Mixer>(48000, 1);
        juce::AudioBuffer<float> output(4, 128);
        const auto render = [&](int start) {
            mixer->render(project, output.getArrayOfWritePointers(), 4, 128, start);
            for (int channel = 0; channel < 4; ++channel)
                for (int i = 0; i < 128; ++i)
                    if (!std::isfinite(output.getSample(channel, i))) return false;
            const auto meters = mixer->levels();
            for (int side = 0; side < 2; ++side)
                if (!std::isfinite(meters.master.peaks[side]) || !std::isfinite(meters.tracks.front().peaks[side]))
                    return false;
            return true;
        };
        if (!render(0) || !mixer->mediaReadError().contains("Test sample delay") ||
            !fixture->refreshPluginTails().contains("Test sample delay") || fixture->refreshPluginTails().isNotEmpty())
            return 4532;
        auto& runtime = *project.tracks.front().plugins.front().live;
        runtime.instance->suspendProcessing(true);
        if (!render(128) || runtime.skippedBlocks.load() != 1) return 4533;
        runtime.instance->suspendProcessing(false);
        if (!render(256) || mixer->mediaReadError().isNotEmpty() || output.getMagnitude(0, 0, 128) < .1f ||
            output.getMagnitude(2, 0, 128) < .05f) return 4534;
    }
    {
        constexpr double rate = 48000;
        constexpr auto pitch = static_cast<int>(studio::PedalType::polyPitch);
        auto slot = dspFixture(std::make_unique<studio::GuitarPedalboard>(), rate);
        if (!slot.live) return 1355;
        auto& board = static_cast<studio::GuitarPedalboard&>(*slot.live->instance);
        board.setFineDrives(false);
        if (slot.live->latencySamples() != 0) return 1355;
        board.setPedal(0, pitch);
        const auto& pedal = board.controls(board.layout()[0]);
        const auto latency = slot.live->latencySamples();
        if (latency < 1024 || latency > 4096) return 1355;
        const auto chord = [](int frame) {
            return 0.1f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * 196 * frame / rate) +
                                             std::sin(juce::MathConstants<double>::twoPi * 247 * frame / rate) +
                                             std::sin(juce::MathConstants<double>::twoPi * 330 * frame / rate));
        };
        for (auto mode : {0.0f, 1.0f, 2.0f})
        {
            pedal.knobs[3]->setValueNotifyingHost(pedal.knobs[3]->convertTo0to1(mode));
            slot.live->reset();
            const auto factor = mode == 0 ? std::exp2(-2.0 / 12) : mode == 1 ? 0.5 : 2.0;
            const std::array frequencies {196.0 * factor, 247.0 * factor, 330.0 * factor};
            std::array<double, 3> real {}, imaginary {};
            for (int at = 0; at < 65536; at += 512)
            {
                std::array<float, 512> left {}, right {};
                for (int i = 0; i < 512; ++i) left[static_cast<size_t>(i)] = chord(at + i);
                slot.live->process(left.data(), right.data(), 512, at, rate, {120, {}, {}});
                if (at < 32768) continue;
                for (size_t note = 0; note < frequencies.size(); ++note)
                    for (int i = 0; i < 512; ++i)
                    {
                        const auto phase = juce::MathConstants<double>::twoPi * frequencies[note] * (at + i) / rate;
                        real[note] += left[static_cast<size_t>(i)] * std::cos(phase);
                        imaginary[note] += left[static_cast<size_t>(i)] * std::sin(phase);
                    }
            }
            for (size_t note = 0; note < frequencies.size(); ++note)
            {
                const auto level = 2 * std::hypot(real[note], imaginary[note]) / 32768;
                if (!(level > 0.025 && level < 0.2))
                {
                    std::fprintf(stderr, "Octave / Drop mode %.0f, %.2f Hz produced %.4f amplitude.\n", mode, frequencies[note], level);
                    return 1356;
                }
            }
        }
        pedal.on->setValueNotifyingHost(0);
        if (slot.live->latencySamples() != latency) return 1357;
        slot.live->reset();
        for (int at = 0; at < 4096; at += 512)
        {
            std::array<float, 512> left {}, right {};
            for (int i = 0; i < 512; ++i) left[static_cast<size_t>(i)] = chord(at + i);
            slot.live->process(left.data(), right.data(), 512, at, rate, {120, {}, {}});
            for (int i = 0; i < 512; ++i)
                if (left[static_cast<size_t>(i)] != (at + i >= latency ? chord(at + i - latency) : 0.0f)) return 1357;
        }
        board.setPedal(0, -1);
        if (slot.live->latencySamples() != 0) return 1357;
        for (size_t i = 0; i < board.slotCount; ++i) board.setPedal(i, pitch);
        if (!slot.live->canProcess() || slot.live->latencySamples() < 1024) return 1357;
    }
    {
        constexpr double sampleRate = 48000;
        auto slot = dspFixture(std::make_unique<studio::PitchCorrection>(), sampleRate);
        if (!slot.live || slot.live->latencySamples() < 1000 || slot.live->latencySamples() > 2400) return 977;
        auto& processor = *slot.live->instance;
        {
            const auto editor = slot.live->createEditor();
            if (!editor) return 1867;
            const auto find = [](const auto& self, juce::Component& parent, const auto& matches) -> juce::Component* {
                for (auto* child : parent.getChildren())
                {
                    if (matches(*child)) return child;
                    if (auto* result = self(self, *child, matches)) return result;
                }
                return nullptr;
            };
            auto* style = dynamic_cast<studio::PluginValueButton*>(find(find, *editor, [](auto& child) {
                return dynamic_cast<studio::PluginValueButton*>(&child) && child.getTitle() == "Retune style";
            }));
            auto* ok = dynamic_cast<juce::TextButton*>(find(find, *editor, [](const auto& child) {
                return child.getComponentID() == "pitch-preset-use";
            }));
            if (!style || style->getBounds().isEmpty() || !ok) return 1867;
            const auto& controls = processor.getParameters();
            const auto originalStrength = controls[2]->getValue(), originalSpeed = controls[3]->getValue();
            auto* key = dynamic_cast<studio::PluginValueButton*>(find(find, *editor, [](auto& child) {
                return child.getComponentID() == "pitch-key";
            }));
            if (!key || !style->getWantsKeyboardFocus() || !key->getWantsKeyboardFocus()) return 1867;
            const auto originalRoot = controls[0]->getValue();
           #if JUCE_WINDOWS
            const auto select = [](studio::PluginValueButton& button, int id) {
                if (!static_cast<juce::Component&>(button).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
                    !studio::app::dispatchWindowMessagesUntil([] { return juce::Component::getCurrentlyModalComponent() != nullptr; }))
                    return false;
                auto* menu = juce::Component::getCurrentlyModalComponent();
                for (auto* item : menu->getChildren())
                    if (auto* a = item->getAccessibilityHandler(); a && a->getTitle() == button.getItemText(id - 1) &&
                        a->getActions().invoke(juce::AccessibilityActionType::press))
                        return studio::app::dispatchWindowMessagesUntil([&] { return button.getSelectedId() == id; });
                juce::PopupMenu::dismissAllActiveMenus();
                return false;
            };
            if (!select(*key, 3) || !select(*style, 4)) return 1867;
           #else
            key->setSelectedId(3, juce::sendNotificationSync);
            style->setSelectedId(4, juce::sendNotificationSync);
           #endif
            if (style->getButtonText() != studio::tr("Hard tune") || key->getButtonText() != "C" ||
                controls[0]->getValue() != originalRoot) return 1867;
            if (controls[2]->getValue() != originalStrength || controls[3]->getValue() != originalSpeed) return 1867;
            ok->onClick();
            if (controls[0]->getValue() == originalRoot || controls[2]->getValue() != 1.0f ||
                controls[3]->getValue() != 0.0f) return 1867;
            controls[0]->setValueNotifyingHost(originalRoot);
        }
        const auto set = [&](const char* id, float value) {
            for (int i = 0; i < processor.getParameters().size(); ++i)
                if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(processor.getHostedParameter(i));
                    parameter && parameter->getParameterID() == id)
                {
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
                    return true;
                }
            return false;
        };
        if (!set("strength", 0)) return 978;
        std::array<float, 512> left {}, right {};
        const auto render = [&](int at, int count, TempoMap map) {
            static_cast<studio::PitchCorrection&>(processor).setProjectKey(map.atTime(at / sampleRate).overrides.key);
            slot.live->process(left.data(), right.data(), count, at, sampleRate, map);
        };
        const auto latency = slot.live->latencySamples();
        for (int at = 0; at <= latency; at += static_cast<int>(left.size()))
        {
            left.fill(0);
            right.fill(0);
            if (at == 0) left.front() = 0.5f;
            render(at, static_cast<int>(left.size()), {120, {}, {}});
            for (int i = 0; i < static_cast<int>(left.size()); ++i)
                if (left[i] != (at + i == latency ? 0.5f : 0.0f) || right[i] != 0.0f) return 979;
        }
        if (!set("strength", 100) || !set("speed", 0)) return 980;
        const auto measure = [&](double frequency, TempoMap map, bool rightOnly) {
            double first = -1, last = 0;
            int crossings = 0;
            float previous = 0;
            slot.live->reset();
            for (int at = 0; at < 48000; at += 512)
            {
                const auto frames = std::min(512, 48000 - at);
                for (int i = 0; i < frames; ++i)
                {
                    const auto sample = 0.3f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * (at + i) / sampleRate));
                    left[i] = rightOnly ? 0.0f : sample;
                    right[i] = sample;
                }
                render(at, frames, map);
                for (int i = 0; i < frames; ++i)
                {
                    const auto sample = right[i];
                    if (!std::isfinite(sample)) return 0.0;
                    if (at + i > 16000 && previous <= 0 && sample > 0)
                    {
                        last = at + i - sample / (sample - previous);
                        if (first < 0) first = last;
                        ++crossings;
                    }
                    previous = sample;
                }
            }
            return crossings > 1 ? (crossings - 1) * sampleRate / (last - first) : 0.0;
        };
        const auto chromatic = measure(449, {120, {}, {}}, false);
        if (std::abs(chromatic - 440) > 2)
        {
            std::fprintf(stderr, "Pitch correction measured %.3f Hz for 449 Hz input.\n", chromatic);
            return 981;
        }
        auto section = TempoChange::inherited(1);
        section.overrides.key = {0, 0};
        const auto inKey = measure(274, {120, {}, std::span{&section, size_t{1}}}, true);
        if (std::abs(inKey - 261.626) > 2)
        {
            std::fprintf(stderr, "Pitch correction measured %.3f Hz for 274 Hz input in C major.\n", inKey);
            return 982;
        }
        {
            auto editor = slot.live->createEditor();
            if (!editor || editor->getWidth() <= 0 || editor->getHeight() <= 0) return 985;
        }
        const auto studioStorage = std::make_unique<Session>();
        auto& studio = *studioStorage;
        studio.addTrack();
        auto track = studio.arrangement().tracks.front();
        track.plugins.push_back(slot);
        Files files;
        const auto reopenedStorage = std::make_unique<Session>();
        auto& reopened = *reopenedStorage;
        if (!studio.setTrackSettings(0, track) || studio.saveProject(files.project).isNotEmpty() ||
            reopened.openProject(files.project).isNotEmpty()) return 983;
        const auto loaded = reopened.arrangement().tracks.front().plugins.front().live;
        if (!loaded || loaded->latencySamples() != latency || !containsComponentState(loaded->captureState(), slot.live->captureState()))
            return 984;
    }
    {
        struct PulseInput final : CaptureInput
        {
            void read(float* destination, int frames, double) noexcept override
            {
                for (int i = 0; i < frames; ++i)
                    destination[i] = position++ == 10 ? 0.5f : 0.0f;
            }
            double delaySeconds() const noexcept override { return 0; }
            bool available() const noexcept override { return true; }
            int position = 0;
        };

        struct Setup { bool loadInsert, effectsEnabled; int budget, delay; };
        for (const auto setup : {Setup{false, true, -1, 0}, Setup{true, false, -1, 0}, Setup{true, true, -1, 64},
                                 Setup{true, true, 0, 0}})
        {
            auto looper = std::make_unique<Session>(Session::Purpose::autoLooper);
            looper->addTrack();
            looper->setClick(false);
            looper->setMonitorDelayBudget(setup.budget);
            auto track = looper->arrangement().tracks.front();
            track.mix.effectsEnabled = setup.effectsEnabled;
            track.monitor = true;
            if (setup.loadInsert)
            {
                auto plugin = std::shared_ptr<PluginRuntime>(new PluginRuntime(std::make_unique<SampleDelayPlugin>(64), true));
                plugin->prepare(48000);
                track.plugins.push_back({"Delay", {}, {}, std::move(plugin), false});
            }
            if (!looper->setTrackSettings(0, track))
                return 551;
            const RecordRoute route {0, 0, std::make_shared<PulseInput>()};
            looper->setMonitoring({route});
            if (looper->startAutoLooper(route, 0, 1).isNotEmpty())
                return 551;
            juce::AudioBuffer<float> output(2, 512);
            const auto tick = [&] {
                looper->audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(),
                                                       2, output.getNumSamples(), {});
            };
            tick();
            if (output.getSample(0, 10 + setup.delay) != 0.5f)
                return 552;
            looper->requestRecordingStop();
            tick();
            std::vector<int> recorded;
            auto target = std::make_unique<Session>();
            bool unloaded = false;
            if (looper->finishRecording(recorded).isNotEmpty() ||
                looper->addAutoLooperToTracks(true, false, recorded, target.get(), &unloaded).isNotEmpty())
                return 553;
            const auto project = target->arrangement();
            const auto& clips = project.clips;
            if (clips.size() != 1 || clips.front().source->samples.getNumSamples() <= 10 ||
                clips.front().source->samples.getSample(0, 10) != 0.5f)
                return 554;
            const auto& copied = project.tracks.front();
            if (copied.mix.effectsEnabled != setup.effectsEnabled ||
                copied.plugins.size() != static_cast<size_t>(setup.loadInsert) || unloaded != setup.loadInsert ||
                (setup.loadInsert && (copied.plugins.front().name != "Delay" || !copied.plugins.front().savedState)))
                return 555;
        }
    }
    {
        const auto insert = [](int samples) {
            auto plugin = std::shared_ptr<PluginRuntime>(new PluginRuntime(std::make_unique<SampleDelayPlugin>(samples), true));
            plugin->prepare(48000);
            return PluginSlot {"Delay", {}, {}, std::move(plugin), false};
        };
        Arrangement project;
        project.tracks.resize(4);
        project.tracks[1].isGroup = true;
        project.tracks[0].outputGroup = project.tracks[1].id;
        project.tracks[2].outputGroup = project.tracks[1].id;
        project.tracks[0].plugins.push_back(insert(19));
        project.tracks[1].plugins.push_back(insert(13));
        project.master.plugins.push_back(insert(17));
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, 240);
        source->samples.clear();
        source->samples.setSample(0, 0, 0.2f);
        source->samples.setSample(0, 90, 0.2f);
        for (const auto index : {0, 2, 3})
            project.clips.push_back({source, 0, 0, 240.0 / 48000, 1, false, index});
        Mixer mixer(48000, 4);
        juce::AudioBuffer<float> result(2, 240);
        mixer.render(project, result.getArrayOfWritePointers(), 2, 33, 0);
        float* rest[] {result.getWritePointer(0, 33), result.getWritePointer(1, 33)};
        mixer.render(project, rest, 2, 207, 33);
        for (int frame = 0; frame < 240; ++frame)
        {
            const auto expected = frame == 0 || frame == 90 ? 0.6f : 0.0f;
            if (std::abs(result.getSample(0, frame) - expected) > 1.0e-5f)
                return 352;
        }
        project.tracks[3].sends.front() = {project.tracks[1].id, 0.5f};
        for (auto* track : {&project.tracks[0], &project.tracks[1], &project.master})
            track->plugins.front().live->reset();
        Mixer parallel(48000, 4);
        parallel.render(project, result.getArrayOfWritePointers(), 2, 240, 0);
        for (int frame = 0; frame < 240; ++frame)
        {
            const auto expected = frame == 0 || frame == 90 ? 0.7f : 0.0f;
            if (std::abs(result.getSample(0, frame) - expected) > 1.0e-5f)
                return 556;
        }
        project.tracks[3].sends = {};
        {
            const auto pre = static_cast<size_t>(AutomationParameter::preGain);
            const auto post = static_cast<size_t>(AutomationParameter::postGain);
            project.tracks[0].automation[pre] = {{0, 0.5f}, {80.0 / 48000, 1.0f}};
            project.tracks[0].automation[post] = {{0, 0.5f}, {95.0 / 48000, 1.0f}};
            project.tracks[0].automationLanes[pre].shape = AutomationShape::stepped;
            project.tracks[0].automationLanes[post].shape = AutomationShape::stepped;
            for (auto* track : {&project.tracks[0], &project.tracks[1], &project.master})
                track->plugins.front().live->reset();
            Mixer staged(48000, 4);
            staged.render(project, result.getArrayOfWritePointers(), 2, 240, 0);
            if (std::abs(result.getSample(0, 0) - 0.45f) > 1.0e-5f ||
                std::abs(result.getSample(0, 90) - 0.50f) > 1.0e-5f)
                return 790;
            project.tracks[0].automation = {};
            project.tracks[0].automationLanes = {};
        }
        struct LivePulse final : MixerInput
        {
            LivePulse() { audible = true; samples[0] = 0.5f; }
            void read(Tracks& tracks, int offset, int) override
            {
                tracks[2] = {samples.data() + offset, samples.data() + offset};
            }
            std::array<float, 240> samples {};
        };
        project.clips.clear();
        for (bool playing : {false, true})
        {
            for (auto* track : {&project.tracks[0], &project.tracks[1], &project.master})
                track->plugins.front().live->reset();
            Mixer liveMixer(48000, 4);
            LivePulse pulse;
            liveMixer.render(project, result.getArrayOfWritePointers(), 2, 240, 0, playing, &pulse);
            const auto latency = Mixer::monitorLatency(project, 2, playing);
            const auto expectedAlignment = playing ? 19 : 0;
            if (latency != std::pair{30, expectedAlignment})
                return 374;
            for (int frame = 0; frame < 240; ++frame)
                if (std::abs(result.getSample(0, frame) - (frame == 30 + expectedAlignment ? 0.5f : 0.0f)) > 1.0e-5f)
                    return 375;
            LowLatencyRouting low;
            low.monitored.set(2);
            low.budgetSamples = 20;
            liveMixer.setLowLatencyRouting(low);
            const auto bypassed = Mixer::bypassedMonitorInserts(project, playing, low);
            if (bypassed.size() != (playing ? 2 : 1) ||
                Mixer::monitorLatency(project, 2, playing, low) != std::pair{17, 0})
                return 412;
            liveMixer.render(project, result.getArrayOfWritePointers(), 2, 240, 0, playing, &pulse);
            for (int frame = 0; frame < 240; ++frame)
                if (std::abs(result.getSample(0, frame) - (frame == 17 ? 0.5f : 0.0f)) > 1.0e-5f)
                    return 413;
            liveMixer.setLowLatencyRouting({});
            liveMixer.render(project, result.getArrayOfWritePointers(), 2, 240, 0, playing, &pulse);
            if (std::abs(result.getSample(0, 30 + expectedAlignment) - 0.5f) > 1.0e-5f ||
                project.tracks[0].plugins.front().bypassed || project.tracks[1].plugins.front().bypassed)
                return 414;
        }
    }
    {
        auto plugin = std::shared_ptr<PluginRuntime>(new PluginRuntime(std::make_unique<SampleDelayPlugin>(64), true));
        plugin->prepare(48000);
        Arrangement project;
        project.tracks.resize(1);
        project.tracks.front().plugins.push_back({"Delay", {}, {}, std::move(plugin), false});
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->samples.setSize(1, 256);
        source->samples.clear();
        source->samples.setSample(0, 110, 0.5f);
        project.clips.push_back({source, 0, 0, source->duration(), 1, false, 0});
        Mixer mixer(48000, 1);
        juce::AudioBuffer<float> output(2, 64);
        for (int block = 0; block < 3; ++block)
        {
            project.tracks.front().mix.muted = block == 1;
            mixer.render(project, output.getArrayOfWritePointers(), 2, 64, block * 64);
            if (output.getMagnitude(0, 0, 64) > 1.0e-5f)
                return 373;
        }
    }
    return 0;
}
}
