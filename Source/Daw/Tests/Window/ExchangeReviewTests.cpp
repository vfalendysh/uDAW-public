#include "../../Editor/Editor.h"
#include "../../ExchangeReviewView.h"
#include "../../ProjectFiles.h"
#include "../../PluginHost.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
#if JUCE_WINDOWS
namespace
{
bool writeReviewFixture(const juce::File& file)
{
    constexpr auto xml = R"xml(<Project version="1.0">
<Application name="Independent fixture" version="1"/>
<Transport><Tempo unit="bpm" value="120"/><TimeSignature numerator="4" denominator="4"/></Transport>
<Structure>
  <Track id="lead" name="Imported lead" contentType="notes">
    <Channel id="lc" role="regular"><Devices>
      <Vst3Plugin deviceID="00112233445566778899AABBCCDDEEFF" deviceName="Unloaded instrument" deviceRole="instrument"/>
      <BuiltinEffect deviceRole="audioFX"/>
    </Devices></Channel>
  </Track>
</Structure>
<Arrangement><Lanes timeUnit="beats"><Lanes track="lead"><Clips>
  <Clip time="4" duration="2"><Notes><Note time="0" duration="0.5" key="64" channel="1" vel="0.5"/></Notes></Clip>
</Clips></Lanes></Lanes></Arrangement>
<Scenes><Scene name="Skipped"/></Scenes>
</Project>)xml";
    juce::ZipFile::Builder zip;
    zip.addEntry(new juce::MemoryInputStream(xml, std::char_traits<char>::length(xml), false), 6, "project.xml", juce::Time::getCurrentTime());
    auto stream = file.createOutputStream();
    return stream && zip.writeToStream(*stream, nullptr);
}

juce::DialogWindow* exchangeDialog()
{
    auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    return dialog && dialog->getComponentID() == "exchange-review-window" ? dialog : nullptr;
}

juce::TextButton* alertButton(juce::AlertWindow& alert, const juce::String& name)
{
    for (auto* child : alert.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->getButtonText() == name)
            return button;
    return nullptr;
}

bool captureReview(ExchangeReviewView& view, const juce::TextButton& cancel, const juce::TextButton& proceed,
                   const juce::TextEditor& report)
{
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_EXCHANGE_REVIEW_SCREENSHOTS", {});
    if (directory.isEmpty()) return true;
    if (!juce::File::isAbsolutePath(directory)) return false;
    const juce::File folder(directory);
    const auto file = folder.getChildFile("ProjectExchangeReview.png");
    if (folder.createDirectory().failed() || (file.existsAsFile() && !file.deleteFile())) return false;
    auto stream = file.createOutputStream();
    std::fprintf(stderr, "Exchange review client %d x %d, report %d x %d, footer %d x %d, gap %d px, default focus %s\n",
        view.getWidth(), view.getHeight(), report.getWidth(), report.getHeight(), proceed.getWidth(), proceed.getHeight(),
        proceed.getX() - cancel.getRight(), cancel.hasKeyboardFocus(false) ? "Cancel" : "other");
    return stream && juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *stream);
}
}
#endif

bool Editor::testExchangeReview(const juce::File& fixture)
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Exchange review: %s\n", check); return false; };
    const auto source = fixture.getChildFile("Independent.dawproject");
    const auto original = fixture.getChildFile("Original").getChildFile(projectFiles::manifest);
    const auto converted = fixture.getChildFile("Converted").getChildFile(projectFiles::manifest);
    juce::MemoryBlock sourceBytes;
    if (fixture.createDirectory().failed() || !writeReviewFixture(source) || !source.loadFileAsData(sourceBytes))
        return fail("write source fixture");

    if (session.addTrack() < 0) return fail("add disposable destination channel");
    auto track = session.arrangement().tracks.front();
    const auto stock = PluginRuntime::stockEffects()[5];
    PluginSlot effect{stock.name, stock.createXml()->toString()};
    juce::String error;
    effect.live = PluginRuntime::load(effect, session.sampleRate(), false, error);
    track.plugins.push_back(effect);
    if (!effect.live || !session.setTrackSettings(0, track) || session.saveProject(original).isNotEmpty() || !openProject(original))
        return fail("open the disposable destination fixture");
    session.renameTrack(0, "Keep these unsaved edits");
    session.seek(1.25);
    refreshDirty();
    updateRecovery(true);
    if (!waitForRecoverySaveTest() || !recoveryFile().existsAsFile()) return fail("create recovery snapshot");
    const auto recovery = recoveryFile();
    const auto recoveryText = recovery.loadFileAsString();
    const auto revision = session.revision();
    const auto untouched = [&] {
        return projectFile == original && session.revision() == revision && saveButton.getToggleState() &&
            std::abs(session.position() - 1.25) < .0001 && recovery.loadFileAsString() == recoveryText;
    };
    const auto closed = [&] { return !confirming && !projectOpenJob && !exchangeDialog(); };
    const juce::ScopeGuard cleanup{[&] {
        if (auto* modal = juce::Component::getCurrentlyModalComponent()) modal->exitModalState(0);
    }};

    interactiveProjectLoading = false;
    requestOpenProject(source);
    auto* dialog = exchangeDialog();
    auto* view = dialog ? dynamic_cast<ExchangeReviewView*>(dialog->getContentComponent()) : nullptr;
    if (!view || !view->isShowing() || !untouched()) return fail("synchronous review changed the active project");
    auto* proceed = findSettingsControl<juce::TextButton>(*view, tr("Continue"));
    auto* cancel = findSettingsControl<juce::TextButton>(*view, tr("Cancel"));
    auto* report = findSettingsControl<juce::TextEditor>(*view, tr("Conversions and omissions"));
    if (!report || !proceed || !cancel || !report->getText().contains("Launcher scenes were skipped.") ||
        !report->getText().contains("Unsupported built-in effects") || !report->getText().contains("Unloaded instrument") ||
        !report->getText().contains("open unloaded") ||
        report->getHeight() < 126 || proceed->getWidth() != cancel->getWidth() || proceed->getHeight() != cancel->getHeight() ||
        proceed->getHeight() != settingsFooterHeight || proceed->getWidth() != settingsButtonWidth ||
        proceed->getX() - cancel->getRight() != SettingsPanel::padding)
        return fail("visible warnings or clickable review bounds");
    if (!captureReview(*view, *cancel, *proceed, *report)) return fail("capture screenshot");
    cancel->onClick();
    if (!dispatchWindowMessagesUntil(closed) || !untouched()) return fail("Cancel changed the active project or recovery");

    interactiveProjectLoading = true;
    requestOpenProject(source);
    if (!dispatchWindowMessagesUntil([] { return exchangeDialog() != nullptr; }) || !untouched())
        return fail("asynchronous review replaced the active project before acceptance");
    exchangeDialog()->closeButtonPressed();
    if (!dispatchWindowMessagesUntil(closed) || !untouched()) return fail("closing the review changed recovery");

    requestOpenProject(source);
    if (!dispatchWindowMessagesUntil([] { return exchangeDialog() != nullptr; })) return fail("open review before stale edit");
    session.updateProjectSettings("Newer metadata", false);
    view = dynamic_cast<ExchangeReviewView*>(exchangeDialog()->getContentComponent());
    proceed = view ? findSettingsControl<juce::TextButton>(*view, tr("Continue")) : nullptr;
    if (!proceed) return fail("stale review lost Continue control");
    proceed->onClick();
    if (!dispatchWindowMessagesUntil(closed) || !untouched() || session.projectMemo() != "Newer metadata")
        return fail("stale preview was allowed to replace the later settings");
    updateRecovery(true);
    if (!waitForRecoverySaveTest()) return fail("update recovery for later settings");

    requestOpenProject(source);
    if (!dispatchWindowMessagesUntil([] { return exchangeDialog() != nullptr; })) return fail("reopen review for acceptance");
    view = dynamic_cast<ExchangeReviewView*>(exchangeDialog()->getContentComponent());
    proceed = view ? findSettingsControl<juce::TextButton>(*view, tr("Continue")) : nullptr;
    if (!proceed) return fail("acceptance review lost Continue control");
    proceed->onClick();
    const auto dirtyAlert = [] { return dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent()); };
    if (!dispatchWindowMessagesUntil([&] { return dirtyAlert() != nullptr; }) || !recovery.existsAsFile() || projectFile != original)
        return fail("dirty prompt did not follow review");
    auto* discard = alertButton(*dirtyAlert(), tr("Discard"));
    if (!discard) return fail("dirty prompt has no discard option");
    discard->triggerClick();
    if (!dispatchWindowMessagesUntil([&] { return closed() && projectFile == juce::File{}; }))
        return fail("accepted review did not open the exchange as a new project");
    const auto imported = session.arrangement();
    if (imported.tracks.size() != 1 || imported.midiClips.size() != 1 || imported.midiClips[0].beat != 4 ||
        !imported.tracks[0].instrument || imported.tracks[0].instrument->live || !saveButton.getToggleState())
        return fail("committed contents or device safety");
    writeProject(converted, {});
    juce::MemoryBlock stillSource;
    Session reopened;
    if (!waitForProjectSaveTest() || reopened.openProject(converted).isNotEmpty() ||
        reopened.arrangement().midiClips.size() != 1 || !source.loadFileAsData(stillSource) || stillSource != sourceBytes)
        return fail("native Save and reopen, or exchange source bytes changed");

    if (!openProject(original)) return fail("reopen clean fixture for plug-in edit");
    const auto clean = session.arrangement();
    const auto device = clean.tracks.front().plugins.front().live;
    if (!device) return fail("local stock plug-in did not reload");
    requestOpenProject(source);
    if (!dispatchWindowMessagesUntil([] { return exchangeDialog() != nullptr; })) return fail("open clean project review");
    const auto parameters = device->automatableParameters();
    const auto pluginChanges = session.pluginChanges();
    if (parameters.empty() || !device->setPatchParameter(parameters.front().id, parameters.front().value > .5f ? .15f : .85f) ||
        session.pluginChanges() == pluginChanges || session.revision() != clean.revision)
        return fail("change stock plug-in state during review");
    view = dynamic_cast<ExchangeReviewView*>(exchangeDialog()->getContentComponent());
    proceed = view ? findSettingsControl<juce::TextButton>(*view, tr("Continue")) : nullptr;
    if (!proceed) return fail("clean review lost Continue control");
    proceed->onClick();
    if (!dispatchWindowMessagesUntil([&] { return dirtyAlert() != nullptr; })) return fail("plug-in edit did not trigger dirty confirmation");
    auto* keep = alertButton(*dirtyAlert(), tr("Cancel"));
    if (!keep) return fail("dirty prompt has no cancel option");
    keep->triggerClick();
    if (!dispatchWindowMessagesUntil(closed) || projectFile != original || session.pluginChanges() == pluginChanges)
        return fail("dirty prompt Cancel lost the plug-in edit");

    if (!openProject(original)) return fail("reset to clean project for menu workflow");
    exchangeChoiceForTest = source;
    runCommand(fileImportDawProject);
    if (!dispatchWindowMessagesUntil([] { return exchangeDialog() != nullptr; })) return fail("File Import command did not review");
    view = dynamic_cast<ExchangeReviewView*>(exchangeDialog()->getContentComponent());
    proceed = view ? findSettingsControl<juce::TextButton>(*view, tr("Continue")) : nullptr;
    if (!proceed) return fail("menu review lost Continue control");
    proceed->onClick();
    if (!dispatchWindowMessagesUntil([&] { return closed() && projectFile == juce::File{}; }) || session.arrangement().midiClips.size() != 1)
        return fail("clean File Import did not open directly after reviewing");
    std::fputs("Exchange review passed: Cancel, stale session, dirty confirmation, native reopen, File import.\n", stderr);
    return true;
   #else
    juce::ignoreUnused(fixture);
    return true;
   #endif
}
}
