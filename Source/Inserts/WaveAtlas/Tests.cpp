#include "../DeviceEditorChecks.h"
#include "WaveAtlas.h"
#include <cstdio>
#include <stdexcept>

namespace
{
using Synth = studio::WaveAtlas;
using Audio = juce::AudioBuffer<float>;
using Message = juce::MidiMessage;
constexpr int rate = 48000;

void check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

std::unique_ptr<Synth> create(double sampleRate = rate)
{
    std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
    auto* synth = dynamic_cast<Synth*>(plugin.get());
    check(synth && synth->acceptsMidi() && synth->getTotalNumInputChannels() == 0 &&
          synth->getTotalNumOutputChannels() == 2 && synth->getParameters().size() == studio::atlas::total,
          "instrument registration");
    synth->prepareToPlay(sampleRate, 512);
    plugin.release();
    return std::unique_ptr<Synth>(synth);
}

void set(Synth& synth, const juce::String& id, float value)
{
    for (auto* p : synth.getParameters())
        if (auto* item = dynamic_cast<juce::RangedAudioParameter*>(p); item && item->paramID == id)
        {
            item->setValueNotifyingHost(item->convertTo0to1(value));
            return;
        }
    throw std::runtime_error(id.toStdString());
}

void applyPatch(Synth& synth, const Synth::Patch& sound)
{
    for (size_t i = 0; i < sound.size(); ++i)
        synth.getParameters()[static_cast<int>(i)]->setValueNotifyingHost(sound[i]);
}

juce::MemoryBlock state(Synth& synth)
{
    juce::MemoryBlock saved;
    synth.getStateInformation(saved);
    return saved;
}

struct Clock final : juce::AudioPlayHead
{
    int64_t sample = 0;
    double tempo = 120, beat = 0;
    bool running = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setTimeInSamples(sample);
        info.setBpm(tempo);
        info.setPpqPosition(beat);
        info.setIsPlaying(running);
        return info;
    }

    void advance(int frames)
    {
        sample += frames;
        beat += frames * tempo / (60 * rate);
    }
};

Audio play(Synth& synth, int length, const juce::MidiBuffer& events = {}, int block = 512, Clock* clock = nullptr)
{
    Audio result(2, length);
    for (int i = 0; i < length; i += block)
    {
        const int frames = std::min(length - i, block);
        Audio buffer(result.getArrayOfWritePointers(), 2, i, frames);
        juce::MidiBuffer midi;
        midi.addEvents(events, i, frames, -i);
        synth.processBlock(buffer, midi);
        if (clock) clock->advance(frames);
    }
    return result;
}

Audio strike(Synth& synth, int frames = 8192, int block = 512)
{
    synth.reset();
    juce::MidiBuffer notes;
    notes.addEvent(Message::noteOn(1, 60, .79f), 19);
    notes.addEvent(Message::noteOff(1, 60), 4096);
    return play(synth, frames, notes, block);
}

float difference(const Audio& a, const Audio& b)
{
    float error = 0;
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const float delta = std::abs(a.getSample(side, i) - b.getSample(side, i));
            check(std::isfinite(delta), "non-finite sample");
            error = std::max(error, delta);
        }
    return error;
}

void checkVoices()
{
    auto synth = create();
    const auto initial = strike(*synth);
    check(initial.getMagnitude(0, 19) == 0 && initial.getMagnitude(19, 4000) > .005f, "MIDI sample offset");
    check(difference(initial, strike(*synth, 8192, 47)) < 1.e-6f, "block-size dependence");
    for (int i = 1; i <= 4; ++i)
    {
        set(*synth, "level-" + juce::String(i), 0);
        set(*synth, "source-" + juce::String(i), 0);
    }
    set(*synth, "drive", 0);
    for (int i = 1; i <= 4; ++i)
    {
        const auto n = juce::String(i);
        set(*synth, "level-" + n, 85);
        set(*synth, "gain-A", 0);
        set(*synth, "gain-B", 100);
        set(*synth, "route-" + n, 0);
        check(strike(*synth).getMagnitude(0, 8192) == 0, "filter A route leak");
        set(*synth, "route-" + n, 1);
        const auto b = strike(*synth);
        check(b.getMagnitude(0, 8192) > .01f, "filter B not audible");
        set(*synth, "gain-A", 100);
        set(*synth, "gain-B", 0);
        check(strike(*synth).getMagnitude(0, 8192) == 0, "filter B route leak");
        set(*synth, "route-" + n, 0);
        const auto a = strike(*synth);
        check(a.getMagnitude(0, 8192) > .01f && difference(a, b) > .001f, "independent filter paths");
        set(*synth, "gain-B", 100);
        set(*synth, "route-" + n, 2);
        const auto both = strike(*synth);
        for (int side = 0; side < 2; ++side)
            for (int frame = 0; frame < 8192; ++frame)
                check(std::abs(both.getSample(side, frame) -
                           .5f * (a.getSample(side, frame) + b.getSample(side, frame))) < 1.e-5f, "parallel routing");
        set(*synth, "gain-A", 0);
        set(*synth, "gain-B", 0);
        set(*synth, "route-" + n, 3);
        set(*synth, "scan-" + n, 0);
        const auto direct = strike(*synth);
        set(*synth, "scan-" + n, 100);
        check(direct.getMagnitude(0, 8192) > .001f && difference(direct, strike(*synth)) > .001f,
              "direct route or wavetable morph");
        set(*synth, "level-" + n, 0);
    }
    applyPatch(*synth, synth->factoryPatch(0));
    set(*synth, "depth-1", -70);
    check(difference(initial, strike(*synth)) > .001f, "modulation matrix has no effect");
    set(*synth, "release", 5);
    const auto dry = strike(*synth, 32000);
    set(*synth, "echo", 38);
    const auto echo = strike(*synth, 32000);
    check(dry.getMagnitude(16000, 16000) == 0 && echo.getMagnitude(18000, 8000) > .001f, "tempo delay");
    set(*synth, "drive", 80);
    check(difference(echo, strike(*synth, 32000)) > .005f, "drive has no effect");
}

void checkPerformance()
{
    auto synth = create();
    set(*synth, "release", 10);
    juce::MidiBuffer events;
    events.addEvent(Message::noteOn(1, 57, .75f), 0);
    events.addEvent(Message::controllerEvent(1, 64, 127), 240);
    events.addEvent(Message::noteOff(1, 57), 480);
    events.addEvent(Message::controllerEvent(1, 64, 0), 4560);
    const auto pedal = play(*synth, 6000, events);
    check(pedal.getMagnitude(3200, 1000) > .001f && pedal.getMagnitude(5200, 800) == 0, "sustain pedal release");
    events.clear();
    for (int i = 0; i < 22; ++i) events.addEvent(Message::noteOn(1, 36 + i, .5f), i * 100);
    events.addEvent(Message::pitchWheel(1, 12000), 2400);
    events.addEvent(Message::controllerEvent(1, 1, 96), 2600);
    events.addEvent(Message::channelPressureChange(1, 98), 2800);
    events.addEvent(Message::allNotesOff(1), 3900);
    const auto chord = play(*synth, 6000, events);
    check(chord.getMagnitude(2400, 1400) > .01f && chord.getMagnitude(4600, 1400) == 0, "voice stealing or stuck notes");

    synth->reset();
    events.clear();
    events.addEvent(Message::noteOn(2, 60, .8f), 0);
    const auto loud = play(*synth, 4000, events);
    set(*synth, "output", -36);
    const auto quiet = play(*synth, 5000);
    check(quiet.getMagnitude(2500, 2000) < .1f * loud.getMagnitude(1000, 2500), "output automation");
    juce::MidiBuffer none;
    Audio bypass(2, 512);
    synth->processBlockBypassed(bypass, none);
    check(bypass.getMagnitude(0, 512) == 0 && play(*synth, 512).getMagnitude(0, 512) == 0, "bypass held notes");
}

void checkClock()
{
    Clock clock;
    auto synth = create();
    synth->setPlayHead(&clock);
    set(*synth, "arp", 1);
    set(*synth, "division", 1);
    set(*synth, "gate", 100);
    juce::MidiBuffer chord;
    for (int key : {60, 64, 67}) chord.addEvent(Message::noteOn(1, key, .7f), 0);
    const auto run = [&](int frames) { return play(*synth, frames, {}, 173, &clock); };
    play(*synth, 12000, chord, 173, &clock);
    check(synth->currentStep() == 60, "first eighth at 120 BPM");
    clock.tempo = 60;
    run(24000);
    check(synth->currentStep() == 64, "second eighth at 60 BPM");
    run(1);
    check(synth->currentStep() == 67, "third arp step");
    clock.advance(48000);
    check(run(1024).getMagnitude(0, 1024) == 0 && synth->currentStep() == -1, "seek left a stuck arp note");
    set(*synth, "arp", 2);
    set(*synth, "octaves", 2);
    set(*synth, "gate", 50);
    play(*synth, 12000, chord, 137, &clock);
    check(synth->currentStep() == 79, "descending octave order");
    run(1);
    check(synth->currentStep() == -1, "arp gate duration");
    clock.running = false;
    check(run(1024).getMagnitude(0, 1024) == 0, "transport stop left arp notes");
    synth->setPlayHead(nullptr);
}

void checkPatches()
{
    auto synth = create();
    for (size_t i = 0; i < studio::atlas::presets().size(); ++i)
    {
        applyPatch(*synth, synth->factoryPatch(i));
        const auto rendered = strike(*synth, 10000);
        check(rendered.getMagnitude(0, 10000) > .0005f, "silent factory preset");
    }
    const auto target = synth->factoryPatch(10);
    const juce::TemporaryFile file{juce::String(Synth::extension)};
    check(Synth::savePatch(file.getFile(), target).isEmpty(), "patch save");
    const auto restored = Synth::readPatch(file.getFile());
    check(restored && *restored == target, "file lost matrix or effect settings");
    applyPatch(*synth, *restored);
    const auto live = strike(*synth, 48000);
    const auto saved = state(*synth);
    auto clone = create();
    clone->setNonRealtime(true);
    clone->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    check(saved == state(*clone) && difference(live, strike(*clone, 48000, 113)) < 1.e-6f,
          "offline state or block-size mismatch");
    check(file.getFile().replaceWithText("broken") && !Synth::readPatch(file.getFile()), "malformed patch accepted");
    auto invalid = target;
    invalid[studio::atlas::matrix] = std::numeric_limits<float>::quiet_NaN();
    check(Synth::savePatch(file.getFile(), invalid).isNotEmpty(), "invalid control value accepted");
}

template<class T>
T* find(juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id) return dynamic_cast<T*>(child);
        if (auto* match = find<T>(*child, id)) return match;
    }
    return nullptr;
}

void checkEditor(const char* png)
{
    auto synth = create();
    const auto initial = state(*synth);
    const auto normal = strike(*synth);
    std::unique_ptr<juce::AudioProcessorEditor> editor(synth->createEditor());
    check(editor && find<juce::Button>(*editor, "plugin-about"), "instrument editor");
    for (const char* id : {"atlas-open", "atlas-save", "atlas-tab-0", "atlas-tab-1", "atlas-tab-2", "atlas-tab-3",
                           "bank-1-menu", "route-4-menu"})
    {
        auto* button = find<juce::Button>(*editor, id);
        check(button && button->getWidth() == 36 && button->getHeight() == 36 && button->getTitle().isNotEmpty(), id);
    }
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds());
    check(image.isValid(), "editor snapshot");
    if (png)
    {
        auto stream = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(png)).createOutputStream();
        check(stream && stream->setPosition(0) && stream->truncate().wasOk() &&
              juce::PNGImageFormat().writeImageToStream(image, *stream), "writing editor preview");
    }
    const auto click = [&](const char* id) {
        auto* button = find<juce::Button>(*editor, id);
        check(button && button->isVisible() && button->onClick, id);
        button->onClick();
    };
    click("atlas-tab-1");
    auto* cutoff = find<juce::Slider>(*editor, "cutoff-A");
    check(cutoff && cutoff->isVisible() && cutoff->getWidth() > 80, "filter page");
    click("atlas-tab-2");
    auto* depth = find<juce::Slider>(*editor, "depth-1");
    check(depth && depth->isVisible(), "matrix page");
    depth->setValue(-65, juce::sendNotificationSync);
    check(state(*synth) == initial && difference(normal, strike(*synth)) > .001f, "matrix audition");
    click("atlas-patch-cancel");
    check(difference(normal, strike(*synth)) < 1.e-6f, "cancel matrix edit");
    click("atlas-tab-3");
    auto* feedback = find<juce::Slider>(*editor, "feedback");
    check(feedback && feedback->isVisible() && feedback->getWidth() > 80, "arpeggiator and FX page");
    click("atlas-presets");
    auto* search = find<juce::TextEditor>(*editor, "atlas-patch-search");
    auto* list = find<juce::ListBox>(*editor, "atlas-patch-results");
    check(search && list && list->getListBoxModel(), "factory browser");
    search->setText("Underpass", false);
    search->onTextChange();
    check(list->getListBoxModel()->getNumRows() > 0, "preset search");
    list->selectRow(0);
    const auto preview = strike(*synth);
    check(state(*synth) == initial && difference(preview, normal) > .001f, "factory preview");
    synth->setNonRealtime(true);
    check(difference(normal, strike(*synth)) < 1.e-6f, "audition leaked into export");
    synth->setNonRealtime(false);
    click("atlas-patch-use");
    check(state(*synth) != initial && difference(preview, strike(*synth)) < 1.e-6f, "factory recall");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (!studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr)) return 98;
    try
    {
        checkVoices();
        checkPerformance();
        checkClock();
        checkPatches();
        checkEditor(argc > 1 ? argv[1] : nullptr);
        for (const auto sampleRate : {44100., 96000., 192000.})
        {
            auto synth = create(sampleRate);
            check(strike(*synth).getMagnitude(0, 8192) > .001f, "sample rate");
        }
        std::puts("PL-009 Wave Atlas voices, routing, modulation, effects, clock, recall and editor passed.");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "PL-009: %s\n", error.what());
        return 1;
    }
}
