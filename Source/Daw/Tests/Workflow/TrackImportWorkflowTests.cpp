#include "WorkflowCases.h"
#include "../../ClipLauncher.h"
#include "../../HostModulation.h"
#include "../../PluginHost.h"
#include "../../ProjectFiles.h"
#include "../../TrackImport.h"
#include <cstdio>

namespace workflow_tests
{
int exerciseSelectedTrackImport(const juce::File& root)
{
    using namespace studio;
    const auto fail = [](const char* check) { std::fprintf(stderr, "Selected track import: %s\n", check); return 3260; };
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder = root.getChildFile("Selected Track Import");
    const auto file = folder.getChildFile("Source").getChildFile(projectFiles::manifest);
    const auto destinationFile = folder.getChildFile("Destination").getChildFile(projectFiles::manifest);
    auto source = std::make_unique<Session>();
    for (int i = 0; i < 5; ++i)
        if (source->addTrack({}, false, i == 2) != i) return fail("could not make source channels");
    constexpr std::array labels{"Vocal", "Double", "Shared bus", "Key input", "Unused"};
    for (int i = 0; i < 5; ++i) source->renameTrack(i, labels[static_cast<size_t>(i)]);

    const auto tone = [](const char* name, float level) {
        auto media = std::make_shared<AudioSource>();
        media->name = name;
        media->rate = rate;
        media->samples.setSize(1, static_cast<int>(rate));
        for (int i = 0; i < media->frameCount(); ++i)
            media->samples.setSample(0, i, level * static_cast<float>(std::sin(i * .044)));
        Session::buildPeaks(*media);
        return media;
    };
    auto shared = tone("Shared phrase", .08f);
    auto keyAudio = tone("Key tone", .25f);
    auto unused = tone("Unused tone", .04f);
    int firstClip = -1, clip = -1;
    if (source->pasteClip({shared, 0, 0, 1}, 0, 0, firstClip).isNotEmpty() ||
        source->pasteClip({shared, 0, 0, 1}, 1, 0, clip).isNotEmpty() ||
        source->pasteClip({keyAudio, 0, 0, 1}, 3, 0, clip).isNotEmpty() ||
        source->pasteClip({unused, 0, 0, 1}, 4, 0, clip).isNotEmpty()) return fail("could not place source assets");
    auto opening = source->arrangement();
    const auto voice = opening.tracks[0].id, doubleTrack = opening.tracks[1].id, bus = opening.tracks[2].id, key = opening.tracks[3].id;
    const auto gainEffect = PluginRuntime::stockEffects()[5];
    PluginSlot slot{gainEffect.name, gainEffect.createXml()->toString()};
    juce::String error;
    slot.live = PluginRuntime::load(slot, rate, false, error);
    if (!slot.live || slot.live->automatableParameters().empty()) return fail("could not create source insert");
    const auto parameter = slot.live->automatableParameters().front().id;
    slot.automation = {{parameter, {{0, .5f}, {1, .55f}}}};
    opening.tracks[0].plugins = {slot};
    opening.tracks[0].dynamicsKey = key;
    opening.tracks[0].mix.dynamics[DynamicsProcessor::compressor].enabled = true;
    opening.tracks[0].mix.compression = .6f;
    opening.tracks[0].mix.sharedReverbSend = .15f;
    opening.tracks[0].inputDevice = "Source-only hardware";
    opening.tracks[0].cueSends[0].level = .25f;
    opening.tracks[0].monitor = true;
    opening.tracks[1].internalInputSource = key;
    opening.tracks[1].stereoInput = true;
    opening.tracks[3].mix.muted = true;
    if (!source->setTrackSettings(0, opening.tracks[0]) || !source->setTrackSettings(3, opening.tracks[3]) ||
        !source->setTrackSettings(1, opening.tracks[1]) ||
        !source->setTrackOutput(voice, bus) || !source->setTrackOutput(doubleTrack, bus) ||
        !source->editAutomation(1, AutomationParameter::balance, 0, -.2f)) return fail("could not route source fixture");
    const auto device = deviceTarget(makePluginLaneKey(opening.tracks[0], 0, parameter));
    HostMacroBank macros;
    macros.controls[0].midi = SurfaceKey{1, 61, false};
    macros.controls[0].assignments = {{device, "Insert gain"}, {mixerTarget(doubleTrack, AutomationParameter::balance), "Double pan"}};
    HostModulationGraph modulation;
    auto& lfo = modulation.sources.emplace_back();
    lfo.name = "Selected modulation";
    lfo.assignments = {{device, "Insert gain", .18f}, {mixerTarget(doubleTrack, AutomationParameter::balance), "Double pan", .06f}};
    VcaBank vcas;
    vcas[0].members = {voice, doubleTrack};
    vcas[0].decibels = -2;
    juce::Uuid scene;
    if (!source->setHostMacros(voice, macros, source->revision()) || !source->setHostModulation(modulation, source->revision()) ||
        !source->setVcaGroups(vcas, source->revision()) || source->addLauncherScene("Imported Scene", source->revision(), scene).isNotEmpty() ||
        source->putLauncherClip(scene, voice, firstClip, source->revision()).isNotEmpty() || source->saveProject(file).isNotEmpty())
        return fail("could not save reference source project");
    PreparedProject originalFile;
    if (Session::prepareProject(file, originalFile).isNotEmpty() || !originalFile.info.audioFiles.contains(unused->id) ||
        !originalFile.info.audioFiles.at(unused->id).deleteFile()) return fail("could not simulate an unrelated missing asset");
    const auto sourceText = file.loadFileAsString();

    TrackImportCatalog catalog;
    if (Session::inspectTrackImport(file, catalog).isNotEmpty() || catalog.project.tracks.size() != 5 ||
        catalog.media[0].isEmpty() || catalog.launcherCells[0] != 1) return fail("preview tried to materialize unrelated media");
    auto destination = std::make_unique<Session>();
    if (destination->addTrack() != 0 || destination->addTrack({}, false, true) != 1) return fail("could not make destination channels");
    auto existing = destination->arrangement();
    const auto existingId = existing.tracks[0].id, existingBus = existing.tracks[1].id;
    if (destination->pasteClip({shared, 0, 0, 1}, 0, 0, clip).isNotEmpty() ||
        !destination->setTrackOutput(existingId, existingBus)) return fail("could not build destination route and asset collision");
    existing = destination->arrangement();
    TrackImportOptions options;
    options.selected = {voice, doubleTrack};
    auto skipped = planTrackImport(catalog.project, existing, options);
    TrackImportResult staged;
    if (skipped.tracks.size() != 2 || skipped.dependencies.size() != 2 || skipped.warnings.size() < 2 ||
        prepareTrackImport(staged, catalog, existing, skipped, rate).isNotEmpty() ||
        !staged.arrangement.tracks[3].hasInternalInput() || staged.arrangement.tracks[3].internalInputSource == key ||
        !staged.arrangement.tracks[2].dynamicsKey.isNull() || !staged.arrangement.tracks[2].outputGroup.isNull())
        return fail("skip did not report and clear external routes");
    options.choices[bus] = {ImportReference::map, existingBus};
    options.choices[key] = {ImportReference::map, existingId};
    auto mapped = planTrackImport(catalog.project, existing, options);
    if (mapped.tracks.size() != 2 || !mapped.mapped.contains(bus) ||
        prepareTrackImport(staged, catalog, existing, mapped, rate).isNotEmpty() ||
        staged.arrangement.tracks[2].outputGroup != existingBus || staged.arrangement.tracks[3].outputGroup != existingBus ||
        staged.arrangement.tracks[3].internalInputSource != existingId || !staged.arrangement.tracks[3].stereoInput ||
        staged.arrangement.tracks[0].outputGroup != existingBus || staged.arrangement.tracks[1].id != existingBus)
        return fail("mapping altered the existing routing or missed the existing bus");
    options.choices.clear();
    options.includeDependencies = true;
    auto included = planTrackImport(catalog.project, existing, options);
    if (included.tracks.size() != 4 || prepareTrackImport(staged, catalog, existing, included, rate).isNotEmpty())
        return fail("could not include the bus and sidechain with the selected sources");
    const auto& preview = staged.arrangement;
    const auto& imported = preview.tracks[2];
    if (preview.tracks.size() != 6 || imported.id == voice || imported.outputGroup != preview.tracks[4].id ||
        preview.tracks[3].internalInputSource != preview.tracks[5].id || !preview.tracks[3].stereoInput ||
        preview.tracks[3].outputGroup != imported.outputGroup || imported.dynamicsKey != preview.tracks[5].id ||
        !imported.inputDevice.isEmpty() || imported.monitor || imported.cueSends != CueSends{} || imported.mix.sharedReverbSend != 0 ||
        imported.plugins[0].id == slot.id || imported.plugins[0].live == slot.live || imported.plugins[0].automation != slot.automation ||
        preview.clips[0].source != shared || preview.clips[1].source->id == shared->id || preview.clips[1].source != preview.clips[2].source ||
        !preview.clipLauncher || preview.clipLauncher->scenes.front().id == scene ||
        preview.clipLauncher->scenes.front().cells.front().track != imported.id ||
        !imported.hostMacros || imported.hostMacros->controls[0].midi ||
        imported.hostMacros->controls[0].assignments[0].target.slot != imported.plugins[0].id ||
        imported.hostMacros->controls[0].assignments[1].target.channel != preview.tracks[3].id ||
        !preview.hostModulation || preview.hostModulation->sources[0].id == lfo.id ||
        preview.hostModulation->sources[0].assignments[0].target.slot != imported.plugins[0].id ||
        !preview.vcaGroups[0].members.contains(imported.id) || preview.vcaGroups[0].decibels != -2)
        return fail("import identities, sharing, automation or portable references were wrong");

    auto missing = options;
    missing.selected.push_back(opening.tracks[4].id);
    TrackImportResult failed;
    if (prepareTrackImport(failed, catalog, existing, planTrackImport(catalog.project, existing, missing), rate).isEmpty() ||
        destination->revision() != existing.revision) return fail("missing selected audio did not block the transaction");
    auto stale = staged;
    destination->renameTrack(0, "Edited during import");
    if (destination->installTrackImport(std::move(stale)).isEmpty() || destination->arrangement().tracks.size() != 2 ||
        !destination->undo()) return fail("stale transaction changed existing tracks");
    auto current = destination->arrangement();
    if (prepareTrackImport(staged, catalog, current, included, rate).isNotEmpty()) return fail("could not restage after a stale edit");
    const auto ids = staged.inserted;
    if (destination->installTrackImport(std::move(staged)).isNotEmpty() || !destination->undo() ||
        destination->arrangement().tracks.size() != 2 || !destination->redo() || destination->arrangement().tracks[2].id != ids[0])
        return fail("atomic install or undo/redo failed");
    if (destination->saveProject(destinationFile, false).isNotEmpty()) return fail("normal save did not collect imported media");
    const auto recovery = destinationFile.getParentDirectory().getChildFile(projectFiles::autosave);
    auto reopened = std::make_unique<Session>();
    ProjectLoadInfo recoveryInfo;
    if (destination->saveProject(recovery, true, {}, nullptr, destinationFile, ProjectSaveMode::recovery).isNotEmpty() ||
        reopened->openProject(recovery, &recoveryInfo).isNotEmpty() || recoveryInfo.recoveryTarget != destinationFile ||
        reopened->arrangement().tracks[2].id != ids[0]) return fail("recovery could not reopen imported media and routes");
    if (reopened->openProject(destinationFile).isNotEmpty() || reopened->arrangement().tracks[2].dynamicsKey != ids[3] ||
        reopened->arrangement().tracks[0].outputGroup != existingBus) return fail("regular reopen lost an existing or imported route");
    Session::PortableArchive archive;
    archive.destination = folder.getChildFile("Portable.zip");
    if (archive.collect(*reopened, destinationFile, {}).isNotEmpty() || archive.write().isNotEmpty()) return fail("portable archive failed");
    const auto extracted = folder.getChildFile("Extracted");
    const auto wav = folder.getChildFile("Audible.wav");
    SampleInstrument rendered;
    juce::ZipFile zip(archive.destination);
    if (zip.uncompressTo(extracted, false).failed() || reopened->openProject(extracted.getChildFile(projectFiles::manifest)).isNotEmpty() ||
        reopened->exportWav(wav).isNotEmpty() || Session::readSampleInstrument(wav, reopened->audioMemoryAvailable(), rendered).isNotEmpty() ||
        rendered.source->samples.getMagnitude(0, 100, 10000) < .04f || file.loadFileAsString() != sourceText)
        return fail("portable archive playback/export or source immutability failed");
    return 0;
}
}
