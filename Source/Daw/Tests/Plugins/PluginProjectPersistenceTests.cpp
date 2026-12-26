#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../DawProject.h"
#include "../../Project/PluginCapture.h"

namespace plugin_tests
{
int PluginCases::testPluginProjectPersistence()
{
    const Files files;
    auto test = std::make_unique<Session>();
    auto restored = std::make_unique<Session>();
    if (!makeSource(files.original.getFile()) || test->importAudio(files.original.getFile(), 0).isNotEmpty())
        return 91;
    auto track = test->arrangement().tracks.front();
    const auto data = std::make_shared<juce::MemoryBlock>("test preset", sizeof("test preset"));
    track.name = "Test guitar";
    track.inputDevice = "Interface A";
    track.inputChannel = 1;
    track.mix.pan = 0.5f;
    track.plugins = {{"Missing effect", "<PLUGIN/>", data, {}, false},
                     {"Bypassed effect", "<PLUGIN/>", {}, {}, true}};
    const juce::TemporaryFile preset(".udawfx");
    std::vector<PluginSlot> restoredChain;
    if (saveFxChainPreset(preset.getFile(), track).isNotEmpty() ||
        loadFxChainPreset(preset.getFile(), restoredChain).isNotEmpty() ||
        restoredChain.size() != 2 || restoredChain[0].live || !restoredChain[0].savedState ||
        *restoredChain[0].savedState != *data || !restoredChain[1].bypassed ||
        restoredChain[0].name != track.plugins[0].name || restoredChain[1].name != track.plugins[1].name)
        return 122;
    if (!test->setTrackSettings(0, track) || test->saveProject(files.project).isNotEmpty() ||
        restored->openProject(files.project).isNotEmpty())
        return 92;
    auto reopened = restored->arrangement().tracks.front();
    if (reopened.name != track.name || reopened.mix != track.mix || reopened.inputDevice != track.inputDevice ||
        reopened.inputChannel != 1 || reopened.plugins.size() != 2 || reopened.plugins[0].live ||
        reopened.plugins[0].name != "Missing effect" || *reopened.plugins[0].savedState != *data ||
        !reopened.plugins[1].bypassed)
        return 93;
    if (!restored->exportWav(files.dry.getFile()).contains("Load or bypass Missing effect"))
        return 94;
    reopened.mix.effectsEnabled = false;
    if (!restored->setTrackSettings(0, reopened) || restored->exportWav(files.dry.getFile()).isNotEmpty() ||
        restored->saveProject(files.project).isNotEmpty() || test->openProject(files.project).isNotEmpty() ||
        test->arrangement().tracks.front().mix.effectsEnabled || test->arrangement().tracks.front().plugins[0].bypassed)
        return 98;
    reopened.mix.effectsEnabled = true;
    reopened.plugins[0].bypassed = true;
    if (!restored->setTrackSettings(0, reopened) || restored->exportWav(files.dry.getFile()).isNotEmpty() ||
        !restored->undo() || restored->arrangement().tracks.front().plugins[0].bypassed)
        return 95;
    auto master = test->arrangement().master;
    master.plugins = {{"Master effect", "<PLUGIN/>", data, {}, false}};
    if (!test->setMasterSettings(master) || test->saveProject(files.project).isNotEmpty() ||
        restored->openProject(files.project).isNotEmpty())
        return 110;
    auto savedMaster = restored->arrangement().master;
    if (savedMaster.plugins.size() != 1 || *savedMaster.plugins.front().savedState != *data ||
        !restored->exportWav(files.dry.getFile()).contains("Load or bypass Master effect on Master"))
        return 111;
    savedMaster.plugins.front().bypassed = true;
    if (!restored->setMasterSettings(savedMaster) || restored->exportWav(files.dry.getFile()).isNotEmpty()) return 112;

    // A legacy inline save can grow into a project with shared external state.
    if (files.project.loadFileAsString().contains("stateAsset")) return 2231;
    auto snapshot = restored->prepareProjectSave(ProjectSaveMode::regular);
    const auto large = std::make_shared<juce::MemoryBlock>(5 * 1024 * 1024, true);
    auto& imported = snapshot.project.master.plugins.front();
    imported.savedState = large;
    imported.vst3ClassId = "00112233445566778899AABBCCDDEEFF";
    imported.vst3Preset = large;
    snapshot.project.tracks.front().plugins.front().savedState = std::make_shared<juce::MemoryBlock>(*large);
    const Files copy;
    if (Session::savePreparedProject(snapshot, copy.project, true, {}, nullptr, ProjectSaveMode::portable, {}).isNotEmpty())
        return 2232;
    const auto assets = copy.project.getSiblingFile("Audio").findChildFiles(juce::File::findFiles, false, "*.udawstate");
    PreparedProject loaded;
    if (assets.size() != 1 || Session::prepareProject(copy.project, loaded).isNotEmpty() ||
        loaded.arrangement.master.plugins.empty() || loaded.arrangement.tracks.empty() ||
        loaded.arrangement.tracks.front().plugins.empty()) return 2233;
    const auto& saved = loaded.arrangement.master.plugins.front().savedState;
    if (!saved || *saved != *large || saved != loaded.arrangement.tracks.front().plugins.front().savedState) return 2234;

    const auto& importedAgain = loaded.arrangement.master.plugins.front();
    if (importedAgain.vst3ClassId != imported.vst3ClassId || importedAgain.vst3Preset) return 2236;
    imported.savedState.reset();
    const auto beforeFailedSave = copy.project.loadFileAsString();
    snapshot.origin = loaded.saveOrigin;
    const auto failure = Session::savePreparedProject(snapshot, copy.project, true, {}, nullptr, ProjectSaveMode::regular, {});
    if (!failure.contains("too large") || copy.project.loadFileAsString() != beforeFailedSave) return 2237;

    auto liveSlot = sidechainFixture(48000.0);
    liveSlot.vst3ClassId = imported.vst3ClassId;
    liveSlot.vst3Vendor = "Fixture vendor";
    savedMaster.plugins = {liveSlot};
    if (!restored->setMasterSettings(savedMaster)) return 2238;
    const auto exported = dawProject::prepareExport(*restored, "Imported device");
    if (exported.project.master.plugins.size() != 1) return 2239;
    const auto& device = exported.project.master.plugins.front();
    if (device.vst3ClassId != liveSlot.vst3ClassId || device.vst3Vendor != liveSlot.vst3Vendor
        || device.vst3Preset) return 2239;

    // The test device is stateless. It may save when there is no previous payload.
    const Files liveFile;
    if (restored->saveProject(liveFile.project).isNotEmpty()) return 2240;
    const auto previousText = liveFile.project.loadFileAsString();
    constexpr char importedPreset[] = "VST3____00112233445566778899AABBCCDDEEFF________";
    savedMaster.plugins.front().vst3Preset =
        std::make_shared<const juce::MemoryBlock>(importedPreset, sizeof(importedPreset));
    if (!restored->setMasterSettings(savedMaster)) return 2241;
    const auto directError = restored->saveProject(liveFile.project);
    if (!directError.contains("Could not capture plug-in state") ||
        liveFile.project.loadFileAsString() != previousText) return 2242;
    try
    {
        (void) restored->prepareProjectSave(ProjectSaveMode::regular);
        return 2243;
    }
    catch (const udaw::project::PluginCaptureError&) {}

    // JUCE may return a wrapper with empty component and controller data.
    udaw::project::CapturedPlugin capture;
    capture.description.pluginFormatName = "VST3";
    juce::XmlElement wrapper("VST3PluginState");
    wrapper.createNewChildElement("IComponent")->addTextElement(juce::MemoryBlock{}.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary(wrapper, capture.data.state);
    imported.savedState = std::make_shared<const juce::MemoryBlock>(capture.data.state);
    const auto wrappedFailure = Session::savePreparedProject(snapshot, copy.project, true, {}, nullptr, ProjectSaveMode::regular, {});
    if (!wrappedFailure.contains("too large") || copy.project.loadFileAsString() != beforeFailedSave) return 2245;
    capture.data.preset = *savedMaster.plugins.front().vst3Preset; // Correct identity, truncated directory.
    try
    {
        udaw::project::validatePluginCapture(savedMaster.plugins.front(), capture);
        return 2244;
    }
    catch (const udaw::project::PluginCaptureError&) {}
    juce::MemoryOutputStream validExchange;
    validExchange.write("VST3", 4);
    validExchange.writeInt(1);
    validExchange.write(imported.vst3ClassId.toRawUTF8(), 32);
    validExchange.writeInt64(49);
    validExchange.writeByte(1);
    validExchange.write("List", 4);
    validExchange.writeInt(1);
    validExchange.write("Comp", 4);
    validExchange.writeInt64(48);
    validExchange.writeInt64(1);
    capture.data.preset = validExchange.getMemoryBlock();
    udaw::project::validatePluginCapture(savedMaster.plugins.front(), capture);
    capture.data.preset.reset();
    capture.hasNativePayload.reset();
    wrapper.createNewChildElement("IEditController")->addTextElement(data->toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary(wrapper, capture.data.state);
    udaw::project::validatePluginCapture(savedMaster.plugins.front(), capture);

    // A project may reference only a digest, never an arbitrary filesystem path.
    const auto text = copy.project.loadFileAsString();
    if (!copy.project.replaceWithText(text.replace(assets[0].getFileNameWithoutExtension(), "../elsewhere")) ||
        Session::prepareProject(copy.project, loaded).isEmpty()) return 2235;
    return 0;
}
}
