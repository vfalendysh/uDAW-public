#include "../../AutomationTargets.h"
#include "../../Editor/Editor.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testAutomationTargetStatus()
{
    const auto fail = [](const char* stage) {
        std::fprintf(stderr, "Automation target window: %s failed.\n", stage);
        return false;
    };
    const auto row = session.addTrack();
    if (row < 0) return fail("fixture track");
    auto track = session.arrangement().tracks[static_cast<size_t>(row)];
    const auto stockEffects = PluginRuntime::stockEffects();
    const auto findStock = [&](const juce::String& name) {
        return std::find_if(stockEffects.begin(), stockEffects.end(),
                            [&](const auto& item) { return item.name == name; });
    };
    const auto gain = findStock("Gain");
    if (gain == stockEffects.end()) return fail("real Gain insert");
    const auto& stock = *gain;
    PluginSlot original{stock.name, stock.createXml()->toString()};
    juce::String error;
    original.live = PluginRuntime::load(original, session.sampleRate(), false, error);
    if (!original.live) return fail("stock fixture");
    const auto parameters = original.live->describeParameters(1);
    if (parameters.empty() || parameters.front().name != stock.name)
        return fail("Gain parameter with the same name as its insert");
    const auto& parameter = parameters.front();
    track.plugins = {original};
    if (!session.setTrackSettings(row, track)) return fail("install target");
    const auto key = makePluginLaneKey(track, 0, parameter.id);
    const PluginTimelineLane lane{parameter.id, parameter.name, parameter.value};
    const PluginAutomation curve{parameter.id, {{0, 0.25f}, {0.5, 0.75f}}};
    if (!session.setPluginEnvelope(key, curve, session.revision())) return fail("add test points");
    selectTrack(row);
    showPluginLane(key, lane, session.revision());

    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_AUTOMATION_TARGET_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(directory)) return true;
        const auto path = juce::File(directory);
        if (path.createDirectory().failed()) return false;
        const auto bounds = timeline.pluginLaneBounds(row, 0, parameter.id, original.id);
        const auto area = getLocalArea(&timeline, bounds.withY(timeline.trackTop(row)).withBottom(bounds.getBottom()))
            .withX(0).withWidth(std::min(getWidth(), 1180)).getIntersection(getLocalBounds());
        if (area.isEmpty()) return false;
        const auto found = pluginLaneHeaders.find(key);
        if (found == pluginLaneHeaders.end()) return false;
        const auto* control = found->second->findChildWithID("automation-bypass");
        if (!control) return false;
        const auto& heading = *found->second;
        std::fprintf(stderr, "Automation target geometry: %s, %s header %dx%d, power %dx%d at %d,%d\n",
                     name, heading.getTitle().toRawUTF8(), heading.getWidth(), heading.getHeight(),
                     control->getWidth(), control->getHeight(), control->getX(), control->getY());
        auto file = path.getChildFile(name).createOutputStream();
        return file && file->setPosition(0) && file->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(area), *file);
    };
    const auto contextPath = juce::SystemStats::getEnvironmentVariable("UDAW_CONTEXT_SCREENSHOTS", {});
    const auto captureContext = [&](AutomationLaneHeader& heading, const char* name) {
        if (!juce::File::isAbsolutePath(contextPath)) return true;
        const auto directory = juce::File(contextPath);
        if (directory.createDirectory().failed() || heading.getLocalBounds().isEmpty()) return false;
        auto output = directory.getChildFile(name).createOutputStream();
        return output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(heading.createComponentSnapshot(heading.getLocalBounds()), *output);
    };
    const auto it = pluginLaneHeaders.find(key);
    if (it == pluginLaneHeaders.end()) return fail("active header");
    auto* header = it->second.get();
    if (header->getTitle() != stock.name || !captureContext(*header, "automation-context-gain.png"))
        return fail("deduplicated Gain lane title");
    const auto* power = header->findChildWithID("automation-bypass");
    if (!power || !power->isEnabled() || !capture("automation-target-active.png")) return fail("active controls");

    track = session.arrangement().tracks[static_cast<size_t>(row)];
    PluginSlot earlier{"Unloaded fixture"};
    earlier.bypassed = true;
    track.plugins.insert(track.plugins.begin(), earlier);
    if (!session.setTrackSettings(row, track)) return fail("reorder fixture");
    midiEdited();
    if (pluginLaneHeaders.find(key) == pluginLaneHeaders.end() || pluginLaneHeaders.at(key).get() != header ||
        !power->isEnabled() || timeline.pluginLaneBounds(row, 0, parameter.id, original.id).isEmpty())
        return fail("stable header after insert reorder");

    track.plugins.back().live.reset();
    if (!session.setTrackSettings(row, track)) return fail("suspend fixture");
    midiEdited();
    if (pluginLaneHeaders.find(key) == pluginLaneHeaders.end() || pluginLaneHeaders.at(key).get() != header ||
        power->isEnabled() || !header->getTitle().startsWith(tr("Unavailable")) ||
        !capture("automation-target-suspended.png"))
        return fail("suspended header and controls");

    track.plugins.back().live = original.live;
    if (!session.setTrackSettings(row, track)) return fail("resume fixture");
    midiEdited();
    if (pluginLaneHeaders.find(key) == pluginLaneHeaders.end() || pluginLaneHeaders.at(key).get() != header ||
        !power->isEnabled() || header->getTitle().startsWith(tr("Unavailable")) ||
        session.arrangement().tracks[static_cast<size_t>(row)].plugins.back().automation != std::vector{curve})
        return fail("resumed header and retained curve");
    const auto compressor = findStock("Compressor");
    if (compressor == stockEffects.end()) return fail("real Compressor insert");
    PluginSlot distinct{compressor->name, compressor->createXml()->toString()};
    distinct.live = PluginRuntime::load(distinct, session.sampleRate(), false, error);
    if (!distinct.live) return fail("load Compressor insert");
    const auto compressorParameters = distinct.live->automatableParameters();
    const auto threshold = std::find_if(compressorParameters.begin(), compressorParameters.end(),
        [](const auto& item) { return item.name == "Threshold"; });
    if (threshold == compressorParameters.end()) return fail("real Threshold parameter");
    track = session.arrangement().tracks[static_cast<size_t>(row)];
    track.plugins.push_back(distinct);
    if (!session.setTrackSettings(row, track)) return fail("install Compressor");
    const auto distinctKey = makePluginLaneKey(track, static_cast<int>(track.plugins.size()) - 1, threshold->id);
    showPluginLane(distinctKey, {threshold->id, threshold->name, threshold->value}, session.revision());
    const auto distinctHeader = pluginLaneHeaders.find(distinctKey);
    const auto combined = compressor->name + juce::String::fromUTF8(" \xc2\xb7 ") + threshold->name;
    if (distinctHeader == pluginLaneHeaders.end() || distinctHeader->second->getTitle() != combined ||
        !captureContext(*distinctHeader->second, "automation-context-compressor-threshold.png"))
        return fail("distinct insert and parameter title");

    const auto beforeSave = session.arrangement().tracks[static_cast<size_t>(row)];
    const auto& storedGain = beforeSave.plugins[beforeSave.plugins.size() - 2];
    const auto& storedCompressor = beforeSave.plugins.back();
    if (storedGain.timelineLanes.size() != 1 || storedGain.timelineLanes.front().name != parameter.name ||
        storedCompressor.timelineLanes.size() != 1 || storedCompressor.timelineLanes.front().name != threshold->name)
        return fail("display titles leave parameter names intact");
    const juce::TemporaryFile folder(".udaw-automation-context-test");
    const auto project = folder.getFile().getChildFile("Project.udaw");
    const juce::ScopeGuard cleanup{[&] {
        if (folder.getFile().isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            folder.getFile().deleteRecursively();
    }};
    const auto reopened = std::make_unique<Session>();
    if (session.saveProject(project).isNotEmpty() ||
        reopened->openProject(project, nullptr, {}, true).isNotEmpty())
        return fail("save and reopen title fixture");
    const auto restored = reopened->arrangement();
    const auto restoredTrack = std::find_if(restored.tracks.begin(), restored.tracks.end(),
                                           [&](const auto& item) { return item.id == beforeSave.id; });
    if (restoredTrack == restored.tracks.end() || restoredTrack->plugins.size() != beforeSave.plugins.size())
        return fail("restore track and insert identities");
    for (size_t i = beforeSave.plugins.size() - 2; i < beforeSave.plugins.size(); ++i)
    {
        const auto& before = beforeSave.plugins[i];
        const auto& after = restoredTrack->plugins[i];
        if (after.id != before.id || after.name != before.name || after.timelineLanes != before.timelineLanes ||
            after.automation != before.automation)
            return fail("round-trip original names, IDs and automation");
    }
    session.removeTrack(row);
    midiEdited();
    return true;
}
}
