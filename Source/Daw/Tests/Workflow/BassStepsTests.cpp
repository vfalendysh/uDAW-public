#include "WorkflowCases.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include "../../SoundLibrary.h"
#include "../../../Inserts/BuiltIn/ModularSynth.h"

namespace workflow_tests
{
namespace
{
using Buffer = juce::AudioBuffer<float>;
constexpr int tempoChange = 96000, noteEnd = 172800;
constexpr std::array changes {TempoChange{2, 150, {4, 4}}};

struct BassClock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return position; }
    PositionInfo position;
};

enum class Variation { original, noAccent, noSlide };

bool sequence(const juce::MemoryBlock& state, Buffer& audio, Variation variation)
{
    BassClock clock;
    studio::ModularSynth voice;
    voice.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    if (voice.length() != 16 || !voice.step(0).accent || !voice.step(3).glide ||
        voice.connection(2) != 3 || voice.isRunning()) return false;
    if (variation == Variation::noAccent)
    {
        auto step = voice.step(0);
        step.accent = false;
        voice.setStep(0, step);
    }
    if (variation == Variation::noSlide)
    {
        auto step = voice.step(3);
        step.glide = false;
        voice.setStep(3, step);
    }

    constexpr int block = 120;
    const TempoMap timing {120, {}, changes};
    voice.setPlayHead(&clock);
    voice.prepareToPlay(rate, block);
    clock.position.setIsPlaying(true);
    audio.setSize(2, 192000);
    audio.clear();
    for (int i = 0; i < audio.getNumSamples(); i += block)
    {
        clock.position.setTimeInSamples(i);
        clock.position.setBpm(timing.bpmAtTime(i / rate));
        clock.position.setPpqPosition(timing.quarterAtTime(i / rate));
        juce::MidiBuffer midi;
        if (i == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 40, static_cast<juce::uint8>(100)), 0);
        if (i == noteEnd) midi.addEvent(juce::MidiMessage::noteOff(1, 40), 0);
        Buffer slice(audio.getArrayOfWritePointers(), 2, i, block);
        voice.processBlock(slice, midi);
        const auto stepFrames = i < tempoChange ? 6000 : 4800;
        const auto age = i < tempoChange ? i : i - tempoChange;
        if (i < noteEnd && age % stepFrames == stepFrames / 2 &&
            (!voice.followsTransport() || voice.playingStep() != age / stepFrames)) return false;
        if (i >= noteEnd && voice.playingStep() >= 0) return false;
    }
    return audio.getMagnitude(190000, 2000) == 0;
}

bool expressiveSteps(const juce::MemoryBlock& state)
{
    Buffer original, plain, separate;
    if (!sequence(state, original, Variation::original) || !sequence(state, plain, Variation::noAccent) ||
        !sequence(state, separate, Variation::noSlide)) return false;
    for (const auto bar : {0, tempoChange})
    {
        const auto length = bar == 0 ? 6000 : 4800;
        const auto accent = original.getRMSLevel(0, bar, 2000);
        if (!(accent > plain.getRMSLevel(0, bar, 2000) * 1.05f)) return false;
        // A glide keeps the preceding gate open all the way to the new pitch.
        const auto end = bar + 3 * length;
        const auto tied = original.getRMSLevel(0, end - 480, 480);
        if (!(tied > 2 * separate.getRMSLevel(0, end - 480, 480))) return false;
        double difference = 0;
        for (int i = end; i < end + 1200; ++i)
            difference += std::abs(original.getSample(0, i) - separate.getSample(0, i));
        if (!(difference > .1)) return false;
    }
    return true;
}

bool processInsert(const PluginSlot& slot, Buffer& audio)
{
    juce::String error;
    const auto effect = PluginRuntime::cloneForOffline(slot, rate, error);
    if (!effect) return false;
    const TempoMap timing {120, {}, changes};
    for (int i = 0; i < audio.getNumSamples();)
    {
        const auto boundary = i < tempoChange ? tempoChange : audio.getNumSamples();
        const auto count = std::min({PluginRuntime::blockSize, boundary - i, audio.getNumSamples() - i});
        effect->process(audio.getWritePointer(0, i), audio.getWritePointer(1, i), count, i, rate, timing);
        i += count;
    }
    return true;
}

double amplitude(const Buffer& audio, double frequency)
{
    // 15360 samples contain an integer number of cycles of 62.5, 125 and 375 Hz.
    constexpr int frames = 15360;
    double sine = 0, cosine = 0;
    for (int i = 0; i < frames; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * frequency * i / rate;
        const auto sample = audio.getSample(0, i + frames);
        sine += std::sin(phase) * sample;
        cosine += std::cos(phase) * sample;
    }
    return 2 * std::hypot(sine, cosine) / frames;
}

bool bassInserts(const Track& patch)
{
    Buffer sub(2, 30720), drive(2, 30720);
    for (int i = 0; i < sub.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            sub.setSample(ch, i, static_cast<float>(.25 * std::sin(juce::MathConstants<double>::twoPi * 125 * i / rate)));
    drive.makeCopyOf(sub);
    if (!processInsert(patch.plugins[0], sub) || !processInsert(patch.plugins[1], drive) ||
        amplitude(sub, 62.5) < .005 || amplitude(sub, 125) < .08 || amplitude(drive, 375) < .001)
        return false;

    Buffer delay(2, 150000);
    delay.clear();
    delay.setSample(0, 12000, .7f);
    delay.setSample(0, 130000, .7f);
    if (!processInsert(patch.plugins[2], delay)) return false;
    // The first echo is an eighth note later at both tempos.
    return delay.getMagnitude(0, 23998, 16) > .002f && delay.getMagnitude(0, 139598, 16) > .002f &&
           delay.getMagnitude(0, 21598, 16) < .0001f && delay.getMagnitude(0, 141998, 16) < .0001f;
}

bool loadBass(Track& patch)
{
    PluginRuntime::loadStockInserts(patch, rate, true);
    if (!patch.isMidi || !patch.instrument || !patch.instrument->live ||
        patch.instrument->live->description().fileOrIdentifier != studio::ModularSynth::identifier ||
        patch.plugins.size() != 3) return false;
    return std::all_of(patch.plugins.begin(), patch.plugins.end(), [](const auto& slot) {
        return slot.live && !slot.bypassed;
    });
}
}

int exerciseBassSteps(const juce::File& root)
{
    const auto folder = root.getChildFile("Bass Steps");
    if (folder.createDirectory().failed()) return 3610;
    const auto catalog = studio::scanTrackPatches(folder);
    const auto entry = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) {
        return item.builtIn() && item.type == studio::TrackPatchType::synth &&
               item.name == studio::tr("Sliding Bass Steps");
    });
    if (entry == catalog.end()) return 3611;
    auto patch = studio::buildFactoryTrackPatch(entry->preset);
    if (!loadBass(patch)) return 3612;
    const auto state = patch.instrument->live->captureState();
    if (!expressiveSteps(state)) return 3613;
    if (!bassInserts(patch)) return 3614;

    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (!session->setTempoChange(2, changes.front()) || session->addTrack({}, true) != 0) return 3615;
    const auto id = session->arrangement().tracks.front().id;
    if (!session->applyTrackPatch(id, patch, session->revision()) || !session->undo() ||
        !session->arrangement().tracks.front().plugins.empty() || !session->redo()) return 3616;

    auto held = std::make_shared<MidiPattern>();
    held->beats = 8;
    held->notes = {{0, 8, 40, 100}};
    if (!session->putMidiClip({juce::Uuid{}, id, "Bass gate", 0, 8, held})) return 3617;
    const auto preset = folder.getChildFile("Steps.udawpatch");
    Track recalled;
    if (session->saveTrackPatch(id, preset, "Bass steps").isNotEmpty() ||
        Session::readTrackPatch(preset, recalled, session->audioMemoryAvailable()).isNotEmpty() ||
        !loadBass(recalled) || recalled.instrument->live->captureState() != state || !bassInserts(recalled)) return 3618;

    const auto project = folder.getChildFile("Project").getChildFile(studio::projectFiles::manifest);
    auto reopened = std::make_unique<Session>();
    if (session->saveProject(project).isNotEmpty() || reopened->openProject(project).isNotEmpty()) return 3619;
    auto track = reopened->arrangement().tracks.front();
    if (!loadBass(track) || track.instrument->live->captureState() != state || !bassInserts(track)) return 3620;

    const auto wav = folder.getChildFile("Bass.wav");
    SampleInstrument bounce;
    if (reopened->exportWav(wav).isNotEmpty() ||
        Session::readSampleInstrument(wav, reopened->audioMemoryAvailable(), bounce).isNotEmpty() ||
        !bounce.source || bounce.source->samples.getNumSamples() < 160000 ||
        bounce.source->samples.getRMSLevel(0, 4800, 48000) < .0001f ||
        bounce.source->samples.getRMSLevel(0, 100800, 48000) < .0001f) return 3621;
    return 0;
}
}
