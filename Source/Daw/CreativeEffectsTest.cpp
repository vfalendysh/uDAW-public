#include "Mixer.h"
#include "PluginHost.h"
#include "CreativeEffectTestHelpers.h"
#include "../Inserts/CitySoundscapes/CityPresets.h"
#include "../Inserts/Reinisfjara/ReinisfjaraPresets.h"
#include "../Inserts/NightLoom/NightLoom.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "../Inserts/VinylCrackle/VinylCrackle.h"
#include "../Inserts/CreativeMotion/IceRelay.h"
#include "../Inserts/CreativeMotion/SignalWeather.h"
#include "../Inserts/CreativeMotion/Switchyard.h"
#include "../Shared/Dsp/SoundscapeDsp.h"
#include <cstdio>

namespace
{
using namespace creativeTest;

Measurement render(PluginRuntime& runtime, double rate, int blocks, bool instrument)
{
    return renderBlocks([&](auto& audio, auto& midi, int at) {
        runtime.process(audio.getWritePointer(0), audio.getWritePointer(1), blockSize, at, rate, {120, {}, {}},
                        instrument ? &midi : nullptr);
    }, rate, blocks, !instrument, instrument);
}

bool verifyNightLoomAdvanced()
{
    studio::NightLoom synth;
    synth.prepareToPlay(48000, blockSize);
    constexpr std::array ids {"character", "intervals", "gate", "bloom", "drift", "tone", "space", "level",
                              "attack", "release", "cutoff", "roomSize", "wetMix", "damping",
                              "driftRate", "pitchDepth", "panDepth"};
    const auto& parameters = synth.getParameters();
    if (parameters.size() != static_cast<int>(ids.size())) return false;
    for (int i = 0; i < parameters.size(); ++i)
    {
        auto* control = dynamic_cast<juce::RangedAudioParameter*>(parameters[i]);
        if (!control || control->paramID != ids[static_cast<size_t>(i)] || !control->isAutomatable()) return false;
    }
    const auto capture = [&] {
        juce::MemoryBlock result;
        synth.getStateInformation(result);
        return result;
    };
    const auto restore = [&](const juce::MemoryBlock& state) {
        synth.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    };
    juce::MemoryBlock legacy;
    {
        juce::MemoryOutputStream out(legacy, false);
        out.writeInt(1);
        for (int i = 0; i < 8; ++i) out.writeFloat(parameters[i]->getValue());
    }
    for (size_t i = 8; i < ids.size(); ++i) set(synth, ids[i], 55.f);
    const auto edited = capture();
    restore(legacy);
    for (int i = 8; i < parameters.size(); ++i)
        if (parameters[i]->getValue() != 0.f) return false;
    const auto opening = capture();
    restore(edited);
    if (edited == opening || capture() != edited) return false;
    restore(legacy);

    const std::unique_ptr<juce::AudioProcessorEditor> editor(synth.createEditor());
    if (!editor) return false;
    studio::addPluginAbout(*editor, {synth.getName(), "1.0.0", "uDAW", "VST3", true});
    const auto button = [&](const char* id) { return dynamic_cast<juce::Button*>(find(*editor, id)); };
    auto* page = button("advanced-settings");
    auto* body = find(*editor, "night-loom-advanced");
    auto* quick = find(*editor, "character-0");
    auto* strip = quick ? quick->findParentComponentOfClass<juce::Viewport>() : nullptr;
    auto* attack = dynamic_cast<juce::Slider*>(find(*editor, "attack-dial"));
    auto* presets = button("effect-factory-presets");
    auto* cancel = button("effect-presets-cancel");
    auto* apply = button("effect-presets-use");
    if (!page || !body || body->isVisible() || !strip || !strip->isVisible() || !attack ||
        !presets || !cancel || !apply) return false;
    const auto bounds = editor->getLocalBounds();
    page->setToggleState(true, juce::sendNotificationSync);
    if (!body->isVisible() || strip->isVisible() || editor->getLocalBounds() != bounds) return false;
    for (size_t i = 8; i < ids.size(); ++i)
    {
        auto* dial = find(*body, juce::String(ids[i]) + "-dial");
        if (!dial || dial->getBounds().isEmpty() || !body->getLocalBounds().contains(dial->getBounds())) return false;
    }
    auto* cutoff = dynamic_cast<juce::Slider*>(find(*body, "cutoff-dial"));
    if (!cutoff || attack->getDoubleClickReturnValue() != -1) return false;
    cutoff->setValue(10, juce::sendNotificationSync);
    attack->setValue(0, juce::sendNotificationSync);
    if (cutoff->getValue() != 20 || attack->getValue() != 1) return false;
    cutoff->setValue(cutoff->getDoubleClickReturnValue(), juce::sendNotificationSync);
    attack->setValue(12, juce::sendNotificationSync);
    page->setToggleState(false, juce::sendNotificationSync);
    if (body->isVisible() || !strip->isVisible()) return false;
    page->setToggleState(true, juce::sendNotificationSync);
    if (attack->getValue() != 12 || capture() != opening || !snapshot(*editor, "Night Loom - Advanced")) return false;
    synth.setNonRealtime(true);
    const auto offline = creativeTest::render(synth, 48000, 24, false, true);
    synth.setNonRealtime(false);
    synth.reset();
    const auto audition = creativeTest::render(synth, 48000, 24, false, true);
    studio::NightLoom reference;
    reference.prepareToPlay(48000, blockSize);
    const auto original = creativeTest::render(reference, 48000, 24, false, true);
    if (offline.energy != original.energy || !audition.finite || audition.energy < 2 * original.energy) return false;
    presets->onClick();
    auto* list = dynamic_cast<juce::ListBox*>(find(*editor, "effect-presets-results"));
    if (!list || !body->isVisible()) return false;
    list->selectRow(0);
    if (attack->getValue() != -1 || capture() != opening || !snapshot(*editor, "Night Loom - Advanced Presets")) return false;
    cancel->onClick();
    if (capture() != opening) return false;
    attack->setValue(20, juce::sendNotificationSync);
    set(synth, "release", 730);
    apply->onClick();
    return static_cast<juce::AudioParameterFloat*>(parameters[8])->get() == 20 &&
           static_cast<juce::AudioParameterFloat*>(parameters[9])->get() == 730;
}

bool verifyNightLoomSound()
{
    const auto measure = [](const char* id, float value) {
        studio::NightLoom voice;
        voice.prepareToPlay(48000, blockSize);
        set(voice, "space", 100);
        set(voice, "bloom", 15);
        set(voice, id, value);
        const auto held = creativeTest::render(voice, 48000, 95, false, true);
        juce::MidiBuffer midi;
        for (const auto note : {45, 52, 55}) midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        juce::AudioBuffer<float> block(2, blockSize);
        voice.processBlock(block, midi);
        const auto tail = creativeTest::render(voice, 48000, 50, false, false);
        return std::pair{held.energy, tail.energy};
    };
    if (!(measure("attack", 4).first > 2 * measure("attack", 2100).first)) return false;
    const auto shortRelease = measure("release", 4);
    const auto longRelease = measure("release", 1500);
    if (shortRelease.first != longRelease.first || !(shortRelease.second < longRelease.second)) return false;
    for (const juce::String id : {"cutoff", "roomSize", "wetMix", "damping", "driftRate", "pitchDepth", "panDepth"})
    {
        const auto low = measure(id.toRawUTF8(), 20).first;
        const auto high = measure(id.toRawUTF8(), id == "cutoff" ? 10000.f : 100.f).first;
        if (!std::isfinite(low) || !std::isfinite(high) || std::abs(low - high) < .00001) return false;
    }
    return true;
}

bool verifyDelayTiming()
{
    studio::CreativeEffect delay(studio::CreativeEffect::Kind::delay);
    delay.prepareToPlay(48000, 2048);
    constexpr std::array ids {"division", "time", "feedback", "cutoff", "duck", "routing", "mix",
                              "duckAttack", "duckRelease"};
    const auto& controls = delay.getParameters();
    if (controls.size() != static_cast<int>(ids.size())) return false;
    for (int i = 0; i < controls.size(); ++i)
    {
        auto* control = dynamic_cast<juce::RangedAudioParameter*>(controls[i]);
        if (!control || control->paramID != ids[static_cast<size_t>(i)] || !control->isAutomatable()) return false;
    }
    set(delay, "time", 10);
    set(delay, "feedback", 0);
    set(delay, "mix", 100);
    set(delay, "duck", 100);
    const auto capture = [&] {
        juce::MemoryBlock state;
        delay.getStateInformation(state);
        return state;
    };
    const auto restore = [&](const juce::MemoryBlock& state) {
        delay.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    };
    juce::MemoryBlock legacy;
    {
        juce::MemoryOutputStream out(legacy, false);
        out.writeInt(1);
        for (int i = 0; i < 7; ++i) out.writeFloat(controls[i]->getValue());
    }
    if (capture() != legacy) return false;
    // Change from 10 to 20 ms just as the first echo arrives. The old
    // 35 ms glide advances the read head by a fraction of a sample.
    {
        set(delay, "duck", 0);
        juce::AudioBuffer<float> block(2, 480);
        block.clear();
        block.setSample(0, 0, .5f);
        juce::MidiBuffer midi;
        delay.processBlock(block, midi);
        set(delay, "time", 20);
        block.clear();
        delay.processBlock(block, midi);
        const auto fraction = 480 * (1 - std::exp(-1.0 / (48000 * .035)));
        const auto tone = 1 - std::exp(-2 * std::numbers::pi * 8000 / 48000);
        if (std::abs(block.getSample(0, 0) - .5 * tone * (1 - fraction)) > .0001) return false;
        restore(legacy);
    }
    // A 10 ms repeat spans both sides of the input falling edge at frame 1500.
    const auto pulse = [&] {
        delay.reset();
        juce::AudioBuffer<float> block(2, 2048);
        block.clear();
        for (int side = 0; side < 2; ++side)
            juce::FloatVectorOperations::fill(block.getWritePointer(side), .5f, 1500);
        juce::MidiBuffer midi;
        delay.processBlock(block, midi);
        return std::pair{block.getSample(0, 540), block.getSample(0, 1900)};
    };
    const auto original = pulse();
    set(delay, "duckRelease", 1);
    const auto recovery = pulse();
    if (recovery.first != original.first || !(recovery.second > 2 * original.second)) return false;
    set(delay, "duckAttack", 100);
    const auto edited = capture();
    if (edited == legacy || !(pulse().first > 2 * original.first)) return false;
    restore(legacy);
    if (capture() != legacy || pulse() != original) return false;
    restore(edited);
    if (capture() != edited) return false;
    restore(legacy);

    const std::unique_ptr<juce::AudioProcessorEditor> editor(delay.createEditor());
    if (!editor) return false;
    studio::addPluginAbout(*editor, {delay.getName(), "1.0.0", "uDAW", "VST3", false});
    const auto button = [&](const char* id) { return dynamic_cast<juce::Button*>(find(*editor, id)); };
    auto* page = button("advanced-settings");
    auto* presets = button("effect-factory-presets");
    auto* cancel = button("effect-presets-cancel");
    auto* apply = button("effect-presets-use");
    auto* quick = find(*editor, "division-0");
    auto* strip = quick ? quick->findParentComponentOfClass<juce::Viewport>() : nullptr;
    auto* attack = dynamic_cast<juce::Slider*>(find(*editor, "detector-attack"));
    auto* release = dynamic_cast<juce::Slider*>(find(*editor, "detector-release"));
    if (!page || !presets || !cancel || !apply || !strip || !strip->isVisible() || !attack || !release ||
        !snapshot(*editor, "Stereo Tempo Delay - Quick")) return false;
    auto* rows = strip->getViewedComponent();
    if (!rows || !std::any_of(rows->getChildren().begin(), rows->getChildren().end(), [](const auto* child) {
            return dynamic_cast<const juce::Button*>(child) && child->isVisible() && child->getWidth() > 0 &&
                   child->getTitle() == studio::tr("Tap tempo");
        })) return false;
    const auto bounds = editor->getLocalBounds();
    page->setToggleState(true, juce::sendNotificationSync);
    if (strip->isVisible() || attack->getBounds().isEmpty() || release->getBounds().isEmpty() ||
        editor->getLocalBounds() != bounds) return false;
    attack->setValue(100, juce::sendNotificationSync);
    page->setToggleState(false, juce::sendNotificationSync);
    if (!strip->isVisible() || capture() != legacy || !(pulse().first > 2 * original.first)) return false;
    delay.setNonRealtime(true);
    if (pulse() != original) return false;
    delay.setNonRealtime(false);
    page->setToggleState(true, juce::sendNotificationSync);
    if (!snapshot(*editor, "Stereo Tempo Delay - Advanced")) return false;
    presets->onClick();
    auto* list = dynamic_cast<juce::ListBox*>(find(*editor, "effect-presets-results"));
    if (!list || !list->getListBoxModel() || list->getListBoxModel()->getNumRows() != 10) return false;
    list->selectRow(0);
    if (std::abs(attack->getValue() - 4) > .001 || release->getValue() != 110 || capture() != legacy ||
        !snapshot(*editor, "Stereo Tempo Delay - Advanced Presets")) return false;
    cancel->onClick();
    if (pulse() != original || capture() != legacy) return false;
    attack->setValue(100, juce::sendNotificationSync);
    release->setValue(1, juce::sendNotificationSync);
    apply->onClick();
    if (capture() != edited) return false;

    const auto description = PluginRuntime::installedUdawPlugin("uDAW Stereo Tempo Delay", false);
    if (!description) return false;
    PluginSlot slot {description->name, description->createXml()->toString()};
    juce::String error;
    auto hosted = PluginRuntime::load(slot, 48000, false, error);
    if (!hosted) return false;
    const auto initial = hosted->captureState();
    for (const auto* id : {"duckAttack", "duckRelease"})
    {
        const auto hash = juce::String(juce::VST3ClientExtensions::convertJuceParameterId(id, true));
        if (!hosted->hasAutomationParameter(hash) || !hosted->setPatchParameter(hash, .75f)) return false;
    }
    if (!render(*hosted, 48000, 1, false).finite) return false;
    slot.savedState = std::make_shared<juce::MemoryBlock>(hosted->captureState());
    const auto reopened = PluginRuntime::load(slot, 48000, false, error);
    return reopened && *slot.savedState != initial && reopened->captureState() == *slot.savedState;
}

bool verifyPacketContinuity()
{
    studio::SignalWeather effect;
    set(effect, "loss", 90.f);
    set(effect, "bandwidth", 16500.f);
    set(effect, "grit", 0.f);
    set(effect, "mix", 100.f);
    constexpr auto rate = 48000;
    effect.prepareToPlay(rate, blockSize);
    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    float previous = 0.f;
    for (int block = 0; block < 6 * rate / blockSize; ++block)
    {
        for (int frame = 0; frame < blockSize; ++frame)
        {
            const auto phase = 2.0 * std::numbers::pi * 73.0 * (block * blockSize + frame) / rate;
            const auto sample = .24f * static_cast<float>(std::sin(phase));
            audio.setSample(0, frame, sample);
            audio.setSample(1, frame, -sample);
        }
        effect.processBlock(audio, midi);
        for (int frame = 0; frame < blockSize; ++frame)
        {
            const auto sample = audio.getSample(0, frame);
            if (!std::isfinite(sample) || std::abs(sample - previous) > .035f) return false;
            previous = sample;
        }
    }
    return true;
}

bool verifySoundscapeTrackMidi(const PluginSlot& slot)
{
    Session session;
    if (session.addTrack({}, true) != 0) return false;
    auto track = session.arrangement().tracks.front();
    track.midiInput = "soundscape-test-controller";
    if (!session.setTrackSettings(0, track) || !session.setMidiInstrument(track.id, slot)) return false;
    session.setMidiMonitorTracks({track.id}, track.id);

    juce::AudioBuffer<float> audio(2, 512);
    const auto output = [&] {
        float peak = 0.f;
        for (int block = 0; block < 12; ++block)
        {
            session.audioDeviceIOCallbackWithContext(nullptr, 0, audio.getArrayOfWritePointers(), 2, 512, {});
            peak = std::max(peak, audio.getMagnitude(0, 512));
        }
        return peak;
    };
    const auto note = juce::MidiMessage::noteOn(1, 60, .85f);
    session.receiveMidi("different-controller", note);
    if (output() > .0001f) return false;
    session.receiveMidi(track.midiInput, note);
    if (output() < .015f) return false;
    session.receiveMidi(track.midiInput, juce::MidiMessage::allSoundOff(1));
    if (output() > .0001f) return false;

    session.previewMidi(track.id, note);
    if (output() < .015f) return false;
    session.previewMidi(track.id, juce::MidiMessage::allSoundOff(1));
    if (output() > .0001f) return false;

    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes.push_back({0, 1, 60, 105, 1});
    if (!session.putMidiClip({juce::Uuid{}, track.id, "Soundscape notes", 0, 2, pattern})) return false;
    session.seek(0);
    session.togglePlayback();
    const auto clipPeak = output();
    slot.live->reset();
    return clipPeak >= .015f;
}

bool verifyLongSoundscape(const PluginSlot& slot, std::span<const float> preset, int seconds)
{
    Session session;
    if (session.addTrack({}, true) != 0) return false;
    const auto track = session.arrangement().tracks.front();
    if (!session.setMidiInstrument(track.id, slot) || slot.live->playsContinuousScene()) return false;

    const auto factoryState = slot.live->captureState();
    const auto changes = slot.live->changes();
    const juce::ScopeGuard restore{[&] { slot.live->restorePreviewState(factoryState, changes); }};
    juce::AudioPluginFormatManager formats;
    formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::String error;
    auto authored = formats.createPluginInstance(slot.live->description(), 48000, blockSize, error);
    if (!authored || static_cast<size_t>(authored->getParameters().size()) < preset.size()) return false;
    // Presets use the processor's declared parameter order, including its discrete choices.
    for (size_t i = 0; i < preset.size(); ++i)
    {
        auto* parameter = authored->getParameters()[static_cast<int>(i)];
        const auto maximum = parameter->isDiscrete() ? parameter->getNumSteps() - 1 : 100;
        if (maximum <= 0 || preset[i] < 0 || preset[i] > maximum) return false;
        parameter->setValueNotifyingHost(preset[i] / maximum);
    }
    juce::MemoryBlock state;
    authored->getStateInformation(state);
    slot.live->restorePreviewState(state, changes);
    if (!slot.live->playsContinuousScene() || session.songLength() != 0.0) return false;

    juce::AudioBuffer<float> audio(2, blockSize);
    const auto renderBlock = [&] {
        session.audioDeviceIOCallbackWithContext(nullptr, 0, audio.getArrayOfWritePointers(), 2, blockSize, {});
        return audio.getMagnitude(0, blockSize);
    };
    session.togglePlayback();
    float minimumWindowPeak = 1.f;
    for (int second = 0; second < seconds; ++second)
    {
        float peak = 0.f;
        while (session.position() < second + 1.0)
        {
            const auto before = session.position();
            const auto blockPeak = renderBlock();
            if (!std::isfinite(blockPeak) || session.position() <= before) return false;
            peak = std::max(peak, blockPeak);
        }
        minimumWindowPeak = std::min(minimumWindowPeak, peak);
    }
    std::printf("%s: %d seconds without clips, quietest 1-second peak %.5f.\n",
                slot.name.toRawUTF8(), seconds, minimumWindowPeak);
    if (minimumWindowPeak < .004f || session.songLength() != 0.0) return false;
    session.stop();
    if (renderBlock() > .0001f || session.position() != 0.0) return false;

    auto project = session.arrangement();
    project.tracks.front().instrument->bypassed = true;
    if (Mixer::endFrame(project, 48000, -1, 0, 2, true, nullptr, true) != 0) return false;
    project.tracks.front().instrument->bypassed = false;
    project.tracks.front().mix.muted = true;
    return Mixer::endFrame(project, 48000, -1, 0, 2, true, nullptr, true) == 0;
}

bool captureTexturePreviews(const auto& effects)
{
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_TEXTURE_PREVIEWS", {});
    if (!juce::File::isAbsolutePath(path)) return true;
    const juce::File directory(path);
    if (directory.createDirectory().failed()) return false;
    constexpr int rate = 48000, duration = rate * 10;
    juce::AudioBuffer<float> dry(2, duration), output(2, duration);
    studio::soundscapeDsp::Oscillator::prepare();
    const auto sine = studio::soundscapeDsp::Oscillator::sine;
    for (int frame = 0; frame < duration; ++frame)
    {
        const auto time = static_cast<float>(frame) / rate;
        const auto beat = std::fmod(time, .5f);
        const auto attack = std::min(1.f, beat * 200.f);
        const auto pulse = attack * std::exp(-beat * 13.f);
        const auto note = std::array{110.f, 130.81f, 146.83f, 98.f}[static_cast<int>(time * 2.f) % 4];
        const auto pluck = pulse * (.21f * sine(note * beat) + .12f * sine(note * beat * 2.f) +
                                    .038f * sine(note * beat * 4.f));
        const auto chord = (0.4f + .6f * std::min(1.f, time)) * .045f *
            (sine(220.f * time) + .52f * sine(329.63f * time) + .24f * sine(523.25f * time));
        dry.setSample(0, frame, pluck + chord);
        dry.setSample(1, frame, .76f * pluck + chord + .021f * sine(277.18f * time));
    }

    studio::VinylCrackle vinyl;
    set(vinyl, "density", 25.f);
    set(vinyl, "pop-level", -19.f);
    set(vinyl, "surface", 45.f);
    const std::array<juce::AudioPluginInstance*, 5> examples {
        effects[0].get(), effects[1].get(), effects[2].get(), effects[3].get(), &vinyl
    };
    juce::MidiBuffer notes, midi;
    for (int note : {45, 52, 59, 64})
    {
        notes.addEvent(juce::MidiMessage::noteOn(1, note, .68f), rate / 2 + (note % 7) * rate / 9);
        notes.addEvent(juce::MidiMessage::noteOff(1, note), rate * 7 + (note % 5) * rate / 8);
    }
    for (auto* effect : examples)
    {
        if (effect->acceptsMidi()) output.clear();
        else output.makeCopyOf(dry);
        effect->prepareToPlay(rate, blockSize);
        for (int frame = 0; frame < duration; frame += blockSize)
        {
            const auto count = std::min(blockSize, duration - frame);
            juce::AudioBuffer<float> block(output.getArrayOfWritePointers(), 2, frame, count);
            midi.clear();
            if (effect->acceptsMidi()) midi.addEvents(notes, frame, count, -frame);
            effect->processBlock(block, midi);
        }
        output.applyGainRamp(0, rate / 10, 0.f, 1.f);
        output.applyGainRamp(duration - rate / 2, rate / 2, 1.f, 0.f);
        if (!writeSoundscapePreview(directory.getChildFile(effect->getName() + ".wav"), output, rate)) return false;
    }
    return true;
}

}

int runCreativeEffectsTest()
{
    auto project = std::make_unique<Session>();
    if (project->addTrack() != 0) return 2310;
    auto inserts = project->arrangement().tracks.front();
    const auto fail = [](const juce::String& name, const char* operation) {
        std::fprintf(stderr, "%s: %s failed.\n", name.toRawUTF8(), operation);
        return 2310;
    };
    std::array<std::unique_ptr<juce::AudioPluginInstance>, 4> effects {
        std::make_unique<studio::NightLoom>(), std::make_unique<studio::IceRelay>(),
        std::make_unique<studio::SignalWeather>(), std::make_unique<studio::Switchyard>()
    };
    if (!verifyDelayTiming()) return fail("Stereo Tempo Delay", "ducking timing, draft and VST3 recall");
    if (!verifyPacketContinuity()) return fail("Signal Weather", "repeated packet continuity");
    if (!captureTexturePreviews(effects)) return fail("Creative effects", "audio previews");
    for (const auto& effect : effects)
    {
        const auto name = effect->getName();
        const auto instrument = effect->acceptsMidi();
        for (const double rate : {44100.0, 48000.0, 96000.0})
        {
            effect->prepareToPlay(rate, blockSize);
            const auto output = render(*effect, rate, 160, !instrument, instrument);
            if (!output.finite || output.peak > 1.0f || output.peak < .025f ||
                (instrument ? output.beforeNote != 0.f : output.error < .02f))
                return fail(name, "stereo render");
        }
        if (!verifyEditor(*effect, instrument ? 12 : 10))
            return fail(name, "ivory editor and presets");

        const auto description = PluginRuntime::installedUdawPlugin("uDAW " + name, instrument);
        if (!description || description->isInstrument != instrument) return fail(name, "bundled VST3 scan");
        PluginSlot slot {description->name, description->createXml()->toString()};
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error, instrument);
        if (!slot.live) return fail(name, "bundled VST3 load");
        const auto hosted = render(*slot.live, 48000, 144, instrument);
        if (!hosted.finite || hosted.peak < .025f) return fail(name, "hosted stereo render");
        {
            const auto editor = slot.live->createEditor();
            if (!editor || editor->getWidth() < 640 || editor->getHeight() != studio::instrumentPanel::SpaceControls::height)
                return fail(name, "hosted editor size");
        }

        if (instrument)
        {
            const auto attackId = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("attack", true));
            if (!slot.live->hasAutomationParameter(attackId)) return fail(name, "advanced VST3 automation");
            set(*effect, "attack", 230);
        }
        juce::MemoryBlock authored, wrapped;
        effect->getStateInformation(authored);
        juce::XmlElement state("VST3PluginState");
        state.createNewChildElement("IComponent")->addTextElement(authored.toBase64Encoding());
        juce::AudioProcessor::copyXmlToBinary(state, wrapped);
        const auto factoryState = slot.live->captureState();
        slot.live->restorePreviewState(wrapped, slot.live->changes());
        const auto saved = slot.live->captureState();
        if (saved == factoryState) return fail(name, "edited VST3 state");
        if (instrument)
        {
            if (project->addTrack(name, true) < 0 ||
                !project->setMidiInstrument(project->arrangement().tracks.back().id, slot))
                return fail(name, "MIDI track insert");
        }
        else inserts.plugins.push_back(std::move(slot));
    }
    // Exercise the same VST3 binaries that the shipped host discovers and loads.
    using namespace studio::citySoundscapes;
    const std::array soundscapes {
        std::pair<const char*, std::span<const float>>{"Day in Tokyo", tokyoPresets[tokyoPresets.size() - 2].values},
        std::pair<const char*, std::span<const float>>{"Spirit of Kyoto", kyotoPresets[kyotoPresets.size() - 2].values},
        std::pair<const char*, std::span<const float>>{"Reinisfjara", studio::iceland::presets.back().values}
    };
    for (const auto& [name, preset] : soundscapes)
    {
        const juce::String pluginName = juce::String("uDAW ") + name;
        const auto description = PluginRuntime::installedUdawPlugin(pluginName, true);
        if (!description || !description->isInstrument || description->pluginFormatName != "VST3")
            return fail(name, "bundled VST3 scan");
        PluginSlot slot {description->name, description->createXml()->toString()};
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error, true);
        if (!slot.live) return fail(name, "bundled VST3 load");
        const auto hosted = render(*slot.live, 48000, 144, true);
        if (!hosted.finite || hosted.peak < .025f) return fail(name, "hosted stereo render");
        slot.live->reset();
        if (!verifySoundscapeTrackMidi(slot)) return fail(name, "MIDI controller, piano roll preview, or clip routing");
        if (!verifyLongSoundscape(slot, preset, 190)) return fail(name, "continuous playback without clips");
        {
            const auto editor = slot.live->createEditor();
            if (!editor || editor->getWidth() < 640 || editor->getHeight() != studio::instrumentPanel::SpaceControls::height)
                return fail(name, "hosted editor size");
        }
        const auto factory = slot.live->captureState();
        if (!slot.live->setPatchParameter("Playback", 1.0f) || slot.live->captureState() == factory ||
            project->addTrack(name, true) < 0 || !project->setMidiInstrument(project->arrangement().tracks.back().id, slot))
            return fail(name, "edited VST3 state or MIDI track insert");
    }
    if (!project->setTrackSettings(0, inserts)) return fail("Creative effects", "project insert setup");
    {
        const juce::TemporaryFile temporary("-creative-project");
        const auto folder = temporary.getFile();
        const juce::ScopeGuard cleanup{[&] { folder.deleteRecursively(); }};
        const auto manifest = folder.getChildFile("Project.udaw");
        auto reopened = std::make_unique<Session>();
        if (project->saveProject(manifest).isNotEmpty() || reopened->openProject(manifest).isNotEmpty())
            return fail("Creative effects", "project reload");
        const auto tracks = reopened->arrangement().tracks;
        const auto original = project->arrangement();
        if (tracks.size() != original.tracks.size() || tracks[0].plugins.size() != inserts.plugins.size())
            return fail("Creative effects", "automatic project insert load");
        for (size_t i = 0; i < inserts.plugins.size(); ++i)
        {
            const auto& restored = tracks[0].plugins[i];
            if (!restored.live || restored.live->captureState() != inserts.plugins[i].live->captureState())
                return fail(restored.name, "edited insert state round trip");
        }
        for (size_t i = 1; i < tracks.size(); ++i)
        {
            const auto& source = original.tracks[i].instrument;
            const auto& restored = tracks[i].instrument;
            if (!source || !source->live || !restored || !restored->live ||
                source->live->captureState() != restored->live->captureState())
                return fail(tracks[i].name, "edited instrument state round trip");
        }
    }

    if (!verifyNightLoomAdvanced()) return fail("Night Loom", "advanced controls, state and preset draft");
    if (!verifyNightLoomSound()) return fail("Night Loom", "independent envelope, reverb and motion");
    studio::NightLoom loom;
    loom.prepareToPlay(48000, blockSize);
    const auto chord = render(loom, 48000, 84, false, true);
    loom.reset();
    const auto top = render(loom, 48000, 84, false, true, true);
    if (std::abs(chord.energy - top.energy) < 0.1)
        return fail("Night Loom", "simultaneous note-on polyphony");
    {
        set(loom, "gate", 1);
        loom.reset();
        render(loom, 48000, 64, false, true);
        juce::AudioBuffer<float> audio(2, blockSize);
        juce::MidiBuffer midi;
        for (const auto note : {45, 52, 55}) midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        loom.processBlock(audio, midi);
        if (!std::isinf(loom.getTailLengthSeconds()) || render(loom, 48000, 48, false, false).peak < .025f)
            return fail("Night Loom", "latched MIDI release");
        midi.addEvent(juce::MidiMessage::allSoundOff(1), 80);
        loom.processBlock(audio, midi);
        if (audio.getMagnitude(0, 0, 80) < .005f || audio.getMagnitude(0, 80, blockSize - 80) != 0.f)
            return fail("Night Loom", "sample-accurate MIDI panic");
    }

    studio::IceRelay ice;
    ice.prepareToPlay(48000, blockSize);
    render(ice, 48000, 150, true, false);
    set(ice, "mode", 1);
    set(ice, "mix", 100);
    const auto frozen = render(ice, 48000, 680, false, false);
    if (!std::isinf(ice.getTailLengthSeconds()) || !frozen.finite || frozen.peak < .025f ||
        render(ice, 48000, 75, false, false).peak < .025f)
        return fail("Ice Relay", "frozen audio persistence");
    ice.reset();
    if (render(ice, 48000, 25, false, false).peak != 0.f) return fail("Ice Relay", "frozen state reset");

    studio::Switchyard switchyard;
    for (int i = 1; i <= 8; ++i) set(switchyard, ("step-" + juce::String(i)).toRawUTF8(), 0);
    switchyard.prepareToPlay(48000, blockSize);
    if (render(switchyard, 48000, 150, true, false).error != 0.f)
        return fail("Switchyard", "all-pass pattern");

    struct Clock final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return position; }
        PositionInfo position;
    } clock;
    set(switchyard, "step-2", 3);
    set(switchyard, "step-3", 3);
    set(switchyard, "timing", 3);
    set(switchyard, "depth", 100);
    set(switchyard, "mix", 100);
    set(switchyard, "slew", 2);
    switchyard.reset();
    switchyard.setPlayHead(&clock);
    clock.position.setBpm(25.0);
    clock.position.setIsPlaying(true);
    juce::AudioBuffer<float> buffer(2, blockSize);
    juce::MidiBuffer events;
    for (int block = 0; block < 600; ++block)
    {
        clock.position.setPpqPosition(static_cast<double>(block) / 300.0);
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), block < 300 ? .25f : -.35f, blockSize);
        switchyard.processBlock(buffer, events);
        if (block == 561 && buffer.getSample(0, blockSize / 2) < .18f)
            return fail("Switchyard", "25 BPM reverse slice");
    }
    clock.position.setPpqPosition(10.34);
    buffer.clear();
    switchyard.processBlock(buffer, events);
    if (buffer.getMagnitude(0, 0, blockSize) != 0.f)
        return fail("Switchyard", "seek-safe slice history");
    return 0;
}
