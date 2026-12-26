#pragma once

#include "PluginFixtures.h"

namespace plugin_tests
{
int runNamLoaderTest();

struct PluginCases
{
    static int testSoundMeadowCompatibility();
    static int testPluginEditors();
    static int testPluginRecall();
    static int testProductionPlugins();
    static int testPluginLatency();
    static int testPluginState();
    static int testPluginScreenshots();
    static int testAmpHead();
    static int testAmpStudio();
    static int testCabinetAndHostedPlugins();
    static int testSidechainRouting();
    static PluginSlot sidechainFixture(double rate);
    static int testInstrumentPlugins();
    static int testPedalboardState();
    static int testPedalboardRouting();
    static int testPluginSessionAudio();
    static int testPluginProjectPersistence();

    static uint64_t skippedBlocks(const PluginRuntime& runtime) { return runtime.skippedBlocks.load(); }
    static PluginSlot dspFixture(std::unique_ptr<juce::AudioPluginInstance> processor, double rate = 48000.0, bool instrument = false);
};
}
