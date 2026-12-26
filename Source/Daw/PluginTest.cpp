#include "TransportControls.h"
#include "TimelineControls.h"
#include "PluginHost.h"
#include "PluginPreflight.h"
#include "PluginCatalog.h"
#include "Bounce.h"
#include "Mixer.h"
#include "SelectionEffects.h"
#include "DawProject.h"
#include "../Inserts/CabinetIR/CabinetIR.h"
#include "../Inserts/BloomReverb/BloomReverb.h"
#include "../Inserts/StereoTempoDelay/CreativeEffects.h"
#include "../Inserts/Pitch/PitchCorrection.h"
#include "../Inserts/Counterphrase/Counterphrase.h"
#include "../Inserts/EchoChamber/EchoChamber.h"
#include "../Inserts/AmpStudio/AmpHead.h"
#include "../Inserts/AmpStudio/AmpStudioEditor.h"
#include "../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include "../Inserts/BuiltIn/ModularSynth.h"
#include "../Inserts/PulseGrid/PulseGrid.h"
#include "../Inserts/CopperDuo/CopperDuo.h"
#include "../Inserts/InteractiveDynamicEq/InteractiveDynamicEq.h"
#include "../Inserts/TempoCurveShaper/TempoCurveShaper.h"
#include "../Inserts/TruePeakLimiter/TruePeakLimiter.h"
#include "../Inserts/VinylCrackle/VinylCrackle.h"
#include "../Inserts/ProductionEffects/ProductionEffects.h"
#include "../Inserts/Voice/VoiceEffects.h"
#include "ExportLoudness.h"
#include "../Shared/Ui/PluginAbout.h"
#include <cmath>
#include <thread>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef near
#undef far
#undef small
#endif

#include "Tests/Plugins/PluginCases.h"

using namespace plugin_tests;

int runSpatialEffectsTest();
int runPhotoPedalsTest(const juce::PluginDescription* external = nullptr);
int runPedalboardPerformanceTest();
int runVoiceEffectsTest();

int runCreativeEffectsTest();
int testProgramBank();
int testHelix13();

int runPluginProjectTest()
{
    if (!studio::preflight::exercise()) return 198;
    {
        PreparedProject staged;
        staged.arrangement.tracks.push_back({"Track", {}, {}, 0, {}});
        if (Session::advanceProjectPlugins(staged, 0) || staged.nextPluginTrack != 1 ||
            !Session::advanceProjectPlugins(staged, 0) || staged.nextPluginTrack != 2 ||
            !Session::advanceProjectPlugins(staged, -1) || staged.nextPluginTrack != 2) return 197;
    }
    if (const auto result = PluginCases::testPluginRecall()) return result;
    if (const auto result = testProgramBank()) return result;
    if (const auto result = testHelix13()) return result;
    if (const auto result = runCreativeEffectsTest()) return result;
    if (const auto result = runNamLoaderTest()) return result;
    if (const auto result = runPhotoPedalsTest()) return result;
    if (const auto result = runPedalboardPerformanceTest()) return result;
    if (const auto result = PluginCases::testSoundMeadowCompatibility()) return result;
    if (const auto result = runVoiceEffectsTest()) return result;
    if (const auto result = runCopperDuoPresetTest()) return result;
    if (const auto result = PluginCases::testPluginEditors()) return result;
    if (const auto result = runSpatialEffectsTest(); result != 0) return result;
    if (const auto result = exerciseVinylCrackle()) return result;
    if (const auto result = PluginCases::testProductionPlugins()) return result;
    if (const auto result = PluginCases::testPluginLatency()) return result;
    if (const auto result = studio::testPluginCatalog(); result != 0) return result;
    if (const auto result = PluginCases::testPluginState()) return result;
    if (const auto result = PluginCases::testPluginScreenshots()) return result;
    if (const auto result = PluginCases::testAmpHead()) return result;
    if (const auto result = PluginCases::testAmpStudio()) return result;
    if (const auto result = PluginCases::testCabinetAndHostedPlugins()) return result;
    if (const auto result = PluginCases::testSidechainRouting()) return result;
    if (const auto result = PluginCases::testInstrumentPlugins()) return result;
    if (const auto result = PluginCases::testPedalboardState()) return result;
    if (const auto result = PluginCases::testPedalboardRouting()) return result;
    if (const auto result = PluginCases::testPluginSessionAudio()) return result;
    return PluginCases::testPluginProjectPersistence();
}

int runPluginSidechainTest(const juce::File& file)
{
    constexpr auto rate = 48000;
    for (const auto& description : PluginRuntime::inspect(file))
    {
        PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
        juce::String error;
        slot.live = PluginRuntime::load(slot, rate, false, error);
        if (!slot.live || !slot.live->supportsSidechain()) continue;
        const auto source = juce::Uuid{};
        if (!PluginRuntime::setSidechainSource(slot, source, rate, error) || slot.live->sidechainChannels() == 0) return 1220;
        std::array<float, 512> left {}, right {}, keyLeft {}, keyRight {};
        left.fill(0.25f);
        right.fill(0.25f);
        keyLeft.fill(0.6f);
        keyRight.fill(0.4f);
        slot.live->process(left.data(), right.data(), 512, 0, rate, {120, {}, {}}, nullptr, {}, keyLeft.data(), keyRight.data());
        const auto finite = [](const auto& channel) { return std::all_of(channel.begin(), channel.end(), [](float x) { return std::isfinite(x); }); };
        if (!finite(left) || !finite(right) || !PluginRuntime::setSidechainSource(slot, juce::Uuid::null(), rate, error) ||
            slot.live->sidechainChannels() != 0) return 1221;
        return 0;
    }
    return 1219;
}

namespace
{
int verifyLargeInstrumentProject(Session& session, const juce::File& project)
{
    const auto audio = project.getSiblingFile("Audio");
    const auto files = audio.findChildFiles(juce::File::findFiles, false, "*.udawstate");
    if (files.size() != 1 || files[0].getSize() <= 16 * 1024 * 1024 ||
        project.getSize() >= 1024 * 1024 || !project.loadFileAsString().contains("stateAsset")) return 2220;
    const auto& data = files[0];
    const auto modified = data.getLastModificationTime();
    if (session.saveProject(project).isNotEmpty() || data.getLastModificationTime() != modified ||
        audio.findChildFiles(juce::File::findFiles, false, "*.udawstate").size() != 1) return 2221;
    PreparedProject prepared;
    if (Session::prepareProject(Session::previousProjectFile(project), prepared).isNotEmpty() ||
        prepared.info.historyIncomplete || prepared.undo.empty() || prepared.undo.back().tracks.empty() ||
        prepared.arrangement.tracks.empty() ||
        !prepared.arrangement.tracks.front().instrument || !prepared.undo.back().tracks.front().instrument ||
        prepared.arrangement.tracks.front().instrument->savedState != prepared.undo.back().tracks.front().instrument->savedState)
        return 2222;

    ProjectMilestone milestone;
    milestone.name = "Long recording";
    if (session.saveMilestone(project, {}, milestone).isNotEmpty()) return 2223;
    Session::PortableArchive archive;
    archive.destination = project.getSiblingFile("Portable.zip");
    if (archive.collect(session, project, {}).isNotEmpty() || archive.historyTrimmed ||
        archive.write().isNotEmpty()) return 2224;
    const auto extracted = project.getSiblingFile("Extracted");
    if (juce::ZipFile(archive.destination).uncompressTo(extracted).failed()) return 2225;
    const auto moved = extracted.getChildFile("Project.udaw");
    const auto movedData = moved.getSiblingFile("Audio").getChildFile(data.getFileName());
    if (!movedData.hasIdenticalContentTo(data)) return 2226;

    // With the source unavailable, the archive must be sufficient for both timelines.
    const auto hidden = data.getSiblingFile("Hidden.udawstate");
    if (!data.moveFileTo(hidden) || Session::prepareProject(project, prepared).isEmpty()) return 2227;
    if (Session::prepareMilestone(moved, milestone.id, prepared).isNotEmpty() ||
        Session::prepareProject(moved, prepared).isNotEmpty() || prepared.info.historyIncomplete) return 2228;

    // Same-size corruption must be detected before a plug-in sees the bytes.
    {
        juce::FileOutputStream out(movedData);
        if (!out.openedOk() || !out.setPosition(0) || !out.writeInt(1234)) return 2229;
    }
    if (Session::prepareProject(moved, prepared).isEmpty()) return 2230;
    return 0;
}

int testVocalSlicer(const juce::PluginDescription& description)
{
    constexpr int rate = 48000;
    constexpr int frames = 30000;
    PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
    juce::String error;
    slot.live = PluginRuntime::load(slot, rate, false, error, true);
    if (!slot.live || description.pluginFormatName != "VST3" || !description.isInstrument ||
        !slot.live->createEditor()) return 2210;

    const auto fixture = juce::SystemStats::getEnvironmentVariable("UDAW_VOCAL_SLICER_TEST_STATE", {});
    if (fixture.isNotEmpty())
    {
        juce::MemoryBlock state;
        if (!juce::File(fixture).loadFileAsData(state)) return 2209;
        slot.live->restorePreviewState(state, 0);
        const auto captured = slot.live->captureState();
        if (captured.getSize() < state.getSize() || captured.getSize() > state.getSize() + 8192) return 2209;
    }
    const auto parameters = slot.live->automatableParameters();
    const auto levelId = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("level"));
    const auto level = std::find_if(parameters.begin(), parameters.end(), [&](const auto& item) {
        return item.id == levelId;
    });
    if (level == parameters.end()) return 2211;
    slot.automation = {{level->id, {{0, 1.0f}, {0.4, 0.0f}}, AutomationShape::stepped}};

    const auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return 2212;
    const auto track = session->arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 0.24, 36, 110, 1}, {1, 0.24, 36, 110, 1}};
    if (!session->setMidiInstrument(track, slot) ||
        !session->putMidiClip({juce::Uuid{}, track, "Slice sequence", 0, 4, pattern})) return 2213;

    juce::AudioBuffer<float> live(2, frames);
    session->togglePlayback();
    constexpr int block = 512;
    for (int start = 0; start < frames; start += block)
    {
        float* channels[] = {live.getWritePointer(0, start), live.getWritePointer(1, start)};
        session->audioDeviceIOCallbackWithContext(nullptr, 0, channels, 2, std::min(block, frames - start), {});
    }
    session->togglePlayback();

    const auto loud = live.getMagnitude(0, 0, 5500);
    const auto quiet = live.getMagnitude(0, 24000, 5500);
    if (loud < 0.005f || quiet < 0.00005f || quiet > loud * 0.1f)
    {
        std::fprintf(stderr, "Vocal Slicer playback automation peaks: %.6f, %.6f\n", loud, quiet);
        return 2214;
    }

    const Files files;
    if (session->saveProject(files.project).isNotEmpty() ||
        session->exportWav(files.wet.getFile(), rate, 24).isNotEmpty()) return 2215;
    const auto restored = std::make_unique<Session>();
    if (restored->openProject(files.project).isNotEmpty()) return 2216;
    const auto instrument = restored->arrangement().tracks.front().instrument;
    if (!instrument || !instrument->live || instrument->automation != slot.automation ||
        restored->exportWav(files.reopenedMix.getFile(), rate, 24).isNotEmpty()) return 2217;

    juce::WavAudioFormat format;
    const auto read = [&](const juce::File& file, juce::AudioBuffer<float>& audio) {
        const std::unique_ptr<juce::AudioFormatReader> reader(
            format.createReaderFor(file.createInputStream().release(), true));
        return reader && reader->sampleRate == rate && reader->lengthInSamples >= frames &&
            reader->read(&audio, 0, frames, 0, true, true);
    };
    juce::AudioBuffer<float> before(2, frames), after(2, frames);
    if (!read(files.wet.getFile(), before) || !read(files.reopenedMix.getFile(), after)) return 2218;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            if (!std::isfinite(after.getSample(c, i)) ||
                std::abs(before.getSample(c, i) - after.getSample(c, i)) > 0.0001f ||
                std::abs(live.getSample(c, i) - after.getSample(c, i)) > 0.0001f) return 2219;
    if (fixture.isNotEmpty()) return verifyLargeInstrumentProject(*session, files.project);
    return 0;
}

bool isCreativeEffect(const juce::String& name)
{
    return name == "uDAW Memory Mosaic" || name == "uDAW Prism Choir" || name == "uDAW Orbit Theatre" ||
           name == "uDAW Glass Comet" || name == "uDAW Orbit Loom";
}

int testBundledEffectRecall(PluginSlot insert, const juce::PluginDescription& description)
{
    constexpr int rate = 48000;
    constexpr int frames = rate;
    const auto fail = [&](const char* stage, const juce::String& detail = {}) {
        std::fprintf(stderr, "%s host test: %s%s%s\n", description.name.toRawUTF8(), stage,
                     detail.isEmpty() ? "" : " - ", detail.toRawUTF8());
        return 2250;
    };
    if (description.pluginFormatName != "VST3" ||
        !PluginRuntime::sameVst3Class(description, insert.live->description()) ||
        !insert.live->createEditor())
        return fail("open bundled VST3 editor");

    const auto vstId = [](const char* id) {
        return juce::String(juce::VST3ClientExtensions::convertJuceParameterId(id));
    };
    const bool creative = isCreativeEffect(description.name);
    const bool graphicEq = description.name == "uDAW Graphic EQ 32";
    const bool radioWave = description.name == "uDAW Radio Wave";
    const char* fixtureVariable = "UDAW_SMOOZY_BOARD_TEST_STATE";
    const char* automationId = "gold-output";
    // The native runner supplies a committed factory patch for each VST3.
    std::vector<std::pair<const char*, float>> preset;
    if (graphicEq)
    {
        fixtureVariable = "UDAW_GRAPHIC_EQ_32_TEST_STATE";
        automationId = "band-1000";
        preset = {{"band-1000", 0.5f}, {"output-gain", 30.f / 48.f}}; // Clean Lift
    }
    else if (creative)
    {
        fixtureVariable = "UDAW_CREATIVE_TEST_STATE";
        automationId = "output-gain";
        const float mix = description.name == "uDAW Glass Comet" ? .48f :
                          description.name == "uDAW Orbit Loom" ? .50f : 1.f;
        preset = {{"mix", mix}, {"output-gain", .6f}};
    }
    else if (radioWave)
    {
        fixtureVariable = "UDAW_RADIO_WAVE_TEST_STATE";
        automationId = "output-gain";
        preset = {{"band", 0.5f}, {"tuning", 0.5f}, {"bandwidth", 0.74f}, {"drive", 0.09f},
                  {"noise", 0}, {"interference", 0}, {"drift", 0}, {"sweep", 0},
                  {"mix", 1}, {"output-gain", 18.f / 30.f}}; // Clear FM Carrier
    }
    else
    {
        preset = {{"comp-on", 0}, {"cut-on", 0}, {"sun-on", 0}, {"echo-on", 0}, {"room-on", 0},
                  {"gold-on", 1}, {"gold-output", 21.f / 30.f}}; // Aurum Clean Lift
    }
    const auto controlled = vstId(automationId);
    const auto fixture = juce::SystemStats::getEnvironmentVariable(fixtureVariable, {});
    if (fixture.isNotEmpty())
    {
        juce::MemoryBlock component;
        if (!juce::File(fixture).loadFileAsData(component) || component.isEmpty()) return fail("read factory preset fixture");
        if (radioWave || creative)
        {
            // These opening presets also ship as defaults. Change the live
            // output first so a failed fixture restore cannot pass by default.
            if (!insert.live->setPatchParameter(controlled, 1)) return fail("edit output before recall");
            std::array<float, PluginRuntime::blockSize> left {}, right {};
            insert.live->process(left.data(), right.data(), PluginRuntime::blockSize, 0, rate, {120, {}, {}});
        }
        juce::XmlElement wrapped("VST3PluginState");
        wrapped.createNewChildElement("IComponent")->addTextElement(component.toBase64Encoding());
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary(wrapped, state);
        insert.live->restorePreviewState(state, insert.live->changes());
    }
    else
    {
        // Allow a manual --plugin-test invocation without the native editor fixture.
        for (const auto& [id, normalized] : preset)
            if (!insert.live->setPatchParameter(vstId(id), normalized)) return fail("set factory parameter", id);
        std::array<float, PluginRuntime::blockSize> left {}, right {};
        insert.live->process(left.data(), right.data(), PluginRuntime::blockSize, 0, rate, {120, {}, {}});
    }

    const auto matchesPreset = [&](const PluginRuntime& runtime) {
        for (const auto& [id, expected] : preset)
        {
            const auto parameter = runtime.describeAutomationParameter(vstId(id));
            if (!parameter || std::abs(parameter->value - expected) >= 0.0001f)
            {
                std::fprintf(stderr, "Preset parameter %s: expected %.4f, read %.4f\n",
                             id, expected, parameter ? parameter->value : -1.f);
                return false;
            }
        }
        return true;
    };
    if (!matchesPreset(*insert.live)) return fail("load factory settings into host");
    // Discard the silent block used to flush the deliberate pre-recall edit.
    // Live playback and the fresh offline renderer must start at the same phase.
    if (creative) insert.live->reset();

    auto source = std::make_shared<AudioSource>();
    source->name = "Stereo insert automation tone";
    source->rate = rate;
    source->samples.setSize(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * (creative ? 330.0 : 1000.0) * i / rate;
        source->samples.setSample(0, i, static_cast<float>(0.04 * std::sin(angle)));
        source->samples.setSample(1, i, static_cast<float>(0.03 * std::cos(angle)));
    }
    Session::buildPeaks(*source);
    const auto session = std::make_unique<Session>();
    int clip = -1;
    if (session->addTrack() != 0 || session->pasteClip({source, 0, 0, source->duration()}, 0, 0, clip).isNotEmpty())
        return fail("place stereo test signal");
    auto track = session->arrangement().tracks.front();
    track.plugins.push_back(insert);
    const PluginLaneKey key {track.id, 0, controlled, insert.id};
    const PluginAutomation automation {controlled, {{0, 1.0f}, {0.5, 0.0f}}, AutomationShape::stepped};
    if (!session->setTrackSettings(0, track) || !session->setPluginEnvelope(key, automation, session->revision()))
        return fail("assign insert automation lane");

    juce::AudioBuffer<float> playback(2, frames);
    session->togglePlayback();
    for (int frame = 0; frame < frames; frame += PluginRuntime::blockSize)
    {
        float* channels[] {playback.getWritePointer(0, frame), playback.getWritePointer(1, frame)};
        session->audioDeviceIOCallbackWithContext(nullptr, 0, channels, 2,
            std::min(PluginRuntime::blockSize, frames - frame), {});
    }
    session->pausePlayback();
    if (!matchesPreset(*insert.live)) return fail("automation changed the base parameter values");

    const Files files;
    if (const auto error = session->saveProject(files.project); error.isNotEmpty()) return fail("save project", error);
    if (const auto error = session->exportWav(files.wet.getFile(), rate, 32); error.isNotEmpty()) return fail("export project", error);
    const auto restored = std::make_unique<Session>();
    if (const auto error = restored->openProject(files.project); error.isNotEmpty()) return fail("reopen project", error);
    const auto project = restored->arrangement();
    if (project.tracks.size() != 1 || project.tracks.front().plugins.size() != 1) return fail("recall insert slot");
    const auto& saved = project.tracks.front().plugins.front();
    if (!saved.live) return fail("recreate live insert", saved.description);
    if (!PluginRuntime::sameVst3Class(description, saved.live->description()))
        return fail("reopen VST3 class", saved.live->description().name);
    if (!matchesPreset(*saved.live)) return fail("recall factory settings");
    if (saved.automation != std::vector<PluginAutomation>{automation})
    {
        for (const auto& lane : saved.automation)
            std::fprintf(stderr, "Read lane %s, %zu points, shape %d, enabled %d, expected %s\n",
                         lane.id.toRawUTF8(), lane.points.size(), static_cast<int>(lane.shape), lane.enabled,
                         controlled.toRawUTF8());
        return fail("recall automation");
    }
    if (const auto error = restored->exportWav(files.reopenedMix.getFile(), rate, 32); error.isNotEmpty())
        return fail("export reopened project", error);

    juce::WavAudioFormat wav;
    const auto read = [&](const juce::File& file, juce::AudioBuffer<float>& audio) {
        const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
        return reader && reader->sampleRate == rate && reader->numChannels == 2 && reader->lengthInSamples >= frames &&
            reader->read(&audio, 0, frames, 0, true, true);
    };
    juce::AudioBuffer<float> exported(2, frames), reopened(2, frames);
    if (!read(files.wet.getFile(), exported) || !read(files.reopenedMix.getFile(), reopened)) return fail("read stereo exports");
    for (int channel = 0; channel < 2; ++channel)
    {
        for (int frame = 0; frame < frames; ++frame)
            if (!std::isfinite(playback.getSample(channel, frame)) || !std::isfinite(exported.getSample(channel, frame)) ||
                !std::isfinite(reopened.getSample(channel, frame)) ||
                std::abs(exported.getSample(channel, frame) - reopened.getSample(channel, frame)) > 0.0001f)
                return fail("compare audio after project recall");

        constexpr int window = rate / 8;
        const auto loud = playback.getRMSLevel(channel, rate / 4, window);
        const auto quiet = playback.getRMSLevel(channel, 3 * rate / 4, window);
        const auto exportedLoud = exported.getRMSLevel(channel, rate / 4, window);
        const auto exportedQuiet = exported.getRMSLevel(channel, 3 * rate / 4, window);
        if (quiet < 0.0001f || loud < quiet * 4 || std::abs(loud - exportedLoud) > loud * 0.02f ||
            std::abs(quiet - exportedQuiet) > quiet * 0.02f)
        {
            std::fprintf(stderr, "Channel %d automation RMS, playback %.6f/%.6f and export %.6f/%.6f\n",
                         channel + 1, loud, quiet, exportedLoud, exportedQuiet);
            return fail("automation audio in playback and export");
        }
    }
    return 0;
}
}

int runPluginTest(const juce::File& path)
{
    const auto descriptions = PluginRuntime::inspect(path);
    if (descriptions.isEmpty())
    {
        const auto instruments = PluginRuntime::inspect(path, true);
        if (instruments.isEmpty())
            return 81;
        const auto& description = instruments.getReference(0);
        if (description.name == "uDAW Vocal Slicer" && description.manufacturerName == "uDAW")
            return testVocalSlicer(description);
        PluginSlot slot {description.name, description.createXml()->toString(), {}, {}, false};
        const auto pulseGrid = description.name.containsIgnoreCase("Pulse Grid");
        const auto copperDuo = description.name == "uDAW Copper Duo" && description.manufacturerName == "uDAW";
        const auto glassCurrent = description.name == "uDAW Glass Current" && description.manufacturerName == "uDAW";
        if (pulseGrid)
        {
            studio::PulseGrid original;
            original.clearPattern(0);
            original.setStep(0, 0, 0, true);
            original.setStep(1, studio::PulseGrid::accentLane, 7, true);
            auto state = std::make_shared<juce::MemoryBlock>();
            original.getStateInformation(*state);
            slot.savedState = std::move(state);
        }
        juce::String error;
        slot.live = PluginRuntime::load(slot, 48000, false, error, true);
        Session session, restored;
        if (!slot.live || session.addTrack({}, true) != 0)
            return 194;
        const auto track = session.arrangement().tracks.front().id;
        if (glassCurrent)
        {
            const auto editor = slot.live->createEditor();
            if (!editor || editor->getWidth() < 400 || editor->getHeight() < 300) return 1945;
            constexpr int block = 512, frames = 4096;
            const auto render = [&](std::initializer_list<int> notes) {
                slot.live->reset();
                juce::AudioBuffer<float> audio(2, frames);
                audio.clear();
                for (int start = 0; start < frames; start += block)
                {
                    juce::MidiBuffer midi;
                    if (start == 0)
                        for (const auto note : notes) midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.72f), 19);
                    slot.live->process(audio.getWritePointer(0, start), audio.getWritePointer(1, start), block,
                        start, 48000, {120, {}, {}}, &midi);
                }
                return audio;
            };
            const auto low = render({48});
            const auto high = render({67});
            const auto pair = render({48, 67});
            const auto full = render({36, 43, 48, 52, 55, 60, 64, 67});
            if (pair.getMagnitude(0, 0, 19) != 0 || low.getMagnitude(0, 0, frames) < 0.002f ||
                full.getMagnitude(0, 0, frames) < 0.01f) return 1946;
            float stereo = 0;
            for (int channel = 0; channel < 2; ++channel)
                for (int frame = 0; frame < frames; ++frame)
                {
                    const auto actual = pair.getSample(channel, frame);
                    const auto expected = low.getSample(channel, frame) + high.getSample(channel, frame);
                    if (!std::isfinite(actual) || !std::isfinite(full.getSample(channel, frame)) ||
                        std::abs(actual - expected) > 0.00002f) return 1946;
                    if (channel == 0) stereo += std::abs(actual - pair.getSample(1, frame));
                }
            if (stereo < 0.05f) return 1946;
            auto& parameters = slot.live->instance->getParameters();
            const auto mix = std::find_if(parameters.begin(), parameters.end(), [](const auto* parameter) {
                return parameter->getName(64) == "Digital mix";
            });
            if (mix == parameters.end()) return 1947;
            (*mix)->setValueNotifyingHost(0.84f);
            const auto digital = render({48, 67});
            float difference = 0;
            for (int i = 0; i < frames; ++i) difference += std::abs(pair.getSample(0, i) - digital.getSample(0, i));
            if (difference < 0.05f) return 1947;
            slot.live->reset();
        }
        if (copperDuo)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                const auto editor = slot.live->createEditor();
                if (!editor || editor->getWidth() <= 0 || editor->getHeight() <= 0) return 1620;
            }
            const auto& parameters = slot.live->instance->getParameters();
            const auto change = [&](const char* name, float value) {
                const auto found = std::find_if(parameters.begin(), parameters.end(), [name](const auto* parameter) {
                    return parameter->getName(80) == name;
                });
                if (found == parameters.end()) return false;
                (*found)->setValueNotifyingHost(value);
                return true;
            };
            if (!change("Wave A", 0) || !change("Wave B", 0) || !change("Sub level", 0) ||
                !change("Cutoff", 0.9f) || !change("Drive", 0) || !change("Voice mode", 1))
                return 1621;
            constexpr int block = 512, length = 48 * block;
            const auto note = [](int key) { return juce::MidiMessage::noteOn(1, key, static_cast<juce::uint8>(110)); };
            const auto play = [&](const juce::MidiBuffer& events) {
                slot.live->reset();
                std::vector<float> result(length);
                std::array<float, block> right {};
                for (int start = 0; start < length; start += block)
                {
                    juce::MidiBuffer input;
                    input.addEvents(events, start, block, -start);
                    slot.live->process(result.data() + start, right.data(), block, start, 48000, {120, {}, {}}, &input);
                }
                return result;
            };
            const auto energyAt = [](const std::vector<float>& audio, int key) {
                double real = 0, imag = 0;
                const auto angular = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(key) / 48000;
                for (int i = 8000; i < 16000; ++i)
                {
                    real += audio[static_cast<size_t>(i)] * std::cos(angular * i);
                    imag += audio[static_cast<size_t>(i)] * std::sin(angular * i);
                }
                return std::hypot(real, imag) / 4000;
            };
            juce::MidiBuffer performance;
            performance.addEvent(note(48), 37);
            performance.addEvent(note(55), 37);
            const auto duo = play(performance);
            if (std::any_of(duo.begin(), duo.end(), [](float sample) { return !std::isfinite(sample); }) ||
                std::any_of(duo.begin(), duo.begin() + 37, [](float sample) { return sample != 0; }) ||
                energyAt(duo, 48) < 0.02 || energyAt(duo, 55) < 0.02)
                return 1622;
            if (!change("Voice mode", 0)) return 1621;
            const auto mono = play(performance);
            if (energyAt(mono, 48) > energyAt(duo, 48) * 0.1 || energyAt(mono, 55) < 0.02) return 1623;
            performance.clear();
            performance.addEvent(note(48), 0);
            const auto loud = play(performance);
            const auto peak = std::max_element(loud.begin() + 4096, loud.begin() + 4608,
                [](float a, float b) { return std::abs(a) < std::abs(b); });
            const auto legatoAt = static_cast<int>(peak - loud.begin());
            auto legatoNotes = performance;
            legatoNotes.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(20)), legatoAt);
            const auto legato = play(legatoNotes);
            if (std::abs(legato[static_cast<size_t>(legatoAt)] - *peak) > std::abs(*peak) * 0.02f ||
                energyAt(legato, 48) >= energyAt(loud, 48) * 0.75) return 1645;
            performance.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 4096);
            const auto bent = play(performance);
            if (energyAt(bent, 50) < 0.02 || energyAt(bent, 48) > energyAt(bent, 50) * 0.2) return 1624;
            performance.clear();
            performance.addEvent(juce::MidiMessage::noteOn(1, 48, static_cast<juce::uint8>(30)), 0);
            const auto soft = play(performance);
            if (energyAt(soft, 48) >= energyAt(loud, 48) * 0.75 || energyAt(soft, 48) < 0.01) return 1624;
            performance.clear();
            performance.addEvent(note(48), 0);
            performance.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 2048);
            performance.addEvent(juce::MidiMessage::noteOff(1, 48), 4096);
            performance.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 16384);
            const auto sustained = play(performance);
            performance.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 4096);
            const auto modulated = play(performance);
            if (energyAt(sustained, 48) < 0.02 ||
                std::any_of(sustained.end() - 256, sustained.end(), [](float value) { return std::abs(value) > 0.00001f; }) ||
                std::equal(sustained.begin() + 4100, sustained.begin() + 7000, modulated.begin() + 4100,
                    [](float a, float b) { return std::abs(a - b) < 0.001f; })) return 1625;

            const auto playWithController = [&](int cc, int value, int key) {
                juce::MidiBuffer input;
                input.addEvent(juce::MidiMessage::controllerEvent(1, cc, value), 0);
                input.addEvent(note(key), 1);
                return energyAt(play(input), key);
            };
            const auto dark = playWithController(74, 0, 84);
            const auto bright = playWithController(74, 127, 84);
            if (bright < 0.02 || dark >= bright * 0.2) return 1627;
            const auto savedCutoff = [&] {
                const auto state = slot.live->captureState();
                const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
                const auto* component = xml ? xml->getChildByName("IComponent") : nullptr;
                juce::MemoryBlock bytes;
                if (!component || !bytes.fromBase64Encoding(component->getAllSubText())) return -1.0f;
                juce::MemoryInputStream stream(bytes, false);
                if (stream.readInt() != 1) return -1.0f;
                // Copper Duo writes voice mode and slope before its continuous controls.
                stream.skipNextBytes((2 + studio::CopperDuo::cutoff) * sizeof(float));
                return stream.getNumBytesRemaining() >= static_cast<int64_t>(sizeof(float)) ? stream.readFloat() : -1.0f;
            };
            constexpr std::array<std::pair<int, int>, 3> relativeValues {{{67, 61}, {3, 125}, {19, 13}}};
            for (size_t index = 0; index < relativeValues.size(); ++index)
            {
                if (!change("MIDI encoder mode", static_cast<float>(index + 1) / 3) || !change("Cutoff", 0.35f))
                    return 1628;
                const auto [up, down] = relativeValues[index];
                playWithController(74, up, 72);
                const auto brighter = savedCutoff();
                if (!change("Cutoff", 0.35f)) return 1628;
                playWithController(74, down, 72);
                const auto darker = savedCutoff();
                if (std::abs(brighter - (0.35f + 3 / 127.0f)) > 0.005f ||
                    std::abs(darker - (0.35f - 3 / 127.0f)) > 0.005f)
                {
                    std::fprintf(stderr, "Copper Duo relative mode %zu: cutoff up %.6f, cutoff down %.6f\n", index + 1, brighter, darker);
                    return 1628;
                }
            }
            if (!change("Cutoff", 0.9f)) return 1629;
            const auto slowAttack = playWithController(82, 127, 48);
            const auto fastAttack = playWithController(82, 0, 48);
            if (fastAttack < 0.02 || slowAttack >= fastAttack * 0.5 || !change("MIDI encoder mode", 0)) return 1629;
            slot.live->reset();

            auto channel = session.arrangement().tracks.front();
            channel.midiInput = "test-controller";
            channel.midiInputName = "Controller test route";
            if (!session.setTrackSettings(0, channel) || !session.setMidiInstrument(track, slot)) return 1626;
            session.setMidiMonitorTracks({track});
            juce::AudioBuffer<float> live(2, block);
            session.receiveMidi("different-controller", note(48));
            session.audioDeviceIOCallbackWithContext(nullptr, 0, live.getArrayOfWritePointers(), 2, block, {});
            if (live.getMagnitude(0, 0, block) > 0.00001f) return 1626;
            session.receiveMidi(channel.midiInput, note(48));
            session.audioDeviceIOCallbackWithContext(nullptr, 0, live.getArrayOfWritePointers(), 2, block, {});
            if (live.getMagnitude(0, 0, block) < 0.015f) return 1626;
            session.receiveMidi(channel.midiInput, juce::MidiMessage::allSoundOff(1));
            session.audioDeviceIOCallbackWithContext(nullptr, 0, live.getArrayOfWritePointers(), 2, block, {});
        }
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0, 0.25, 36, 105, 1}, {1, 0.25, 60, 96, 1}};
        if (pulseGrid)
        {
            if (!slot.live->createEditor()) return 194;
            pattern->notes = {{0, 2, studio::PulseGrid::gateNote, 105, 1}, {3, 0.25, 36, 96, 1}};
        }
        const Files files;
        if ((!copperDuo && !session.setMidiInstrument(track, slot)) ||
            !session.putMidiClip({juce::Uuid{}, track, "Instrument test", 0, 4, pattern}))
            return 195;
        if (copperDuo)
        {
            const auto originalEnd = Mixer::endFrame(session.arrangement(), 48000);
            const auto& parameters = slot.live->instance->getParameters();
            const auto release = std::find_if(parameters.begin(), parameters.end(), [](const auto* item) {
                return item->getName(80) == "Amp release";
            });
            if (release == parameters.end()) return 1643;
            (*release)->setValueNotifyingHost(1);
            Session::ExportRequest stems;
            const auto folder = files.folder.getFile();
            if (folder.createDirectory().failed()) return 1643;
            const auto exportError = session.prepareExport(stems, folder, 48000, 24, ExportFormat::wav, true);
            if (exportError.isNotEmpty() || stems.range.end < originalEnd / 48000.0 + 4.5)
            {
                std::fprintf(stderr, "Copper Duo stem length: %.3f s (original %.3f s), %s\n", stems.range.end,
                             originalEnd / 48000.0, exportError.toRawUTF8());
                return 1643;
            }
            if (stems.run().isNotEmpty()) return 1643;
            std::array<float, 512> left {}, right {};
            slot.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
            session.refreshPluginTails();
            const auto liveEnd = Mixer::endFrame(session.arrangement(), 48000);
            if (liveEnd < originalEnd + 216000)
            {
                std::fprintf(stderr, "Copper Duo playback length: %.3f s (original %.3f s)\n", liveEnd / 48000.0, originalEnd / 48000.0);
                return 1643;
            }
        }
        if (session.exportWav(files.wet.getFile()).isNotEmpty())
            return 197;
        if (session.saveProject(files.project).isNotEmpty())
            return 198;
        Session safe;
        if (safe.openProject(files.project, nullptr, {}, true).isNotEmpty())
            return 237;
        const auto skipped = safe.arrangement().tracks.front().instrument;
        if (!skipped || skipped->live || skipped->name != slot.name || !safe.undo() || !safe.redo())
            return 238;
        const auto redone = safe.arrangement().tracks.front().instrument;
        if (!redone || redone->live || !redone->savedState)
            return 239;
        if (restored.openProject(files.project).isNotEmpty())
            return 199;
        const auto resumed = restored.arrangement();
        if (!resumed.tracks.front().instrument || !resumed.tracks.front().instrument->live)
        {
            if (!resumed.tracks.front().instrument)
                return 200;
            if (!PluginRuntime::isInstalledModule(path))
                return 202;
            return PluginRuntime::load(*resumed.tracks.front().instrument, 48000, false, error, true) ? 203 : 204;
        }
        if (restored.exportWav(files.reopenedMix.getFile()).isNotEmpty())
            return 201;
        if ((pulseGrid || copperDuo || glassCurrent) &&
            resumed.tracks.front().instrument->live->captureState() != slot.live->captureState())
            return 201;
        if (copperDuo)
        {
            const PluginHistoryEdit edit {slot.live, std::make_shared<const juce::MemoryBlock>(slot.live->captureState())};
            const auto& parameters = slot.live->instance->getParameters();
            const auto cutoff = std::find_if(parameters.begin(), parameters.end(), [](const auto* item) {
                return item->getName(80) == "Cutoff";
            });
            RecordRoute route;
            route.track = 0;
            route.midi = true;
            if (cutoff == parameters.end() || session.record({route}, 0).isNotEmpty()) return 1644;
            (*cutoff)->setValueNotifyingHost(0.4f);
            if (!session.keepPluginEditorState(track, edit)) return 1644;
            std::vector<int> recorded;
            session.finishRecording(recorded);
            if (session.hasRecording() || !session.undo()) return 1644;
            const auto undone = session.arrangement().tracks.front().instrument;
            if (!undone || !undone->live || undone->live->captureState() != *edit.openingState) return 1644;
        }
        InstrumentBounce bounce;
        if (restored.prepareInstrumentBounce(resumed.tracks.front().id, true, bounce).isNotEmpty())
            return 235;
        bounce.render();
        int audioTrack = -1;
        if (restored.finishInstrumentBounce(bounce, audioTrack).isNotEmpty() || audioTrack != 1)
            return 236;
        juce::WavAudioFormat format;
        const std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(files.reopenedMix.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> output(2, 48000);
        return reader && reader->read(&output, 0, 48000, 0, true, true) && output.getMagnitude(0, 0, 48000) > 0.001f ? 0 : 196;
    }
    const auto& description = descriptions.getReference(0);
    PluginSlot insert {description.name, description.createXml()->toString(), {}, {}, false};
    juce::String error;
    insert.live = PluginRuntime::load(insert, 48000, false, error);
    if (!insert.live)
        return 82;
    if (description.manufacturerName == "uDAW" &&
        (description.name == "uDAW Graphic EQ 32" || description.name == "uDAW Smoozy Board" ||
         description.name == "uDAW Radio Wave" || isCreativeEffect(description.name)))
        return testBundledEffectRecall(std::move(insert), description);
    if (description.name == "uDAW Guitar Pedalboard" && description.manufacturerName == "uDAW")
    {
        if (description.version.compareNatural("1.1.0") >= 0)
            if (const auto result = runPhotoPedalsTest(&description)) return result;
        if (!insert.live->createEditor()) return 1294;
        const auto& parameters = insert.live->instance->getParameters();
        const auto driveId = juce::String(juce::VST3ClientExtensions::convertJuceParameterId("2-on"));
        const auto drive = std::find_if(parameters.begin(), parameters.end(), [&](const auto* parameter) {
            const auto* hosted = dynamic_cast<const juce::AudioPluginInstance::HostedParameter*>(parameter);
            return hosted && hosted->getParameterID() == driveId;
        });
        if (drive == parameters.end()) return 1295;
        std::array<float, 512> left, right;
        left.fill(0.3f);
        right = left;
        insert.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
        if (left.back() != 0.3f || left != right) return 1296;

        std::array<float, 512> dry;
        for (size_t i = 0; i < dry.size(); ++i)
            dry[i] = 0.3f * std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / 64);
        const auto render = [&](PluginRuntime& runtime) {
            left = right = dry;
            runtime.process(left.data(), right.data(), 512, 512, 48000, {120, {}, {}});
            return left != dry && left == right && std::all_of(left.begin(), left.end(), [](float sample) {
                return std::isfinite(sample);
            }) && *std::max_element(left.begin(), left.end()) > 0.01f;
        };
        (*drive)->setValueNotifyingHost(1);
        // VST3 delivers the host parameter change to the processor in a render block.
        if (!render(*insert.live)) return 1298;
        insert.savedState = std::make_shared<const juce::MemoryBlock>(insert.live->captureState());
        const auto restored = PluginRuntime::load(insert, 48000, false, error);
        if (!restored || restored->captureState() != *insert.savedState) return 1297;
        return render(*restored) ? 0 : 1299;
    }
    const auto meadowAmp = description.name == studio::SoundMeadowAmpStudio::product;
    if ((description.name == "uDAW Amp Studio" || meadowAmp) && description.manufacturerName == "uDAW")
    {
        if (meadowAmp)
        {
            const auto original = PluginRuntime::installedUdawPlugin("uDAW Amp Studio");
            if (!original || PluginRuntime::sameVst3Class(*original, description)) return 1570;
            if (!insert.live->createEditor()) return 1570;
            studio::SoundMeadowAmpStudio effect;
            effect.prepareToPlay(48000, 512);
            const juce::TemporaryFile favorites(".json");
            const juce::TemporaryFile legacyPreset(".udawamp");
            studio::AmpStudio legacy;
            const auto parameterOf = [](studio::AmpStudio& amp, const char* id) -> juce::RangedAudioParameter* {
                for (auto* parameter : amp.getParameters())
                    if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged && ranged->getParameterID() == id)
                        return ranged;
                return nullptr;
            };
            auto* legacyMic = parameterOf(legacy, "mic2");
            auto* legacyBlend = parameterOf(legacy, "micBlend");
            auto* firstLevel = parameterOf(effect, "mic1-level");
            auto* secondLevel = parameterOf(effect, "mic2-level");
            if (!legacyMic || !legacyBlend || !firstLevel || !secondLevel) return 1574;
            legacyMic->setValueNotifyingHost(1.f);
            legacyBlend->setValueNotifyingHost(legacyBlend->convertTo0to1(35.f));
            const auto factoryState = effect.captureRig();
            if (legacy.savePreset(legacyPreset.getFile()).isNotEmpty() || effect.openPreset(legacyPreset.getFile()).isNotEmpty() ||
                std::abs(firstLevel->convertFrom0to1(firstLevel->getValue()) - 65.f) > 0.01f ||
                std::abs(secondLevel->convertFrom0to1(secondLevel->getValue()) - 35.f) > 0.01f)
                return 1574;
            effect.setStateInformation(factoryState.getData(), static_cast<int>(factoryState.getSize()));
            const auto checkNewRigs = [&] {
                using Studio = studio::SoundMeadowAmpStudio;
                if (effect.factoryRigCount() != studio::ampStudioPresets.size() ||
                    legacy.factoryRigCount() != Studio::firstMeadowRig) return false;
                juce::AudioBuffer<float> block(2, 512);
                juce::MidiBuffer midi;
                Studio restored;
                const auto render = [&] {
                    effect.reset();
                    for (int pass = 0; pass < 12; ++pass)
                    {
                        for (int frame = 0; frame < block.getNumSamples(); ++frame)
                        {
                            const auto t = static_cast<float>(512 * pass + frame) / 48000.f;
                            const auto phase = juce::MathConstants<float>::twoPi * t;
                            const auto sample = .08f * std::sin(phase * 196.f) + .04f * std::sin(phase * 1100.f) +
                                                .035f * std::sin(phase * 3400.f);
                            for (int channel = 0; channel < block.getNumChannels(); ++channel) block.setSample(channel, frame, sample);
                        }
                        effect.processBlock(block, midi);
                    }
                };
                for (auto rig = Studio::firstMeadowRig; rig < static_cast<int>(effect.factoryRigCount()); ++rig)
                {
                    effect.loadFactoryRig(rig);
                    const auto model = Studio::firstMeadowExtension + rig - Studio::firstMeadowRig;
                    if (effect.effectiveModelIndex() != static_cast<size_t>(model)) return false;
                    const auto state = effect.captureRig();
                    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                    if (restored.effectiveModelIndex() != static_cast<size_t>(model) || restored.captureRig() != state)
                        return false;
                    render();
                    const auto* output = block.getReadPointer(0);
                    if (block.getMagnitude(0, block.getNumSamples()) < 1.0e-4f ||
                        !std::all_of(output, output + block.getNumSamples(), [](float sample) {
                            return std::isfinite(sample) && std::abs(sample) < 4.f;
                        })) return false;
                }
                // Restore layouts both before pan was added and before the expanded model parameter.
                effect.loadFactoryRig(Studio::firstMeadowRig + Studio::redWheat - Studio::firstMeadowExtension);
                const auto latest = effect.captureRig();
                juce::MemoryInputStream fields(latest, false);
                if (fields.readInt() != 13) return false;
                const auto* raw = static_cast<const char*>(latest.getData()) + sizeof(int32_t);
                const auto allValues = static_cast<size_t>(effect.getParameters().size()) * sizeof(float);
                if (latest.getSize() <= sizeof(int32_t) + allValues) return false;
                for (const auto version : {11, 12})
                {
                    juce::MemoryOutputStream previous;
                    previous.writeInt(version);
                    previous.write(raw, allValues - static_cast<size_t>(15 - version) * sizeof(float));
                    previous.write(raw + allValues, latest.getSize() - sizeof(int32_t) - allValues);
                    restored.setStateInformation(previous.getData(), static_cast<int>(previous.getDataSize()));
                    if (restored.effectiveModelIndex() != Studio::redWheat || restored.captureRig() != latest) return false;
                }

                const auto nickel = Studio::firstMeadowRig + Studio::nickelPocket - Studio::firstMeadowExtension;
                auto* model = parameterOf(effect, "meadow-amp-model");
                auto* cabinet = parameterOf(effect, "cabinet");
                if (!model || !cabinet) return false;
                const auto detachedCabinet = cabinet->getValue();
                effect.loadFactoryRig(nickel);
                model->setValueNotifyingHost(0);
                if (cabinet->getValue() != detachedCabinet) return false;
                effect.loadFactoryRig(nickel);
                render();
                juce::AudioBuffer<float> nickelWithFactoryCabinet;
                nickelWithFactoryCabinet.makeCopyOf(block);
                const juce::TemporaryFile unrelated(".wav");
                if (!makeSource(unrelated.getFile()) || effect.loadCustomIR(unrelated.getFile()).isNotEmpty()) return false;
                render();
                for (int side = 0; side < block.getNumChannels(); ++side)
                    for (int frame = 0; frame < block.getNumSamples(); ++frame)
                        if (std::abs(block.getSample(side, frame) - nickelWithFactoryCabinet.getSample(side, frame)) > 1.0e-6f)
                            return false;
                effect.loadFactoryRig(Studio::firstVintageRig);
                const auto change = [&](const char* id, float value) {
                    auto* parameter = parameterOf(effect, id);
                    if (!parameter) return false;
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
                    return true;
                };
                const auto sameChannels = [&] {
                    return std::equal(block.getReadPointer(0), block.getReadPointer(0) + block.getNumSamples(), block.getReadPointer(1));
                };
                if (effect.effectiveModelIndex() != Studio::compactJazz || !change("roomType", 0) ||
                    !change("modulation", 1) || !change("mic1-enabled", 1) || !change("mic2", 0) ||
                    !change("mic1-level", 100) || !change("position", 0) || !change("mic-x", 0) ||
                    !change("mic-y", 0) || !change("angle", 0) || !change("distance", 2)) return false;
                render();
                const auto closeMic = block.getRMSLevel(0, 0, block.getNumSamples());
                juce::AudioBuffer<float> centeredMic;
                centeredMic.makeCopyOf(block);
                if (!sameChannels() || closeMic < 0.005f || !change("distance", 50)) return false;
                render();
                const auto distantMic = block.getRMSLevel(0, 0, block.getNumSamples());
                if (!sameChannels() || distantMic >= closeMic * .32f || !change("distance", 2) ||
                    !change("mic-y", 30)) return false;
                render();
                const auto offCenter = block.getRMSLevel(0, 0, block.getNumSamples());
                if (!sameChannels() || offCenter >= closeMic * .85f || !change("mic-y", 0) ||
                    !change("mic-x", 27) || !change("modulation", 1)) return false;
                render();
                const auto movement = std::inner_product(block.getReadPointer(0), block.getReadPointer(0) + block.getNumSamples(),
                    centeredMic.getReadPointer(0), 0.0, std::plus<>{}, [](float a, float b) { return std::abs(a - b); });
                if (!sameChannels() || movement / block.getNumSamples() < closeMic * .07f || !change("mic1-enabled", 0) ||
                    !change("mic2", 1) || !change("mic2-level", 100)) return false;
                render();
                if (!sameChannels() || block.getRMSLevel(0, 0, block.getNumSamples()) < 0.001f ||
                    !change("roomType", 3) || !change("roomLevel", 65)) return false;
                render();
                if (sameChannels()) return false;
                std::fprintf(stderr, "Compact Jazz dry mic distance 2 cm to 50 cm: %.1f dB RMS\n",
                    20.f * std::log10(distantMic / closeMic));

                const auto checkPan = [](const char* step) {
                    std::fprintf(stderr, "Sound Meadow mic routing: %s\n", step);
                    return false;
                };
                if (!change("roomType", 0) || !change("mic1-enabled", 1) || !change("mic-x", 0) ||
                    !change("mic2-x", 26) || !change("mic2-y", 0) || !change("mic2Distance", 2) ||
                    !change("mic-stereo-pair", 1)) return checkPan("parameters");
                render();
                if (sameChannels() || !change("mic2", 0)) return checkPan("stereo pair");
                render();
                if (!sameChannels() || !change("mic1-pan", -100)) return checkPan("solo center");
                render();
                const auto leftOnly = block.getMagnitude(0, 0, block.getNumSamples());
                const auto leftLeak = block.getMagnitude(1, 0, block.getNumSamples());
                if (leftOnly < .001f || leftLeak > 1.e-7f || !change("mic1-pan", 100)) return checkPan("hard left");
                render();
                if (block.getMagnitude(1, 0, block.getNumSamples()) < .001f || block.getMagnitude(0, 0, block.getNumSamples()) > 1.e-7f ||
                    !change("mic2", 1) || !change("mic1-pan", -73) || !change("mic2-pan", 86)) return checkPan("hard right");
                const auto panned = effect.captureRig();
                restored.setStateInformation(panned.getData(), static_cast<int>(panned.getSize()));
                if (restored.captureRig() != panned) return checkPan("state round trip");

                const auto stereoLayout = effect.getBusesLayout();
                auto mono = stereoLayout;
                mono.inputBuses.set(0, juce::AudioChannelSet::mono());
                mono.outputBuses.set(0, juce::AudioChannelSet::mono());
                effect.releaseResources();
                if (!effect.setBusesLayout(mono)) return checkPan("mono layout");
                effect.prepareToPlay(48000, 512);
                block.setSize(1, 512);
                render();
                juce::AudioBuffer<float> monoMix;
                monoMix.makeCopyOf(block);
                if (!change("mic-stereo-pair", 0) || !change("mic1-pan", 100) || !change("mic2-pan", -100)) return checkPan("mono settings");
                render();
                if (!std::equal(block.getReadPointer(0), block.getReadPointer(0) + block.getNumSamples(), monoMix.getReadPointer(0)) ||
                    !change("mic2-level", 0)) return checkPan("mono invariant");
                render();
                if (std::equal(block.getReadPointer(0), block.getReadPointer(0) + block.getNumSamples(), monoMix.getReadPointer(0)))
                    return checkPan("mono level");
                effect.releaseResources();
                if (!effect.setBusesLayout(stereoLayout)) return checkPan("stereo layout");
                effect.prepareToPlay(48000, 512);
                block.setSize(2, 512);

                effect.setStateInformation(factoryState.getData(), static_cast<int>(factoryState.getSize()));
                auto* placement = parameterOf(effect, "mic1-placement");
                auto* roomX = parameterOf(effect, "mic1-room-across");
                auto* roomY = parameterOf(effect, "mic1-room-height");
                auto* roomDepth = parameterOf(effect, "mic1-room-depth");
                if (!placement || !roomX || !roomY || !roomDepth) return false;
                placement->setValueNotifyingHost(1.0f);
                roomX->setValueNotifyingHost(roomX->convertTo0to1(0.f));
                roomY->setValueNotifyingHost(roomY->convertTo0to1(0.f));
                roomDepth->setValueNotifyingHost(roomDepth->convertTo0to1(8.f));
                render();
                const auto near = block.getMagnitude(0, block.getNumSamples());
                roomX->setValueNotifyingHost(1.f);
                roomY->setValueNotifyingHost(1.f);
                roomDepth->setValueNotifyingHost(1.f);
                render();
                const auto far = block.getMagnitude(0, block.getNumSamples());
                if (near <= 1.0e-4f || far >= near * .8f) return false;
                effect.setStateInformation(factoryState.getData(), static_cast<int>(factoryState.getSize()));
                return true;
            };
            if (!checkNewRigs()) return 1577;
            const auto checkEditor = [&](bool use) {
                auto editor = std::make_unique<studio::AmpStudioEditor>(effect, favorites.getFile(), effect.name);
                studio::addPluginAbout(*editor, {effect.getName(), description.version, "uDAW", "VST3", false});
                const auto locate = [](const auto& find, juce::Component& parent, const char* id) -> juce::Component* {
                    for (auto* child : parent.getChildren())
                    {
                        if (child->getComponentID() == id) return child;
                        if (auto* nested = find(find, *child, id)) return nested;
                    }
                    return nullptr;
                };
                const auto find = [&](const char* id) { return locate(locate, *editor, id); };
                auto* open = dynamic_cast<juce::Button*>(find("meadow-amp-presets"));
                auto* accept = dynamic_cast<juce::Button*>(find(use ? "meadow-amp-use" : "meadow-amp-cancel"));
                auto* speaker = find("amp-studio-cabinet-view");
                auto* positions = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find("meadow-mic-positions"));
                const auto* ampCategory = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find("meadow-amp-type-0"));
                auto* bankA = dynamic_cast<juce::Button*>(find("meadow-amp-bank-A"));
                auto* bankB = dynamic_cast<juce::Button*>(find("meadow-amp-bank-B"));
                const auto* levels = find("amp-match-levels");
                const auto* info = find("plugin-about");
                const auto* headTitle = dynamic_cast<juce::Label*>(find("meadow-amp-head-title"));
                auto* micOne = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find("meadow-mic-1-model"));
                auto* micTwo = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find("meadow-mic-2-model"));
                auto* micOneLevel = dynamic_cast<juce::Slider*>(find("meadow-mic-1-level"));
                auto* micTwoLevel = dynamic_cast<juce::Slider*>(find("meadow-mic-2-level"));
                auto* micOnePan = dynamic_cast<juce::Slider*>(find("meadow-mic-1-pan"));
                auto* micTwoPan = dynamic_cast<juce::Slider*>(find("meadow-mic-2-pan"));
                const auto fail = [](const char* details) {
                    std::fprintf(stderr, "Sound Meadow Amp Studio editor: %s\n", details);
                    return false;
                };
                if (!open || !open->onClick || !accept || !accept->onClick || !speaker || !bankA || !bankB ||
                    !bankA->onClick || !bankB->onClick || !micOne || !micTwo || !micOne->icon || !micTwo->icon ||
                    !micOne->onClick || !micTwo->onClick ||
                    !micOneLevel || !micTwoLevel || !micOnePan || !micTwoPan || !levels || !info || !headTitle ||
                    !ampCategory || !positions || !positions->icon || !positions->onClick || !find("amp-favorites-tab") ||
                    !find("meadow-cab-tab-0") || !find("meadow-room-mix") || find("amp-factory-rig"))
                    return fail("required controls are missing");
                if (find("meadow-cabinet-zoom-in") || find("meadow-cabinet-zoom-out") || find("meadow-cabinet-zoom"))
                    return fail("the cabinet still has visible zoom controls");
                const auto micToolbarAligned = [&] {
                    constexpr auto inset = studio::SettingsPanel::padding;
                    const auto bounds = editor->getLocalArea(positions, positions->getLocalBounds());
                    const auto glassTop = studio::instrumentPanel::SpaceControls::headerHeight + studio::reverbLab::screenGlassInset;
                    const auto categoryBounds = editor->getLocalArea(ampCategory, ampCategory->getLocalBounds());
                    return bounds == categoryBounds.withX(bounds.getX()) &&
                           bounds.getWidth() == studio::reverbLab::selectorSize &&
                           headTitle->getRight() == bounds.getRight() && bounds.getY() - glassTop == inset;
                };
                if (!micToolbarAligned() || positions->getTitle() != studio::tr("Mic positions") ||
                    positions->getButtonText() != positions->getTitle() || positions->getTooltip().isEmpty())
                    return fail("mic positions icon lacks padding, alignment, or an accessible name");
                const auto* drive = find("meadow-amp-knob-drive");
                if (!drive || drive->getWidth() != studio::instrumentPanel::SpaceControls::dialSize ||
                    drive->getHeight() != drive->getWidth())
                    return fail("the amp knobs do not use the standard dial size");
                auto* micTwoOn = parameterOf(effect, "mic2");
                auto* micTwoProfile = parameterOf(effect, "mic2Profile");
                auto* micTwoGeneric = parameterOf(effect, "mic2-generic");
                if (!micTwoOn || !micTwoProfile || !micTwoGeneric || micTwo->getToggleState() ||
                    micTwo->choice != 0 || micTwoLevel->isEnabled() || micTwoPan->isEnabled())
                    return fail("mic 2 was not off");
                const auto original = effect.captureRig();
               #if JUCE_WINDOWS
                const auto chooseMenuItem = [&](studio::instrumentPanel::SwitchButton& button, const char* name, juce::String title) {
                    button.onClick();
                    auto* menu = juce::Component::getCurrentlyModalComponent();
                    if (!menu) return false;
                    bool first = true, picked = false;
                    for (auto* item : menu->getChildren())
                    {
                        const auto* handler = item->getAccessibilityHandler();
                        if (!handler || !handler->getActions().contains(juce::AccessibilityActionType::press)) continue;
                        const auto title = handler->getTitle();
                        if (first && title != studio::tr("Off")) break;
                        first = false;
                        if (title != studio::tr(name)) continue;
                        picked = handler->getActions().invoke(juce::AccessibilityActionType::press);
                        break;
                    }
                    if (!picked) { juce::PopupMenu::dismissAllActiveMenus(); return false; }
                    const auto start = juce::Time::getMillisecondCounter();
                    while (button.getTitle() != title &&
                           juce::Time::getMillisecondCounter() - start < 2000)
                    {
                        MSG message {};
                        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                        {
                            TranslateMessage(&message);
                            DispatchMessageW(&message);
                        }
                        else juce::Thread::sleep(1);
                    }
                    return button.getTitle() == title;
                };
               #endif
                const auto chooseMicTwo = [&](const char* name, int profile, int generic, bool enabled) {
                   #if JUCE_WINDOWS
                    if (!chooseMenuItem(*micTwo, name, studio::tr("Mic 2") + " / " + studio::tr(name))) return false;
                   #else
                    if (enabled)
                    {
                        micTwoProfile->setValueNotifyingHost(micTwoProfile->convertTo0to1(static_cast<float>(profile)));
                        micTwoGeneric->setValueNotifyingHost(micTwoGeneric->convertTo0to1(static_cast<float>(generic)));
                    }
                    micTwoOn->setValueNotifyingHost(enabled ? 1.f : 0.f);
                   #endif
                    return micTwoProfile->convertFrom0to1(micTwoProfile->getValue()) == static_cast<float>(profile) &&
                           micTwoGeneric->convertFrom0to1(micTwoGeneric->getValue()) == static_cast<float>(generic) &&
                           micTwo->getTitle() == studio::tr("Mic 2") + " / " + studio::tr(name) &&
                           micTwo->getToggleState() == enabled && micTwoLevel->isEnabled() == enabled && micTwoPan->isEnabled() == enabled;
                };
                if (!chooseMicTwo("Ribbon", 0, 1, true) || micTwo->choice != 2 ||
                    !chooseMicTwo("Figure-8 Ribbon", 4, 1, true) || micTwo->choice != 7)
                    return fail("mic menu did not select a generic and a named profile");
                const auto glassInset = 2 * studio::SettingsPanel::padding + studio::reverbLab::screenGlassInset;
                if (headTitle->getX() != glassInset || headTitle->getRight() != editor->getWidth() - glassInset ||
                    headTitle->getBounds().getCentreX() != speaker->getBounds().getCentreX() ||
                    headTitle->getY() - speaker->getBottom() != studio::SettingsPanel::padding)
                    return fail("the combined rig and its title are not centered on the screen");
                if (bankA->getY() != open->getY() || bankB->getY() != open->getY() ||
                    bankB->getX() - bankA->getRight() != 12 || levels->getX() - bankB->getRight() != 12 ||
                    info->getX() - levels->getRight() != 12 || open->getX() - info->getRight() != 12 ||
                    headTitle->getJustificationType() != juce::Justification::centred)
                    return fail("header controls are misaligned");
                const auto screenshot = [&](const char* name) {
                    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_SOUND_MEADOW_AMP_SCREENSHOTS", {});
                    if (!juce::File::isAbsolutePath(path)) return true;
                    const juce::File dir(path);
                    if (dir.createDirectory().failed()) return false;
                    auto stream = dir.getChildFile(name).createOutputStream();
                    return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
                        juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream);
                };
                using Layout = studio::instrumentPanel::SpaceControls;
                constexpr auto screenHeight = 443;
                const auto screenBottom = headTitle->getBottom() + studio::reverbLab::screenGlassInset + Layout::padding;
                if (editor->getWidth() != 916 || screenBottom - Layout::headerHeight != screenHeight ||
                    (use && !screenshot("Sound Meadow Amp Studio.png")))
                    return fail("the compact amp editor could not be rendered");

                auto* roomSelector = dynamic_cast<studio::instrumentPanel::SwitchButton*>(find("meadow-room-type"));
                const auto* roomMix = find("meadow-room-mix");
                if (!roomSelector || !roomSelector->icon || !roomSelector->onClick || !roomMix ||
                    micOne->getY() != screenBottom + Layout::selectorTop || drive->getY() != screenBottom + Layout::dialTop ||
                    micTwo->getX() - micOnePan->getRight() != Layout::groupGap ||
                    roomSelector->getX() - micTwoPan->getRight() != Layout::groupGap ||
                    roomMix->getX() - roomSelector->getRight() != Layout::padding ||
                    (micOne->getX() + roomMix->getRight()) / 2 != editor->getWidth() / 2)
                    return fail("the lower controls do not follow the Echo Chamber row spacing");
                for (const auto* control : std::array<const juce::Component*, 8>{
                         micOne, micOneLevel, micOnePan, micTwo, micTwoLevel, micTwoPan, roomSelector, roomMix})
                    if (control->getWidth() != studio::reverbLab::selectorSize ||
                        control->getHeight() != control->getWidth() || control->getY() != micOne->getY())
                        return fail("a lower control does not match the standard selector size and alignment");
                if (micOneLevel->getX() - micOne->getRight() != Layout::padding ||
                    micOnePan->getX() - micOneLevel->getRight() != Layout::padding ||
                    micTwoLevel->getX() - micTwo->getRight() != Layout::padding ||
                    micTwoPan->getX() - micTwoLevel->getRight() != Layout::padding)
                    return fail("the controls within each group do not use the standard padding");

                const auto footerTop = editor->getHeight() - studio::instrumentPanel::footerHeight;
                const auto expectedFooterInset = Layout::padding + (use ? 0 : Layout::padding + studio::pluginActionSize);
                if (footerTop - drive->getBottom() - Layout::labelHeight != Layout::padding + Layout::rackBottomInset ||
                    accept->getY() - footerTop != (studio::instrumentPanel::footerHeight - studio::pluginActionSize) / 2 ||
                    accept->getLocalBounds() != juce::Rectangle<int>(36, 36) || !accept->getWantsKeyboardFocus() ||
                    accept->getTooltip().isEmpty() || accept->getButtonText().isNotEmpty() ||
                    editor->getWidth() - accept->getRight() != expectedFooterInset)
                {
                    std::fprintf(stderr, "Dial label clearance %d, footer button inset %d / %d, button height %d\n",
                                 footerTop - drive->getBottom() - Layout::labelHeight, accept->getY() - footerTop,
                                 editor->getWidth() - accept->getRight(), accept->getHeight());
                    return fail("the amp dial captions and footer do not match the spatial effects rack");
                }
                const juce::Component* previousDial = nullptr;
                for (const auto* id : {"drive", "bass", "middle", "treble", "presence", "master"})
                {
                    const auto* dial = find(("meadow-amp-knob-" + juce::String(id)).toRawUTF8());
                    if (!dial || dial->getWidth() != Layout::dialSize ||
                        (previousDial && dial->getX() - previousDial->getX() != Layout::dialPitch(4)))
                        return fail("the amp knobs do not have the same spacing as Echo Chamber");
                    previousDial = dial;
                }
               #if JUCE_WINDOWS
                if (!chooseMenuItem(*roomSelector, "Hall", studio::tr("Room") + " / " + studio::tr("Hall")) ||
                    roomSelector->choice != 3 || !roomSelector->getToggleState() || !roomMix->isEnabled() ||
                    !chooseMenuItem(*roomSelector, "Off", studio::tr("Room") + " / " + studio::tr("Off")) ||
                    roomSelector->choice != 0 || roomSelector->getToggleState() || roomMix->isEnabled())
                    return fail("the room icon and mix control did not follow the room menu");
               #endif
                if (use)
                {
                    using Studio = studio::SoundMeadowAmpStudio;
                    const auto wheelZoom = [&](float delta) {
                        juce::MouseWheelDetails wheel {};
                        wheel.deltaY = delta;
                        const auto point = speaker->getLocalBounds().getCentre().toFloat();
                        const auto now = juce::Time::getCurrentTime();
                        speaker->mouseWheelMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                            point, {}, 0, 0, 0, 0, 0, speaker, speaker, now, point, now, 0, false), wheel);
                    };
                    const auto initial = effect.captureRig();
                    auto* cleanHeads = dynamic_cast<juce::Button*>(find("meadow-amp-type-0"));
                    auto* favorites = dynamic_cast<juce::Button*>(find("amp-favorites-tab"));
                    if (!cleanHeads || !favorites || !cleanHeads->isVisible() || !favorites->isVisible() ||
                        cleanHeads->getY() != favorites->getY())
                        return fail("amp categories are missing from the top row");
                    auto right = cleanHeads->getX();
                    for (int i = 0; i < 7; ++i)
                    {
                        const auto id = "meadow-amp-type-" + juce::String(i);
                        auto* tab = dynamic_cast<juce::TextButton*>(find(id.toRawUTF8()));
                        if (!tab || !tab->isVisible() || !tab->onClick || tab->getX() != right ||
                            tab->getY() != cleanHeads->getY() || tab->getHeight() != cleanHeads->getHeight() ||
                            tab->getWidth() != studio::reverbLab::selectorSize || tab->getHeight() != tab->getWidth() ||
                            tab->getTitle().isEmpty() || tab->getButtonText() != tab->getTitle() ||
                            tab->getTooltip() != tab->getTitle())
                            return fail("amp category switches lack square bounds, alignment, or accessible names");
                        right = tab->getRight() + Layout::padding;
                        const auto active = effect.effectiveModelIndex();
                        tab->onClick();
                        int visible = 0;
                        for (const auto* child : editor->getChildren())
                        {
                            if (!child->getComponentID().startsWith("amp-model-") || !child->isVisible()) continue;
                            const auto expected = cleanHeads->getBounds().getBottomLeft().translated(
                                54 * (visible % 3), Layout::padding + 54 * (visible / 3));
                            if (child->getPosition() != expected || child->getWidth() != 48 || child->getHeight() != 48)
                                return fail("the amps do not fill three columns down the left side");
                            ++visible;
                        }
                        if (!tab->getToggleState() || visible == 0 || effect.effectiveModelIndex() != active)
                            return fail("browsing a category changed the rig or hid all amps");
                    }
                    if (favorites->getX() != right || favorites->getWidth() != cleanHeads->getWidth())
                        return fail("Favorites does not match the amp category switches");
                    cleanHeads->onClick();
                    const auto micButtonX = editor->getLocalArea(positions, positions->getLocalBounds()).getX();
                    auto tabX = micButtonX - Layout::groupGap - studio::reverbLab::selectorRowWidth(3);
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto id = "meadow-cab-tab-" + juce::String(i);
                        const auto* tab = find(id.toRawUTF8());
                        if (!tab || tab->getBounds() != cleanHeads->getBounds().withX(tabX))
                            return fail("cabinet switches must keep a full group gap before the mic control");
                        tabX = tab->getRight() + Layout::padding;
                    }
                    const auto cabinetStart = juce::Point<int>(headTitle->getRight() - 156, cleanHeads->getBottom() + Layout::padding);
                    int cabinetIndex = 0;
                    for (const auto* tile : editor->getChildren())
                    {
                        const auto id = tile->getComponentID();
                        if (!tile->isVisible() || !id.startsWith("meadow-cab-") ||
                            !juce::CharacterFunctions::isDigit(id[11])) continue;
                        if (tile->getPosition() != cabinetStart.translated(54 * (cabinetIndex % 3), 54 * (cabinetIndex / 3)) ||
                            tile->getWidth() != 48 || tile->getHeight() != 48)
                            return fail("the cabinets do not fill three columns down the right side");
                        ++cabinetIndex;
                    }
                    if (cabinetIndex < 4) return fail("the cabinet grid did not wrap to a second row");
                    auto* other = dynamic_cast<juce::Button*>(find("meadow-cab-tab-2"));
                    if (!other || !other->onClick || find("meadow-cab-open"))
                        return fail("the Other group has an extra IR load button");
                    other->onClick();
                    std::vector<juce::Button*> otherChoices;
                    for (auto* tile : editor->getChildren())
                    {
                        const auto id = tile->getComponentID();
                        if (!tile->isVisible() || !id.startsWith("meadow-cab-") ||
                            !juce::CharacterFunctions::isDigit(id[11])) continue;
                        if (auto* button = dynamic_cast<juce::Button*>(tile)) otherChoices.push_back(button);
                    }
                    if (otherChoices.size() != 3 || !otherChoices[0]->onClick || !otherChoices[1]->onClick || !otherChoices[2]->onClick)
                        return fail("the Other group should contain Off, Acoustic Nearfield, and IR");
                    otherChoices[0]->onClick();
                    if (!otherChoices[0]->getToggleState() || otherChoices[1]->getToggleState() || otherChoices[2]->getToggleState())
                        return fail("the Off cabinet choice did not become the only selection");
                    otherChoices[1]->onClick();
                    if (otherChoices[0]->getToggleState() || !otherChoices[1]->getToggleState() || otherChoices[2]->getToggleState())
                        return fail("Acoustic Nearfield did not become the only selection");
                    const juce::TemporaryFile response {".wav"};
                    if (!makeSource(response.getFile()) || effect.loadCustomIR(response.getFile()).isNotEmpty() ||
                        otherChoices[0]->getToggleState() || otherChoices[1]->getToggleState() || !otherChoices[2]->getToggleState() ||
                        !screenshot("Amp Studio Other Cabinets.png"))
                        return fail("a loaded IR did not become the only selection");
                    otherChoices[1]->onClick();
                    if (!otherChoices[1]->getToggleState() || otherChoices[2]->getToggleState())
                        return fail("changing away from IR did not clear its selection");
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));

                    for (size_t model = 0; model < studio::ampHardware::models.size(); ++model)
                    {
                        const auto id = "amp-model-" + juce::String(static_cast<int>(model));
                        auto* tile = dynamic_cast<juce::Button*>(find(id.toRawUTF8()));
                        if (!tile || !tile->onClick) return fail("an amp is missing from the model selector");
                        tile->onClick();
                        if (tile->getWidth() != 48 || tile->getHeight() != tile->getWidth())
                            return fail("an amp model tile does not use the standard square");
                        const auto title = headTitle->getText();
                        const auto hasExpectedTitle = effect.isCombo() ? title == tile->getName() :
                            title.startsWith(tile->getName() + " / ");
                        if (!hasExpectedTitle || effect.effectiveModelIndex() != model ||
                            !tile->isVisible() || !tile->getToggleState())
                            return fail("an amp title or model does not match the selector");
                        if (studio::ampHardware::models[model].speakers > 0 && model != 1 && find("meadow-cab-tab-0")->isVisible())
                            return fail("a combo is missing its built-in cabinet");
                        if (!micToolbarAligned()) return fail("mic toolbar moved against the frame when changing amps");
                        const auto file = "Amp " + juce::String(static_cast<int>(model)).paddedLeft('0', 2) + ".png";
                        if (!screenshot(file.toRawUTF8())) return fail("an amp could not be rendered");
                        if (model == Studio::cedarAcoustic || model == Studio::amberCube || model == Studio::redWheat)
                        {
                            for (int i = 0; i < 5; ++i) wheelZoom(1.f);
                            const auto closeUp = file.upToLastOccurrenceOf(".", false, false) + " 150 percent.png";
                            if (!screenshot(closeUp.toRawUTF8())) return fail("a combo could not be rendered at 150%");
                            for (int i = 0; i < 5; ++i) wheelZoom(-1.f);
                        }
                    }
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
                    const auto speakerWithControls = speaker->getBounds();
                    auto* combo = dynamic_cast<juce::Button*>(find("amp-model-9"));
                    if (!combo || !combo->onClick) return fail("the combo model is missing");
                    combo->onClick();
                    const auto* clean = find("meadow-amp-type-0");
                    const auto* stereo = find("meadow-stereo-0");
                    if (!clean || !stereo || !stereo->isVisible() || stereo->getX() != clean->getX() ||
                        headTitle->getBottom() != stereo->getBottom() ||
                        clean->getHeight() != stereo->getHeight())
                        return fail("the stereo controls do not align with the screen edges");
                    if (find("meadow-cab-tab-0")->isVisible() || speaker->getBounds() != speakerWithControls ||
                        speaker->getBounds().getCentreX() != headTitle->getBounds().getCentreX() ||
                        !screenshot("Sound Meadow Amp Studio Combo.png"))
                        return fail("the combo cabinet does not use the centered rig preview");
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
                    auto* micPosition = parameterOf(effect, "mic1-placement");
                    auto* micX = parameterOf(effect, "mic-x");
                    auto* micY = parameterOf(effect, "mic-y");
                    auto* micDistance = parameterOf(effect, "distance");
                    auto* roomX = parameterOf(effect, "mic1-room-across");
                    auto* roomY = parameterOf(effect, "mic1-room-height");
                    auto* roomDepth = parameterOf(effect, "mic1-room-depth");
                    const auto* thumbnail = find("meadow-cab-3");
                    if (!micPosition || !micX || !micY || !micDistance || !roomX || !roomY || !roomDepth || !thumbnail ||
                        !thumbnail->isVisible() || thumbnail->getWidth() != 48 ||
                        thumbnail->getHeight() != thumbnail->getWidth())
                        return fail("cabinet thumbnails or position controls are missing");
                    const juce::Point<float> center(speaker->getWidth() * .5f + 25.f, speaker->getHeight() * .65f);
                    const auto mouse = [&](juce::Point<float> point, juce::Point<float> start, int mods, bool dragged = false) {
                        const auto now = juce::Time::getCurrentTime();
                        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods),
                            0, 0, 0, 0, 0, speaker, speaker, now, start, now, dragged ? 1 : 2, dragged);
                    };
                    const auto drag = [&](juce::Point<float> from, juce::Point<float> to, int mods = 0) {
                        speaker->mouseDown(mouse(from, from, mods));
                        speaker->mouseDrag(mouse(to, from, mods, true));
                        speaker->mouseUp(mouse(to, from, mods, true));
                    };
                    const auto changeMic = [&](const char* id, float value) {
                        auto* parameter = parameterOf(effect, id);
                        if (!parameter) return false;
                        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
                        return true;
                    };
                    const juce::Point<float> orbitHandle(14.f, 55.f);
                    drag(orbitHandle, orbitHandle.translated(-73.333f, 0.f));
                    for (const bool secondInFront : {true, false})
                    {
                        const auto nearMic = secondInFront ? "mic2" : "mic1-enabled";
                        const auto farMic = secondInFront ? "mic1-enabled" : "mic2";
                        if (!changeMic("mic-stereo-pair", 0) || !changeMic("mic-x", 18.25f) || !changeMic("mic-y", 0) ||
                            !changeMic("mic2-x", 0) || !changeMic("mic2-y", 0) || !changeMic("mic1-placement", 1) ||
                            !changeMic("mic2-placement", 1) || !changeMic("distance", secondInFront ? 8.f : 21.f) ||
                            !changeMic("mic2Distance", secondInFront ? 21.f : 8.f) ||
                            !changeMic("micProfile", secondInFront ? 3.f : 2.f) ||
                            !changeMic("mic2Profile", secondInFront ? 2.f : 3.f) ||
                            !changeMic(nearMic, 1) || !changeMic(farMic, 0))
                            return fail("could not arrange the two overlapping microphones");
                        const auto snapshot = [&] { return speaker->createComponentSnapshot(speaker->getLocalBounds()); };
                        const auto foreground = snapshot();
                        changeMic(farMic, 1);
                        changeMic(nearMic, 0);
                        const auto backgroundMic = snapshot();
                        changeMic(nearMic, 1);
                        if (!speaker->keyPressed(juce::KeyPress(secondInFront ? '1' : '2')))
                            return fail("could not select the farther microphone");
                        const auto together = snapshot();
                        int overlap = 0, frontVisible = 0;
                        const auto centerX = speaker->getWidth() / 2;
                        for (int y = 202; y < 230; ++y)
                            for (int x = centerX - 7; x < centerX + 7; ++x)
                            {
                                const auto front = foreground.getPixelAt(x, y);
                                const auto back = backgroundMic.getPixelAt(x, y);
                                if (front.getRed() <= front.getBlue() + 15 || front.getGreen() <= front.getBlue() + 7 ||
                                    back.getBlue() <= back.getRed() + 6 || back.getBlue() < 50) continue;
                                ++overlap;
                                const auto drawn = together.getPixelAt(x, y);
                                if (drawn.getRed() > drawn.getBlue() + 12 && drawn.getGreen() > drawn.getBlue() + 5)
                                    ++frontVisible;
                            }
                        if (!screenshot(secondInFront ? "Amp Studio Mic 2 in Front.png" : "Amp Studio Mic 1 in Front.png"))
                            return fail("the overlapping microphones could not be rendered");
                        if (overlap < 15 || frontVisible * 4 < overlap * 3)
                        {
                            std::fprintf(stderr, "Mic %d in front: %d foreground pixels out of %d overlap pixels\n",
                                         secondInFront ? 2 : 1, frontVisible, overlap);
                            return fail("the selected microphone occluded the one closer to the camera");
                        }
                    }
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
                    drag(orbitHandle, orbitHandle.translated(73.333f, 0.f));
                    if (!speaker->keyPressed(juce::KeyPress('1'))) return fail("could not select mic 1 again");
                    micPosition->setValueNotifyingHost(.5f);
                    const auto oldX = micX->getValue(), oldY = micY->getValue(), oldDistance = micDistance->getValue();
                    speaker->mouseDoubleClick(mouse(center, center, 0));
                    if (micX->getValue() <= oldX || !speaker->keyPressed(juce::KeyPress('1')))
                        return fail("double-click did not aim the overhead mic toward the middle");
                    const auto centerAim = micX->getValue();
                    drag(center, center.translated(12.f, 20.f));
                    if (micX->getValue() <= centerAim || micY->getValue() <= oldY || micDistance->getValue() != oldDistance)
                        return fail("dragging overhead aim did not move across the grille independently of distance");
                    if (!speaker->keyPressed(juce::KeyPress(juce::KeyPress::upKey)) || micDistance->getValue() >= oldDistance)
                        return fail("overhead distance did not move closer");
                    const auto x = micX->getValue(), y = micY->getValue(), distance = micDistance->getValue();
                    micPosition->setValueNotifyingHost(0.f);
                    if (micX->getValue() != x || micY->getValue() != y || micDistance->getValue() != distance)
                        return fail("Front and Overhead do not share aim and distance");
                    if (!speaker->keyPressed(juce::KeyPress(juce::KeyPress::upKey)) || micDistance->getValue() >= distance ||
                        !speaker->keyPressed(juce::KeyPress(juce::KeyPress::downKey)) || micDistance->getValue() != distance)
                        return fail("Front and Overhead do not move in the same direction");
                    const auto oldRoomX = roomX->getValue(), oldRoomY = roomY->getValue(), oldRoomDepth = roomDepth->getValue();
                    micPosition->setValueNotifyingHost(1.f);
                    if (!speaker->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) ||
                        !speaker->keyPressed(juce::KeyPress(juce::KeyPress::upKey)) ||
                        !speaker->keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::ctrlModifier, 0)) ||
                        roomX->getValue() >= oldRoomX || roomY->getValue() <= oldRoomY || roomDepth->getValue() <= oldRoomDepth ||
                        micX->getValue() != x || micY->getValue() != y || micDistance->getValue() != distance)
                        return fail("room position did not move independently");
                    if (!screenshot("Sound Meadow Amp Studio Room Mic.png")) return fail("the room mic could not be rendered");
                    const auto room = std::array {roomX->getValue(), roomY->getValue(), roomDepth->getValue()};
                    const juce::Point<float> background(14.f, 55.f);
                    for (const auto side : {-1.f, 1.f})
                    {
                        roomX->setValueNotifyingHost(side < 0 ? 0.f : 1.f);
                        roomY->setValueNotifyingHost(1.f);
                        roomDepth->setValueNotifyingHost(1.f);
                        drag(background, background.translated(side * 400.f, 0.f));
                        if (!screenshot(side < 0 ? "Sound Meadow Room Mic Left.png" : "Sound Meadow Room Mic Right.png"))
                            return fail("the room mic could not be rendered at the edge");
                    }
                    drag(background, background.translated(-95.556f, 0.f));
                    roomX->setValueNotifyingHost(room[0]);
                    roomY->setValueNotifyingHost(room[1]);
                    roomDepth->setValueNotifyingHost(room[2]);
                    micPosition->setValueNotifyingHost(.5f);
                    const auto moved = effect.captureRig();
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
                    effect.setStateInformation(moved.getData(), static_cast<int>(moved.getSize()));
                    if (effect.captureRig() != moved || roomDepth->getValue() <= oldRoomDepth)
                        return fail("microphone positions did not restore");
                    if (!screenshot("Sound Meadow Amp Studio Overhead Mic.png")) return fail("the overhead mic could not be rendered");
                    drag(background, background.translated(-400.f, 0.f));
                    if (!screenshot("Sound Meadow Amp Studio Cabinet Left.png")) return fail("the cabinet could not be rendered from the left");
                    drag(background, background.translated(400.f, 0.f));
                    if (!screenshot("Sound Meadow Amp Studio Cabinet Right.png")) return fail("the cabinet could not be rendered from the right");
                    const auto previewPixels = [&] {
                        const auto image = speaker->createComponentSnapshot(speaker->getLocalBounds());
                        std::vector<juce::uint32> pixels;
                        for (int y = 0; y < image.getHeight(); y += 4)
                            for (int x = 0; x < image.getWidth(); x += 4)
                                pixels.push_back(image.getPixelAt(x, y).getARGB());
                        return pixels;
                    };
                    const auto normal = previewPixels();
                    wheelZoom(1.f);
                    const auto nearer = previewPixels();
                    wheelZoom(-1.f);
                    if (nearer == normal || previewPixels() != normal)
                        return fail("mouse-wheel zoom did not change and restore the preview");
                    for (int i = 0; i < 5; ++i) wheelZoom(1.f);
                    const auto fitted = previewPixels();
                    for (int i = 0; i < 3; ++i) wheelZoom(1.f);
                    const auto upper = previewPixels();
                    wheelZoom(1.f);
                    if (upper == fitted || previewPixels() != upper ||
                        !screenshot("Sound Meadow Amp Studio Cabinet Zoom.png"))
                        return fail("the upper cabinet zoom limit did not work");
                    for (int i = 0; i < 13; ++i) wheelZoom(-1.f);
                    const auto lower = previewPixels();
                    wheelZoom(-1.f);
                    if (lower == normal || previewPixels() != lower)
                        return fail("the lower cabinet zoom limit did not work");
                    for (int i = 0; i < 5; ++i) wheelZoom(1.f);
                    if (previewPixels() != normal) return fail("the preview did not return to its starting zoom");
                    effect.setStateInformation(initial.getData(), static_cast<int>(initial.getSize()));
                }
                if (!chooseMicTwo("Off", 4, 1, false) || micTwo->choice != 0)
                    return fail("the Off menu item did not disable mic 2");
                effect.setStateInformation(original.getData(), static_cast<int>(original.getSize()));
                const auto before = effect.captureRig();
                bankB->onClick();
                const auto width = editor->getWidth();
                const auto cabinetBounds = editor->getLocalArea(speaker, speaker->getLocalBounds());
                open->onClick();
                auto* browser = find("meadow-amp-preset-browser");
                auto* source = find("meadow-amp-preset-source");
                auto* type = find("meadow-amp-preset-style");
                auto* search = find("meadow-amp-preset-search");
                auto* list = dynamic_cast<juce::ListBox*>(find("meadow-amp-preset-results"));
                constexpr auto padding = studio::SettingsPanel::padding;
                const auto headerButton = editor->getLocalArea(open, open->getLocalBounds());
                if (!browser || !browser->isVisible() || browser->getX() != width ||
                    headerButton.getHeight() != 36 || headerButton.getWidth() != 36 ||
                    headerButton.getY() != (Layout::headerHeight - headerButton.getHeight()) / 2 ||
                    browser->getY() - headerButton.getBottom() != headerButton.getY() ||
                    headerButton.getRight() != width - padding ||
                    editor->getWidth() - browser->getRight() != padding ||
                    !source || !type || !search || !list || source->getWidth() != type->getWidth() ||
                    source->getY() != type->getY() || search->getBottom() >= source->getY() ||
                    cabinetBounds != editor->getLocalArea(speaker, speaker->getLocalBounds()) || !micToolbarAligned() ||
                    editor->getWidth() != width + studio::PluginPresetPanel::width ||
                    list->getListBoxModel()->getNumRows() < static_cast<int>(studio::ampStudioPresets.size()))
                    return fail("preset drawer layout or factory list is incomplete");
                list->selectRow(0);
                const auto selected = effect.captureRig();
                if (selected == before || !bankB->getToggleState())
                    return fail("selecting a preset did not update the active rig");
                bankA->onClick();
                if (effect.captureRig() != before) return fail("preview changed the inactive rig");
                bankB->onClick();
                if (effect.captureRig() != selected) return fail("the edited B rig did not survive a bank switch");
                if (use && !screenshot("Sound Meadow Amp Studio Presets.png")) return fail("could not render the preset drawer");
                open->onClick();
                if (browser->isVisible() || editor->getWidth() != width || effect.captureRig() != selected)
                    return fail("closing the drawer changed the selected rig or window size");
                accept->onClick();
                editor.reset();
                return effect.captureRig() == (use ? selected : before) || fail(use ? "Use changed the selected rig" : "Cancel did not restore the original rig");
            };
            if (!checkEditor(false)) return 1574;
            if (!checkEditor(true)) return 1575;
        }
        else
            for (int pass = 0; pass < 2; ++pass)
                if (!insert.live->createEditor()) return 1570;
        const auto& parameters = insert.live->instance->getParameters();
        const auto setParameter = [&](const char* name, float value) {
            for (auto* parameter : parameters)
                if (parameter->getName(80) == name)
                {
                    parameter->setValueNotifyingHost(value);
                    return true;
                }
            return false;
        };
        const auto render = [](PluginRuntime& runtime) {
            std::array<float, 512> left, right;
            for (int block = 0; block < 24; ++block)
            {
                for (size_t i = 0; i < left.size(); ++i)
                    left[i] = 0.15f * std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / 64);
                right = left;
                runtime.process(left.data(), right.data(), 512, block * 512, 48000, {120, {}, {}});
            }
            return left;
        };
        const auto single = render(*insert.live);
        if (meadowAmp)
        {
            if (!setParameter("Mic 1 level", 0)) return 1571;
            const auto muted = render(*insert.live);
            if (std::any_of(muted.begin(), muted.end(), [](float value) { return std::abs(value) > 0.0001f; }) ||
                !setParameter("Second microphone", 1) || !setParameter("Mic 2 level", 1))
                return 1572;
            const auto second = render(*insert.live);
            if (std::none_of(second.begin(), second.end(), [](float value) { return std::abs(value) > 0.002f; }) ||
                !setParameter("Mic 2 placement", 0.5f))
                return 1572;
            const auto overhead = render(*insert.live);
            if (!setParameter("Mic 2 placement", 1.f)) return 1572;
            const auto corner = render(*insert.live);
            const auto audible = [](const auto& samples) {
                return std::any_of(samples.begin(), samples.end(), [](float value) { return std::abs(value) > 0.002f; });
            };
            if (!audible(overhead) || !audible(corner) || overhead == second || corner == overhead ||
                !setParameter("Mic 2 placement", 0.f) || !setParameter("Mic 1 level", 1.f))
                return 1572;
        }
        if (!setParameter("Second microphone", 1) || !setParameter("Room", 0.75f) ||
            !setParameter("Room mix", 0.65f)) return 1571;
        const auto room = render(*insert.live);
        if (!std::all_of(room.begin(), room.end(), [](float sample) { return std::isfinite(sample); }) ||
            std::inner_product(room.begin(), room.end(), single.begin(), 0.0f, std::plus<>{},
                [](float a, float b) { return std::abs(a - b); }) < 0.05f) return 1572;
        insert.savedState = std::make_shared<const juce::MemoryBlock>(insert.live->captureState());
        const auto restored = PluginRuntime::load(insert, 48000, false, error);
        if (!restored || restored->captureState() != *insert.savedState || !restored->createEditor()) return 1573;
        return 0;
    }
    if (description.name == "uDAW Echo Chamber" && description.manufacturerName == "uDAW")
    {
        for (int pass = 0; pass < 2; ++pass)
            if (!insert.live->createEditor()) return 1596;
        if (!insert.live->toggleEchoChamberFreeze() || !insert.live->toggleEchoChamberFreeze()) return 1596;
        const auto& parameters = insert.live->instance->getParameters();
        const auto direct = std::find_if(parameters.begin(), parameters.end(), [](const auto* parameter) {
            return parameter->getName(80) == "Direct signal";
        });
        if (direct == parameters.end()) return 1596;
        (*direct)->setValueNotifyingHost(0.0f);
        std::array<float, 512> left, right;
        float reflection = 0;
        for (int offset = 0; offset < 16384; offset += 512)
        {
            left.fill(0);
            right.fill(0);
            if (offset == 0) left.front() = right.front() = 1;
            insert.live->process(left.data(), right.data(), 512, offset, 48000, {120, {}, {}});
            if (offset > 0)
                for (const auto sample : left) reflection = std::max(reflection, std::abs(sample));
        }
        if (reflection < 0.01f) return 1597;
        insert.savedState = std::make_shared<const juce::MemoryBlock>(insert.live->captureState());
        const auto restored = PluginRuntime::load(insert, 48000, false, error);
        if (!restored || restored->captureState() != *insert.savedState) return 1598;
        left.fill(0);
        right.fill(0);
        left.front() = right.front() = 1;
        restored->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
        return left.front() == 0 && right.front() == 0 ? 0 : 1598;
    }
    const auto spatial = description.manufacturerName == "uDAW" &&
        (description.name == "uDAW Spring Tank" || description.name == "uDAW Reflection Sequencer" ||
         description.name == "uDAW Resonance Room" || description.name == "uDAW Acoustic Spaces");
    if (insert.live->isTempoDelay() && !insert.live->legacyDelayTail)
    {
        const auto parameters = insert.live->automatableParameters();
        const auto set = [&](const juce::String& name, float normalized) {
            const auto found = std::find_if(parameters.begin(), parameters.end(), [&](const auto& control) { return control.name == name; });
            if (found == parameters.end()) return false;
            const auto parameter = std::find_if(insert.live->parameters.begin(), insert.live->parameters.end(),
                [&](const auto& control) { return control.id == found->id; });
            parameter->control->setValueNotifyingHost(normalized);
            return true;
        };
        if (!set("Delay sync", 1.0f / 7) || !set("Feedback", 70.0f / 90) || !set("Mix", 1)) return 1642;
        auto source = std::make_shared<AudioSource>();
        source->rate = 48000;
        source->name = "Tempo delay impulse";
        source->samples.setSize(1, 480);
        source->samples.clear();
        source->samples.setSample(0, 0, 0.8f);
        auto session = std::make_unique<Session>();
        int placed = -1;
        if (session->addTrack() != 0 || session->pasteClip({source, 0, 0, source->duration()}, 0, 0, placed).isNotEmpty()) return 1642;
        session->setTempo(60);
        auto track = session->arrangement().tracks.front();
        track.plugins.push_back(insert);
        const Files files;
        if (!session->setTrackSettings(0, track) || session->exportWav(files.wet.getFile()).isNotEmpty()) return 1642;
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> rendered(wav.createReaderFor(files.wet.getFile().createInputStream().release(), true));
        juce::AudioBuffer<float> echo(2, 2048);
        if (!rendered || rendered->lengthInSamples <= 20 * 48000 ||
            !rendered->read(&echo, 0, 2048, 12 * 48000 - 512, true, true) || echo.getMagnitude(0, 0, 2048) < 0.0001f) return 1642;
        const auto mix = std::find_if(parameters.begin(), parameters.end(), [](const auto& control) { return control.name == "Mix"; });
        if (mix == parameters.end() || !set("Mix", 0) || !set("Feedback", 30.0f / 90)) return 1652;
        track.plugins.front().automation.push_back({mix->id, {{0, 1}}});
        if (!session->setTrackSettings(0, track) || session->exportWav(files.dry.getFile()).isNotEmpty()) return 1652;
        const std::unique_ptr<juce::AudioFormatReader> automated(wav.createReaderFor(files.dry.getFile().createInputStream().release(), true));
        if (!automated || automated->lengthInSamples < 48000 || automated->lengthInSamples > 14 * 48000 ||
            !automated->read(&echo, 0, 2048, 48000 - 512, true, true) || echo.getMagnitude(0, 0, 2048) < 0.1f) return 1652;
        return 0;
    }
    if (spatial)
    {
        for (int pass = 0; pass < 2; ++pass)
            if (!insert.live->createEditor()) return 1616;
        const auto initial = insert.live->captureState();
        const auto& parameters = insert.live->instance->getParameters();
        const auto mix = std::find_if(parameters.begin(), parameters.end(), [](const auto* parameter) {
            const auto name = parameter->getName(80);
            return name == "Mix" || name == "Reflection mix";
        });
        if (mix == parameters.end()) return 1616;
        (*mix)->setValueNotifyingHost(1.0f);
        std::array<float, 512> left, right;
        float tail = 0;
        for (int start = 0; start < 32768; start += 512)
        {
            for (int i = 0; i < 512; ++i)
                left[static_cast<size_t>(i)] = start < 4096
                    ? static_cast<float>(0.5 * std::sin(juce::MathConstants<double>::twoPi * 130.8128 * (start + i) / 48000)) : 0.0f;
            right = left;
            insert.live->process(left.data(), right.data(), 512, start, 48000, {120, {}, {}});
            for (const auto sample : left)
            {
                if (!std::isfinite(sample)) return 1617;
                if (start >= 4096) tail = std::max(tail, std::abs(sample));
            }
        }
        const auto changed = insert.live->captureState();
        if (tail < 0.003f || changed == initial) return 1617;
        if (description.name == "uDAW Reflection Sequencer" &&
            description.version.compareNatural(PluginRuntime::reflectionTempoTailVersion) < 0)
        {
            if (!insert.live->allowsExtendedTail() || insert.live->tailSeconds(120) != 36 ||
                insert.live->tailSeconds(30) != 36) return 1617;
        }
        if (description.name == "uDAW Reflection Sequencer" &&
            description.version.compareNatural(PluginRuntime::reflectionTempoTailVersion) >= 0)
        {
            const auto set = [&](const juce::String& name, float normalized) {
                const auto found = std::find_if(parameters.begin(), parameters.end(), [&](const auto* parameter) {
                    return parameter->getName(80) == name;
                });
                if (found == parameters.end()) return false;
                (*found)->setValueNotifyingHost(normalized);
                return true;
            };
            if (!set("Time division", 0.0f) || !set("Reflection 1 step", 1.0f) || !set("Feedback", 1.0f))
                return 1617;
            left.fill(0);
            right.fill(0);
            insert.live->process(left.data(), right.data(), 512, 32768, 48000, {30, {}, {}});
            Arrangement project;
            project.bpm = 30;
            project.tracks.resize(1);
            project.tracks.front().plugins.push_back(insert);
            auto source = std::make_shared<AudioSource>();
            source->rate = 48000;
            source->name = "Reflection tail impulse";
            source->samples.setSize(1, 480);
            source->samples.clear();
            source->samples.setSample(0, 479, 0.8f);
            project.clips.push_back({source, 0, 0, source->duration()});
            if (!insert.live->allowsExtendedTail() || insert.live->tailSeconds(120) >= insert.live->tailSeconds(30) ||
                Mixer::endFrame(project, 48000) <= (32 * 48000 + 480)) return 1617;
            auto song = std::make_unique<Session>();
            int placed = -1;
            if (song->addTrack() != 0 || song->pasteClip(project.clips.front(), 0, 0, placed).isNotEmpty())
                return 1617;
            song->setTempo(30);
            auto track = song->arrangement().tracks.front();
            track.plugins.push_back(insert);
            const Files files;
            if (!song->setTrackSettings(0, track) || song->exportWav(files.wet.getFile()).isNotEmpty()) return 1617;
            juce::WavAudioFormat wav;
            const std::unique_ptr<juce::AudioFormatReader> rendered(wav.createReaderFor(
                files.wet.getFile().createInputStream().release(), true));
            juce::AudioBuffer<float> repeat(2, 2400);
            if (!rendered || !rendered->read(&repeat, 0, 2400, 32 * 48000, true, true) ||
                repeat.getMagnitude(0, 0, 2400) < 0.0001f) return 1617;

            if (!set("Feedback", 0.0f)) return 1617;
            left.fill(0);
            right.fill(0);
            insert.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
            project.bpm = 120;
            if (Mixer::endFrame(project, 48000) != 480 + 4 * 48000 + 2400) return 1617;
            project.tempoChanges = {{2, 30, {4, 4}}};
            if (Mixer::endFrame(project, 48000) != 480 + 16 * 48000 + 2400) return 1617;
            song->setTempo(120);
            if (!song->setTempoChange(2, project.tempoChanges.front()) ||
                song->exportWav(files.dry.getFile()).isNotEmpty()) return 1617;
            const std::unique_ptr<juce::AudioFormatReader> tempoRender(wav.createReaderFor(
                files.dry.getFile().createInputStream().release(), true));
            if (!tempoRender || !tempoRender->read(&repeat, 0, 2400, 16 * 48000, true, true) ||
                repeat.getMagnitude(0, 0, 2400) < 0.0001f) return 1617;

            (*mix)->setValueNotifyingHost(0.0f);
            left.fill(0);
            right.fill(0);
            insert.live->process(left.data(), right.data(), 512, 32768, 48000, {120, {}, {}});
            if (Mixer::endFrame(project, 48000) != 480) return 1617;
        }
        insert.savedState = std::make_shared<const juce::MemoryBlock>(changed);
        const auto restored = PluginRuntime::load(insert, 48000, false, error);
        return restored && restored->captureState() == changed ? 0 : 1618;
    }
    const auto packagedStock = description.manufacturerName == "uDAW" && description.name.startsWith("uDAW ");
    if (packagedStock)
    {
        for (int pass = 0; pass < 2; ++pass)
            if (!insert.live->createEditor()) return 1623;
        auto& processor = *insert.live->instance;
        const auto initial = insert.live->captureState();
        const auto& parameters = processor.getParameters();
        const auto adjustable = std::find_if(parameters.begin(), parameters.end(), [](const auto* parameter) {
            return parameter->isAutomatable() && !parameter->isDiscrete();
        });
        if (adjustable == parameters.end()) return 1624;
        (*adjustable)->setValueNotifyingHost((*adjustable)->getValue() < 0.5f ? 0.62f : 0.31f);
        constexpr auto rate = 48000;
        constexpr auto frames = 512;
        const auto render = [&](int inputs, int outputs) {
            juce::AudioBuffer<float> audio(outputs, frames);
            juce::MidiBuffer midi;
            std::array<float, 2> peaks {};
            for (int offset = 0; offset < 32768; offset += frames)
            {
                for (int side = 0; side < outputs; ++side)
                    for (int i = 0; i < frames; ++i)
                        audio.setSample(side, i, side >= inputs ? 0.0f :
                            static_cast<float>(0.19 * std::sin(juce::MathConstants<double>::twoPi * 220 * (i + offset) / rate)));
                processor.processBlock(audio, midi);
                for (int side = 0; side < outputs; ++side)
                    for (int i = 0; i < frames; ++i)
                    {
                        const auto sample = audio.getSample(side, i);
                        if (!std::isfinite(sample)) return false;
                        auto& peak = peaks[static_cast<size_t>(side)];
                        peak = std::max(peak, std::abs(sample));
                    }
            }
            return std::all_of(peaks.begin(), peaks.begin() + outputs, [](float peak) { return peak > 0.001f && peak < 4.0f; });
        };
        if (!render(2, 2)) return 1624;
        const auto changed = insert.live->captureState();
        if (changed == initial) return 1624;
        insert.savedState = std::make_shared<const juce::MemoryBlock>(changed);
        const auto restored = PluginRuntime::load(insert, rate, false, error);
        if (!restored || restored->captureState() != changed) return 1625;
        for (const auto outputs : {1, 2})
        {
            processor.releaseResources();
            auto layout = processor.getBusesLayout();
            layout.inputBuses.set(0, juce::AudioChannelSet::mono());
            layout.outputBuses.set(0, outputs == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            if (!processor.checkBusesLayoutSupported(layout)) continue;
            if (!processor.setBusesLayout(layout))
            {
                std::fprintf(stderr, "%s rejected its reported mono input, %d-output layout.\n", description.name.toRawUTF8(), outputs);
                return 1626;
            }
            processor.prepareToPlay(rate, frames);
            if (!render(1, outputs))
            {
                std::fprintf(stderr, "%s failed to render with mono input and %d outputs.\n", description.name.toRawUTF8(), outputs);
                return 1626;
            }
        }
        return 0;
    }
    bool setGain = false;
    for (auto* parameter : insert.live->instance->getParameters())
    {
        const auto name = parameter->getName(90);
        if (name.containsIgnoreCase("gain") && !name.containsIgnoreCase("range"))
        {
            parameter->setValueNotifyingHost(0.25f);
            setGain = true;
            break;
        }
    }
    if (!setGain)
        return 83;
    PluginSlot exchange;
    exchange.name = description.name;
    exchange.vst3Vendor = description.manufacturerName;
    auto snapshot = insert.live->captureProjectState(true);
    if (snapshot.state.isEmpty() || snapshot.changes != insert.live->changes()) return 228;
    exchange.vst3Preset = std::make_shared<juce::MemoryBlock>(std::move(snapshot.preset));
    exchange.vst3ClassId = PluginRuntime::presetClassId(*exchange.vst3Preset);
    auto imported = PluginRuntime::load(exchange, 48000, false, error);
    if (!imported)
        return 228;
    const auto restoredGain = std::any_of(imported->instance->getParameters().begin(), imported->instance->getParameters().end(),
        [](auto* parameter) {
            const auto name = parameter->getName(90);
            return name.containsIgnoreCase("gain") && !name.containsIgnoreCase("range") &&
                std::abs(parameter->getValue() - 0.25f) < 0.0001f;
        });
    if (!restoredGain) return 229;
    // Match the installed regression fixture by its scanned VST3 identifier.
    if (static_cast<uint32_t>(description.uniqueId) == 0xbb820324u)
    {
        const Files files;
        const juce::TemporaryFile exchangeFile(".dawproject");
        Session session;
        if (!makeSource(files.original.getFile()) || session.importAudio(files.original.getFile(), 0).isNotEmpty()) return 1650;
        auto track = session.arrangement().tracks.front();
        track.plugins.push_back(insert);
        if (!session.setTrackSettings(0, track)) return 1650;
        const auto exported = dawProject::prepareExport(session, "External effect parameter round trip");
        juce::StringArray warnings;
        PreparedProject roundTrip;
        if (dawProject::write(exported, exchangeFile.getFile(), warnings).isNotEmpty() ||
            Session::prepareDawProject(exchangeFile.getFile(), roundTrip).isNotEmpty() ||
            roundTrip.arrangement.tracks.empty() || roundTrip.arrangement.tracks.front().plugins.size() != 1) return 1651;
        const auto exchanged = PluginRuntime::load(roundTrip.arrangement.tracks.front().plugins.front(), 48000, false, error);
        const auto cloned = PluginRuntime::cloneForOffline(insert, 48000, error);
        const auto unedited = PluginRuntime::load(insert, 48000, false, error);
        if (!exchanged || !cloned || !unedited) return 1652;

        const auto render = [](PluginRuntime& runtime) {
            std::array<float, 4096> output;
            std::array<float, PluginRuntime::blockSize> right;
            for (size_t i = 0; i < output.size(); ++i)
                output[i] = 0.3f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * static_cast<float>(i) / 48000.0f);
            for (size_t offset = 0; offset < output.size(); offset += right.size())
            {
                std::copy_n(output.data() + offset, right.size(), right.data());
                runtime.process(output.data() + offset, right.data(), static_cast<int>(right.size()), offset, 48000, {120, {}, {}});
            }
            return output;
        };
        const auto difference = [](const auto& left, const auto& right) {
            float peak = 0;
            for (size_t i = 0; i < left.size(); ++i) peak = std::max(peak, std::abs(left[i] - right[i]));
            return peak;
        };
        const auto edited = render(*insert.live);
        if (difference(edited, render(*unedited)) < 0.001f || difference(edited, render(*imported)) > 0.00001f ||
            difference(edited, render(*exchanged)) > 0.00001f || difference(edited, render(*cloned)) > 0.00001f) return 1653;
        return 0;
    }
    imported.reset();
    const Files files;
    Session test, reopened;
    if (!makeSource(files.original.getFile()) || test.importAudio(files.original.getFile(), 0).isNotEmpty())
        return 84;
    auto track = test.arrangement().tracks.front();
    track.plugins.push_back(insert);
    if (!test.setTrackSettings(0, track) || test.exportWav(files.wet.getFile()).isNotEmpty())
        return 85;
    const auto wet = level(files.wet.getFile());
    if (wet <= 0.00001f || std::abs(wet - 0.3f) < 0.01f)
        return 86;
    {
        const auto project = test.arrangement();
        const auto selection = project.clips.front().section(0.015625, 0.078125);
        const juce::TemporaryFile preset(".udawfx");
        std::vector<PluginSlot> chain;
        if (saveFxChainPreset(preset.getFile(), track).isNotEmpty() || loadFxChainPreset(preset.getFile(), chain).isNotEmpty())
            return 427;
        std::shared_ptr<AudioSource> processed;
        const std::atomic<bool> cancelled {false};
        if (SelectionEffects::prepareChain(chain, 48000).isNotEmpty() ||
            SelectionEffects::render(selection, std::move(chain), project.timing(), 48000, 1 << 20, cancelled, processed).isNotEmpty() ||
            !processed || processed->samples.getNumSamples() != 3000 ||
            std::abs(processed->samples.getMagnitude(0, 1000, 32) - wet) > 0.001f)
            return 428;
    }

    juce::AudioBuffer<float> playback(2, 4800);
    test.togglePlayback();
    test.audioDeviceIOCallbackWithContext(nullptr, 0, playback.getArrayOfWritePointers(), 2, 4800, {});
    if (std::abs(playback.getMagnitude(0, 3000, 32) - wet) > 0.001f)
        return 87;

    if (test.saveProject(files.project).isNotEmpty() ||
        reopened.openProject(files.project, nullptr, {}, true).isNotEmpty())
        return 88;
    const auto restored = reopened.arrangement().tracks.front();
    if (restored.plugins.size() != 1 || restored.plugins.front().live ||
        !restored.plugins.front().savedState || restored.plugins.front().savedState->isEmpty())
        return 89;
    if (reopened.openProject(files.project).isNotEmpty() ||
        !reopened.arrangement().tracks.front().plugins.front().live ||
        reopened.exportWav(files.reopenedMix.getFile()).isNotEmpty() ||
        std::abs(level(files.reopenedMix.getFile()) - wet) > 0.001f)
        return 90;

    auto second = insert;
    second.savedState = std::make_shared<juce::MemoryBlock>(insert.live->captureState());
    second.live = PluginRuntime::load(second, 48000, false, error);
    track.plugins.push_back(std::move(second));
    if (!track.plugins.back().live || !test.setTrackSettings(0, track) ||
        test.exportWav(files.reopenedMix.getFile()).isNotEmpty() ||
        std::abs(level(files.reopenedMix.getFile()) - wet * wet / 0.3f) > 0.001f)
        return 97;

    track.mix.effectsEnabled = false;
    if (!test.setTrackSettings(0, track) || test.exportWav(files.dry.getFile()).isNotEmpty() ||
        std::abs(level(files.dry.getFile()) - 0.3f) > 0.001f || !test.undo() ||
        !test.arrangement().tracks.front().mix.effectsEnabled)
        return 99;
    track.mix.effectsEnabled = true;
    track.plugins.pop_back();
    track.plugins.front().bypassed = true;
    return test.setTrackSettings(0, track) && test.exportWav(files.dry.getFile()).isEmpty() &&
           std::abs(level(files.dry.getFile()) - 0.3f) < 0.001f ? 0 : 96;
}
