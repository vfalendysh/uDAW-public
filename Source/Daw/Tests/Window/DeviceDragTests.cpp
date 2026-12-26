#include "../../DeviceDrag.h"
#include "../../Editor/Editor.h"
#include "../../ProjectFiles.h"
#include "../Workflow/WorkflowFixtures.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
namespace
{
bool reportDeviceFailure(const char* step)
{
    std::fprintf(stderr, "Device drop test: %s\n", step);
    return false;
}
}

bool Editor::testDeviceDrag(const juce::File& folder)
{
    if (folder.createDirectory().failed()) return reportDeviceFailure("fixture folder");
    const auto wave = folder.getChildFile("Source.wav");
    juce::WavAudioFormat wav;
    if (!workflow_tests::createFixture(wave, wav) ||
        session.importAudio(wave, 0).isNotEmpty() || session.importAudio(wave, 0).isNotEmpty())
        return reportDeviceFailure("fixture audio");

    auto project = session.arrangement();
    const auto first = project.tracks[0].id, second = project.tracks[1].id;
    const auto makeDrag = [&](int track, int index) {
        const auto snapshot = session.arrangement();
        const auto& owner = snapshot.tracks[static_cast<size_t>(track)];
        const auto& slot = owner.plugins[static_cast<size_t>(index)];
        return DeviceDrag{deviceDragOwner, owner.id, slot.id, snapshot.revision, slot.live ? slot.live->changes() : 0};
    };
    const auto addStock = PluginRuntime::stockEffects()[5];
    const auto hosted = PluginRuntime::installedUdawPlugin("uDAW Cabinet IR Loader");
    if (!hosted || !PluginRuntime::isExternalFormat(*hosted)) return reportDeviceFailure("hosted VST3 fixture");
    const auto commit = [&](const DeviceDrag& source, const DeviceDrop& target) {
        auto plan = planDeviceDrop(session.arrangement(), source, target);
        if (plan.error.isNotEmpty()) return false;
        if (plan.load)
        {
            juce::String error;
            auto loaded = *plan.load;
            loaded.live = PluginRuntime::load(loaded, session.sampleRate(), false, error);
            if (!loaded.live || error.isNotEmpty()) return false;
            plan.edits.insertChains[static_cast<size_t>(plan.chainToLoad)].after[static_cast<size_t>(plan.slotToLoad)] = std::move(loaded);
        }
        return session.applyProjectEdits(plan.edits);
    };
    const auto browser = [&](const juce::PluginDescription& item) {
        return DeviceDrag{deviceDragOwner, juce::Uuid::null(), juce::Uuid::null(), session.revision(), 0, item};
    };
    PluginLibraryView library(juce::Array<juce::PluginDescription>{addStock}, {}, false, false, true);
    library.deviceDrag = [&](const auto& plugin) { return browser(plugin).encode(); };
    auto* results = findSettingsControl<juce::ListBox>(library, tr("Library results"));
    if (!results || !results->getListBoxModel()) return reportDeviceFailure("browser drag source");
    juce::SparseSet<int> selected;
    selected.addRange({0, 1});
    const auto stockDrag = DeviceDrag::decode(results->getListBoxModel()->getDragSourceDescription(selected));
    if (!stockDrag || !stockDrag->plugin || DeviceDrag::decode(juce::var("foreign")) ||
        !commit(*stockDrag, {first}) || commit(*stockDrag, {first}))
        return reportDeviceFailure("typed browser add and stale drag");
    const auto stock = makeDrag(0, 0).slot;
    if (!commit(browser(*hosted), {first, stock, DevicePlacement::before}))
        return reportDeviceFailure("browser insert before");
    const auto external = makeDrag(0, 0).slot;
    if (!commit(browser(addStock), {first, stock, DevicePlacement::after}))
        return reportDeviceFailure("browser insert after");
    const auto last = makeDrag(0, 2).slot;
    if (!commit(makeDrag(0, 0), {first, last, DevicePlacement::swap}))
        return reportDeviceFailure("exact swap");
    project = session.arrangement();
    if (project.tracks[0].plugins[0].id != last || project.tracks[0].plugins[1].id != stock ||
        project.tracks[0].plugins[2].id != external)
        return reportDeviceFailure("swap order and identity");
    if (!commit(makeDrag(0, 0), {first, external, DevicePlacement::after}))
        return reportDeviceFailure("same-rack move");

    project = session.arrangement();
    auto channel = project.tracks[0];
    auto& gain = channel.plugins[0];
    const auto parameter = gain.live->describeParameters(1);
    if (parameter.empty() || !gain.live->setPatchParameter(parameter.front().id, 0.73f))
        return reportDeviceFailure("gain parameter");
    const std::vector<PluginAutomation> curves {{parameter.front().id, {{0, 0.55f}, {1, 0.8f}}}};
    const std::vector<PluginTimelineLane> lanes {{parameter.front().id, "Gain", 0.55f}};
    gain.automation = curves;
    gain.timelineLanes = lanes;
    if (!session.setTrackSettings(0, channel)) return reportDeviceFailure("automation fixture");

    const auto staleGain = makeDrag(0, 0);
    if (!gain.live->setPatchParameter(parameter.front().id, 0.61f) ||
        planDeviceDrop(session.arrangement(), staleGain, {second}, false).error.isEmpty() ||
        !gain.live->setPatchParameter(parameter.front().id, 0.73f))
        return reportDeviceFailure("reject live parameter changes during drag");
    const auto originalGain = makeDrag(0, 0);
    if (!commit(originalGain, {second, juce::Uuid::null(), DevicePlacement::append, true}))
        return reportDeviceFailure("stock copy");
    project = session.arrangement();
    const auto& original = project.tracks[0].plugins[0];
    const auto& copy = project.tracks[1].plugins[0];
    const auto copiedParameters = copy.live ? copy.live->describeParameters(1) : std::vector<PluginRuntime::ParameterDetails>{};
    if (copy.id == original.id || copy.live == original.live || !copy.timelineLanes.empty() || !copy.automation.empty() ||
        copiedParameters.empty() || std::abs(copiedParameters.front().value - 0.73f) > 0.02f)
        return reportDeviceFailure("independent copy and serializable parameter state");
    if (!commit(makeDrag(0, 1), {second, juce::Uuid::null(), DevicePlacement::append, true}))
        return reportDeviceFailure("hosted copy");
    project = session.arrangement();
    if (!project.tracks[1].plugins[1].live || project.tracks[1].plugins[1].live == project.tracks[0].plugins[1].live)
        return reportDeviceFailure("hosted instance independence");
    if (!commit(makeDrag(0, 1), {second}) || !commit(makeDrag(0, 0), {second}))
        return reportDeviceFailure("hosted and stock cross-track moves");
    project = session.arrangement();
    if (project.tracks[1].plugins[2].id != external || project.tracks[1].plugins.back().id != stock ||
        project.tracks[1].plugins.back().automation != curves || project.tracks[1].plugins.back().timelineLanes != lanes)
        return reportDeviceFailure("move carries identities and both automation representations");
    if (!session.undo()) return reportDeviceFailure("undo move");
    project = session.arrangement();
    if (project.tracks[0].plugins.front().id != stock || project.tracks[1].plugins.size() != 3 || !session.redo())
        return reportDeviceFailure("one undo restores both tracks");

    project = session.arrangement();
    channel = project.tracks[0];
    PluginSlot missing{"Unavailable effect", "Unavailable test plug-in"};
    missing.bypassed = true;
    missing.sidechainSource = second;
    channel.plugins.push_back(missing);
    if (!session.setTrackSettings(0, channel))
        return reportDeviceFailure("missing slot fixture");
    if (commit(makeDrag(0, 1), {second}) || !commit(makeDrag(0, 1), {first, last, DevicePlacement::before}))
        return reportDeviceFailure("reject invalid sidechain, reorder missing slot");
    if (commit(browser(PluginRuntime::stockInstruments()[0]), {first}))
        return reportDeviceFailure("invalid instrument route");

    const auto saved = folder.getChildFile("Session").getChildFile(projectFiles::manifest);
    Session reopened;
    if (session.saveProject(saved).isNotEmpty() || reopened.openProject(saved).isNotEmpty())
        return reportDeviceFailure("save and reopen with missing effect");
    const auto reopenedProject = reopened.arrangement();
    if (reopenedProject.tracks[0].plugins.front().id != missing.id ||
        reopenedProject.tracks[1].plugins[2].id != external ||
        reopenedProject.tracks[1].plugins.back().id != stock ||
        reopenedProject.tracks[1].plugins.back().automation != curves)
        return reportDeviceFailure("slot and automation persistence");
    const auto rendered = folder.getChildFile("Rendered.wav");
    if (reopened.exportWav(rendered).isNotEmpty()) return reportDeviceFailure("render reopened session");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(rendered));
    juce::AudioBuffer<float> frames(2, 4096);
    if (!reader || reader->lengthInSamples < frames.getNumSamples() ||
        !reader->read(&frames, 0, frames.getNumSamples(), 0, true, true) ||
        frames.getMagnitude(0, frames.getNumSamples()) <= 0.001f)
        return reportDeviceFailure("audible reopened render");

    const auto preDrag = session.arrangement();
    auto mix = preDrag.tracks[0].mix;
    mix.pan = 0.1f;
    session.setTrackMix(0, mix);
    if (planDeviceDrop(session.arrangement(), DeviceDrag{deviceDragOwner, first, missing.id, preDrag.revision}, {second}).error.isEmpty())
        return reportDeviceFailure("atomic stale chain check");

    #if JUCE_WINDOWS
    midiEdited();
    selectTrack(1);
    effectsRack.setVisible(true);
    resized();
    updateControls();
    effectsRack.setSize(428, EffectsRack::height);
    const auto insets = effectsRack.getLocalBounds().reduced(6);
    const auto point = juce::Point<int>(insets.getRight() - 5, insets.getCentreY());
    const auto example = makeDrag(0, 1);
    auto& target = static_cast<juce::DragAndDropTarget&>(effectsRack);
    const juce::DragAndDropTarget::SourceDetails details(example.encode(), &effectsRack, point);
    if (!target.isInterestedInDragSource(details)) return reportDeviceFailure("rack drop target");
    target.itemDragEnter(details);
    if (!effectsRack.testDeviceEdgeScroll())
        return reportDeviceFailure("rack scroll-edge drag");
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_DEVICE_DRAG_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        auto output = juce::File(screenshot).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(effectsRack.createComponentSnapshot(effectsRack.getLocalBounds()), *output))
            return reportDeviceFailure("rack screenshot");
    }
    target.itemDragExit(details);
    auto& header = static_cast<juce::DragAndDropTarget&>(*trackHeaders[1]);
    const auto moved = browser(addStock);
    const juce::DragAndDropTarget::SourceDetails headerDetails(moved.encode(), &effectsRack, {5, 5});
    if (!header.isInterestedInDragSource(headerDetails)) return reportDeviceFailure("track header drop target");
    const auto number = session.arrangement().tracks[1].plugins.size();
    header.itemDropped(headerDetails);
    if (!dispatchWindowMessagesUntil([&] { return session.arrangement().tracks[1].plugins.size() == number + 1; }))
        return reportDeviceFailure("live browser drop through track header");
    #endif
    return testDeviceDock(folder.getChildFile("Dock"));
}
}
