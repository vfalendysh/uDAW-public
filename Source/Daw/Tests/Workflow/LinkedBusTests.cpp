#include "WorkflowCases.h"
#include "../../PluginHost.h"
#include "../../SoundLibrary.h"
#include "../../../Shared/Ui/UiLanguage.h"

namespace workflow_tests
{
namespace
{
struct BusResponse
{
    float onset = 0, sustained = 0, recovery = 0;
    bool linked = true;
};

BusResponse measureBus(PluginRuntime& effect)
{
    // A low continuous pilot reveals the applied gain in both channels.
    // Only the left channel carries the 100 ms transient.
    constexpr int block = 480;
    constexpr float pilot = .05f;
    std::array<float, block> left, right;
    BusResponse result;
    effect.reset();
    for (int i = 0; i < 20; ++i)
    {
        const float input = i >= 2 && i < 12 ? .8f : pilot;
        left.fill(input);
        right.fill(pilot);
        effect.process(left.data(), right.data(), block, i * block, rate, {120, {}, {}});
        for (size_t j = 0; j < left.size(); ++j)
            if (!near(left[j] / input, right[j] / pilot, 1.e-6)) result.linked = false;
        if (i == 2) result.onset = right.back() / pilot;
        if (i == 11) result.sustained = right.back() / pilot;
        if (i == 19) result.recovery = right.back() / pilot;
    }
    return result;
}
}

int exerciseLinkedBus(const juce::File& root)
{
    const auto catalog = studio::scanTrackPatches(root.getChildFile("Bus fixtures"));
    const auto found = std::find_if(catalog.begin(), catalog.end(), [](const auto& item) {
        return item.builtIn() && item.type == studio::TrackPatchType::mixAndFx &&
               item.name == studio::tr("Linked Bus");
    });
    if (found == catalog.end()) return 3550;
    auto patch = studio::buildFactoryTrackPatch(found->preset);
    PluginRuntime::loadStockInserts(patch, rate);
    if (patch.plugins.size() != 1 || !patch.plugins[0].live || patch.plugins[0].bypassed ||
        patch.mix.dynamics[DynamicsProcessor::compressor].enabled) return 3551;
    auto& effect = *patch.plugins[0].live;
    if (effect.description().fileOrIdentifier != "udaw.compressor") return 3552;
    const auto parameter = [&](const char* id, float value) {
        const auto entry = effect.describeAutomationParameter(id);
        return entry && near(entry->value, value);
    };
    if (!parameter("threshold", 46.f / 60) || !parameter("ratio", 1.f / 19) ||
        !parameter("attack", 19.f / 149) || !parameter("release", 145.f / 995) ||
        !parameter("makeup", 0)) return 3553;

    const auto baseline = measureBus(effect);
    if (!baseline.linked || baseline.onset <= baseline.sustained || !near(baseline.sustained, .5, .01) ||
        baseline.recovery <= baseline.sustained || baseline.recovery >= 1) return 3554;
    if (!effect.setPatchParameter("attack", 0) || !effect.setPatchParameter("release", 25.f / 995))
        return 3555;
    const auto quick = measureBus(effect);
    if (!effect.setPatchParameter("attack", 49.f / 149) ||
        !effect.setPatchParameter("release", 295.f / 995)) return 3556;
    const auto slow = measureBus(effect);
    if (!quick.linked || !slow.linked || quick.onset >= slow.onset - .2f ||
        quick.recovery <= slow.recovery + .2f) return 3557;

    const auto file = root.getChildFile("Linked Bus.udawfx");
    Track recalled;
    if (saveFxChainPreset(file, patch).isNotEmpty() ||
        loadFxChainPreset(file, recalled.plugins).isNotEmpty() || recalled.plugins.size() != 1) return 3558;
    PluginRuntime::loadStockInserts(recalled, rate);
    const auto& slot = recalled.plugins.front();
    if (!slot.live || slot.live->captureState() != effect.captureState()) return 3559;
    juce::String error;
    const auto offline = PluginRuntime::cloneForOffline(slot, rate, error);
    if (!offline) return 3560;
    const auto rendered = measureBus(*offline);
    if (!rendered.linked || !near(rendered.onset, slow.onset) || !near(rendered.sustained, slow.sustained) ||
        !near(rendered.recovery, slow.recovery)) return 3561;

    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0) return 3562;
    const auto id = session->arrangement().tracks.front().id;
    if (!session->applyTrackPatch(id, recalled, session->revision(), TrackPatchScope::mixAndFx) ||
        !session->undo() || !session->arrangement().tracks.front().plugins.empty() ||
        !session->redo() || session->arrangement().tracks.front().plugins.size() != 1) return 3563;
    return 0;
}
}
