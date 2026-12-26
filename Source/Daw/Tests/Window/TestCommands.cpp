#include "../../Application/App.h"

#if defined(UDAW_ENABLE_TESTS)
#include "../../AiCommand.h"
#include "../../AppPreferences.h"
#include "../../DawProject.h"
#include "../../PluginHost.h"
#include "../../PluginLoading.h"
#include "../../ProjectExchange.h"
#include "../../RecordingDevices.h"
#include "../../Session.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <cstdio>
#include <utility>

#if JUCE_WINDOWS
int runPluginWindowTest(const juce::String& modulePath);
#endif

namespace studio
{
bool testDawMenuLayout();
bool testDawShortcuts();
}

namespace studio::app
{
bool testMainWindowSpacing();
bool testDialogThemes();
bool testConsoleStress();

// The factory state of Groove Agent SE may have no kit loaded. Check the
// bus layout and buffer boundaries without requiring a particular sound bank.
static bool checkPluginOutputs(PluginRuntime& runtime)
{
    const auto info = runtime.description();
    const bool drums = info.name == "Groove Agent SE" && info.pluginFormatName == "VST3" &&
                       info.manufacturerName.startsWithIgnoreCase("Steinberg");
    if (info.isInstrument && !drums) return true;
    auto editor = drums ? runtime.createEditor() : nullptr;
    if (drums)
    {
        if (!editor) return false;
        auto& processor = *editor->getAudioProcessor();
        for (int bus = 0; bus < processor.getBusCount(false); ++bus)
            if (processor.getChannelCountOfBus(false, bus) != 2) return false;
    }

    int64_t sample = 0;
    for (const auto frames : {512, 73, 512, 1, 256})
    {
        juce::AudioBuffer<float> audio(2, frames + 1);
        audio.clear();
        audio.setSample(0, frames, 0.75f);
        audio.setSample(1, frames, 0.25f);
        if (!drums)
        {
            audio.setSample(0, 0, 0.125f);
            audio.setSample(1, 0, -0.125f);
        }
        juce::MidiBuffer notes;
        if (drums && sample == 512) notes.addEvent(juce::MidiMessage::noteOn(1, 36, 0.5f), 0);
        if (drums && sample == 585) notes.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
        runtime.process(audio.getWritePointer(0), audio.getWritePointer(1), frames,
                        sample, 48000, {120, {}, {}}, &notes);
        if (runtime.quarantined() || runtime.hasInvalidAudio() ||
            audio.getSample(0, frames) != 0.75f || audio.getSample(1, frames) != 0.25f) return false;
        sample += frames;
    }
    return true;
}

bool App::runTestCommand(const juce::String& command)
{
    if (command == "--console-stress-test")
    {
        setApplicationReturnValue(testConsoleStress() ? 0 : 1);
        quit();
        return true;
    }
    if (command == "--dialog-theme-test")
    {
        setApplicationReturnValue(testDialogThemes() ? 0 : 1);
        quit();
        return true;
    }
    if (command == "--main-spacing-test")
    {
        setApplicationReturnValue(testMainWindowSpacing() ? 0 : 1);
        quit();
        return true;
    }
    if (command == "--localization-test")
    {
        setApplicationReturnValue(testUiLanguages() ? 0 : 1);
        quit();
        return true;
    }
    if (command == "--ai-test")
    {
        setApplicationReturnValue(ai::runTests());
        quit();
        return true;
    }
    if (command == "--menu-layout-test" || command == "--shortcut-test")
    {
        const auto passed = command == "--menu-layout-test" ? testDawMenuLayout() : testDawShortcuts();
        setApplicationReturnValue(passed ? 0 : 1);
        quit();
        return true;
    }
    if (command.startsWith("--clap-host-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        setApplicationReturnValue(juce::File::isAbsolutePath(path) ? runClapHostTest(juce::File(path)) : 160);
        quit();
        return true;
    }
    if (command.startsWith("--plugin-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        setApplicationReturnValue(juce::File::isAbsolutePath(path) ? runPluginTest(juce::File(path)) : 81);
        quit();
        return true;
    }
    if (command.startsWith("--plugin-loading-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        const auto descriptions = juce::File::isAbsolutePath(path) ? PluginRuntime::inspectModule(juce::File(path))
                                                                  : juce::Array<juce::PluginDescription>{};
        const auto finish = [this](int result) { setApplicationReturnValue(result); quit(); };
        if (descriptions.isEmpty()) { finish(1330); return true; }
        auto description = descriptions.getReference(0);
        const auto instrument = description.isInstrument;
        PluginSlot valid {description.name, description.createXml()->toString()};
        description.fileOrIdentifier += ".missing.vst3";
        description.name = "uDAW unavailable test class 8e5fc11d";
        description.uniqueId = 0x3abd55f2;
        description.deprecatedUid = 0;
        PluginSlot missing {description.name, description.createXml()->toString()};
        juce::Timer::callAfterDelay(15000, [finish] { finish(1331); });
        const auto wanted = [] { return true; };
        if (!loadPluginAsync(std::move(valid), 48000, instrument, wanted, [finish, wanted, missing, instrument](PluginSlot slot, juce::String error) {
            if (!slot.live || error.isNotEmpty()) { finish(1332); return; }
            if (!checkPluginOutputs(*slot.live)) { finish(1335); return; }
            if (!loadPluginAsync(missing, 48000, instrument, wanted, [finish](PluginSlot failed, juce::String failure) {
                    finish(!failed.live && failure.isNotEmpty() ? 0 : 1333);
                })) finish(1334);
        })) finish(1334);
        return true;
    }
    if (command.startsWith("--plugin-sidechain-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        setApplicationReturnValue(juce::File::isAbsolutePath(path) ? runPluginSidechainTest(juce::File(path)) : 81);
        quit();
        return true;
    }
    if (command.startsWith("--asio-timing-test "))
    {
        setApplicationReturnValue(runAsioTimingTest(getCommandLineParameterArray()));
        quit();
        return true;
    }
    if (command == "--recording-stress-test" || command.startsWith("--recording-stress-test "))
    {
        const auto duration = command.fromFirstOccurrenceOf(" ", false, false).trim();
        setApplicationReturnValue(runRecordingStressTest(duration.isEmpty() ? 3600 : duration.getIntValue()));
        quit();
        return true;
    }
    if (command.startsWith("--project-open-test "))
    {
        runProjectOpenTest();
        return true;
    }
    if (command.startsWith("--timeline-exchange-test "))
    {
        const auto suffix = command.fromFirstOccurrenceOf(" ", false, false).trim();
        const auto format = projectExchange::fromFile(juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("Timeline" + suffix));
        setApplicationReturnValue(format && *format != projectExchange::Format::dawproject
            ? runTimelineExchangeTest(*format) : 1);
        quit();
        return true;
    }
    if (command == "--guitar-rig-recording-test" || command == "--guitar-rig-level-matched-test")
    {
        setApplicationReturnValue(runGuitarRigTest(command == "--guitar-rig-level-matched-test"));
        quit();
        return true;
    }
    if (command == "--plugin-project-test")
    {
        setApplicationReturnValue(runPluginProjectTest());
        quit();
        return true;
    }
    if (command == "--self-test" || command == "--project-test" || command == "--studio-test" ||
        command == "--transport-test" || command == "--workflow-test")
    {
        setApplicationReturnValue(command == "--self-test" ? runSmokeTest()
                                  : command == "--project-test" ? runProjectTest()
                                  : command == "--workflow-test" ? runWorkflowTest()
                                  : command == "--studio-test" ? runStudioTest() : runTransportTest());
        quit();
        return true;
    }
    if (command.startsWith("--wav-import-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        Session fixture;
        setApplicationReturnValue(juce::File::isAbsolutePath(path) &&
            fixture.importAudio(juce::File(path), 0).isEmpty() ? 0 : 151);
        quit();
        return true;
    }
    if (command.startsWith("--audio-import-test "))
    {
        const auto path = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        setApplicationReturnValue(juce::File::isAbsolutePath(path) ? runAudioImportTest(juce::File(path)) : 151);
        quit();
        return true;
    }
    if (command == "--dawproject-test" || command.startsWith("--dawproject-test "))
    {
        const auto paths = juce::StringArray::fromTokens(command, " ", "\"");
        const auto fileAt = [&](int index) {
            const auto path = paths[index].unquoted();
            return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File{};
        };
        setApplicationReturnValue(runDawProjectTest(fileAt(1), fileAt(2)));
        quit();
        return true;
    }
    if (command == "--preferences-test")
    {
        setApplicationReturnValue(runPreferencesTest());
        quit();
        return true;
    }
    if (command == "--input-test" || command.startsWith("--input-test "))
    {
        const auto name = command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted();
        setApplicationReturnValue(runRecordingInputTest(name));
        quit();
        return true;
    }
    if (command == "--window-test")
    {
        const auto result = runWindowTest();
        if (result != 0) std::fprintf(stderr, "Window test failed at check %d.\n", result);
        setApplicationReturnValue(result);
        quit();
        return true;
    }
#if JUCE_WINDOWS
    if (command == "--project-switch-workflow-test")
    {
        setApplicationReturnValue(runProjectSwitchWorkflowTest());
        quit();
        return true;
    }
    if (command == "--plugin-editor-test" || command.startsWith("--plugin-editor-test "))
    {
        setApplicationReturnValue(runPluginWindowTest(command.fromFirstOccurrenceOf(" ", false, false).trim().unquoted()));
        quit();
        return true;
    }
#endif
    return false;
}
}
#endif
