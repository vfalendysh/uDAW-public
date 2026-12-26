#include "WorkflowCases.h"
#include "../../PluginHost.h"
#include "../../SamplerKeyboardView.h"
#include "../../SamplerVoices.h"
#include "../../SoundLibrary.h"

namespace workflow_tests
{
namespace
{
constexpr SamplerEnvelope edited {32, 275, 8400, 1150, 240};

bool checkEnvelopes(const SampleInstrument& patch)
{
    const auto play = [&](SamplerEnvelope envelope) {
        auto keyboard = std::make_shared<SamplerKeyboardMap>(*patch.keyboard);
        keyboard->envelope = envelope;
        SampleInstrument sample;
        sample.keyboard = keyboard;
        juce::AudioBuffer<float> audio(2, 16800);
        audio.clear();
        juce::MidiBuffer events;
        events.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        events.addEvent(juce::MidiMessage::noteOff(1, 60), 4800);
        SampleVoices voices;
        voices.render(sample, events, audio.getWritePointer(0), audio.getWritePointer(1), audio.getNumSamples(), rate);
        return audio;
    };
    const auto original = play({});
    const auto shaped = play({75, 170});
    const auto filtered = play({5, 5, 12000, 40, 50});
    return original.getRMSLevel(0, 480, 480) > .05f &&
           shaped.getRMSLevel(0, 480, 480) < .4f * original.getRMSLevel(0, 480, 480) &&
           original.getMagnitude(0, 6000, 600) < 1.e-6f && shaped.getRMSLevel(0, 6000, 600) > .02f &&
           shaped.getMagnitude(0, 14000, 600) < 1.e-6f &&
           filtered.getRMSLevel(0, 480, 480) > .8f * original.getRMSLevel(0, 480, 480) &&
           filtered.getRMSLevel(0, 3600, 960) < .3f * original.getRMSLevel(0, 3600, 960);
}

juce::Component* findControl(juce::Component& view, const char* id)
{
    if (view.getComponentID() == id) return &view;
    for (auto* child : view.getChildren())
        if (auto* control = findControl(*child, id)) return control;
    return nullptr;
}

bool editMap(Session& session, const juce::Uuid& id)
{
    const auto opening = session.arrangement().tracks.front().sampleInstrument;
    if (!opening || !opening->keyboard) return false;
    studio::SamplerKeyboardView view(opening);
    const auto revision = session.revision();
    const auto change = [&](const char* name, int value) {
        auto* slider = dynamic_cast<juce::Slider*>(findControl(view, name));
        if (!slider || !slider->isEnabled() || slider->getBounds().isEmpty()) return false;
        slider->setValue(value, juce::sendNotificationSync);
        return true;
    };
    bool auditioned = false, committed = false;
    view.audition = [&](SampleInstrument sample, int key) {
        auditioned = sample.keyboard && sample.keyboard->envelope == edited && sample.keyboard->zoneForNote(key);
    };
    view.commit = [&](SampleInstrument sample) {
        committed = session.setSampleInstrument(id, std::move(sample), revision);
        return committed;
    };
    auto* preview = dynamic_cast<juce::TextButton*>(findControl(view, "sampler-zone-preview"));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(view, "sampler-zones-apply"));
    if (!preview || !apply || !change("sampler-amp-attack", edited.attackMs) ||
        !change("sampler-amp-release", edited.releaseMs) || !change("sampler-filter-start", edited.filterStartHz) ||
        !change("sampler-filter-end", edited.filterEndHz) || !change("sampler-filter-decay", edited.filterDecayMs))
        return false;
    preview->onClick();
    if (!auditioned || session.revision() != revision) return false;
    apply->onClick();
    const auto matches = [&](const SamplerEnvelope& envelope) {
        const auto sample = session.arrangement().tracks.front().sampleInstrument;
        return sample && sample->keyboard && sample->keyboard->envelope == envelope &&
               sample->keyboard->zones == opening->keyboard->zones;
    };
    return committed && matches(edited) && session.undo() && matches(opening->keyboard->envelope) &&
           session.redo() && matches(edited);
}

bool sameEffects(const Track& factory, const Track& restored)
{
    if (restored.plugins.size() != 2) return false;
    for (size_t i = 0; i < restored.plugins.size(); ++i)
    {
        const auto& actual = restored.plugins[i];
        if (actual.bypassed || actual.name != factory.plugins[i].name || !actual.live ||
            actual.live->captureState() != factory.plugins[i].live->captureState()) return false;
    }
    return true;
}

std::shared_ptr<const AudioSource> bounce(Session& session, const juce::File& file)
{
    SampleInstrument audio;
    if (session.exportWav(file, 48000, 32).isNotEmpty() ||
        Session::readSampleInstrument(file, Session::memoryLimit, audio).isNotEmpty()) return {};
    return audio.source;
}
}

int exerciseMultisamplePatch(const juce::File& root)
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto fail = [](const char* detail) {
        std::fprintf(stderr, "Glass Mallets: %s\n", detail);
        return 3680;
    };
    const auto folder = root.getNonexistentChildFile("Glass Mallets", "", false);
    const auto original = folder.getChildFile("Source");
    if (original.createDirectory().failed()) return fail("fixture directory");
    const auto catalog = studio::scanTrackPatches(original);
    const auto entry = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) {
        return item.builtIn() && item.type == studio::TrackPatchType::sampler && item.name == studio::tr("Glass Mallets");
    });
    if (entry == catalog.end()) return fail("missing factory sampler patch");
    auto patch = studio::buildFactoryTrackPatch(entry->preset);
    PluginRuntime::loadStockInserts(patch, rate, true);
    if (!patch.sampleInstrument || !patch.sampleInstrument->valid() || !patch.sampleInstrument->keyboard ||
        patch.plugins.size() != 2 || !patch.plugins.front().live || !patch.plugins.back().live)
        return fail("invalid map or missing EQ and chorus");
    const auto& map = *patch.sampleInstrument->keyboard;
    if (map.zones.size() != 9 || !map.envelope.filterDecayMs || !checkEnvelopes(*patch.sampleInstrument))
        return fail("envelope response");
    auto sequence = std::make_shared<MidiPattern>();
    sequence->beats = static_cast<double>(map.zones.size());
    int next = 0;
    for (const auto& zone : map.zones)
    {
        if (!zone.source || zone.low != next || map.zoneForNote(zone.root) != &zone)
            return fail("zone coverage or root");
        next = zone.high + 1;
        sequence->notes.push_back({static_cast<double>(sequence->notes.size()), .65, zone.root, 100, 1});
    }
    if (next != 128) return fail("incomplete keyboard");

    auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return fail("instrument track");
    session->setTempo(120);
    const auto id = session->arrangement().tracks.front().id;
    if (!session->applyTrackPatch(id, patch, session->revision()) || !session->undo() ||
        session->arrangement().tracks.front().sampleInstrument || !session->redo() || !editMap(*session, id))
        return fail("patch or keyboard editor preview, Apply, Undo and Redo");
    if (!session->putMidiClip({juce::Uuid{}, id, "Bars", 0, sequence->beats, sequence}))
        return fail("note sequence");

    const auto fx = original.getChildFile("Mallet colour.udawfx");
    const auto preset = original.getChildFile("Patches").getChildFile("Edited.udawpatch");
    Track effects, saved;
    if (saveFxChainPreset(fx, session->arrangement().tracks.front()).isNotEmpty() ||
        loadFxChainPreset(fx, effects.plugins).isNotEmpty() ||
        session->saveTrackPatch(id, preset, "Edited mallets").isNotEmpty() ||
        Session::readTrackPatch(preset, saved, Session::memoryLimit).isNotEmpty())
        return fail("FX chain or instrument preset round trip");
    PluginRuntime::loadStockInserts(effects, rate, true);
    PluginRuntime::loadStockInserts(saved, rate, true);
    if (!sameEffects(patch, effects) || !sameEffects(patch, saved) || !saved.sampleInstrument ||
        !saved.sampleInstrument->keyboard || saved.sampleInstrument->keyboard->envelope != edited)
        return fail("preset altered effects or envelope");

    const auto project = original.getChildFile("Bars.mydaw");
    const auto portable = folder.getChildFile("Portable").getChildFile("Bars.mydaw");
    const auto before = bounce(*session, folder.getChildFile("Before.wav"));
    if (!before || session->saveProject(project, true).isNotEmpty() ||
        session->savePortableProject(project, portable, {}).isNotEmpty()) return fail("portable save");
    session.reset();
    if (!original.moveFileTo(folder.getChildFile("Unavailable")) || original.exists())
        return fail("could not detach the source tree");
    session = std::make_unique<Session>();
    if (session->openProject(portable).isNotEmpty()) return fail("portable reopen");
    const auto reopened = session->arrangement().tracks.front();
    if (!sameEffects(patch, reopened) || !reopened.sampleInstrument || !reopened.sampleInstrument->keyboard ||
        reopened.sampleInstrument->keyboard->envelope != edited ||
        reopened.sampleInstrument->keyboard->zones.size() != map.zones.size()) return fail("portable patch state");
    for (const auto& zone : reopened.sampleInstrument->keyboard->zones)
        if (!zone.source || !zone.source->backingFile.existsAsFile() ||
            !zone.source->backingFile.isAChildOf(portable.getParentDirectory()))
            return fail("zone still requires source media");

    const auto after = bounce(*session, folder.getChildFile("After.wav"));
    if (!after || before->samples.getNumSamples() != after->samples.getNumSamples() ||
        after->samples.getNumSamples() < 9 * 24000) return fail("portable export duration");
    for (int c = 0; c < after->samples.getNumChannels(); ++c)
        for (int i = 0; i < after->samples.getNumSamples(); ++i)
            if (!near(before->samples.getSample(c, i), after->samples.getSample(c, i), 1.e-5))
                return fail("portable export changed");
    session->seek(0);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 480);
    for (int note = 0; note < 9; ++note)
    {
        float peak = 0;
        for (int frame = 0; frame < 24000; frame += block.getNumSamples())
        {
            tick(*session, block, block.getNumSamples());
            peak = std::max(peak, block.getMagnitude(0, 0, block.getNumSamples()));
        }
        if (peak < .001f || after->samples.getMagnitude(0, note * 24000, 24000) < .001f)
            return fail("silent live or exported zone");
    }
    return 0;
}
}
