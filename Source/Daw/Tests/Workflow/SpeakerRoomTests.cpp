#include "WorkflowCases.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include "../../SoundLibrary.h"
#include "../../../Inserts/CabinetIR/CabinetIR.h"

namespace workflow_tests
{
namespace
{
constexpr int duration = 12000;
constexpr int samples = 28800;

bool loadPair(Track& track)
{
    PluginRuntime::loadStockInserts(track, rate, true);
    const auto& slots = track.plugins;
    return slots.size() == 2 && slots[0].live && slots[1].live && !slots[0].bypassed && !slots[1].bypassed &&
           slots[0].live->description().name == "uDAW Cabinet IR Loader" &&
           slots[1].live->description().name == "uDAW Bloom Reverb";
}

float tone(int sample, double frequency)
{
    return sample < duration
        ? static_cast<float>(.25 * std::sin(juce::MathConstants<double>::twoPi * sample * frequency / rate))
        : 0.f;
}

// Probe the two slots separately. Changing the cabinet also changes the
// signal exciting the room, so the chain's wet level cannot measure decay.
double response(const PluginSlot& slot, double frequency, bool tail, bool offline = true)
{
    juce::String error;
    const auto effect = offline ? PluginRuntime::cloneForOffline(slot, rate, error) : slot.live;
    if (!effect) return -1;
    effect->reset();
    juce::AudioBuffer<float> signal(2, samples);
    for (int i = 0; i < samples; ++i)
        for (int ch = 0; ch < 2; ++ch) signal.setSample(ch, i, tone(i, frequency));
    for (int i = 0; i < samples; i += PluginRuntime::blockSize)
    {
        const auto count = std::min(PluginRuntime::blockSize, samples - i);
        effect->process(signal.getWritePointer(0, i), signal.getWritePointer(1, i), count, i, rate, {120, {}, {}});
    }
    return signal.getRMSLevel(0, tail ? 21600 : 7200, 4800);
}

struct Signature
{
    double treble = 0, decay = 0;
    bool valid() const { return std::isfinite(treble) && std::isfinite(decay) && treble > 0 && decay > 0; }
    bool matches(Signature other) const
    {
        return valid() && other.valid() && near(treble, other.treble, 1.e-4) && near(decay, other.decay, 1.e-6);
    }
};

Signature measurePair(const Track& track, bool offline = true)
{
    const auto mid = response(track.plugins[0], 900, false, offline);
    const auto high = response(track.plugins[0], 8000, false, offline);
    const auto tail = response(track.plugins[1], 600, true, offline);
    return mid > 0 ? Signature{high / mid, tail} : Signature{};
}

bool replaceSpeaker(Track& track)
{
    studio::CabinetIR speaker;
    if (speaker.loadFactory(studio::CabinetIR::Factory::acousticNearfield).isNotEmpty()) return false;
    const auto description = speaker.getPluginDescription();
    auto state = std::make_shared<juce::MemoryBlock>();
    speaker.getStateInformation(*state);
    track.plugins[0] = {description.name, description.createXml()->toString(), std::move(state)};
    return loadPair(track);
}
}

int exerciseSpeakerRoom(const juce::File& root)
{
    const auto folder = root.getChildFile("Speaker room");
    if (folder.createDirectory().failed()) return 3590;
    const auto catalog = studio::scanTrackPatches(folder);
    const auto entry = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) {
        return item.builtIn() && item.type == studio::TrackPatchType::mixAndFx &&
               item.name == studio::tr("Speaker and Room");
    });
    if (entry == catalog.end() || !entry->supports(false) || !entry->supports(true)) return 3591;
    auto patch = studio::buildFactoryTrackPatch(entry->preset);
    if (!loadPair(patch) || patch.mix.reverb != 0 || patch.mix.dynamics[DynamicsProcessor::compressor].enabled)
        return 3592;

    const auto original = measurePair(patch);
    if (!original.valid() || !replaceSpeaker(patch)) return 3593;
    const auto replaced = measurePair(patch);
    if (!replaced.valid() || replaced.treble < 2 * original.treble || !near(original.decay, replaced.decay, 1.e-6))
        return 3594;

    auto& room = patch.plugins[1];
    if (!room.live->setPatchParameter("Time", .53f)) return 3595;
    // Deliver the hosted parameter change before saving the component state.
    std::array<float, PluginRuntime::blockSize> left {}, right {};
    room.live->process(left.data(), right.data(), PluginRuntime::blockSize, 0, rate, {120, {}, {}});
    room.savedState = std::make_shared<juce::MemoryBlock>(room.live->captureState());
    const auto changed = measurePair(patch);
    if (!changed.valid() || !near(changed.treble, replaced.treble, 1.e-4) || changed.decay < 2 * replaced.decay)
        return 3596;
    if (!changed.matches(measurePair(patch, false))) return 3597;

    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0) return 3598;
    const auto id = session->arrangement().tracks.front().id;
    auto source = std::make_shared<AudioSource>();
    source->name = "Speaker probe";
    source->rate = rate;
    source->samples.setSize(1, samples);
    for (int i = 0; i < samples; ++i) source->samples.setSample(0, i, tone(i, 600));
    Session::buildPeaks(*source);
    int index = -1;
    if (session->pasteClip({source, 0, 0, source->duration()}, 0, 0, index).isNotEmpty()) return 3599;
    if (!session->applyTrackPatch(id, patch, session->revision(), TrackPatchScope::mixAndFx) ||
        !session->undo() || !session->arrangement().tracks.front().plugins.empty() || !session->redo()) return 3600;
    auto active = session->arrangement().tracks.front();
    if (!loadPair(active) || !changed.matches(measurePair(active))) return 3601;

    const auto chain = folder.getChildFile("Speaker.udawfx");
    Track recalled;
    if (saveFxChainPreset(chain, active).isNotEmpty() || loadFxChainPreset(chain, recalled.plugins).isNotEmpty() ||
        !loadPair(recalled) || !changed.matches(measurePair(recalled))) return 3602;

    const auto preset = folder.getChildFile("Speaker.udawpatch");
    Track saved;
    TrackPatchScope scope {};
    if (session->saveTrackPatch(id, preset, "Speaker probe", TrackPatchScope::mixAndFx).isNotEmpty() ||
        Session::readTrackPatch(preset, saved, session->audioMemoryAvailable(), &scope).isNotEmpty() ||
        scope != TrackPatchScope::mixAndFx || !loadPair(saved) || !changed.matches(measurePair(saved))) return 3603;

    const auto project = folder.getChildFile("Project").getChildFile(studio::projectFiles::manifest);
    auto restored = std::make_unique<Session>();
    if (session->saveProject(project).isNotEmpty() || restored->openProject(project).isNotEmpty()) return 3604;
    auto reopened = restored->arrangement().tracks.front();
    if (!loadPair(reopened) || !changed.matches(measurePair(reopened))) return 3605;

    const auto wav = folder.getChildFile("Speaker bounce.wav");
    SampleInstrument bounced;
    if (restored->exportWav(wav).isNotEmpty() ||
        Session::readSampleInstrument(wav, restored->audioMemoryAvailable(), bounced).isNotEmpty()) return 3606;
    if (!bounced.source || bounced.source->samples.getNumSamples() < 26400 ||
        bounced.source->samples.getRMSLevel(0, 7200, 4800) < .01f ||
        bounced.source->samples.getRMSLevel(0, 21600, 4800) < 1.e-6f) return 3607;
    return 0;
}
}
