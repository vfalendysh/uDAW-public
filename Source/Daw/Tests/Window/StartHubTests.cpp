#include "../../Editor/Editor.h"
#include "../../NewProjectView.h"
#include "../../StartHubView.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"

#if JUCE_WINDOWS
#include <cstdio>

namespace studio::app
{
using startHub::StartHubView;

namespace
{
juce::TextButton* findButton(juce::Component& root, const juce::String& caption)
{
    for (auto* child : root.getChildren())
    {
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->getButtonText() == caption)
            return button;
        if (auto* button = findButton(*child, caption)) return button;
    }
    return nullptr;
}

bool measureButton(juce::TextButton& button, const juce::Component& root, int expectedHeight, bool log)
{
    const auto hit = root.getLocalArea(&button, button.getLocalBounds());
    if (hit.getHeight() != expectedHeight || !root.getLocalBounds().contains(hit) ||
        !button.hitTest(1, 1) || !button.hitTest(button.getWidth() - 2, button.getHeight() - 2))
        return false;

    const auto image = button.createComponentSnapshot(button.getLocalBounds());
    if (!image.isValid()) return false;
    const auto caption = button.findColour(juce::TextButton::textColourOffId);
    auto ink = juce::Rectangle<int>{};
    for (int y = 3; y < image.getHeight() - 3; ++y)
        for (int x = 4; x < image.getWidth() - 4; ++x)
        {
            const auto pixel = image.getPixelAt(x, y);
            const auto distance = std::abs(int(pixel.getRed()) - int(caption.getRed())) +
                                  std::abs(int(pixel.getGreen()) - int(caption.getGreen())) +
                                  std::abs(int(pixel.getBlue()) - int(caption.getBlue()));
            if (distance <= 36) ink = ink.getUnion({x, y, 1, 1});
        }
    if (log)
        std::fprintf(stderr, "Start Hub geometry %s: hit [%d,%d %dx%d], letters [%d,%d %dx%d] in button\n",
                     button.getButtonText().toRawUTF8(), hit.getX(), hit.getY(), hit.getWidth(), hit.getHeight(),
                     ink.getX(), ink.getY(), ink.getWidth(), ink.getHeight());
    return !ink.isEmpty() && std::abs(ink.getCentreY() - hit.getHeight() / 2) <= 4;
}
}

bool Editor::testStartHub(const juce::File& expectedProject)
{
    const auto failed = [](const char* stage) {
        std::fprintf(stderr, "Start Hub test: %s\n", stage);
        return false;
    };
    const auto sandbox = recoveryRoot.getParentDirectory();
    if (!sandbox.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)) ||
        !expectedProject.isAChildOf(sandbox.getParentDirectory()))
        return failed("test sandbox");
    if (!dispatchWindowMessagesUntil([] { return dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent()) != nullptr; }))
        return failed("startup recovery offer");
    auto* recovery = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
    if (recovery->getName() != "Recover autosave" || startHubWindow || projectFile != expectedProject)
        return failed("restored project precedes hub");
    recovery->triggerButtonClick("Keep for Later");
    if (!dispatchWindowMessagesUntil([this] { return startHubWindow != nullptr; }))
        return failed("startup hub");

    auto* view = dynamic_cast<StartHubView*>(startHubWindow->getContentComponent());
    if (!view) return failed("hub content");
    const auto revision = session.revision();
    const auto modified = projectFile.getLastModificationTime();
    const auto openLastProject = preferences.read().settings.autoOpenLastProject;
    const auto button = [&](const char* caption) { return findButton(*view, tr(caption)); };
    const auto reopen = [&] {
        runCommand(fileStartHub);
        view = startHubWindow ? dynamic_cast<StartHubView*>(startHubWindow->getContentComponent()) : nullptr;
        return view != nullptr;
    };
    const auto activate = [&](const char* caption) {
        auto* target = button(caption);
        if (!target || !target->isShowing() || !target->isEnabled() || !target->getWantsKeyboardFocus()) return false;
        target->onClick();
        return true;
    };
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_START_HUB_SCREENSHOTS", {});
    const auto capturesEnabled = juce::File::isAbsolutePath(directory);
    const auto capture = [&](const char* name) {
        if (!capturesEnabled) return true;
        const auto folder = juce::File(directory);
        if (folder.createDirectory().failed()) return false;
        auto stream = folder.getChildFile(name).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(startHubWindow->createComponentSnapshot(startHubWindow->getLocalBounds()), *stream);
    };
    for (const auto* name : {"Open recent", "New Project", "New from Template", "Playback", "Recover autosave", "First lesson", "Close"})
    {
        auto* control = button(name);
        if (!control || !control->isEnabled() || !control->getWantsKeyboardFocus() ||
            !measureButton(*control, *view, control == button("Close") ? settingsFooterHeight : SettingsPanel::rowHeight, capturesEnabled))
            return failed(name);
    }
    const auto* recent = button("Open recent");
    const auto* fresh = button("New Project");
    const auto* fromTemplate = button("New from Template");
    const auto* playback = button("Playback");
    constexpr auto gutter = SettingsPanel::padding;
    if (fresh->getX() - recent->getRight() != gutter || fromTemplate->getX() - fresh->getRight() != gutter ||
        playback->getY() - recent->getBottom() != gutter || std::abs(recent->getWidth() - fromTemplate->getWidth()) > 1)
        return failed("hub gutters");
    startHubWindow->toFront(true);
    view->focusFirstLink();
    if (!dispatchWindowMessagesUntil([&] { return recent->hasKeyboardFocus(false); }))
        return failed("initial keyboard focus");
    const auto moveFocus = [](bool forward, const juce::Component* expected) {
        if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
            focused->moveKeyboardFocusToSibling(forward);
        return expected->hasKeyboardFocus(false);
    };
    if (!moveFocus(true, fresh) || !moveFocus(true, fromTemplate) || !moveFocus(false, fresh) || !moveFocus(false, recent) ||
        !capture("start-hub.png"))
        return failed("forward and reverse keyboard traversal");
    auto* lesson = button("First lesson");
    // Traverse to the lesson through the actual JUCE focus order.
    if (!moveFocus(true, fresh) || !moveFocus(true, fromTemplate) || !moveFocus(true, playback) ||
        !moveFocus(true, button("Recover autosave")) || !moveFocus(true, lesson) ||
        !static_cast<juce::Component*>(lesson)->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
        !dispatchWindowMessagesUntil([&] { return view->projectForTest() != nullptr; }) || !activate("Import Audio"))
        return failed("keyboard activation and import");
    const auto originalSample = view->projectForTest()->sample.getFile();
    if (!originalSample.existsAsFile() || !activate("Cancel") || originalSample.exists() ||
        !activate("First lesson") || !activate("Import Audio") || !activate("Restart lesson") ||
        view->projectForTest()->step != 0 || !activate("Import Audio"))
        return failed("cancel and restart");
    view->play = [](const Clip&) { return false; };
    if (!activate("Play") || view->projectForTest()->step != 1)
        return failed("failed playback must keep its step");
    Session previewSession;
    view->play = [&](const Clip& clip) {
        const auto rendered = Session::renderSoundPreview(Track{}, clip, previewSession.sampleRate(), 120);
        if (!rendered || !previewSession.previewAudio(rendered)) return false;
        juce::AudioBuffer<float> frames(2, 512);
        for (int block = 0; block < 20; ++block)
        {
            frames.clear();
            previewSession.audioDeviceIOCallbackWithContext(nullptr, 0, frames.getArrayOfWritePointers(), 2, frames.getNumSamples(), {});
            if (frames.getMagnitude(0, frames.getNumSamples()) > 0.001f)
            {
                previewSession.stopPreviewOf(*rendered);
                return !previewSession.isPreviewingAudio();
            }
        }
        return false;
    };
    if (!activate("Play") || view->projectForTest()->step != 2 ||
        !measureButton(*button("Split at playhead"), *view, SettingsPanel::rowHeight, capturesEnabled) ||
        !capture("start-hub-lesson.png"))
        return failed("play and capture split step");
    auto* playhead = findSettingsControl<juce::Slider>(*view, tr("Playhead"));
    if (!playhead || !playhead->isEnabled() || !playhead->getWantsKeyboardFocus())
        return failed("keyboard playhead");
    playhead->setValue(0, juce::dontSendNotification);
    if (!activate("Split at playhead") || view->projectForTest()->step != 2)
        return failed("split boundary");
    playhead->setValue(0.75, juce::dontSendNotification);
    if (!activate("Split at playhead") || view->projectForTest()->project.snapshot().size() != 2 || !activate("Export"))
        return failed("split and export");
    const auto output = view->projectForTest()->mix.getFile();
    if (output.getSize() <= 44 || !activate("Done") || output.exists() || !activate("Close"))
        return failed("complete and clean up practice WAV");
    if (!dispatchWindowMessagesUntil([this] { return startHubWindow == nullptr; }))
        return failed("dismiss hub");
    if (!reopen() || !activate("Recover autosave") || !dispatchWindowMessagesUntil([&] {
            recovery = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            return recovery != nullptr;
        }) || recovery->getName() != "Recover autosave")
        return failed("hub recovery re-offer");
    recovery->triggerButtonClick("Keep for Later");
    if (!dispatchWindowMessagesUntil([this] { return !confirming && startHubWindow == nullptr; }))
        return failed("leave snapshot for later");

    const auto setup = devices.getAudioDeviceSetup();
    const auto deviceType = devices.getCurrentAudioDeviceType();
    const auto savedSettings = preferences.read().settings;
    if (!reopen() || !activate("Playback") ||
        !dispatchWindowMessagesUntil([this] { return preferencesWindow != nullptr; }))
        return failed("hub playback settings handoff");
    auto* tabs = findSettingsControl<juce::TabbedComponent>(*preferencesWindow->getContentComponent());
    if (!tabs || tabs->getCurrentTabIndex() != static_cast<int>(AppSettingsView::Page::playback) ||
        devices.getAudioDeviceSetup() != setup || devices.getCurrentAudioDeviceType() != deviceType)
        return failed("current playback setup");
    preferencesWindow->closeButtonPressed();
    if (!dispatchWindowMessagesUntil([this] { return preferencesWindow == nullptr && startHubWindow == nullptr; }) ||
        devices.getAudioDeviceSetup() != setup || devices.getCurrentAudioDeviceType() != deviceType ||
        preferences.read().settings != savedSettings)
        return failed("close playback without changing device");
    if (projectFile != expectedProject || session.revision() != revision ||
        projectFile.getLastModificationTime() != modified || preferences.read().settings.autoOpenLastProject != openLastProject)
        return failed("existing project and preference");

    const auto parent = sandbox.getChildFile("Template Workflow");
    if (parent.createDirectory().failed()) return failed("template directories");
    const auto templateFile = parent.getChildFile("Template Source").getChildFile(projectFiles::manifest);
    constexpr auto trackName = "Start Hub Template Track";
    Session fixture;
    const auto track = fixture.addTrack();
    if (track < 0) return failed("template track");
    fixture.renameTrack(track, trackName);
    if (fixture.saveProject(templateFile).isNotEmpty()) return failed("write template fixture");
    const auto originalTemplate = templateFile.getLastModificationTime();
    const auto destination = parent.getChildFile("From Start Hub").getChildFile(projectFiles::manifest);
    templateChoiceForTest = std::pair{templateFile, parent};
    if (!reopen() || !activate("New from Template") ||
        !dispatchWindowMessagesUntil([this] { return newProjectWindow != nullptr; }))
        return failed("hub template handoff");
    auto* form = dynamic_cast<NewProjectView*>(newProjectWindow->getContentComponent());
    if (!form) return failed("template form");
    auto* name = findSettingsControl<juce::TextEditor>(*form, tr("Project name"));
    auto* folder = findSettingsControl<juce::TextEditor>(*form, tr("Parent folder"));
    auto* create = findButton(*form, tr("Create"));
    if (!name || !folder || !create || folder->getText() != parent.getFullPathName())
        return failed("template form constrained to fixture");
    const auto realCreate = std::move(form->createProject);
    form->createProject = [destination, templateFile, realCreate](const NewProjectDraft& draft) {
        if (draft.file() != destination || draft.templateFile != templateFile)
            return;
        return realCreate(draft);
    };
    name->setText("From Start Hub", false);
    name->onTextChange();
    create->onClick();
    const auto tracks = session.arrangement().tracks;
    return (projectFile == destination && destination.existsAsFile() && tracks.size() == 1 &&
            tracks.front().name == trackName && templateFile.getLastModificationTime() == originalTemplate &&
            expectedProject.getLastModificationTime() == modified &&
            devices.getAudioDeviceSetup() == setup && preferences.read().settings == savedSettings) ||
           failed("create and open disposable template project");
}
}
#endif
