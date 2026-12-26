#include "../../Editor/Editor.h"
#include "../../StemSeparationView.h"
#include "../StemSeparationFixture.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testStemSeparationWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Stem separation window: %s\n", check); return false; };
    using stemSeparation::View;
    const auto original = session.arrangement();
    if (original.clips.empty()) return fail("no source track for fixture");
    const auto track = original.clips.front().track;
    const auto source = stem_tests::Fixture::tone();
    int index = -1;
    if (session.pasteClip({source, 3.25, 0.125, 0.75}, track, 3.25, index).isNotEmpty())
        return fail("could not stage the source clip");
    const auto staged = session.arrangement();
    const auto& clip = staged.clips[static_cast<size_t>(index)];
    timeline.select(index, track);
    midiEdited();
    auto fixture = std::make_shared<stem_tests::Fixture>();
    const auto originalPython = stemSeparationPython;
    stemSeparationPython = fixture->python();
    stemSeparationTestRun = [fixture](const auto& args, const auto& cancelled) {
        using stemSeparation::Execution;
        if (args.size() != 7 || args[3] == "-c") return fixture->run(args, cancelled);
        const auto status = juce::File(args[6]);
        if (!status.replaceWithText("torch")) return Execution::failed;
        fixture->entered = true;
        const auto start = juce::Time::getMillisecondCounter();
        while (fixture->hold && !cancelled && juce::Time::getMillisecondCounter() - start < 6000)
            juce::Thread::sleep(5);
        if (cancelled) return Execution::cancelled;
        if (fixture->fail || fixture->hold) return Execution::failed;
        const auto interpreter = juce::File(args[4]).getChildFile("Scripts/python.exe");
        if (interpreter.getParentDirectory().createDirectory().failed() || interpreter.create().failed())
            return Execution::failed;
        fixture->missingDependency = false;
        return Execution::succeeded;
    };
    const auto restoreBackend = juce::ScopeGuard{[&] {
        fixture->hold = false;
        stemSeparationTestRun = {};
        stemSeparationPython = originalPython;
    }};
    const auto dialog = []() -> juce::DialogWindow* {
        auto* window = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        return window && window->getComponentID() == "stem-separation-window" ? window : nullptr;
    };
    const auto closeTestWindow = juce::ScopeGuard{[&] { if (auto* window = dialog()) window->exitModalState(0); }};
    const auto get = [&](const char* id) -> juce::Component* {
        const auto find = [&](auto&& self, juce::Component& item) -> juce::Component* {
            if (item.getComponentID() == id) return &item;
            for (auto* child : item.getChildren())
                if (auto* control = self(self, *child)) return control;
            return nullptr;
        };
        auto* window = dialog();
        auto* view = window ? window->getContentComponent() : nullptr;
        return view ? find(find, *view) : nullptr;
    };
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(get(id)); };
    const auto enabled = [&](const char* id) { auto* item = button(id); return item && item->isEnabled(); };
    const auto click = [&](const char* id) {
        auto* item = button(id);
        if (!item || !item->isEnabled()) return false;
        item->onClick();
        return true;
    };
    const auto capture = [&](const char* name) {
        auto* content = dialog()->getContentComponent();
        const auto bounds = [&](const char* id) {
            auto* item = get(id);
            return item ? content->getLocalArea(item, item->getLocalBounds()) : juce::Rectangle<int>{};
        };
        const auto python = bounds("stem-python"), browse = bounds("stem-browse"), packages = bounds("stem-packages"),
                   output = bounds("stem-model-choice"), model = bounds("stem-model"), policy = bounds("stem-policy"),
                   apply = bounds("stem-apply"),
                   cancel = bounds("stem-cancel"), audition = bounds("stem-audition-original"), stems = bounds("stem-audition-stems");
        if (python.getHeight() != SettingsPanel::rowHeight || packages.getHeight() != SettingsPanel::rowHeight ||
            model.getHeight() != SettingsPanel::rowHeight || policy.getHeight() != SettingsPanel::rowHeight ||
            browse.getY() != python.getY() || browse.getX() - python.getRight() != SettingsPanel::padding ||
            packages.getY() - python.getBottom() != SettingsPanel::padding ||
            output.getHeight() != SettingsPanel::rowHeight || output.getX() != python.getX() ||
            output.getY() - packages.getBottom() != SettingsPanel::padding ||
            model.getY() - output.getBottom() != SettingsPanel::padding ||
            python.getX() != packages.getX() || python.getX() != model.getX() || python.getX() != policy.getX() ||
            audition.getX() != policy.getX() || audition.getY() != stems.getY() ||
            stems.getX() - audition.getRight() != SettingsPanel::padding ||
            apply.getWidth() != settingsButtonWidth || apply.getHeight() != settingsFooterHeight ||
            cancel.getWidth() != settingsButtonWidth || cancel.getHeight() != settingsFooterHeight ||
            apply.getY() != cancel.getY() || apply.getX() - cancel.getRight() != SettingsPanel::padding ||
            content->getWidth() - apply.getRight() != SettingsPanel::padding ||
            content->getHeight() - apply.getBottom() != SettingsPanel::padding)
            return false;
        const auto capturePath = juce::SystemStats::getEnvironmentVariable("UDAW_STEM_SEPARATION_SCREENSHOTS", {});
        if (juce::File::isAbsolutePath(capturePath))
        {
            const juce::File folder(capturePath);
            if (folder.createDirectory().failed()) return false;
            auto stream = folder.getChildFile(name).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(content->getLocalBounds()), *stream))
                return false;
            const auto log = [&](const char* control, juce::Rectangle<int> area) {
                std::fprintf(stderr, "%s %s bounds %d,%d %dx%d\n", name, control,
                             area.getX(), area.getY(), area.getWidth(), area.getHeight());
            };
            log("client", content->getLocalBounds());
            log("Python field", python);
            log("Browse", browse);
            log("Model choice", output);
            log("Original audition", audition);
            log("Stems audition", stems);
            log("Apply", apply);
            log("Cancel", cancel);
        }
        return true;
    };
    if (!enabledCommand(editSeparateStems)) return fail("the Audio Edits command was disabled");
    fixture->missingDependency = true;
    runCommand(editSeparateStems);
    if (!dispatchWindowMessagesUntil([&] {
            return enabled("stem-download") && button("stem-download")->getButtonText() == tr("Install packages");
        }) || enabled("stem-separate") || fixture->downloads != 0 || !capture("stem-packages.png"))
        return fail("missing dependencies did not offer the explicit installation action");
    const auto progress = [&] { return dynamic_cast<juce::TextButton*>(findChildWithID("stem-install-progress")); };
    const auto installInBackground = [&] {
        fixture->hold = true;
        fixture->entered = false;
        return click("stem-download") && dispatchWindowMessagesUntil([&] { return fixture->entered.load(); }) &&
            enabled("stem-background") && button("stem-background")->isShowing() && enabled("stem-stop") &&
            button("stem-stop")->getX() - button("stem-background")->getRight() == SettingsPanel::padding &&
            capture("install.png") && click("stem-background") &&
            dispatchWindowMessagesUntil([&] {
                return !dialog() && !isCurrentlyBlockedByAnotherModalComponent() && progress() &&
                    progress()->getButtonText().contains("PyTorch");
            }) && !stretchBusy && !enabledCommand(editSeparateStems);
    };
    if (!installInBackground() || !progress()->isShowing()) return fail("background setup did not unblock the arrangement");
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_INSTALL_STATUS", {});
    if (path.isNotEmpty())
    {
        juce::FileOutputStream out{juce::File(path)};
        if (!juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), out)) return false;
    }
    keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    if (!stemSeparationCancel || stemSeparationCancel->load()) return fail("arrangement Escape stopped setup");
    progress()->onClick();
    if (!dialog() || progress() || !click("stem-stop") ||
        !dispatchWindowMessagesUntil([&] { return !stemSeparationCancel && enabled("stem-check"); }))
        return fail("restoring and stopping a hidden installation failed");
    fixture->fail = true;
    if (!installInBackground()) return fail("background retry failed");
    fixture->hold = false;
    if (!dispatchWindowMessagesUntil([&] { return !stemSeparationCancel && !progress() && !stemWindow; }) ||
        stemSeparationPython != fixture->python()) return fail("failed setup left the editor blocked");
    fixture->fail = false;
    timeline.select(index, track);
    runCommand(editSeparateStems);
    if (!dispatchWindowMessagesUntil([&] { return enabled("stem-download"); }) || !installInBackground())
        return fail("retry after a background failure failed");
    session.renameTrack(track, "Editing during setup");
    fixture->hold = false;
    if (!dispatchWindowMessagesUntil([&] { return !stemSeparationCancel && !progress() && !stemWindow; }) ||
        stemSeparationPython == fixture->python() || !session.undo() || session.snapshot() != staged.clips)
        return fail("editing during installation lost the setup or affected clips");
    stemSeparationPython = fixture->python();
    timeline.select(index, track);
    runCommand(editSeparateStems);
    if (!dispatchWindowMessagesUntil([&] { return enabled("stem-check"); })) return fail("could not reopen setup");
    const auto postInstallRevision = session.revision();
    if (!click("stem-check")) return fail("could not retry setup");
    if (!dispatchWindowMessagesUntil([&] { return enabled("stem-download"); }) || enabled("stem-separate") ||
        !capture("stem-setup.png") || fixture->downloads != 0 || fixture->sixDownloads != 0)
        return fail("the first-use preflight or setup layout failed");
    if (!click("stem-download") || !dispatchWindowMessagesUntil([&] { return enabled("stem-separate"); }) ||
        fixture->downloads != 1)
        return fail("the explicit download flow did not enable separation");

    fixture->hold = true;
    fixture->entered = false;
    if (!click("stem-separate") || !dispatchWindowMessagesUntil([&] { return fixture->entered.load(); }) ||
        !click("stem-stop") || !dispatchWindowMessagesUntil([&] { return !stretchBusy && enabled("stem-separate"); }) ||
        session.arrangement().midiClips != staged.midiClips || session.snapshot() != staged.clips ||
        session.revision() != postInstallRevision || enabled("stem-apply"))
        return fail("stopping separation changed the project or yielded results");

    fixture->entered = false;
    if (!click("stem-separate") || !dispatchWindowMessagesUntil([&] { return fixture->entered.load(); }))
        return fail("could not exercise a project change during processing");
    session.renameTrack(track, "Stale stem source");
    fixture->hold = false;
    if (!dispatchWindowMessagesUntil([&] { return !stretchBusy; }) || enabled("stem-apply") || enabled("stem-separate") ||
        session.snapshot() != staged.clips || !click("stem-cancel") ||
        !dispatchWindowMessagesUntil([&] { return !dialog() && !stemWindow; }) || !session.undo())
        return fail("a stale separation remained actionable");

    timeline.select(index, track);
    const auto playingAtOpen = session.isPlaying();
    const auto initialPosition = session.position();
    session.seek(0);
    if (!playingAtOpen) session.togglePlayback();
    runCommand(editSeparateStems);
    if (!dispatchWindowMessagesUntil([&] { return enabled("stem-separate"); }) || !click("stem-separate") ||
        !dispatchWindowMessagesUntil([&] { return enabled("stem-apply"); }) || !session.isPlaying())
        return fail("processing interrupted the transport or failed to stage results");
    if (!click("stem-audition-original") ||
        !dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio() && !session.isPlaying(); }) ||
        !click("stem-audition-stems") ||
        !dispatchWindowMessagesUntil([&] { return button("stem-audition-stems")->getToggleState(); }) ||
        button("stem-audition-original")->getToggleState() || !capture("stem-results.png") ||
        session.snapshot() != staged.clips)
        return fail("the Original/Stems audition did not switch exclusively");
    auto* output = dynamic_cast<juce::ComboBox*>(get("stem-model-choice"));
    if (!output || output->getSelectedId() != 1 || !output->isItemEnabled(2))
        return fail("four stems were not the default or six stems were unavailable");
    output->setSelectedId(2, juce::sendNotificationSync);
    if (enabled("stem-apply") || !dispatchWindowMessagesUntil([&] { return enabled("stem-download"); }) ||
        enabled("stem-separate") || fixture->sixDownloads != 0 || button("stem-audition-stems")->getToggleState() ||
        enabled("stem-audition-stop") || session.isPreviewingAudio() || !capture("stem-six-setup.png"))
        return fail("changing models did not invalidate the four-stem result and check the separate cache");
    if (!click("stem-download") || !dispatchWindowMessagesUntil([&] { return enabled("stem-separate"); }) ||
        fixture->sixDownloads != 1 || fixture->downloads != 1 || !click("stem-separate") ||
        !dispatchWindowMessagesUntil([&] { return enabled("stem-apply"); }))
        return fail("the six-stem model could not be prepared and run independently");
    if (!click("stem-audition-stems") ||
        !dispatchWindowMessagesUntil([&] { return button("stem-audition-stems")->getToggleState(); }) ||
        !session.isPreviewingAudio() || session.isPlaying() || !capture("stem-six-results.png"))
        return fail("the six-stem audition or result layout failed");
    auto* choice = dynamic_cast<juce::ComboBox*>(get("stem-policy"));
    if (!choice) return fail("the commit policy was unavailable");
    choice->setSelectedId(2, juce::sendNotificationSync);
    if (!click("stem-apply") || !dispatchWindowMessagesUntil([&] { return !dialog() && !stemWindow; }))
        return fail("could not apply the stem group");
    const auto result = session.arrangement();
    const auto& group = result.tracks[static_cast<size_t>(track + 1)];
    if (result.tracks.size() != staged.tracks.size() + stemSeparation::tracksNeeded(stemSeparation::Model::six) || group.mix.muted || !group.isGroup ||
        result.clips.size() != staged.clips.size() + stemSeparation::sixOutputs.size() ||
        !result.clips[static_cast<size_t>(index)].muted || result.clips[static_cast<size_t>(index)].source != clip.source)
        return fail("Apply did not retain the source and enable its aligned stem group");
    if (!result.tracks[static_cast<size_t>(track + 5)].name.endsWith(tr("Guitar")) ||
        !result.tracks[static_cast<size_t>(track + 6)].name.endsWith(tr("Piano")))
        return fail("the six-stem group omitted Guitar or Piano");
    runCommand(editUndo);
    if (session.snapshot() != staged.clips) return fail("Apply did not make one Undo entry");
    runCommand(editRedo);
    if (session.snapshot() != result.clips) return fail("Redo did not restore the six stems");
    if (!session.undo() || !session.undo() || session.snapshot() != original.clips)
        return fail("the fixture did not restore the original arrangement");
    if (session.isPlaying() != playingAtOpen) session.togglePlayback();
    session.seek(initialPosition);
    timeline.select(0, original.clips.front().track);
    midiEdited();
   #endif
    return true;
}
}
