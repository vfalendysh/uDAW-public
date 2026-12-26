#include "PluginCases.h"
#include "../../PluginHost.h"
#include "../../../Inserts/GuitarPedalboard/GuitarPedalboard.h"
#include <cstdio>
#include <cstring>

namespace plugin_tests
{
int PluginCases::testSoundMeadowCompatibility()
{
    {
        const auto meadow = PluginRuntime::installedUdawPlugin(PluginRuntime::soundMeadowName);
        if (!meadow) { std::fputs("Sound Meadow bundle not found.\n", stderr); return 2310; }
        auto former = *meadow;
        former.name = former.descriptiveName = PluginRuntime::formerSoundMeadowName;
        former.version = "1.0.4";
        former.fileOrIdentifier = juce::File(meadow->fileOrIdentifier).getSiblingFile("uDAW Ivory Coast.vst3").getFullPathName();
        former.uniqueId = static_cast<int>(0xef062267u);
        if (!PluginRuntime::sameVst3Class(former, *meadow)) { std::fputs("Sound Meadow class ID changed.\n", stderr); return 2310; }

        PluginSlot slot {former.name, former.createXml()->toString()};
        slot.savedState = PluginRuntime::pedalboardPatchState(slot, 0, 0);
        if (!slot.savedState || !PluginRuntime::autoLoadsInsert(slot, true)) { std::fputs("Legacy Sound Meadow slot was not recognized.\n", stderr); return 2310; }
        Track track;
        track.plugins.push_back(std::move(slot));
        PluginRuntime::loadStockInserts(track, 48000, true);
        const auto& restored = track.plugins.front();
        if (restored.name != PluginRuntime::soundMeadowName || !restored.live)
        {
            std::fprintf(stderr, "Legacy slot loaded as %s.\n", restored.name.toRawUTF8());
            return 2310;
        }

        const auto expected = std::make_unique<studio::GuitarPedalboard>();
        const auto state = restored.live->captureState();
        const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
        const auto* component = xml ? xml->getChildByName("IComponent") : nullptr;
        juce::MemoryBlock payload;
        if (!component || !payload.fromBase64Encoding(component->getAllSubText()) || !expected->loadFactoryPatch(0, 0))
        {
            std::fputs("Could not read Sound Meadow component state.\n", stderr);
            return 2310;
        }
        const auto formerPatch = expected->capturePatch();
        if (payload.getSize() < formerPatch.getSize() || std::memcmp(payload.getData(), formerPatch.getData(), formerPatch.getSize()) != 0)
        {
            std::fputs("Sound Meadow did not restore the legacy patch.\n", stderr);
            return 2310;
        }
        constexpr auto scene = studio::GuitarPedalboard::sceneController;
        constexpr int nextScene = studio::GuitarPedalboard::sceneCount;
        if (!restored.live->queuePedalboardExpression(.5f) || !restored.live->queuePedalboardCommand(scene, nextScene) ||
            !restored.live->queuePedalboardCommand(scene, nextScene))
            return 2311;
        std::array<float, 512> left {}, right {};
        restored.live->process(left.data(), right.data(), 512, 0, 48000, {120, {}, {}});
        const auto captured = restored.live->captureState();
        const auto root = juce::AudioProcessor::getXmlFromBinary(captured.getData(), static_cast<int>(captured.getSize()));
        const auto* data = root ? root->getChildByName("IComponent") : nullptr;
        juce::MemoryBlock patch;
        if (!data || !patch.fromBase64Encoding(data->getAllSubText()) || patch.isEmpty()) return 2311;
        // JUCE may append VST3 wrapper data after the component's serialized scene banks.
        const auto sceneOffset = formerPatch.getSize() - 2 * sizeof(int);
        juce::MemoryInputStream raw(patch, false);
        if (sceneOffset + 2 * sizeof(int) > patch.getSize() || !raw.setPosition(static_cast<juce::int64>(sceneOffset))) return 2311;
        const auto delivered = raw.readInt();
        if (delivered != 2)
        {
            const auto loaded = restored.live->description();
            std::fprintf(stderr, "Sound Meadow %s (%s), ordered events %d, pending %d, reached scene %d.\n",
                loaded.version.toRawUTF8(), loaded.fileOrIdentifier.toRawUTF8(), restored.live->orderedPedalboardControl,
                restored.live->pedalboardCommandQueue.getNumReady(), delivered);
            return 2311;
        }
    }
    return 0;
}
}
