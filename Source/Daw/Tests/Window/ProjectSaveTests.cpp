#include "../../Editor/Editor.h"
#include "../../Editor/EditorProjectJobs.h"
#include "../../AutoLooperView.h"
#include "../../ProjectFiles.h"
#include "../../NewProjectView.h"
#include "DispatchWindowMessages.h"
#include "../Plugins/PluginCases.h"
#include "../../ProjectFolderSaveView.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app
{
bool Editor::testProjectLoading(const juce::File& startup, const juce::File& next)
{
    const auto finish = [this] {
        if (!projectOpenJob) return false;
        const auto started = juce::Time::getMillisecondCounter();
        while (!projectOpenJob->ready.load(std::memory_order_acquire))
        {
            if (juce::Time::getMillisecondCounter() - started >= 5000) return false;
            juce::Thread::sleep(1);
        }
        updateProjectOpen();
        return !projectOpenJob;
    };
    if (!projectOpenJob || !projectOpenJob->splash || projectFile != juce::File{} || !finish() || projectFile != startup)
        return false;
    requestOpenProject(next);
    if (!projectLoading.isVisible() || enabledCommand(fileOpen) || projectFile != startup || !finish() || projectFile != next ||
        projectLoading.isVisible())
        return false;
    requestOpenProject(next.getSiblingFile("Missing project.udaw"));
    if (!projectLoading.isVisible() || !finish() || projectFile != next || projectLoading.isVisible()) return false;
   #if JUCE_WINDOWS
    // The single-file startup diagnostic can point to a real user project.
    if (startup == next) return true;
    const auto count = session.arrangement().tracks.size();
    const auto cancelLateEdit = [&] {
        juce::AlertWindow* prompt = nullptr;
        if (!confirming || !dispatchWindowMessagesUntil([&] {
            prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            return prompt && prompt->getName() == tr("Unsaved Changes");
        })) return false;
        prompt->triggerButtonClick(tr("Cancel"));
        return dispatchWindowMessagesUntil([this] { return !confirming; }) && projectFile == next &&
               session.arrangement().tracks.size() == count + 1 && session.undo() &&
               session.arrangement().tracks.size() == count;
    };
    requestOpenProject(startup);
    if (session.addTrack() < 0 || !finish() || !cancelLateEdit()) return false;
    if (!openProject(next)) return false;
    showNewProject();
    if (!newProjectWindow) return false;
    auto* view = dynamic_cast<NewProjectView*>(newProjectWindow->getContentComponent());
    if (!view || session.addTrack() < 0) return false;
    const NewProjectDraft draft {"Late Edit", next.getParentDirectory()};
    view->createProject(draft);
    if (!cancelLateEdit() || draft.file().exists() || !newProjectWindow) return false;
    newProjectWindow->exitModalState(0);
   #endif
    return true;
}

#if JUCE_WINDOWS
bool Editor::testRepeatedProjectSwitch(const juce::File& first, const juce::File& second)
{
    const auto fail = [](const char* reason) { std::fprintf(stderr, "Project switch: %s.\n", reason); return false; };
    devices.closeAudioDevice();
    const auto wait = [](const auto& ready) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < 5000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else juce::Thread::sleep(1);
        }
        return ready();
    };
    if (!wait([&] { return projectFile == first && !projectOpenJob; })) return fail("startup project");
    juce::AudioBuffer<float> audio(2, PluginRuntime::blockSize);
    const auto tick = [&] {
        session.audioDeviceIOCallbackWithContext(nullptr, 0, audio.getArrayOfWritePointers(), 2, audio.getNumSamples(), {});
        return audio.getMagnitude(0, audio.getNumSamples());
    };
    auto& desktop = juce::Desktop::getInstance();
    for (const auto& next : {second, first, second, first})
    {
        const auto project = session.arrangement();
        if (project.tracks.size() != 1 || project.master.plugins.size() != 2) return fail("restore master inserts");
        for (const auto& slot : project.master.plugins)
            if (!editMasterInsertForTest(slot.name)) return fail("open hosted editor");
        std::vector<juce::Component::SafePointer<HostedPluginWindow>> editors;
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* editor = dynamic_cast<HostedPluginWindow*>(desktop.getComponent(i)); editor && editor->isShowing())
                editors.emplace_back(editor);
        if (editors.size() != 2) return fail("two hosted editors should be visible");
        for (const auto& editor : editors)
            if (editor->getPeer()) editor->getPeer()->performAnyPendingRepaintsNow();
        session.seek(.15);
        session.togglePlayback();
        if (!session.isPlaying() || tick() < .001f) return fail("render live playback before switching");
        requestOpenProject(next);
        bool responded = false;
        if (!wait([&] {
                if (confirming && !responded)
                    if (auto* prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                        prompt && prompt->getName() == tr("Unsaved Changes"))
                    {
                        responded = true;
                        prompt->triggerButtonClick(tr("Discard"));
                    }
                return projectFile == next && !projectOpenJob &&
                    std::none_of(editors.begin(), editors.end(), [](const auto& editor) { return editor != nullptr; });
            })) return fail("wait for the replacement project and old editors");
        if (session.isPlaying() || tick() != 0 || projectLoading.isVisible() || !enabledCommand(fileOpen))
            return fail("playback and open command after switching");
        const auto opened = session.arrangement();
        if (opened.tracks.size() != 1 || opened.tracks.front().name != next.getParentDirectory().getFileName())
            return fail("wrong project content after switching");
    }
    return true;
}
#endif

bool Editor::editMasterInsertForTest(const juce::String& name)
{
    const auto project = session.arrangement();
    const auto& inserts = project.master.plugins;
    const auto it = std::find_if(inserts.begin(), inserts.end(), [&](const auto& slot) { return slot.name == name; });
    if (it == inserts.end() || !it->live) return false;
    editTrackInsert(-1, static_cast<int>(it - inserts.begin()), InsertAction::edit);
    return HostedPluginWindow::raiseExisting(*it->live);
}

bool Editor::testSaveAs()
{
    const auto fail = [this](const char* step) {
        std::fprintf(stderr, "Save As failed at %s (pending warnings %d).\n", step, recordingRecoveryDialogs);
        return false;
    };
    const auto original = projectFile;
    const auto originalContents = original.loadFileAsString();
    const juce::TemporaryFile zip(".zip");
    if (!zip.getFile().replaceWithText("Previous ZIP")) return false;
    beginProjectCopy(original, zip.getFile(), true);
    if (!exportJob || !exportProgress.isVisible() || exportThread.joinable()) return fail("staging progress");
    exportProgress.onCancel();
    updateExport();
    if (exportJob || exportProgress.isVisible() || zip.getFile().loadFileAsString() != "Previous ZIP") return fail("cancel staging");
   #if JUCE_WINDOWS
    {
        const juce::TemporaryFile root(".udaw-playback-save");
        const auto folder = root.getFile();
        if (folder.exists() || folder.createDirectory().failed()) return fail("playback fixture folder");
        const juce::ScopeGuard cleanup{[&] { folder.deleteRecursively(); }};
        bool continued = false;
        auto fixture = std::make_unique<Editor>(folder.getChildFile("Preferences.json"), false);
        fixture->devices.closeAudioDevice();
        const auto target = folder.getChildFile("First").getChildFile(projectFiles::manifest);
        const auto next = folder.getChildFile("Second").getChildFile(projectFiles::manifest);
        auto& audio = fixture->session;
        auto tone = std::make_shared<AudioSource>();
        tone->name = "Playback";
        tone->rate = 48000;
        tone->samples.setSize(1, 48000);
        tone->samples.clear();
        int placed = -1;
        if (audio.pasteClip({tone, 0, 0, 1}, audio.addTrack(), 0, placed).isNotEmpty())
            return fail("playback fixture clip");
        const auto effects = PluginRuntime::stockEffects();
        const auto use = [&](const char* effect) {
            const auto entry = std::find_if(effects.begin(), effects.end(),
                [&](const auto& item) { return item.name == effect; });
            if (entry == effects.end()) return false;
            PluginSlot slot{entry->name, entry->createXml()->toString()};
            juce::String error;
            slot.live = PluginRuntime::load(slot, audio.sampleRate(), false, error);
            if (!slot.live) return false;
            auto master = audio.arrangement().master;
            master.plugins = {slot};
            return audio.setMasterSettings(master);
        };
        if (!use("Studio Clipper")) return fail("audited processor");
        audio.togglePlayback();
        fixture->writeProject(target, {});
        if (fixture->confirming || !fixture->writingProject || !fixture->waitForProjectSaveTest() ||
            !audio.isPlaying() || fixture->projectFile != target) return fail("uninterrupted audited save");
        if (!use("Reference A/B")) return fail("exclusive processor");
        const auto choose = [&](const char* caption) {
            auto* prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            if (!fixture->confirming || fixture->writingProject || !prompt || prompt->getName() != tr("Save During Playback"))
                return false;
            const auto* pause = prompt->getButton(tr("Pause and Save"));
            const auto* cancel = prompt->getButton(tr("Cancel"));
            if (!pause || !pause->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::returnKey)) ||
                !cancel || !cancel->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::escapeKey)) ||
                !prompt->getButton(tr("Save Now"))) return false;
            prompt->triggerButtonClick(tr(caption));
            return dispatchWindowMessagesUntil([&] { return !fixture->confirming; });
        };
        const auto before = target.loadFileAsString();
        audio.updateProjectSettings("Unsaved edit", false);
        fixture->refreshDirty();
        fixture->saveProject([&](Editor&) { continued = true; });
        if (!choose("Cancel") || fixture->writingProject || continued || !audio.isPlaying() ||
            !fixture->saveButton.getToggleState() || target.loadFileAsString() != before)
            return fail("playback save cancellation");
        fixture->saveProject([&](Editor&) { continued = true; });
        audio.updateProjectSettings("Edited during the choice", false);
        if (!choose("Pause and Save") || audio.isPlaying() || !fixture->waitForProjectSaveTest() || !continued ||
            juce::JSON::parse(target).getProperty("memo", {}).toString() != "Edited during the choice")
            return fail("pause and save current state");
        audio.updateProjectSettings("Saved at rest", false);
        fixture->saveProject();
        if (fixture->confirming || !fixture->writingProject || !fixture->waitForProjectSaveTest() ||
            juce::JSON::parse(target).getProperty("memo", {}).toString() != "Saved at rest")
            return fail("direct idle save");
        audio.togglePlayback();
        fixture->writeProject(next, {}, true);
        if (!choose("Save Now") || !audio.isPlaying()) return fail("continue playback");
        audio.updateProjectSettings("Late edit", false);
        if (!fixture->waitForProjectSaveTest() || !fixture->waitForRecoverySaveTest() ||
            !fixture->saveButton.getToggleState() || fixture->projectFile != next || !audio.isPlaying() ||
            juce::JSON::parse(next).getProperty("memo", {}).toString() != "Saved at rest" ||
            juce::JSON::parse(fixture->recoveryFile()).getProperty("memo", {}).toString() != "Late edit")
            return fail("save now with late edit");
        audio.stop();

// Exercise the real replacement prompt against this temporary project.
        using Scheme = AppPreferences::ColourScheme;
        const auto restoreTheme = juce::ScopeGuard{[this] { applyColourScheme(); }};
        const auto answer = [&](Scheme scheme, const char* caption, const char* capture)
        {
            fixture->appPreferences.colourScheme = scheme;
            fixture->applyColourScheme();
            continued = false;
            fixture->confirmBeforeReplacing([&](Editor&) { continued = true; });
            juce::AlertWindow* prompt = nullptr;
            if (!dispatchWindowMessagesUntil([&] {
                    prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                    return prompt && prompt->getName() == tr("Unsaved Changes");
                })) return false;
            if (prompt->getNumButtons() != 3 || prompt->findColour(juce::AlertWindow::textColourId) != text ||
                !prompt->getButton(2)->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::escapeKey))) return false;
            int right = prompt->getWidth() - 13;
            for (int i = 2; i >= 0; --i)
            {
                const auto& button = *prompt->getButton(i);
                if (button.getRight() != right || button.getBottom() != prompt->getHeight() - 13 ||
                    button.getWidth() != prompt->getButton(0)->getWidth() || button.getWidth() < 75 ||
                    button.getHeight() != 32 || !button.getWantsKeyboardFocus() ||
                    button.findColour(juce::TextButton::textColourOffId) != text) return false;
                right = button.getX() - 12;
            }
            const auto image = prompt->createComponentSnapshot(prompt->getLocalBounds());
            if (image.getPixelAt(0, 0) != grid || image.getPixelAt(5, 5) != panel ||
                image.getPixelAt(23, 40) != red) return false;
            const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_ALERT_SCREENSHOTS", {});
            if (directory.isNotEmpty())
            {
                const juce::File folderPath(directory);
                if (folderPath.createDirectory().failed()) return false;
                auto out = folderPath.getChildFile(juce::String(capture) + ".png").createOutputStream();
                if (!out || !out->setPosition(0) || out->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(image, *out)) return false;
            }
            prompt->triggerButtonClick(tr(caption));
            return dispatchWindowMessagesUntil([&] { return !fixture->confirming; });
        };
        const auto beforePrompt = next.loadFileAsString();
        if (!answer(Scheme::studioSand, "Cancel", "studio-sand") || continued || fixture->writingProject ||
            next.loadFileAsString() != beforePrompt) return fail("cancel unsaved changes");
        if (!answer(Scheme::oceanBlue, "Discard", "ocean-blue") || !continued || fixture->writingProject ||
            next.loadFileAsString() != beforePrompt) return fail("discard unsaved changes");
        if (!answer(Scheme::windowsLight, "Save", "windows-light") || !fixture->waitForProjectSaveTest() ||
            !continued || juce::JSON::parse(next).getProperty("memo", {}).toString() != "Late edit")
            return fail("save unsaved changes");

        // Hold the exclusive state lock over 16 simulated callbacks, as in the
        // latency test, but let the editor decide whether playback continues.
        using Cases = plugin_tests::PluginCases;
        struct SlowCopyState final : plugin_tests::SampleDelayPlugin
        {
            explicit SlowCopyState(Session& owner) : SampleDelayPlugin(1), engine(owner) {}
            void getStateInformation(juce::MemoryBlock& data) override
            {
                ++captures;
                std::thread callback([this] {
                    juce::AudioBuffer<float> output(2, 128);
                    for (int block = 0; block < 16; ++block)
                        engine.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 128, {});
                });
                callback.join();
                juce::MemoryOutputStream(data, false).writeInt(42);
            }
            Session& engine;
            int captures = 0;
        };
        auto processor = std::make_unique<SlowCopyState>(audio);
        const auto& slow = *processor;
        auto master = audio.arrangement().master;
        master.plugins = {Cases::dspFixture(std::move(processor), audio.sampleRate())};
        const auto& runtime = *master.plugins.front().live;
        if (!audio.setMasterSettings(master) || !runtime.requiresExclusiveStateCapture())
            return fail("exclusive copy fixture");
        fixture->stopTimer();
        const auto finishCopy = [&] {
            const auto begin = juce::Time::getMillisecondCounter();
            while (fixture->exportJob && juce::Time::getMillisecondCounter() - begin < 8000)
            {
                fixture->updateExport();
                if (fixture->exportJob) juce::Thread::sleep(1);
            }
            return !fixture->exportJob && !fixture->recordingRecoveryDialogs;
        };
        audio.togglePlayback();
        for (const bool archive : {false, true})
        {
            const auto source = archive ? next : juce::File{};
            const auto destination = [&](const char* name) {
                auto path = folder.getChildFile(name);
                return archive ? path.withFileExtension(".zip") : path.getChildFile(projectFiles::manifest);
            };
            const auto cancelled = destination("Cancelled");
            if (cancelled.getParentDirectory().createDirectory().failed() || !cancelled.replaceWithText("Keep me"))
                return fail("cancel fixture");
            const auto captures = slow.captures;
            fixture->beginProjectCopy(source, cancelled, archive);
            if (!choose("Cancel") || !audio.isPlaying() || fixture->exportJob || fixture->exportProgress.isVisible() ||
                slow.captures != captures || cancelled.loadFileAsString() != "Keep me")
                return fail("copy cancellation");
            const auto skipped = Cases::skippedBlocks(runtime);
            const auto paused = destination("Paused");
            fixture->beginProjectCopy(source, paused, archive);
            if (!choose("Pause and Save") || audio.isPlaying() || !finishCopy() || slow.captures != captures + 1 ||
                Cases::skippedBlocks(runtime) != skipped || !paused.existsAsFile())
                return fail("paused copy during exclusive capture");
            audio.togglePlayback();
            const auto playing = destination("Playing");
            fixture->beginProjectCopy(source, playing, archive);
            if (!choose("Save Now") || !audio.isPlaying() || !finishCopy() || !audio.isPlaying() ||
                slow.captures != captures + 2 || !playing.existsAsFile() || Cases::skippedBlocks(runtime) == skipped)
                return fail("copy with explicit playback consent");
            std::fprintf(stderr, "Exclusive %s copy: paused 0 skipped, Save Now %llu skipped in 16 callbacks.\n",
                         archive ? "ZIP" : "template",
                         static_cast<unsigned long long>(Cases::skippedBlocks(runtime) - skipped));
        }
        const auto duplicate = folder.getChildFile("Duplicate").getChildFile(projectFiles::manifest);
        juce::String copyResult = "Pending";
        const auto captures = slow.captures;
        const auto completed = [&](const juce::String& result) { copyResult = result; };
        fixture->beginProjectCopy(target, duplicate, false, completed);
        if (fixture->confirming || !finishCopy() || copyResult.isNotEmpty() || !duplicate.existsAsFile() ||
            slow.captures != captures || !audio.isPlaying()) return fail("unrelated project duplicate");
        const auto interrupted = folder.getChildFile("Interrupted").getChildFile(projectFiles::manifest);
        fixture->beginProjectCopy(next, interrupted, false, completed);
        if (!choose("Pause and Save") || audio.isPlaying()) return fail("pause live duplicate");
        audio.togglePlayback();
        if (!finishCopy() || copyResult != tr("Playback resumed before the save was complete. Pause playback and save again.") ||
            interrupted.exists() || slow.captures != captures) return fail("resumed playback before capture");
        audio.stop();
        if (!fixture->openProject(next)) return fail("restore after live copies");
        fixture->startTimerHz(30);

        // Discard authorizes replacement, but the wizard can still be cancelled or fail.
        if (audio.addTrack() < 0) return fail("replacement edit");
        fixture->refreshDirty();
        fixture->updateRecovery(true);
        if (!fixture->waitForRecoverySaveTest()) return fail("replacement snapshot");
        const auto oldState = fixture->replacementState();
        const auto snapshot = fixture->recoveryFile();
        const auto contents = snapshot.loadFileAsString();
        const auto preserved = [&] {
            return fixture->projectFile == next && fixture->replacementState() == oldState &&
                   contents.isNotEmpty() && snapshot.loadFileAsString() == contents;
        };
        const auto discardForNew = [&] {
            fixture->showNewProject({}, folder);
            juce::AlertWindow* prompt = nullptr;
            if (!dispatchWindowMessagesUntil([&] {
                prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                return prompt && prompt->getName() == tr("Unsaved Changes");
            })) return false;
            prompt->triggerButtonClick(tr("Discard"));
            return dispatchWindowMessagesUntil([&] { return fixture->newProjectWindow && !fixture->confirming; });
        };
        if (!discardForNew()) return fail("discard before cancel");
        fixture->newProjectWindow->exitModalState(0);
        if (!dispatchWindowMessagesUntil([&] { return !fixture->newProjectWindow; }) || !preserved())
            return fail("recovery after cancellation");
        if (!discardForNew()) return fail("discard before retry");
        auto* form = dynamic_cast<NewProjectView*>(fixture->newProjectWindow->getContentComponent());
        if (!form) return fail("replacement form");
        NewProjectDraft draft {"Replacement", folder};
        draft.templateFile = folder.getChildFile("Missing.udaw");
        form->createProject(draft);
        if (!preserved() || draft.file().exists()) return fail("recovery after failed creation");
        draft.templateFile = juce::File{};
        form->createProject(draft);
        if (fixture->projectFile != draft.file() || fixture->replacementState() == oldState || snapshot.exists() ||
            !dispatchWindowMessagesUntil([&] { return !fixture->newProjectWindow; }))
            return fail("recovery after successful retry");
    }
    const juce::TemporaryFile blocked(".tmp");
    if (!blocked.getFile().replaceWithText("Not a folder")) return false;
    const auto acknowledge = [&](const juce::String& title, bool expectSaveAs) {
        auto* prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!prompt || prompt->getName() != tr(title) || !prompt->getButton(tr("OK")) ||
            (expectSaveAs && !prompt->getButton(tr("Save As...")))) return false;
        setStatus("Routine notice");
        if (!prompt->isVisible() || (appPreferences.notificationPosition == AppPreferences::NotificationPosition::off &&
            toast.isVisible())) return false;
        prompt->triggerButtonClick(tr("OK"));
        return dispatchWindowMessagesUntil([this] { return recordingRecoveryDialogs == 0; });
    };
    using Position = AppPreferences::NotificationPosition;
    for (const auto mode : {Position::top, Position::bottom, Position::transport, Position::off})
    {
        const juce::ScopedValueSetter position(appPreferences.notificationPosition, mode);
        toast.hide();
        writeProject(blocked.getFile().getChildFile(projectFiles::manifest), {});
        if (!waitForProjectSaveTest() || !acknowledge("Save Project", true) || projectFile != original)
            return fail("blocked destination warning");
        applyFinishedTake({}, {}, false, false, true);
        if (!acknowledge("Recording", false)) return fail("recording warning");
    }
   #endif
    const auto copy = original.getParentDirectory().getSiblingFile("Save As").getChildFile(projectFiles::manifest);
    const auto temporaryFolder = original.getParentDirectory().getSiblingFile("Rename before");
    const auto renamedFolder = temporaryFolder.getSiblingFile("Rename after");
    if (temporaryFolder.createDirectory().failed() ||
        !ProjectFolderSaveView::testFolderRename(temporaryFolder, renamedFolder.getFileName()) ||
        temporaryFolder.exists() || !renamedFolder.isDirectory() ||
        ProjectFolderSaveView::testFolderRename(renamedFolder, original.getParentDirectory().getFileName()))
        return fail("rename folder");
    session.updateProjectSettings("Saved as a new project", false);
    writeProject(copy, {}, true);
    if (!projectSaveSpinner.isVisible() || saveButton.isVisible()) return false;
    session.updateProjectSettings("Edited while saving", false);
    session.togglePlayback();
    const juce::ScopeGuard stopPlayback{[this] { session.stop(); }};
    if (!waitForProjectSaveTest() || !saveButton.getToggleState() || projectSaveSpinner.isVisible() || !saveButton.isVisible() ||
        !waitForRecoverySaveTest()) return fail("save during playback");
    Session recovered;
    ProjectLoadInfo recovery;
    if (recovered.openProject(recoveryFile(), &recovery).isNotEmpty() || recovery.recoveryTarget != copy ||
        recovered.projectMemo() != "Edited while saving") return fail("late edit recovery");
    session.stop();
    Session saved;
    const auto recent = recentProjects();
    if (projectFile != copy || saved.openProject(copy).isNotEmpty() || saved.projectMemo() != "Saved as a new project" ||
        recent.empty() || recent.front() != copy ||
        fileToast.lastMessage() != juce::String::fromUTF8("Saved \xe2\x80\x9cSave As\xe2\x80\x9d"))
        return fail("copy contents, recents or confirmation");
    session.updateProjectSettings("Saved again in the new project", false);
    saveButton.onClick();
    if (!waitForProjectSaveTest() || original.loadFileAsString() != originalContents || saved.openProject(copy).isNotEmpty() ||
        saved.projectMemo() != "Saved again in the new project") return fail("resave the copy");
    return true;
}

#if JUCE_WINDOWS
bool Editor::testUnsavedAutoLooperQuit()
{
    showAutoLooper();
    struct TestInput final : CaptureInput
    {
        void read(float* output, int frames, double) noexcept override { std::fill_n(output, frames, .25f); }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
    };
    const RecordRoute route {0, 0, std::make_shared<TestInput>()};
    looperSession.setMonitoring({route});
    if (looperSession.startAutoLooper(route, 0, 1).isNotEmpty()) return false;
    juce::AudioBuffer<float> output(2, 512);
    const auto tick = [&] {
        looperSession.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, 512, {});
    };
    tick();
    requestQuit();
    if (!quitAfterLooperTake) return false;
    tick();
    updateAutoLooper();

    const auto dispatchUntil = [](const auto& ready) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < 2000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else juce::Thread::sleep(1);
        }
        return ready();
    };
    if (!dispatchUntil([&] {
            auto* prompt = juce::Component::getCurrentlyModalComponent();
            return prompt && prompt->getName() == tr("Unsaved Auto Looper takes");
        })) return false;
    juce::Component::getCurrentlyModalComponent()->exitModalState(0);
    if (!dispatchUntil([&] { return !confirming; })) return false;

    Session::RecordingReport recovered;
    recovered.recoveredAudio.add(recoveryFile().getSiblingFile("Take.wav").getFullPathName());
    showRecoveredAudio(recovered);
    requestQuit();
    if (!quitAfterRecordingRecovery || recordingRecoveryDialogs != 1 || confirming ||
        !dispatchUntil([&] {
            auto* prompt = juce::Component::getCurrentlyModalComponent();
            return prompt && prompt->getName() == tr("Recovered recording audio");
        })) return false;
    juce::Component::getCurrentlyModalComponent()->exitModalState(1);
    if (!dispatchUntil([&] {
            auto* prompt = juce::Component::getCurrentlyModalComponent();
            return prompt && prompt->getName() == tr("Unsaved Auto Looper takes");
        }) || quitAfterRecordingRecovery || recordingRecoveryDialogs != 0 ||
        !hasUnsavedAutoLooperTakes() || looperSession.hasRecording())
        return false;
    juce::Component::getCurrentlyModalComponent()->exitModalState(0);
    if (!dispatchUntil([&] { return !confirming; }) || !hasUnsavedAutoLooperTakes()) return false;
    const auto takeTempo = looperSession.arrangement().bpm;
    {
        const juce::ScopedValueSetter differentTempo(bar.bpm, takeTempo == 98.0 ? 110.0 : 98.0);
        syncAutoLooperTempo();
        if (looperSession.arrangement().bpm != takeTempo) return false;
    }
    savedLooperTakeState = looperSaveState();
    looperSession.setAutoLooperGain(0, looperSession.getAutoLooperGains()[0]);
    looperSession.setClickSettings(looperSession.getClickSettings());
    if (hasUnsavedAutoLooperTakes()) return false;
    looperSession.setAutoLooperGain(0, 0.25f);
    if (!hasUnsavedAutoLooperTakes()) return false;
    savedLooperTakeState = looperSaveState();
    looperSession.setClick(!looperSession.clickEnabled());
    if (!hasUnsavedAutoLooperTakes()) return false;
    savedLooperTakeState = looperSaveState();
    auto profile = looperSession.getClickSettings();
    profile.volume = profile.volume == 50 ? 75 : 50;
    looperSession.setClickSettings(profile);
    if (!hasUnsavedAutoLooperTakes()) return false;
    savedLooperTakeState = looperSaveState();
    auto transport = autoLooper().transportSettings(false);
    transport.passes = transport.passes == 1 ? 2 : 1;
    autoLooper().setTransport(transport);
    if (!hasUnsavedAutoLooperTakes()) return false;
    looperSession.clearAutoLooper();
    autoLooperWindow->closeButtonPressed();
    return !hasUnsavedAutoLooperTakes();
}
#endif

bool Editor::testQueuedTakeSave()
{
    const auto file = recoveryRoot.getParentDirectory().getChildFile("Queued Take").getChildFile(projectFiles::manifest);
    if (session.saveProject(file, true, projectView(), nullptr, {}, ProjectSaveMode::portable).isNotEmpty() ||
        !openProject(file))
        return false;
    session.updateProjectSettings("Initial save snapshot", false);
    writeProject(file, {});
    if (!writingProject) return false;
    session.updateProjectSettings("Completed take while saving", false);
    saveAfterPendingWrite = true;

    struct TestInput final : CaptureInput
    {
        void read(float* output, int frames, double) noexcept override { std::fill_n(output, frames, .25f); }
        double delaySeconds() const noexcept override { return 0; }
        bool available() const noexcept override { return true; }
    };
    const auto inputTrack = session.addTrack();
    const auto error = inputTrack < 0 ? juce::String("could not create fixture track")
                                       : session.record({{inputTrack, 0, std::make_shared<TestInput>()}}, 0);
    if (error.isNotEmpty())
    {
        std::fprintf(stderr, "Queued take test: %s\n", error.toRawUTF8());
        return false;
    }
    const auto stop = juce::ScopeGuard{[this] {
        std::vector<int> ignored;
        if (session.hasRecording()) session.finishRecording(ignored);
    }};
    if (enabledCommand(appShortcuts) || enabledCommand(helpShortcuts))
    {
        std::fputs("Keyboard shortcuts must be unavailable during recording.\n", stderr);
        return false;
    }
    if (!waitForProjectSaveTest() || saveAfterPendingWrite)
    {
        std::fputs("Queued take test: the second save did not complete.\n", stderr);
        return false;
    }
    Session saved;
    const auto openError = saved.openProject(file, nullptr, {}, true);
    if (openError.isNotEmpty() || saved.projectMemo() != "Completed take while saving")
    {
        std::fprintf(stderr, "Queued take test: reopen error '%s', saved memo '%s', status '%s'.\n",
            openError.toRawUTF8(), saved.projectMemo().toRawUTF8(), toast.lastMessage().toRawUTF8());
        return false;
    }
    return true;
}

bool Editor::testRecovery()
{
    const auto original = projectFile;
    session.updateProjectSettings("Recovered from autosave", false);
    refreshDirty();
    lastRecoveryCheck = juce::Time::getMillisecondCounter() - 16000;
    updateRecovery();
    if (!waitForRecoverySaveTest() || !recoveryFile().existsAsFile())
        return false;
    const auto legacy = recoveryRoot.getChildFile("Autosave.mydaw");
    {
        Editor second(recoveryRoot.getParentDirectory().getChildFile("Preferences.json"));
        second.devices.closeAudioDevice();
        if (second.availableRecovery())
            return false;
        if (second.session.saveProject(legacy).isNotEmpty() || !second.availableRecovery())
            return false;
        auto tone = std::make_shared<AudioSource>();
        tone->name = "Recovery playback";
        tone->rate = 48000;
        tone->samples.setSize(1, 48000);
        tone->samples.clear();
        int placed = -1;
        if (second.session.pasteClip({tone, 0, 0, 1}, second.session.addTrack(), 0, placed).isNotEmpty())
            return false;
        second.session.updateProjectSettings("Routine snapshot", false);
        second.updateRecovery(true);
        if (!second.recoveryJob || second.recoveryFolder.exists()) return false;
        second.clearRecovery();
        second.finishRecoverySave();
        if (second.recoveryJob || second.recoveryFolder.exists()) return false;
        second.lastRecoveryCheck = juce::Time::getMillisecondCounter() - 16000;
        second.updateRecovery();
        if (!second.recoveryJob || !second.recoveryJob->prepared || second.recoveryJob->immediate) return false;
        second.session.togglePlayback();
        second.finishRecoverySave();
        second.updateRecovery();
        if (!second.session.isPlaying() || second.recoveryJob || second.recoveryFile().exists()) return false;
        second.session.stop();
        second.session.updateProjectSettings("Edited before idle", false);
        second.updateRecovery();
        if (!second.recoveryJob || !second.waitForRecoverySaveTest() ||
            juce::JSON::parse(second.recoveryFile()).getProperty("memo", {}).toString() != "Edited before idle")
            return false;
        second.session.togglePlayback();
        second.session.updateProjectSettings("Second project", false);
        second.updateRecovery(true);
        if (!second.session.isPlaying() || !second.recoveryJob || !second.recoveryJob->immediate) return false;
        second.session.updateProjectSettings("Newest unnamed take", false);
        second.updateRecovery(true);
        if (!second.waitForRecoverySaveTest() || !second.recoveryFile().existsAsFile() || second.recoveryFile() == recoveryFile())
            return false;
        second.session.stop();
        const auto manifest = juce::JSON::parse(second.recoveryFile());
        if (manifest.getProperty("memo", {}).toString() != "Newest unnamed take") return false;
        const auto available = second.availableRecovery();
        if (!available || available->file != legacy)
            return false;
        second.deleteRecovery(available->file);
    }
    const auto available = availableRecovery();
    if (!available || available->file == recoveryFile() || !recoveryFile().existsAsFile())
        return false;
    deleteRecovery(available->file);
    Session saved;
    if (saved.openProject(original).isNotEmpty() || saved.projectMemo() == session.projectMemo())
        return false;
    session.updateProjectSettings("Newer autosave", false);
    updateRecovery(true);
    const auto fallback = Session::previousProjectFile(recoveryFile());
    if (!waitForRecoverySaveTest() || !fallback.existsAsFile() ||
        !recoveryFile().replaceWithText(R"({"version":2,"clips":[],"tracks":false})"))
        return false;
    const auto goodFallback = fallback.loadFileAsString();
    openRecovery({recoveryFile(), {}});
    if (projectFile != original || !saveButton.getToggleState() || session.projectMemo() != "Recovered from autosave")
        return false;
    #if JUCE_WINDOWS
    {
        const auto locked = CreateFileW(recoveryFile().getFullPathName().toWideCharPointer(), GENERIC_READ,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (locked == INVALID_HANDLE_VALUE) return false;
        const juce::ScopeGuard close{[&] { CloseHandle(locked); }};
        updateRecovery(true);
        if (!waitForRecoverySaveTest() || recoveryFallback != recoveryFile() || goodFallback != fallback.loadFileAsString())
            return false;
        auto* prompt = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!prompt || prompt->getName() != tr("Save Project") || !prompt->getButton(tr("OK")) ||
            !prompt->getButton(tr("Save As...")) || recordingRecoveryDialogs != 1)
        {
            std::fputs("Missing warning for the locked recovery file.\n", stderr);
            return false;
        }
        prompt->triggerButtonClick(tr("OK"));
        if (!dispatchWindowMessagesUntil([this] { return recordingRecoveryDialogs == 0; })) return false;
    }
    #endif
    updateRecovery(true);
    if (!waitForRecoverySaveTest() || recoveryFallback != juce::File{} ||
        goodFallback != fallback.loadFileAsString() || saved.openProject(recoveryFile()).isNotEmpty())
        return false;
    saveButton.onClick();
    if (!waitForProjectSaveTest()) return false;
    return !recoveryFile().existsAsFile() && !saveButton.getToggleState() &&
           saved.openProject(original).isEmpty() && saved.projectMemo() == session.projectMemo() &&
           testStartupRecoveryOffer();
}

bool Editor::testRelinkedRecovery(const juce::File& base)
{
    const auto original = base.getChildFile(projectFiles::manifest);
    const auto snapshot = recoveryRoot.getChildFile(juce::Uuid().toString()).getChildFile(projectFiles::autosave);
    const juce::TemporaryFile source(".wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = source.getFile().createOutputStream();
        const auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000)
                                                   .withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> samples(1, 512);
        samples.clear();
        if (!writer || !writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples()))
            return false;
    }
    Session fixture;
    if (fixture.saveProject(original).isNotEmpty() || fixture.importAudio(source.getFile(), 0).isNotEmpty() ||
        fixture.saveProject(snapshot, true, {}, nullptr, original).isNotEmpty())
        return false;
    const auto assets = Session::projectAudioFiles(snapshot);
    const auto moved = base.getChildFile("Relink");
    if (assets.size() != 1 || moved.createDirectory().failed() ||
        !assets.begin()->second.moveFileTo(moved.getChildFile(assets.begin()->second.getFileName())))
        return false;
    ProjectLoadInfo missing;
    if (fixture.openProject(snapshot, &missing).isEmpty() || missing.missingAudio == juce::File{})
        return false;
    const auto available = availableRecovery();
    if (!available || available->file != snapshot)
        return false;
    // Switch owners while the outgoing worker still owns its destination.
    session.updateProjectSettings("Outgoing edit", false);
    updateRecovery(true);
    while (recoveryJob && recoveryJob->prepared) advanceRecoverySave();
    if (!recoveryThread.joinable()) return false;
    const auto incoming = snapshot.loadFileAsString();
    openRecovery(*available, moved);
    if (!claimedRecovery || claimedRecovery->file != snapshot || projectFile != original ||
        session.snapshot().size() != 1 || !waitForRecoverySaveTest() || recoveryFile().exists() ||
        incoming.isEmpty() || snapshot.loadFileAsString() != incoming)
        return false;
    writeProject(original, {});
    if (!waitForProjectSaveTest()) return false;
    return !claimedRecovery && !snapshot.existsAsFile() && !availableRecovery() &&
           fixture.openProject(original).isEmpty() && fixture.snapshot().size() == 1;
}

bool Editor::waitForProjectSaveTest()
{
   #if JUCE_WINDOWS
    const auto start = juce::Time::getMillisecondCounter();
    while (writingProject && juce::Time::getMillisecondCounter() - start < 8000)
    {
        MSG message {};
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        else juce::Thread::sleep(1);
    }
   #endif
    return !writingProject;
}

bool Editor::waitForRecoverySaveTest()
{
    const auto start = juce::Time::getMillisecondCounter();
    while ((recoveryJob || recoverySaveRequested) && juce::Time::getMillisecondCounter() - start < 8000)
    {
        finishRecoverySave();
        if (recoverySaveRequested) updateRecovery();
        if (recoveryJob) juce::Thread::sleep(1);
    }
    return !recoveryJob && !recoverySaveRequested;
}

bool Editor::testStartupRecoveryOffer()
{
   #if JUCE_WINDOWS
    const auto broken = recoveryRoot.getParentDirectory().getChildFile("Broken").getChildFile("Project.mydaw");
    const auto snapshot = recoveryRoot.getChildFile("Autosave.mydaw");
    Session fixture;
    if (fixture.saveProject(broken).isNotEmpty() || fixture.saveProject(broken).isNotEmpty() ||
        !broken.replaceWithText("unreadable manifest") || fixture.saveProject(snapshot).isNotEmpty())
        return false;
    const auto cleanup = juce::ScopeGuard{[&] { deleteRecovery(snapshot); }};
    const auto dispatchUntil = [](const auto& ready) {
        const auto start = juce::Time::getMillisecondCounter();
        while (!ready() && juce::Time::getMillisecondCounter() - start < 1000)
        {
            MSG message {};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            else
                juce::Thread::sleep(1);
        }
        return ready();
    };
    const auto modalNamed = [](const juce::String& name) {
        const auto* component = juce::Component::getCurrentlyModalComponent();
        return component != nullptr && component->getName() == name;
    };
    openProject(broken, true);
    offerRecovery(true);
    if (!dispatchUntil([&] { return modalNamed(tr("Open the previous project save?")); }))
        return false;
    juce::Component::getCurrentlyModalComponent()->exitModalState(0);
    if (!dispatchUntil([&] { return modalNamed("Recover autosave"); }))
        return false;
    juce::Component::getCurrentlyModalComponent()->exitModalState(0);
    return dispatchUntil([&] { return !confirming; }) && snapshot.existsAsFile();
   #else
    return true;
   #endif
}
}
