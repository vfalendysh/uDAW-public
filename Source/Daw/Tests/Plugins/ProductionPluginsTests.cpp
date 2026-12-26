#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/ProductionEffects/ProductionEffects.h"
#include <cmath>
#include <thread>
#include <cstdio>

namespace plugin_tests
{
int PluginCases::testPluginRecall()
{
    {
        const auto width = PluginRuntime::installedUdawPlugin("uDAW Stereo Width");
        const auto echo = PluginRuntime::installedUdawPlugin("uDAW Quickening Echo");
        if (!width || !echo) return 2097;
        PluginSlot slot {width->name, width->createXml()->toString()};
        juce::String error;
        auto original = PluginRuntime::load(slot, 48000, false, error);
        if (!original) return 2097;
        const auto parameters = original->automatableParameters();
        if (parameters.empty()) return 2097;
        const auto changed = parameters.front().value < 0.5f ? 1.0f : 0.0f;
        if (!original->setPatchParameter(parameters.front().id, changed)) return 2097;
        const auto snapshot = original->captureProjectState(true);
        if (snapshot.state.isEmpty()) return 2097;
        slot.savedState = std::make_shared<juce::MemoryBlock>(snapshot.state);
        const auto expected = original->automatableParameters().front();
        const auto originalPath = original->description().fileOrIdentifier;
        original.reset();
        const auto checkRecovered = [&] {
            error = "stale error";
            const auto recovered = PluginRuntime::load(slot, 48000, false, error);
            if (!recovered || !error.isEmpty() || !PluginRuntime::sameVst3Class(*width, recovered->description()) ||
                recovered->description().fileOrIdentifier != originalPath || recovered->description().name != width->name ||
                (slot.vst3ClassId.isNotEmpty() && PluginRuntime::presetClassId(recovered->captureVst3Preset()) != slot.vst3ClassId))
                return false;
            const auto recalled = recovered->automatableParameters();
            return !recalled.empty() && recalled.front().id == expected.id &&
                   std::abs(recalled.front().value - expected.value) < 0.0001f;
        };
        auto displaced = *width;
        displaced.fileOrIdentifier = echo->fileOrIdentifier;
        slot.description = displaced.createXml()->toString();
        if (!checkRecovered()) return 2097;

        // JUCE can create the replacement through its deprecated UID. Reject
        // that result and locate the saved canonical class without using its name.
        displaced = *echo;
        displaced.uniqueId = width->uniqueId;
        slot.description = displaced.createXml()->toString();
        slot.vst3ClassId = PluginRuntime::presetClassId(snapshot.preset);
        if (slot.vst3ClassId.isEmpty() || !checkRecovered()) return 2097;

        // Same file and class, but JUCE cannot instantiate the old display name.
        auto renamed = *width;
        renamed.name = renamed.descriptiveName = slot.name = "Previous width name";
        slot.description = renamed.createXml()->toString();
        PluginRuntime::invalidateDiscoveryCache();
        if (!checkRecovered()) return 2098;
        slot.vst3ClassId.clear(); // Native projects predating full class IDs.
        if (!checkRecovered()) return 2098;
    }
    for (const auto* name : {"uDAW Memory Mosaic", "uDAW Tape Gesture"})
    {
        const auto fail = [&](const char* stage, const juce::String& detail = {}) {
            std::fprintf(stderr, "%s automation recall failed at %s %s\n", name, stage, detail.toRawUTF8());
            return 2099;
        };
        const auto description = PluginRuntime::installedUdawPlugin(name);
        if (!description) return fail("discovery");
        const auto session = std::make_unique<Session>();
        const auto rate = session->sampleRate();
        auto source = std::make_shared<AudioSource>();
        source->name = "Automation input";
        source->rate = rate;
        source->samples.setSize(1, 4096);
        source->samples.clear();
        source->samples.setSample(0, 0, 0.5f);
        int clip = -1;
        if (session->addTrack() != 0 || session->pasteClip({source, 0, 0, source->duration()}, 0, 0, clip).isNotEmpty())
            return fail("track setup");

        const auto mix = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("mix"));
        constexpr float base = 0.30f;
        auto track = session->arrangement().tracks.front();
        auto& slot = track.plugins.emplace_back();
        slot.name = description->name;
        slot.description = description->createXml()->toString();
        juce::String error;
        slot.live = PluginRuntime::load(slot, rate, false, error);
        if (!slot.live || !slot.live->setPatchParameter(mix, base)) return fail("setting Mix", error);
        const PluginAutomation lane {mix, {{0, 1.f}}};
        slot.automation = {lane};
        if (!session->setTrackSettings(0, track)) return fail("automation setup");

        juce::AudioBuffer<float> block(2, PluginRuntime::blockSize);
        session->togglePlayback();
        for (int i = 0; i < 3; ++i)
            session->audioDeviceIOCallbackWithContext(nullptr, 0, block.getArrayOfWritePointers(), 2, block.getNumSamples(), {});
        const auto* parameter = slot.live->findAutomationParameter(mix);
        if (!session->isPlaying() || !parameter || slot.live->previousValues.empty() ||
            slot.live->previousValues.front().control != parameter->control ||
            std::abs(slot.live->previousValues.front().value - base) > 0.0001f)
            return fail("automated playback");

        // Capture both paths between playing blocks, before a nonautomated block
        // can replace the last value the VST3 component rendered.
        const Files files;
        if (const auto saved = session->saveProject(files.project); saved.isNotEmpty()) return fail("save", saved);
        slot.automation.front().enabled = false;
        const auto clone = PluginRuntime::cloneForOffline(slot, rate, error);
        if (!clone) return fail("clone", error);
        session->pausePlayback();

        const auto reopened = std::make_unique<Session>();
        if (const auto opened = reopened->openProject(files.project); opened.isNotEmpty()) return fail("reopen", opened);
        const auto project = reopened->arrangement();
        if (project.tracks.size() != 1 || project.tracks.front().plugins.size() != 1) return fail("reopened track");
        const auto& restored = project.tracks.front().plugins.front();
        const PluginLaneKey key {project.tracks.front().id, 0, mix, restored.id};
        if (!restored.live || restored.live == slot.live || restored.automation != std::vector<PluginAutomation>{lane} ||
            !reopened->setPluginEnvelope(key, slot.automation.front(), reopened->revision()))
            return fail("disable recalled lane");
        const auto readMix = [&](const PluginRuntime& runtime) {
            const auto setting = runtime.describeAutomationParameter(mix);
            return setting ? setting->value : -1.f;
        };
        const auto live = readMix(*slot.live), recalled = readMix(*restored.live), offline = readMix(*clone);
        std::fprintf(stderr, "%s Mix under 100%% automation: live %.4f, reopened %.4f, offline %.4f\n",
                     name, live, recalled, offline);
        for (const auto value : {live, recalled, offline})
            if (!std::isfinite(value) || std::abs(value - base) > 0.0001f) return fail("base Mix");
    }
    return 0;
}

int PluginCases::testProductionPlugins()
{
    {
        auto session = std::make_unique<Session>();
        if (session->addTrack() != 0) return 1650;
        auto track = session->arrangement().tracks.front();
        track.plugins = {dspFixture(std::make_unique<SampleDelayPlugin>(8))};
        const auto setRate = [&](int rate) {
            auto rates = session->audioRates();
            rates.working = rate;
            return session->setAudioRates(rates);
        };
        const auto checkAudio = [&] {
            const auto project = session->arrangement();
            if (project.tracks.empty() || project.tracks.front().plugins.size() != 1) return false;
            const auto live = project.tracks.front().plugins.front().live;
            if (!live) return false;
            std::array<float, 32> left {}, right {};
            left[0] = right[0] = 0.5f;
            live->process(left.data(), right.data(), 32, 0, session->sampleRate(), project.timing());
            return left[0] == 0 && left[8] == 0.5f && right[8] == 0.5f;
        };
        if (!session->setTrackSettings(0, track) || !session->removeTrack(0) || !setRate(44100) ||
            !session->undo() || !checkAudio() || !session->undo() || !setRate(96000) ||
            !session->redo() || !checkAudio())
        {
            std::fputs("Undo/redo did not restore insert audio at the current working rate.\n", stderr);
            return 1650;
        }
    }
    using Kind = studio::ProductionEffect::Kind;
    for (const auto kind : {Kind::retro, Kind::bands, Kind::transient})
    {
        studio::ProductionEffect effect(kind);
        constexpr int frames = 512;
        effect.prepareToPlay(48000, frames);
        const std::unique_ptr<juce::AudioProcessorEditor> editor(effect.createEditor());
        if (!editor) return 2083;
        const auto idle = editor->createComponentSnapshot(editor->getLocalBounds());
        juce::AudioBuffer<float> audio(2, frames);
        juce::MidiBuffer midi;
        for (int offset = 0; offset < frames * 30; offset += frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                const auto t = static_cast<float>(offset + i) / 48000.f;
                const auto sample = .31f * std::sin(1163.f * t) * (.55f + .42f * std::sin(83.f * t));
                audio.setSample(0, i, sample);
                audio.setSample(1, i, .86f * sample);
            }
            effect.processBlock(audio, midi);
        }
        const auto active = editor->createComponentSnapshot(editor->getLocalBounds());
        int changed = 0;
        for (int y = 215; y < std::min(300, active.getHeight()); ++y)
            for (int x = 36; x < active.getWidth() - 36; x += 2)
                changed += active.getPixelAt(x, y) != idle.getPixelAt(x, y) ? 1 : 0;
        if (changed < 40)
        {
            std::fprintf(stderr, "%s: output waveform changed only %d sampled pixels.\n", effect.getName().toRawUTF8(), changed);
            return 2083;
        }
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MOTION_SCREENSHOTS", {});
        if (juce::File::isAbsolutePath(path))
        {
            const juce::File folder(path);
            if (folder.createDirectory().failed()) return 2083;
            auto output = folder.getChildFile(effect.getName() + ".png").createOutputStream();
            if (!output || !output->setPosition(0) || output->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(active, *output)) return 2083;
        }
    }
    {
        const auto description = PluginRuntime::installedUdawPlugin("uDAW Spring Tank");
        if (!description) return 1650;
        PluginSlot first {description->name, description->createXml()->toString()}, second = first;
        juce::String error;
        first.live = PluginRuntime::load(first, 48000, false, error);
        second.live = PluginRuntime::load(second, 48000, false, error);
        if (!first.live || !second.live) return 1650;
        auto session = std::make_unique<Session>();
        if (session->addTrack() != 0) return 1650;
        auto track = session->arrangement().tracks.front();
        track.plugins = {first, second};
        if (!session->setTrackSettings(0, track)) return 1650;
        const auto original = session->editHistorySince(0, 0);
        const auto opening = std::make_shared<const juce::MemoryBlock>(second.live->captureState());
        if (!original || first.live->captureState() != *opening ||
            !session->keepPluginEditorState(track.id, {second.live, opening})) return 1650;
        std::swap(track.plugins[0], track.plugins[1]);
        if (!session->setTrackSettings(0, track) ||
            !session->jumpToEdit(original->current, session->revision(), session->projectSettingsRevision())) return 1650;
        const auto restored = session->arrangement().tracks.front().plugins;
        if (!restored[0].live || !restored[1].live || restored[0].live == restored[1].live) return 1650;

        auto external = *description;
        external.manufacturerName = "External fixture";
        PluginSlot inactive {external.name, external.createXml()->toString(), opening};
        track.plugins = {inactive};
        if (!session->setTrackSettings(0, track)) return 1651;
        track.plugins.front().live = PluginRuntime::load(inactive, 48000, false, error);
        if (!track.plugins.front().live || !session->setTrackSettings(0, track) || !session->undo() ||
            session->arrangement().tracks.front().plugins.front().live || !session->redo() ||
            !session->arrangement().tracks.front().plugins.front().live) return 1651;

        const auto live = session->arrangement().tracks.front().plugins.front().live;
        if (!renderOtherTrackStem(*session, live) || live->appliedResetGeneration != live->resetGeneration.load(std::memory_order_relaxed)) return 1672;

        const Files files;
        inactive.bypassed = true;
        track.plugins = {inactive};
        auto master = session->arrangement().master;
        master.plugins = {inactive};
        if (!session->setTrackSettings(0, track) || !session->setMasterSettings(master) ||
            session->saveProject(files.project).isNotEmpty() || session->openProject(files.project).isNotEmpty())
            return 1651;
        const auto opened = session->arrangement();
        const auto& channelInsert = opened.tracks.front().plugins.front();
        const auto& masterInsert = opened.master.plugins.front();
        if (!channelInsert.live || !masterInsert.live || channelInsert.live == masterInsert.live ||
            !channelInsert.bypassed || !masterInsert.bypassed ||
            channelInsert.live->captureState() != *opening || masterInsert.live->captureState() != *opening)
            return 1651;
        if (session->openProject(files.project, nullptr, {}, true).isNotEmpty()) return 1651;
        const auto safe = session->arrangement();
        if (safe.tracks.front().plugins.front().live || safe.master.plugins.front().live ||
            !safe.master.plugins.front().savedState || *safe.master.plugins.front().savedState != *opening)
            return 1651;
    }
    for (const auto* name : {"uDAW Wave Atlas", "uDAW Vowel Keys"})
    {
        const auto description = PluginRuntime::installedUdawPlugin(name, true);
        if (!description) return 1652;
        auto session = std::make_unique<Session>();
        if (session->addTrack({}, true) != 0) return 1653;
        auto track = session->arrangement().tracks.front();
        track.instrument = PluginSlot{description->name, description->createXml()->toString()};
        juce::String error;
        track.instrument->live = PluginRuntime::load(*track.instrument, session->sampleRate(), false, error, true);
        if (!track.instrument->live || !session->setTrackSettings(0, track)) return 1654;
        const Files files;
        session->renameTrack(0, "New name");
        if (session->saveProject(files.project).isNotEmpty() || session->openProject(files.project).isNotEmpty()) return 1655;
        const auto check = [&](const char* title) {
            const auto restored = session->arrangement().tracks.front();
            if (restored.name != title || !restored.instrument || !restored.instrument->live ||
                restored.instrument->live->description().name != name)
            {
                std::fprintf(stderr, "Expected %s on %s, got %s on %s.\n", name, title,
                    restored.instrument && restored.instrument->live ?
                        restored.instrument->live->description().name.toRawUTF8() : "(unloaded)", restored.name.toRawUTF8());
                return false;
            }
            if (PluginRuntime::cloneForOffline(*restored.instrument, session->sampleRate(), error, true)) return true;
            std::fprintf(stderr, "%s offline preparation failed. %s\n", name, error.toRawUTF8());
            return false;
        };
        if (!check("New name") || !session->undo() || !check(track.name.toRawUTF8()) || !session->redo() || !check("New name"))
            return 1656;
        if (session->openProject(files.project, nullptr, {}, true).isNotEmpty()) return 1657;
        const auto safe = session->arrangement().tracks.front();
        if (!safe.instrument || safe.instrument->live) return 1658;
    }
    for (const auto& devices : {
        std::initializer_list<const char*>{"uDAW Guitar Pedalboard", "uDAW Spring Tank", "uDAW Reflection Sequencer",
                                           "uDAW Resonance Room", "uDAW Acoustic Spaces", "uDAW Vinyl Crackle"},
        std::initializer_list<const char*>{"uDAW Stereo Width", "uDAW Quickening Echo", "uDAW Spectral Duck",
                                           "uDAW Frequency Shift", "uDAW Tape Gesture", "uDAW Motion Filter",
                                           "uDAW Carrier Voice", "uDAW Beat Repeat"},
        std::initializer_list<const char*>{"uDAW Phase Align", "uDAW Optical Level", "uDAW Band Drive",
                                           "uDAW Band Image", "uDAW Band Dynamics", "uDAW Band Envelope"}})
    {
        auto session = std::make_unique<Session>();
        const Files files;
        const auto fail = [](const juce::String& detail) {
            std::fprintf(stderr, "Bundled plug-in history: %s\n", detail.toRawUTF8());
            return 1640;
        };
        if (session->addTrack() != 0) return fail("Could not create the test track.");
        auto track = session->arrangement().tracks.front();
        for (const auto* name : devices)
        {
            const auto description = PluginRuntime::installedUdawPlugin(name);
            if (!description) return fail(juce::String("Missing fixture: ") + name);
            PluginSlot slot {description->name, description->createXml()->toString()};
            juce::String error;
            slot.live = PluginRuntime::load(slot, session->sampleRate(), false, error);
            if (!slot.live) return fail(error);
            track.plugins.push_back(std::move(slot));
        }
        if (!session->setTrackSettings(0, track)) return fail("Could not set the insert chain.");
        session->renameTrack(0, "After rename");
        if (const auto error = session->saveProject(files.project); error.isNotEmpty()) return fail(error);
        if (const auto error = session->openProject(files.project); error.isNotEmpty()) return fail(error);
        const auto loaded = [&](const char* name) {
            const auto restored = session->arrangement().tracks.front();
            if (restored.name != name || restored.plugins.size() != track.plugins.size())
            {
                std::fprintf(stderr, "Expected track %s with %zu inserts; found %s with %zu inserts.\n",
                             name, track.plugins.size(), restored.name.toRawUTF8(), restored.plugins.size());
                return false;
            }
            for (const auto& slot : restored.plugins)
                if (!slot.live)
                {
                    std::fprintf(stderr, "%s did not load on %s.\n", slot.name.toRawUTF8(), name);
                    return false;
                }
            return true;
        };
        if (!loaded("After rename") || !session->undo() || !loaded(track.name.toRawUTF8()) ||
            !session->redo() || !loaded("After rename")) return fail("The reopened project, Undo or Redo had different inserts.");
        const auto restored = session->arrangement().tracks.front();
        for (const auto& slot : restored.plugins)
        {
            juce::String error;
            const auto offline = PluginRuntime::cloneForOffline(slot, session->sampleRate(), error);
            if (!offline) return fail(slot.name + " failed offline preparation. " + error);
        }
    }
    {
        auto slot = dspFixture(std::make_unique<SampleDelayPlugin>(8));
        auto& runtime = *slot.live;
        std::array<float, 512> left, right;
        left.fill(0.4f);
        right = left;
        runtime.process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
        juce::WaitableEvent acquired, release;
        std::thread hold([&] {
            const juce::ScopedLock lock(runtime.instance->getCallbackLock());
            acquired.signal();
            release.wait();
        });
        acquired.wait();
        left.fill(0);
        right.fill(0);
        juce::MidiBuffer noteOff;
        noteOff.addEvent(juce::MidiMessage::noteOff(1, 60), 3);
        runtime.process(left.data(), right.data(), 512, 512, 48000, {120, {}, {}}, &noteOff);
        release.signal();
        hold.join();
        if (runtime.skippedBlocks.load() != 1 || runtime.deferredNoteCount != 1 ||
            std::abs(left.front() - 0.4f) > 0.0001f || left.back() != 0) return 1641;
        left.fill(0.4f);
        right = left;
        runtime.process(left.data(), right.data(), 512, 1024, 48000, {120, {}, {}}, &noteOff);
        if (runtime.deferredNoteCount != 0 || std::abs(left.back() - 0.4f) > 0.0001f) return 1641;

        acquired.reset();
        release.reset();
        std::thread heldAcrossReset([&] {
            const juce::ScopedLock lock(runtime.instance->getCallbackLock());
            acquired.signal();
            release.wait();
        });
        acquired.wait();
        juce::MidiBuffer events;
        events.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
        runtime.process(left.data(), right.data(), 512, 1536, 48000, {120, {}, {}}, &events);
        runtime.requestReset();
        events.clear();
        events.addEvent(juce::MidiMessage::noteOn(1, 61, static_cast<juce::uint8>(100)), 0);
        runtime.process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}}, &events);
        release.signal();
        heldAcrossReset.join();
        events.clear();
        runtime.process(left.data(), right.data(), 512, 512, 48000, {120, {}, {}}, &events);
        if (static_cast<const SampleDelayPlugin&>(*runtime.instance).noteOns != (1u << (61 % 32))) return 2207;
    }
    return 0;
}
}
