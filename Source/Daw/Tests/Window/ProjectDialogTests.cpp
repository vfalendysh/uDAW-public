#include "../../Editor/Editor.h"
#include "../../DrummerView.h"
#include "../../InitialSetupView.h"
#include "../../NewProjectView.h"
#include "../../ProjectBrowser.h"
#include "FindSettingsControl.h"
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
#if JUCE_WINDOWS
int Editor::testDialogPlacement(const juce::File& fixture)
{
    const auto owner = static_cast<HWND>(getTopLevelComponent()->getPeer()->getNativeHandle());
    const auto monitor = MonitorFromWindow(owner, MONITOR_DEFAULTTONULL);
    MONITORINFO info {};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return 154;
    const auto check = [&](const juce::String& title) {
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!dialog || !dialog->getPeer()) return false;
        const auto handle = static_cast<HWND>(dialog->getPeer()->getNativeHandle());
        RECT bounds {};
        const auto valid = dialog->getName() == title && GetWindowRect(handle, &bounds) &&
            MonitorFromWindow(handle, MONITOR_DEFAULTTONULL) == monitor &&
            bounds.left >= info.rcWork.left && bounds.right <= info.rcWork.right &&
            bounds.top >= info.rcWork.top && bounds.bottom <= info.rcWork.bottom;
        juce::Component::SafePointer<juce::DialogWindow> lifetime(dialog);
        dialog->closeButtonPressed();
        // The native test runs synchronously before JUCE can dispatch deferred modal deletion.
        lifetime.deleteAndZero();
        return valid;
    };
    showNewProject();
    if (!check(tr("New Project"))) return 155;
    showNewProject(fixture);
    if (!check(tr("New from Template"))) return 156;
    showProjectBrowser();
    if (!check(tr("Project Browser"))) return 157;
    runCommand(appSettings);
    if (!check(tr("uDAW Settings"))) return 158;
    showProjectSettings();
    if (!check(menuCaption("Project settings"))) return 159;
    showTrackSettings(0);
    if (!check(tr("Track Settings"))) return 160;
    showTrackSettings(-1);
    if (!check(tr("Master Settings"))) return 161;
    showAutoLooper();
    showAutoLooperSettings();
    if (!check(tr("Looper Settings"))) return 162;
    autoLooperWindow->closeButtonPressed();
    showSaveMilestone();
    if (!check(tr("Save Milestone"))) return 163;
    if (timeline.selected < 0) timeline.select(0, 0);
    repeatAudioClip();
    if (!check(tr("Repeat Clip"))) return 164;
    showAudioStretch();
    auto* stretch = juce::Component::getCurrentlyModalComponent();
    auto* mode = stretch ? findSettingsControl<juce::ComboBox>(*stretch, tr("Stretch by")) : nullptr;
    auto* value = stretch ? findSettingsControl<juce::TextEditor>(*stretch, tr("Value")) : nullptr;
    if (mode == nullptr || value == nullptr) return 165;
    value->giveAwayKeyboardFocus();
    mode->setSelectedId(3, juce::sendNotificationSync);
    const auto selected = value->getHighlightedRegion();
    const auto valueSelected = !selected.isEmpty() && selected.getLength() == value->getText().length();
    return check(tr("Time Stretch")) && valueSelected ? 0 : 165;
}
#endif

bool Editor::testInitialSetupDialog()
{
    const auto failed = [](const char* stage) {
        std::fprintf(stderr, "Initial setup test: %s\n", stage);
        return false;
    };
    runCommand(fileInitialSetup);
    auto* live = initialSetupWindow ? dynamic_cast<InitialSetupView*>(initialSetupWindow->getContentComponent()) : nullptr;
    if (!live) return failed("menu entry");

    const juce::TemporaryFile folder(".workspace");
    const RecordingDevices::Catalog inputs{{{"Interface", {"Mic", "Line", "Left", "Right"}}}, "Interface"};
    const InitialSetupDraft::Playback output{"Windows Audio", "Speakers"};
    InitialSetupView setup({folder.getFile(), {}, {}, output}, inputs, {output});
    std::optional<InitialSetupDraft> saved;
    setup.save = [&](const InitialSetupDraft& value) { saved = value; return juce::String{}; };
    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_INITIAL_SETUP_SCREENSHOT", {});
    const auto capture = [&](const juce::String& suffix) {
        if (!juce::File::isAbsolutePath(screenshot)) return true;
        const juce::File requested(screenshot);
        const auto destination = suffix.isEmpty() ? requested
            : requested.getSiblingFile(requested.getFileNameWithoutExtension() + suffix + ".png");
        auto file = destination.createOutputStream();
        return file && file->setPosition(0) && file->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(setup.createComponentSnapshot(setup.getLocalBounds()), *file);
    };
    auto* next = findSettingsControl<juce::TextButton>(setup, "Next");
    auto* back = findSettingsControl<juce::TextButton>(setup, "Back");
    if (!next || !back || !next->isVisible() || back->isVisible() || !capture("-welcome")) return failed("welcome");
    const auto size = setup.getLocalBounds();
    next->onClick();
    auto* artist = findSettingsControl<juce::TextEditor>(setup, "Artist / author");
    auto* location = findSettingsControl<juce::TextEditor>(setup, "Workspace folder");
    if (!artist || !location || !artist->getParentComponent()->getParentComponent()->isVisible() || !back->isVisible() ||
        setup.getLocalBounds() != size)
        return failed("workspace step");
    location->setText("relative", false);
    next->onClick();
    if (next->getButtonText() != "Next" || saved) return failed("invalid folder");
    location->setText(folder.getFile().getFullPathName(), false);
    location->onTextChange();
    artist->setText("Fixture artist", false);
    if (!capture("-workspace")) return failed("workspace capture");
    next->onClick();
    if (next->getButtonText() != "Save" || setup.getLocalBounds() != size) return failed("audio devices step");
    back->onClick();
    if (artist->getText() != "Fixture artist" || next->getButtonText() != "Next") return failed("back navigation");
    next->onClick();
    auto* device = findSettingsControl<juce::ComboBox>(setup, "Input device");
    auto* mode = findSettingsControl<juce::ComboBox>(setup, "Recording mode");
    auto* inheritInput = findSettingsControl<juce::ToggleButton>(setup, "Use this input for new audio tracks");
    if (!device || !mode || !inheritInput || inheritInput->getToggleState() || device->getNumItems() != 2)
        return failed("device list");
    device->setSelectedId(2, juce::sendNotificationSync);
    mode->setSelectedId(2, juce::sendNotificationSync);
    auto* channel = findSettingsControl<juce::ComboBox>(setup, "Stereo input");
    if (!channel || channel->getNumItems() != 7) return failed("channel list");
    channel->setSelectedId(duplicateInputStart + 2, juce::dontSendNotification);
    inheritInput->setToggleState(true, juce::dontSendNotification);
    if (!capture({})) return failed("audio devices capture");
    next->onClick();
    if (!saved || saved->folder != folder.getFile() || saved->artist != "Fixture artist" ||
        saved->input != RecordingInput{"Interface", 2, true, true} || saved->output != output || !saved->useDefaultRecordingInput)
        return failed("submitted defaults");

    #if JUCE_WINDOWS
    auto* liveNext = findSettingsControl<juce::TextButton>(*live, "Next");
    auto* startProject = findSettingsControl<juce::ToggleButton>(*live, "Start a new project after setup");
    if (!liveNext || !startProject) return failed("new project option");
    const auto dialogBounds = initialSetupWindow->getBounds();
    liveNext->onClick();
    liveNext->onClick();
    if (liveNext->getButtonText() != "Save" || initialSetupWindow->getBounds() != dialogBounds)
        return failed("dialog geometry");
    live->save = [](const InitialSetupDraft&) { return juce::String{}; };
    startProject->setToggleState(true, juce::dontSendNotification);
    liveNext->onClick();
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1000;
    while (!newProjectWindow && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        MSG message;
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        else juce::Thread::sleep(1);
    }
    if (!closeTestNewProjectDialog()) return failed("new project handoff");
    #else
    initialSetupWindow->exitModalState(0);
    #endif
    return true;
}

bool Editor::testNewProjectDialog()
{
    if (!newProjectButton.isVisible() || !enabledCommand(fileNewProject))
    {
        std::fprintf(stderr, "New project after restart: visible %d, confirming %d, recovery available %d, loading %d.\n",
                     newProjectButton.isVisible(), confirming, availableRecovery().has_value(), projectOpenJob != nullptr);
        return false;
    }
    newProjectButton.onClick();
    if (!closeTestNewProjectDialog())
        return false;
    const juce::TemporaryFile sandbox(".udaw-test");
    const auto parent = sandbox.getFile();
    if (!parent.createDirectory().wasOk())
        return false;
    const juce::ScopeGuard cleanup{[&] {
        if (parent.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory)))
            parent.deleteRecursively();
    }};
    const NewProjectDraft draft {"New Session", parent, 112.5, {6, 8}};
    if (NewProjectDraft{"..", parent}.create().isEmpty() || draft.create().isNotEmpty() ||
        !draft.file().hasFileExtension(".udaw"))
        return false;
    const auto modified = draft.file().getLastModificationTime();
    Session reopened;
    ProjectLoadInfo reopenedInfo;
    if (draft.create().isEmpty() || reopened.openProject(draft.file(), &reopenedInfo).isNotEmpty() ||
        reopened.canUndo() || !reopenedInfo.view.snap)
        return false;
    const auto created = reopened.arrangement();
    const ProjectAudioRates starterRates {96000, 88200, 44100, 24};
    SongMetadata starterMetadata;
    starterMetadata.set(SongField::title, "Recording sketch");
    const RecordingInput preferred{"Interface", 2, true, true};
    const NewProjectDraft starter {"Audio Session", parent, 95, {4, 4}, starterRates, {}, ProjectStarter::recording,
                                   "Practice recording", starterMetadata, preferred};
    const NewProjectDraft midi {.name = "MIDI Session", .parent = parent, .starter = ProjectStarter::midi};
    auto midiProject = std::make_unique<Session>();
    if (midi.create().isNotEmpty() || midiProject->openProject(midi.file()).isNotEmpty()) return false;
    const auto midiArrangement = midiProject->arrangement();
    if (midiArrangement.tracks.size() != 1 || !midiArrangement.midiClips.empty() ||
        !midiArrangement.tracks.front().isMidi || midiArrangement.tracks.front().synth != SynthSettings::preset(5))
        return false;
    SongMetadata defaults;
    defaults.set(SongField::title, "Default title");
    defaults.set(SongField::artist, "Default artist");
    defaults.set(SongField::genre, "Instrumental");
    auto expectedMetadata = defaults;
    expectedMetadata.set(SongField::title, starterMetadata[SongField::title]);
    const NewProjectDraft fromTemplate {.name = "Audio Take 2", .parent = parent, .templateFile = starter.file(), .metadata = defaults};
    Session copied;
    ProjectLoadInfo templateInfo;
    if (starter.create().isNotEmpty() || copied.openProject(starter.file(), &templateInfo).isNotEmpty() || !templateInfo.view.snap) return false;
    templateInfo.view.snap = false;
    if (copied.saveProject(starter.file(), true, templateInfo.view).isNotEmpty() ||
        copied.openProject(starter.file(), &templateInfo).isNotEmpty() || templateInfo.view.snap ||
        fromTemplate.create().isNotEmpty() || copied.openProject(fromTemplate.file(), &templateInfo).isNotEmpty() ||
        !templateInfo.view.snap || copied.canUndo() || copied.audioRates() != starterRates ||
        copied.projectMemo() != starter.memo || copied.projectSongMetadata() != expectedMetadata ||
        copied.arrangement().bpm != 95 || copied.arrangement().tracks.size() != 1 ||
        copied.arrangement().tracks.front().inputDevice != preferred.device ||
        copied.arrangement().tracks.front().inputChannel != preferred.channel ||
        !copied.arrangement().tracks.front().stereoInput || !copied.arrangement().tracks.front().duplicateInput ||
        copied.arrangement().tracks.front().monitor)
        return false;
    const auto testDialog = [&](const juce::File& source) {
        const auto fromFile = source != juce::File{};
        NewProjectView form(parent, source, 0.0, defaults);
        auto* name = findSettingsControl<juce::TextEditor>(form, "Project name");
        auto* location = findSettingsControl<SettingsPanel>(form, "Project location");
        const auto* setup = findSettingsControl<SettingsPanel>(form, fromFile ? "Template" : "Project setup");
        auto* destination = findSettingsControl<juce::Label>(form, "Destination");
        auto* badge = findSettingsControl<TrackBadgeButton>(form);
        auto* tabs = findSettingsControl<juce::TabbedComponent>(form);
        const auto button = [&form](const char* caption) -> juce::TextButton* {
            for (auto* child : form.getChildren())
                if (auto* control = dynamic_cast<juce::TextButton*>(child); control && control->getButtonText() == caption)
                    return control;
            return nullptr;
        };
        if (!fromFile)
        {
            const auto* type = findSettingsControl<juce::ComboBox>(form, "Project type");
            if (!type || type->getNumItems() != 3 || type->getText() != "Empty Project" ||
                type->getItemText(1) != "Recording Session" || type->getItemText(2) != "MIDI Project")
                return false;
            const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_NEW_PROJECT_SCREENSHOT", {});
            if (juce::File::isAbsolutePath(screenshot))
            {
                auto file = juce::File(screenshot).createOutputStream();
                if (!file || !file->setPosition(0) || file->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *file))
                    return false;
            }
        }
        auto* create = button("Create");
        const auto* cancel = button("Cancel");
        constexpr auto pad = SettingsPanel::padding;
        if (!name || !location || !setup || !destination || !badge || !tabs || !create || !cancel || button("Next") || button("Back") ||
            !location->isVisible() || !setup->isVisible() || setup->getY() - location->getBottom() != pad ||
            badge->getWidth() != trackBadgeSize || tabs->getNumTabs() != (fromFile ? 1 : 2) ||
            name->getX() != SettingsPanel::labelWidth + 2 * pad || name->getHeight() != SettingsPanel::rowHeight ||
            create->getWidth() != settingsButtonWidth || create->getHeight() != settingsFooterHeight ||
            create->getX() - cancel->getRight() != pad || form.getHeight() - create->getBottom() != pad)
            return false;
        std::optional<NewProjectDraft> submitted;
        form.createProject = [&](const NewProjectDraft& value) {
            submitted = value;
            return juce::String{};
        };
        create->onClick();
        if (submitted) return false;
        const juce::String projectName = fromFile ? "Template Fixture" : "Project Fixture";
        name->setText(projectName, false);
        name->onTextChange();
        if (destination->getText() != NewProjectDraft{projectName, parent}.file().getFullPathName()) return false;
        if (!fromFile)
        {
            auto* tempo = findSettingsControl<juce::TextEditor>(form, "Tempo");
            auto* working = findSettingsControl<juce::ComboBox>(form, "Working rate");
            auto* recording = findSettingsControl<juce::ComboBox>(form, "Recording rate");
            auto* exportRate = findSettingsControl<juce::ComboBox>(form, "Export rate");
            auto* bits = findSettingsControl<juce::ComboBox>(form, "Recording bit depth");
            auto* scroll = findSettingsControl<juce::Viewport>(form);
            if (!tempo || !working || !recording || !exportRate || !bits || !scroll ||
                findSettingsControl<juce::TextEditor>(*tabs->getCurrentContentComponent(), "Project memo") ||
                working->getSelectedId() != 48000 || recording->getSelectedId() != 48000 ||
                exportRate->getSelectedId() != 1 || bits->getSelectedId() != 32) return false;
            const auto height = form.getHeight();
            form.setSize(form.getWidth(), 300);
            if (!scroll->getVerticalScrollBar().isVisible() || create->getBottom() != form.getHeight() - pad) return false;
            tempo->setText("20", false);
            create->onClick();
            if (submitted) return false;
            tempo->setText("95", false);
            working->setSelectedId(starterRates.working, juce::dontSendNotification);
            recording->setSelectedId(starterRates.recording, juce::dontSendNotification);
            exportRate->setSelectedId(starterRates.exportRate, juce::dontSendNotification);
            bits->setSelectedId(starterRates.recordingBits, juce::dontSendNotification);
            tabs->setCurrentTabIndex(1);
            auto* notesScroll = findSettingsControl<juce::Viewport>(*tabs->getCurrentContentComponent());
            auto* memo = findSettingsControl<juce::TextEditor>(*tabs->getCurrentContentComponent(), "Project memo");
            auto* title = findSettingsControl<juce::TextEditor>(form, "Song title");
            auto* artist = findSettingsControl<juce::TextEditor>(form, "Artist / author");
            if (!memo || !notesScroll || !notesScroll->getVerticalScrollBar().isVisible() || !title || !artist ||
                title->getText() != defaults[SongField::title] ||
                artist->getText() != defaults[SongField::artist]) return false;
            memo->setText(starter.memo, false);
            title->setText(starterMetadata[SongField::title], false);
            const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_NEW_PROJECT_METADATA_SCREENSHOT", {});
            if (juce::File::isAbsolutePath(screenshot))
            {
                form.setSize(form.getWidth(), height);
                auto file = juce::File(screenshot).createOutputStream();
                if (!file || !file->setPosition(0) || file->truncate().failed() ||
                    !juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *file))
                    return false;
            }
        }
        create->onClick();
        if (!submitted || submitted->parent != parent || submitted->name != projectName || submitted->templateFile != source ||
            submitted->create().isNotEmpty()) return false;
        const auto result = std::make_unique<Session>();
        return result->openProject(submitted->file()).isEmpty() && result->audioRates() == starterRates &&
            result->projectMemo() == starter.memo && result->projectSongMetadata() == expectedMetadata &&
            result->arrangement().bpm == 95;
    };
    if (!testDialog({}) || !testDialog(starter.file()))
        return false;
    const auto library = parent.getChildFile("Library");
    AppPreferences browserPreferences(parent.getChildFile("Browser.json"));
    std::vector<juce::File> expected;
    for (int i = 0; i < 13; ++i)
    {
        const auto name = "Session " + juce::String(i);
        // The oldest three fall out of Recent. Cover a direct path and both folder formats.
        const auto file = i == 12 ? draft.file() : i == 0 ? library.getChildFile(name + ".udaw")
            : library.getChildFile(name).getChildFile(i == 1 ? projectFiles::legacyManifest : projectFiles::manifest);
        if (file != draft.file() && (file.getParentDirectory().createDirectory().failed() ||
            !draft.file().copyFileTo(file))) return false;
        if (!browserPreferences.rememberProject(file)) return false;
        expected.push_back(file);
    }
    const auto recent = browserPreferences.read().recentProjects;
    if (recent.size() != 10 || recent.front() != draft.file()) return false;
    ProjectBrowser browser(recent, library);
    auto* projects = findSettingsControl<SettingsPanel>(browser, "Projects");
    auto* details = findSettingsControl<juce::TextEditor>(browser, "Project details");
    auto* sort = findSettingsControl<juce::ComboBox>(browser, "Sort projects");
    auto* list = findSettingsControl<juce::ListBox>(browser);
    if (!projects || !details || !sort || !list || list->getParentComponent() != projects ||
        list->getRowHeight() != SettingsPanel::rowHeight || !list->getListBoxModel() || list->getListBoxModel()->getNumRows() != 13)
        return false;
    for (int i = 0; i < 13; ++i)
    {
        list->selectRow(i);
        const auto path = juce::StringArray::fromLines(details->getText())[2];
        if (std::erase(expected, juce::File(path)) != 1) return false;
    }
    if (!expected.empty() || browserPreferences.read().recentProjects != recent) return false;
    sort->setSelectedId(2, juce::sendNotificationSync);
    list->selectRow(0);
    if (!details->getText().startsWith("New Session"))
        return false;
    const auto changed = library.getChildFile("Session 0.udaw");
    if (Session::renameProject(changed, "A changed project name").isNotEmpty()) return false;
    // Sorting is entirely in memory, including the selected row and its details.
    sort->setSelectedId(1, juce::sendNotificationSync);
    sort->setSelectedId(2, juce::sendNotificationSync);
    list->selectRow(0);
    if (!details->getText().startsWith("New Session")) return false;
    browser.browseFolder(library);
    list->selectRow(0);
    if (!details->getText().startsWith("A changed project name")) return false;
    const auto other = parent.getChildFile("Other library");
    if (other.createDirectory().failed() || !draft.file().copyFileTo(other.getChildFile("Another.udaw"))) return false;
    browser.browseFolder(other);
    if (list->getListBoxModel()->getNumRows() != 11 || browserPreferences.read().recentProjects != recent) return false;
    for (int i = 0; i < 11; ++i)
    {
        list->selectRow(i);
        const auto file = juce::File(juce::StringArray::fromLines(details->getText())[2]);
        if (!file.isAChildOf(other) && std::find(recent.begin(), recent.end(), file) == recent.end()) return false;
    }
    ExportSettingsView exportForm(48000, {}, true, true);
    exportForm.setSize(exportForm.getWidth(), 300);
    auto* exportScroll = findSettingsControl<juce::Viewport>(exportForm);
    if (!exportScroll || !exportScroll->getVerticalScrollBar().isVisible())
        return false;
    auto* range = findSettingsControl<SettingsPanel>(*exportScroll, "Export range");
    if (!range || range->getBottom() != exportScroll->getViewedComponent()->getHeight())
        return false;
    bool previewStarted = false, previewStopped = false, songPlaying = false, songStopped = false;
    float previewLevel = 1.0f;
    DrummerView drummer(DrummerOptions{}, 13);
    drummer.setSize(drummer.getWidth(), 300);
    auto* drummerFrame = findSettingsControl<SettingsPanel>(drummer, "Performance");
    auto* drummerScroll = drummerFrame ? findSettingsControl<juce::Viewport>(*drummerFrame) : nullptr;
    if (!drummerScroll || !drummerScroll->getVerticalScrollBar().isVisible() ||
        drummerScroll->getBounds() != drummerFrame->contentBounds())
        return false;
    auto* startBar = findSettingsControl<juce::Slider>(drummer, "First bar");
    auto* barCount = findSettingsControl<juce::Slider>(drummer, "Bars");
    auto* fillTrack = findSettingsControl<juce::ToggleButton>(drummer, "Fill to end of longest track");
    auto* playPreview = findSettingsControl<TransportButton>(drummer, "Play");
    auto* stopPreview = findSettingsControl<TransportButton>(drummer, "Stop");
    if (!startBar || !barCount || !fillTrack || !playPreview || !stopPreview || stopPreview->isEnabled() ||
        playPreview->getHeight() != TransportLayout::buttonHeight)
        return false;
    startBar->setValue(3, juce::sendNotificationSync);
    fillTrack->setToggleState(true, juce::dontSendNotification);
    fillTrack->onClick();
    if (barCount->isEnabled() || barCount->getValue() != 10) return false;
    drummer.onPreview = [&](DrummerView& view, const DrummerOptions& options) {
        previewStarted = options.firstBar == 3 && options.bars == 10;
        view.beginPreview([&] { previewStopped = true; }, [] { return true; });
        view.finishPreview(true);
    };
    playPreview->onClick();
    if (!previewStarted || playPreview->isEnabled() || !stopPreview->isEnabled()) return false;
    stopPreview->onClick();
    fillTrack->setToggleState(false, juce::dontSendNotification);
    fillTrack->onClick();
    if (!previewStopped || !playPreview->isEnabled() || stopPreview->isEnabled() ||
        !barCount->isEnabled() || barCount->getValue() != DrummerOptions{}.bars)
        return false;
    auto* level = findSettingsControl<juce::Slider>(drummer, "Preview level (%)");
    if (!level || !findSettingsControl<juce::ToggleButton>(drummer, "Play with song")) return false;
    drummer.onSongPreview = [&](DrummerView&, const DrummerOptions&, float) { return songPlaying = true; };
    drummer.songIsPlaying = [&] { return songPlaying; };
    drummer.toggleSongPlayback = [&] { songPlaying = !songPlaying; };
    drummer.stopSongPlayback = [&](bool rewind) { songStopped = rewind; songPlaying = false; };
    drummer.setSongLevel = [&](float gain) { previewLevel = gain; };
    playPreview->onClick();
    if (!songPlaying || !stopPreview->isEnabled() || !playPreview->getToggleState()) return false;
    level->setValue(45, juce::sendNotificationSync);
    if (std::abs(previewLevel - 0.45f) > 1.0e-6f) return false;
    playPreview->onClick();
    if (songPlaying || playPreview->getToggleState() || !stopPreview->isEnabled()) return false;
    playPreview->onClick();
    stopPreview->onClick();
    if (songPlaying || !songStopped || stopPreview->isEnabled()) return false;
    playPreview->onClick();
    drummer.finishSongPreview(false);
    if (songPlaying || stopPreview->isEnabled() || !playPreview->isEnabled()) return false;
    playPreview->onClick();
    if (!songPlaying || !stopPreview->isEnabled()) return false;
    stopPreview->onClick();
    return modified == draft.file().getLastModificationTime() && created.tracks.empty() &&
        created.bpm == draft.tempo && created.signature == draft.signature;
}
}
