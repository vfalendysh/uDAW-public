#include "WorkflowCases.h"
#include "../../DeviceDrag.h"
#include "../../PluginHost.h"
#include "../../SoundLibrary.h"
#include "../../../Shared/Ui/UiLanguage.h"

namespace workflow_tests
{
namespace
{
bool opticalOrder(const Track& track, bool opticalFirst)
{
    if (track.plugins.size() != 3) return false;
    for (const auto& slot : track.plugins)
        if (!slot.live || slot.bypassed) return false;
    const auto& optical = track.plugins[opticalFirst ? 0 : 2];
    const auto& drive = track.plugins[opticalFirst ? 1 : 0];
    const auto& shelf = track.plugins[opticalFirst ? 2 : 1];
    return optical.live->description().name == "uDAW Optical Level" &&
           drive.live->description().fileOrIdentifier == "udaw.console-drive" &&
           shelf.live->description().fileOrIdentifier == "udaw.tube-shelf-eq";
}

// Render a fresh copy so the level comparison always starts with an
// uncharged gain cell and the same EQ and saturation history.
double opticalRackRms(const Track& track)
{
    constexpr int frames = 24000;
    juce::AudioBuffer<float> audio(2, frames);
    for (int i = 0; i < frames; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / rate;
        audio.setSample(0, i, static_cast<float>(.62 * std::sin(124 * t) + .21 * std::sin(5190 * t)));
        audio.setSample(1, i, static_cast<float>(.24 * std::sin(720 * t)));
    }
    for (const auto& slot : track.plugins)
    {
        juce::String error;
        const auto effect = PluginRuntime::cloneForOffline(slot, rate, error);
        if (!effect) return -1;
        for (int i = 0; i < frames; i += PluginRuntime::blockSize)
        {
            const int count = std::min(PluginRuntime::blockSize, frames - i);
            effect->process(audio.getWritePointer(0, i), audio.getWritePointer(1, i), count, i, rate, {120, {}, {}});
        }
    }
    return audio.getRMSLevel(0, 0, frames);
}
}

int exerciseOpticalRack(const juce::File& root)
{
    const auto catalog = studio::scanTrackPatches(root.getChildFile("Optical fixtures"));
    const auto entry = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) {
        return item.builtIn() && item.type == studio::TrackPatchType::mixAndFx &&
               item.name == studio::tr("Optical Channel Strip");
    });
    if (entry == catalog.end()) return 3570;
    auto patch = studio::buildFactoryTrackPatch(entry->preset);
    PluginRuntime::loadStockInserts(patch, rate, true);
    if (!opticalOrder(patch, false) || patch.mix.dynamics[DynamicsProcessor::compressor].enabled)
        return 3571;
    // Give the built-in EQ a non-default transfer gain before moving the optical stage.
    if (!patch.plugins[1].live->setPatchParameter("output", .5f)) return 3572;
    const auto originalRms = opticalRackRms(patch);
    if (!(originalRms > 0)) return 3573;

    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0) return 3574;
    const auto trackId = session->arrangement().tracks.front().id;
    if (!session->applyTrackPatch(trackId, patch, session->revision(), TrackPatchScope::mixAndFx)) return 3575;
    const auto before = session->arrangement();
    const auto& track = before.tracks.front();
    if (!opticalOrder(track, false)) return 3576;
    const auto& source = track.plugins.back();
    const studio::DeviceDrag drag{juce::Uuid{}, trackId, source.id, before.revision, source.live->changes()};
    auto move = studio::planDeviceDrop(before, drag, {trackId, track.plugins.front().id, studio::DevicePlacement::before});
    if (move.error.isNotEmpty() || move.load || !session->applyProjectEdits(move.edits)) return 3577;
    const auto firstId = [&] {
        const auto snapshot = session->arrangement();
        const auto& slots = snapshot.tracks.front().plugins;
        return slots.empty() ? juce::Uuid::null() : slots.front().id;
    };
    if (firstId() != source.id || !session->undo() || firstId() != track.plugins.front().id ||
        !session->redo() || firstId() != source.id) return 3578;
    auto changed = session->arrangement().tracks.front();
    PluginRuntime::loadStockInserts(changed, rate, true);
    if (!opticalOrder(changed, true)) return 3579;
    const double movedRms = opticalRackRms(changed);
    if (!(movedRms > 0) || near(originalRms, movedRms, .0001)) return 3580;

    const auto preset = root.getChildFile("Optical order.udawfx");
    Track recalled;
    if (saveFxChainPreset(preset, changed).isNotEmpty() ||
        loadFxChainPreset(preset, recalled.plugins).isNotEmpty()) return 3581;
    PluginRuntime::loadStockInserts(recalled, rate, true);
    if (!opticalOrder(recalled, true) || !near(opticalRackRms(recalled), movedRms, .00001)) return 3582;
    const auto project = root.getChildFile("Optical order.udaw");
    auto restored = std::make_unique<Session>();
    if (session->saveProject(project).isNotEmpty() || restored->openProject(project).isNotEmpty()) return 3583;
    auto reopened = restored->arrangement().tracks.front();
    PluginRuntime::loadStockInserts(reopened, rate, true);
    if (!opticalOrder(reopened, true) || !near(opticalRackRms(reopened), movedRms, .00001)) return 3584;
    return 0;
}
}
