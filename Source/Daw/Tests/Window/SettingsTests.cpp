#include "../../Editor/Editor.h"
#include "../../ProjectSettingsView.h"
#include "../../CommandPalette.h"
#include "../../PlayheadDisplay.h"
#include "../../OutputControlView.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testOutputControlDialog()
{
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_OUTPUT_CONTROL_SCREENSHOT", {});
    const auto pair = [](int first) { return juce::String(first) + juce::String::charToString(0x2013) + juce::String(first + 1); };
    juce::StringArray names;
    for (int channel = 1; channel <= 8; ++channel)
        names.add("Out " + juce::String(channel));
    juce::BigInteger active;
    active.setRange(0, 8, true);
    Arrangement project;
    for (const auto* name : {"Guitar", "Vocal", "Bass", "Drums"})
    {
        Track track;
        track.name = name;
        project.tracks.push_back(std::move(track));
    }
    using Point = OutputControl::Point;
    const auto guitar = project.tracks[0].id;
    const auto vocal = project.tracks[1].id;
    project.outputControl = {false, "Test output",
        {{0, 1.f, false, {{juce::Uuid::null(), Point::postPan}}},
         {2, 1.f, true, {{guitar, Point::preFader, .8f}, {vocal, Point::preFader, .45f}}},
         {4, .9f, false, {{juce::Uuid::null(), Point::preMasterEffects}}},
         {6, 1.f, false, {{vocal, Point::preFader, .9f}}}}};
    OutputControlView view(project, "Test output", "Test audio interface", names, active);
    const auto findControl = [](juce::Component& root, const juce::String& title) {
        juce::Array<juce::Component*> controls {&root};
        for (int i = 0; i < controls.size(); ++i)
        {
            auto* candidate = controls[i];
            if (candidate->getTitle() == title) return candidate;
            controls.addArray(candidate->getChildren());
        }
        return static_cast<juce::Component*>(nullptr);
    };
    const auto cell = [&](const char* source, int first) {
        return dynamic_cast<juce::TextButton*>(findControl(view, juce::String(source) + " / " + pair(first)));
    };
    auto* toggle = dynamic_cast<juce::ToggleButton*>(findControl(view, "Enable advanced output control"));
    auto* target = cell("Guitar", 7);
    if (!toggle || toggle->getToggleState() || !target || target->isEnabled()) return false;
    toggle->setToggleState(true, juce::dontSendNotification);
    toggle->onClick();

    int previousRight = -1;
    for (int first = 1; first <= 7; first += 2)
    {
        auto* connection = cell("Guitar", first);
        const auto* scroll = connection ? connection->findParentComponentOfClass<juce::Viewport>() : nullptr;
        if (!connection || !scroll || !connection->isEnabled() || connection->getHeight() != SettingsPanel::rowHeight ||
            !scroll->getViewArea().contains(connection->getBounds()) ||
            (previousRight >= 0 && connection->getX() - previousRight != SettingsPanel::padding))
            return false;
        previousRight = connection->getRight();
    }
    target->onClick();
    auto* popup = dynamic_cast<juce::CallOutBox*>(juce::Component::getCurrentlyModalComponent());
    if (!popup) return false;
    bool edited = false;
    {
        const juce::ScopeGuard dismiss{[popup] {
            popup->setVisible(false);
            popup->exitModalState(0);
        }};
        auto* tap = dynamic_cast<juce::ComboBox*>(findControl(*popup, "Signal point"));
        auto* level = dynamic_cast<juce::Slider*>(findControl(*popup, "Level (%)"));
        auto* balance = dynamic_cast<juce::Slider*>(findControl(*popup, "Balance"));
        if (!tap || !level || !balance || tap->getText() != "Off") return false;
        tap->setSelectedId(tap->getItemId(1), juce::dontSendNotification);
        tap->onChange();
        level->setValue(40, juce::sendNotificationSync);
        balance->setValue(-20, juce::sendNotificationSync);
        edited = target->getButtonText().contains("40%");
    }
    auto* click = cell("Metronome", 7);
    auto* outputLevel = dynamic_cast<juce::Slider*>(findControl(view, "Output level (%) / " + pair(7)));
    auto* apply = dynamic_cast<juce::TextButton*>(findControl(view, "Apply"));
    if (!edited || !click || !outputLevel || !apply) return false;
    click->onClick();
    outputLevel->setValue(85, juce::sendNotificationSync);
    OutputControl saved;
    view.onApply = [&](OutputControl control) {
        saved = std::move(control);
        return juce::String{};
    };
    apply->onClick();
    const std::vector<OutputControl::Source> expected {
        {vocal, Point::preFader, .9f}, {guitar, Point::preFader, .4f, -.2f}};
    if (!saved.enabled || saved.mixes.size() != 4 ||
        !std::equal(saved.mixes.begin(), saved.mixes.begin() + 3, project.outputControl.mixes.begin()) ||
        saved.mixes.back() != OutputControl::Mix{6, .85f, true, expected})
        return false;
    if (juce::File::isAbsolutePath(capture))
    {
        const juce::File file(capture);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *output))
            return false;
    }
    return true;
}

bool Editor::testPopupMenuAlignment()
{
    constexpr int width = 296, rowHeight = 22, rows = 4;
    auto& look = getLookAndFeel();
    const auto icon = menuDrawable(dawMenuGlyph(trackSettings));
    const auto render = [&](const std::array<juce::String, rows>& labels) {
        juce::Image image(juce::Image::RGB, width, rows * rowHeight, true);
        juce::Graphics graphics(image);
        graphics.fillAll(panel);
        for (int i = 0; i < rows; ++i)
        {
            juce::Graphics::ScopedSaveState state(graphics);
            look.drawPopupMenuItem(graphics, {0, i * rowHeight, width, rowHeight}, false, i != 3,
                                   i == 1, i == 2, i == 1 || i == 3, labels[static_cast<size_t>(i)],
                                   {}, i == 0 ? icon.get() : nullptr, nullptr);
        }
        return image;
    };
    const auto probe = render({"Track settings...", "Track settings...", "Track settings...", "Track settings..."});
    const auto textLeft = [&](int row) {
        const auto backdrop = probe.getPixelAt(200, row * rowHeight + rowHeight / 2);
        for (int x = 22; x < 180; ++x)
            for (int y = row * rowHeight + 3; y < (row + 1) * rowHeight - 3; ++y)
                if (probe.getPixelAt(x, y) != backdrop) return x;
        return -1;
    };
    const auto start = textLeft(0);
    if (start < 22 || textLeft(1) != start || textLeft(2) != start || textLeft(3) != start) return false;
    bool checked = false;
    for (int y = 2 * rowHeight + 3; y < 3 * rowHeight - 3; ++y)
        for (int x = 5; x < 21; ++x)
            checked |= probe.getPixelAt(x, y) != panel;
    if (!checked) return false;

    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_MENU_ALIGNMENT_SCREENSHOT", {});
    if (!juce::File::isAbsolutePath(screenshot)) return true;
    auto file = juce::File(screenshot).createOutputStream();
    return file && file->setPosition(0) && file->truncate().wasOk() &&
           juce::PNGImageFormat().writeImageToStream(render({"Track settings...", "Move to", "Top level (no folder)", "Output to"}), *file);
}

bool Editor::testCommandPalette()
{
    {
        int chosen = 0;
        const std::vector<CommandPalette::Choice> choices{{11, "Gain", "Pre-FX"}, {22, "Gain", "Post-FX"}};
        CommandPalette picker(choices, [&](int id) { chosen = id; });
        auto* field = findSettingsControl<juce::TextEditor>(picker, "Search commands");
        auto* list = findSettingsControl<juce::ListBox>(picker, "Commands");
        if (!field || !list || !list->getModel()) return false;
        field->setText("post gain", false);
        field->onTextChange();
        if (list->getModel()->getNumRows() != 1 || chosen != 0) return false;
        list->getModel()->returnKeyPressed(0);
        if (chosen != 22) return false;
    }
    const auto* action = shortcuts::find(viewCommandPalette);
    const shortcuts::Key defaultKey{'P', shortcuts::ctrl | shortcuts::shift};
    shortcuts::Profile previousBindings;
    previousBindings.overrides[viewFollow] = defaultKey;
    const auto restored = shortcuts::decode(shortcuts::encode(previousBindings));
    if (!action || restored != previousBindings || restored.keys(*action)[0] ||
        restored.match(defaultKey) != shortcuts::find(viewFollow) ||
        !keyPressed(juce::KeyPress(defaultKey.code, juce::ModifierKeys(defaultKey.modifiers), 0)))
        return false;

    auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* palette = dialog ? dynamic_cast<CommandPalette*>(dialog->getContentComponent()) : nullptr;
    if (!palette) return false;
    auto* search = findSettingsControl<juce::TextEditor>(*palette, "Search commands");
    auto* results = findSettingsControl<juce::ListBox>(*palette, "Commands");
    if (!search || !results || !results->getModel()) return false;
    const auto filter = [&](const juce::String& query) {
        search->setText(query, false);
        search->onTextChange();
        return results->getModel()->getNumRows();
    };
    if (filter("qzxjv91827") != 0 || results->getSelectedRow() != -1) return false;
    results->getModel()->returnKeyPressed(-1);
    if (!dialog->isCurrentlyModal() || filter("export mp3") < 1 || results->getSelectedRow() != 0 ||
        results->getModel()->getNameForRow(0) != "Export mix")
        return false;
    if (commandUnavailable(fileExport).isNotEmpty())
    {
        results->getModel()->returnKeyPressed(0);
        if (!dialog->isCurrentlyModal()) return false;
    }

    const auto screenshot = juce::SystemStats::getEnvironmentVariable("UDAW_COMMAND_PALETTE_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(screenshot))
    {
        filter("export");
        auto output = juce::File(screenshot).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(palette->createComponentSnapshot(palette->getLocalBounds()), *output))
            return false;
    }

    if (filter("transcribe track") != 1 || filter("unpin tracks") != 1) return false;
    if (filter("routing matrix") < 1 || results->getModel()->getNameForRow(0) != "Routing and monitoring: Routing matrix...")
        return false;
    const auto followed = checkedCommand(viewFollow);
    if (filter("fllw plyhd") < 1) return false;
    results->getModel()->returnKeyPressed(results->getSelectedRow());
    if (dialog->isCurrentlyModal() || followed == checkedCommand(viewFollow)) return false;
    runCommand(viewFollow);
    return checkedCommand(viewFollow) == followed;
}

namespace
{
bool testAudioReconnect()
{
    RecordingDevices::Reconnect events;
    if (events.due(20, false, false) || events.due(30, true, false) || events.due(590, true, false) ||
        events.due(1130, false, false) || events.due(1300, false, true) || !events.due(1350, false, false) ||
        events.due(2000, false, false) || events.due(0xffffff00u, true, true) || !events.due(400, false, false))
        return false;
    struct FakeManager
    {
        juce::AudioDeviceManager::AudioDeviceSetup current;
        int closes = 0, scans = 0, opens = 0;
        auto getAudioDeviceSetup() const { return current; }
        juce::String getCurrentAudioDeviceType() const { return "ASIO"; }
        void closeAudioDevice() { ++closes; }
        FakeManager* getCurrentDeviceTypeObject() { return this; }
        void scanForDevices() { ++scans; }
        bool getCurrentAudioDevice() const { return current.outputDeviceName.isNotEmpty(); }
        juce::String setAudioDeviceSetup(const juce::AudioDeviceManager::AudioDeviceSetup& setup, bool save)
        {
            ++opens;
            if (save || closes != opens || scans != opens) return "Unexpected device operation";
            if (opens == 1)
            {
                current = {};
                return "Can't create i/o buffers";
            }
            current = setup;
            return {};
        }
    } audio;
    audio.current.outputDeviceName = "Interface";
    audio.current.sampleRate = 48000;
    audio.current.bufferSize = 256;
    audio.current.outputChannels.setRange(2, 2, true);
    const auto original = audio.current;
    int releases = 0;
    PlaybackDevices::Retry retry;
    const auto release = [&] { ++releases; };
    if (retry.reopen(audio, true, release).isEmpty() || releases || audio.closes || audio.opens ||
        !retry.reopen(audio, false, release).contains("Can't create i/o buffers") ||
        retry.reopen(audio, false, release).isNotEmpty() || releases != 2 || audio.current != original) return false;

    const juce::String route = "ASIO: Interface";
    RecordingDevices::Catalog catalog;
    catalog.devices.push_back({route, {}, "Interface", false, "Can't create i/o buffers"});
    AppPreferences::Settings draft;
    draft.enabledInputs = juce::StringArray{route};
    draft.defaultRecordingInput = {route, 2, true, false};
    juce::AudioDeviceManager manager;
    AppSettingsView settings(draft, catalog, manager, [] {}, [] { return juce::String{}; });
    settings.showPage(AppSettingsView::Page::recording);
    auto* action = findSettingsControl<SettingsActionButton>(settings, "Reinitialize audio devices");
    auto* selected = findSettingsControl<RecordingInputView>(settings);
    auto* list = findSettingsControl<SettingsPanel>(settings, "Available devices");
    if (!action || !action->onClick || !action->getWantsKeyboardFocus() || !list || !selected ||
        action->getX() != list->getX() || action->getY() - list->getBottom() != SettingsPanel::padding ||
        action->getHeight() != settingsFooterHeight) return false;
    auto* check = findSettingsControl<juce::ToggleButton>(*list);
    if (!check || !check->getToggleState()) return false;
    check->setToggleState(false, juce::dontSendNotification);
    int attempts = 0;
    settings.onReconnect = [&](std::optional<RecordingDevices::Catalog>& updated) -> juce::String {
        updated = catalog;
        if (++attempts == 1) return "Can't create i/o buffers";
        updated->devices.front() = {route, {"1", "2", "3", "4"}, "Interface"};
        return {};
    };
    action->onClick();
    if (!action->isEnabled() || !findSettingsControl<juce::Label>(settings, "Can't create i/o buffers")) return false;
    action->onClick();
    check = findSettingsControl<juce::ToggleButton>(*list);
    if (attempts != 2 || !check || check->getToggleState() || check->getButtonText() != route ||
        !findSettingsControl<juce::Label>(settings, "Audio devices reinitialized.") ||
        selected->value() != draft.defaultRecordingInput) return false;
    std::fputs("Audio reconnect: blocked active take, retried failed setup, preserved channels and checkbox edits.\n", stderr);
    return true;
}
}

bool Editor::testSettingsDialog()
{
    if (preferencesWindow == nullptr || !testAudioReconnect())
        return false;
    auto* view = dynamic_cast<AppSettingsView*>(preferencesWindow->getContentComponent());
    if (view == nullptr)
        return false;
    juce::TabbedComponent* tabs = nullptr;
    for (auto* child : view->getChildren())
        if (auto* control = dynamic_cast<juce::TabbedComponent*>(child))
            tabs = control;
    if (tabs == nullptr || tabs->getTabNames() != juce::StringArray{"General", "UI", "Playback", "Recording", "Shortcuts", "Remote", "AI", "Metadata"})
        return false;
    constexpr auto padding = AppSettingsView::padding;
    if (tabs->getCurrentTabIndex() != 0 || tabs->getX() != padding || tabs->getY() != padding ||
        view->getWidth() - tabs->getRight() != padding)
        return false;
    const auto titles = juce::StringArray{"General Settings", "User Interface", "Audio Playback Device", "Recording Inputs",
        "Keyboard Shortcuts", "Remote Control", "AI Command Settings", "Default metadata"};
    constexpr int pageContentIndex = 3;
    const auto headerBottom = padding + trackBadgeSize;
    {
        AiSettingsView codexPage({});
        codexPage.setSize(724, codexPage.minimumContentHeight());
        auto* provider = findSettingsControl<juce::ComboBox>(codexPage, "AI provider");
        auto* apiKey = findSettingsControl<juce::TextEditor>(codexPage, "Provider API key");
        auto* model = findSettingsControl<juce::TextEditor>(codexPage, "Model ID");
        if (!provider || !apiKey || !model) return false;
        provider->setSelectedId(static_cast<int>(ai::Provider::codexCli) + 1, juce::sendNotificationSync);
        ai::Settings saved;
        if (apiKey->isEnabled() || !model->isEnabled() ||
            codexPage.save(saved, [] { return true; }).isNotEmpty() ||
            saved.provider != ai::Provider::codexCli || saved.model().isNotEmpty()) return false;
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_CODEX_SETTINGS_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(codexPage.createComponentSnapshot(codexPage.getLocalBounds()), *stream))
                return false;
        }
    }
    for (int i = 0; i < titles.size(); ++i)
    {
        const auto* page = tabs->getTabContentComponent(i);
        const auto* badge = dynamic_cast<const TrackBadgeButton*>(page->getChildComponent(0));
        const auto* title = dynamic_cast<const juce::Label*>(page->getChildComponent(1));
        const auto* description = dynamic_cast<const juce::Label*>(page->getChildComponent(2));
        const auto* content = page->getChildComponent(pageContentIndex);
        if (!badge || badge->getBounds() != juce::Rectangle<int>(padding, padding, trackBadgeSize, trackBadgeSize) ||
            !title || title->getText() != titles[i] || title->getX() != badge->getRight() + padding ||
            title->getY() != padding || title->getRight() != page->getWidth() - padding ||
            !description || description->getText().isEmpty() || description->getX() != title->getX() ||
            description->getY() != title->getBottom() || description->getBottom() != headerBottom || !content ||
            content->getX() != padding || content->getY() != headerBottom + padding ||
            content->getRight() != page->getWidth() - padding)
            return false;
    }
    const auto usesSettingsGrid = [padding](const SettingsPanel& section, const juce::Component* scrollBody = nullptr) {
        const auto* heading = dynamic_cast<const juce::Label*>(section.getChildComponent(0));
        if (!heading || heading->getPosition() != juce::Point<int>(padding, 0))
            return false;
        std::set<int> rows;
        const auto& body = scrollBody ? *scrollBody : section;
        const auto inset = scrollBody ? 0 : padding;
        const auto& children = body.getChildren();
        for (auto* field : children)
        {
            if (field == heading || !field->isVisible())
                continue;
            if (field->getX() < inset || field->getRight() > body.getWidth() - inset ||
                field->getHeight() != SettingsPanel::rowHeight)
                return false;
            rows.insert(field->getY());
            if (auto* choice = dynamic_cast<juce::ComboBox*>(field))
            {
                const auto label = std::find_if(children.begin(), children.end(), [&](auto* child) {
                    return child->isVisible() && child->getX() == inset && child->getY() == choice->getY() &&
                           dynamic_cast<const juce::Label*>(child);
                });
                if (label == children.end() || (*label)->getRight() + padding != choice->getX() ||
                    static_cast<const juce::Label*>(*label)->getBorderSize().getLeft() != SettingsPanel::checkboxInset ||
                    choice->findColour(juce::ComboBox::backgroundColourId) != background ||
                    choice->findColour(juce::ComboBox::outlineColourId) != grid.brighter(0.15f))
                    return false;
            }
        }
        auto y = scrollBody ? 0 : heading->getBottom() + padding;
        for (int row : rows)
        {
            if (row != y)
                return false;
            y += SettingsPanel::rowHeight + padding;
        }
        return !rows.empty() && body.getHeight() + (scrollBody ? padding : 0) == y;
    };
    view->showPage(AppSettingsView::Page::playback);
    auto* playbackPage = tabs->getCurrentContentComponent();
    auto* outputPanel = findSettingsControl<SettingsPanel>(*playbackPage, "Output configuration");
    const auto* playbackList = outputPanel ? findSettingsControl<juce::Viewport>(*outputPanel) : nullptr;
    if (!playbackList || !outputPanel->isShowing() || !usesSettingsGrid(*outputPanel, playbackList->getViewedComponent()))
        return false;
    for (const auto* title : {"Test", "Control Panel", "Reset Device"})
    {
        auto* action = findSettingsControl<SettingsActionButton>(*outputPanel, title);
        if (!action || !action->getWantsKeyboardFocus() || !action->onClick) return false;
    }
    view->showPage(AppSettingsView::Page::remote);
    auto* remotePanel = findSettingsControl<SettingsPanel>(*tabs->getCurrentContentComponent(), "OSC connection");
    if (!remotePanel || remotePanel->getTitle() != "OSC connection" || !usesSettingsGrid(*remotePanel))
        return false;
    juce::ComboBox* oscMode = nullptr;
    juce::TextEditor* oscPort = nullptr;
    for (auto* child : remotePanel->getChildren())
    {
        if (child->getTitle() == "Listen on") oscMode = dynamic_cast<juce::ComboBox*>(child);
        if (child->getTitle() == "UDP port") oscPort = dynamic_cast<juce::TextEditor*>(child);
    }
    if (!oscMode || !oscPort)
        return false;
    view->showPage(AppSettingsView::Page::assistant);
    const auto* providerPanel = findSettingsControl<SettingsPanel>(*tabs->getCurrentContentComponent(), "Provider configuration");
    if (!providerPanel || providerPanel->getTitle() != "Provider configuration" || !usesSettingsGrid(*providerPanel))
        return false;
    view->showPage(AppSettingsView::Page::recording);
    auto* preferredInput = findSettingsControl<SettingsPanel>(*tabs->getCurrentContentComponent(), "Default recording input");
    const auto* recordingPanel = findSettingsControl<SettingsPanel>(*tabs->getCurrentContentComponent(), "Available devices");
    const auto* recordingList = recordingPanel ? dynamic_cast<const juce::Viewport*>(recordingPanel->getChildComponent(1)) : nullptr;
    if (!preferredInput || !usesSettingsGrid(*preferredInput) || !recordingList || recordingPanel->getTitle() != "Available devices" ||
        recordingList->getBounds() != recordingPanel->contentBounds())
        return false;
    auto* inheritInput = findSettingsControl<juce::ToggleButton>(*preferredInput, "Use this input for new audio tracks");
    if (!inheritInput || inheritInput->getToggleState()) return false;
    const auto recordingCapture = juce::SystemStats::getEnvironmentVariable("UDAW_RECORDING_DEFAULTS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(recordingCapture))
    {
        auto output = juce::File(recordingCapture).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return false;
    }
    inheritInput->setToggleState(true, juce::dontSendNotification);
    const auto* deviceRows = recordingList->getViewedComponent();
    int deviceRowY = 0;
    for (const auto* row : deviceRows->getChildren())
    {
        if (row->getBounds() != juce::Rectangle<int>(0, deviceRowY, deviceRows->getWidth(), SettingsPanel::rowHeight))
            return false;
        deviceRowY += SettingsPanel::rowHeight + padding;
    }
    if (deviceRowY - padding != deviceRows->getHeight())
        return false;
    view->showPage(AppSettingsView::Page::general);
    juce::ToggleButton* startup = nullptr;
#if JUCE_WINDOWS
    juce::ToggleButton* updateStartup = nullptr;
#endif
    juce::ToggleButton* masterMove = nullptr;
    juce::ToggleButton* performanceSetting = nullptr;
    juce::ComboBox* position = nullptr;
    juce::ComboBox* notification = nullptr;
    juce::ComboBox* scheme = nullptr;
    juce::ComboBox* palette = nullptr;
    juce::ComboBox* effect = nullptr;
    juce::ComboBox* playhead = nullptr;
    juce::ComboBox* cursorColour = nullptr;
    const auto* generalList = dynamic_cast<const juce::Viewport*>(tabs->getCurrentContentComponent()->getChildComponent(pageContentIndex));
    if (!generalList)
        return false;
    const auto* general = generalList->getViewedComponent();
    if (!general || tabs->getCurrentContentComponent()->getHeight() - generalList->getBottom() != padding)
        return false;
    view->showPage(AppSettingsView::Page::ui);
    auto* uiList = dynamic_cast<juce::Viewport*>(tabs->getCurrentContentComponent()->getChildComponent(pageContentIndex));
    if (!uiList || !uiList->getViewedComponent()) return false;
    const auto* ui = uiList->getViewedComponent();
    if (tabs->getCurrentContentComponent()->getHeight() - uiList->getBottom() != padding ||
        view->getHeight() > settingsDialogHeight(*tabs, ui->getHeight()))
        return false;
    auto* buttonStyle = findSettingsControl<juce::ComboBox>(*uiList, "Transport buttons");
    auto* displayStyle = findSettingsControl<juce::ComboBox>(*uiList, "Transport display");
    if (!buttonStyle || !displayStyle || buttonStyle->getText() != "Deck" || displayStyle->getText() != "Digital" ||
        buttonStyle->getItemText(0) != "Classic" || displayStyle->getItemText(0) != "Classic")
        return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_UI_SETTINGS_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto out = juce::File(path).createOutputStream();
        if (!out || !out->setPosition(0) || out->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *out)) return false;
    }
    buttonStyle->setSelectedId(1, juce::sendNotificationSync);
    if (!play.deckStyle || !outputFace.digital || displayStyle->getSelectedId() != 2) return false;
    const auto sections = juce::StringArray{"Project", "Timeline", "Appearance", "Meters and playhead"};
    auto sectionTop = 0;
    for (int i = 0; i < sections.size(); ++i)
    {
        if (i == 2) sectionTop = 0;
        const auto* body = i < 2 ? general : ui;
        const auto* section = dynamic_cast<const SettingsPanel*>(body->getChildComponent(i % 2));
        if (!section || section->getTitle() != sections[i] || section->getX() != 0 ||
            section->getRight() != body->getWidth() || section->getY() != sectionTop || !usesSettingsGrid(*section))
            return false;
        sectionTop = section->getBottom() + padding;
        if (i % 2 == 1 && section->getBottom() != body->getHeight()) return false;
        for (auto* child : section->getChildren())
        {
            if (auto* choice = dynamic_cast<juce::ComboBox*>(child))
            {
                if (choice->getTitle() == "Control panel position") position = choice;
                if (choice->getTitle() == "Notification position") notification = choice;
                if (choice->getTitle() == "Color scheme") scheme = choice;
                if (choice->getTitle() == "Meter colors") palette = choice;
                if (choice->getTitle() == "Meter effect") effect = choice;
                if (choice->getTitle() == "Playhead style") playhead = choice;
                if (choice->getTitle() == "Playhead color") cursorColour = choice;
            }
            if (auto* check = dynamic_cast<juce::ToggleButton*>(child))
            {
                if (check->getButtonText() == "Open last project at startup") startup = check;
#if JUCE_WINDOWS
                if (check->getButtonText() == "Check for updates when app starts") updateStartup = check;
#endif
                if (check->getButtonText() == "Allow moving the Master lane") masterMove = check;
                if (check->getButtonText() == "Show memory and CPU usage") performanceSetting = check;
            }
        }
    }
    view->showPage(AppSettingsView::Page::general);
#if JUCE_WINDOWS
    if (!startup || !updateStartup || updateStartup->getParentComponent() != startup->getParentComponent() ||
        updateStartup->getBounds() != startup->getBounds().translated(0, SettingsPanel::rowHeight + padding))
        return false;
    if (const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_GENERAL_SETTINGS_SCREENSHOT", {});
        juce::File::isAbsolutePath(capture))
    {
        auto output = juce::File(capture).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return false;
    }
#endif
    ProjectSettingsView projectSettings({}, {}, true, {}, 48000);
    auto* projectTabs = dynamic_cast<juce::TabbedComponent*>(projectSettings.getChildComponent(0));
    auto* projectPage = projectTabs ? projectTabs->getCurrentContentComponent() : nullptr;
    auto* projectList = projectPage ? dynamic_cast<juce::Viewport*>(projectPage->getChildComponent(pageContentIndex)) : nullptr;
    auto* projectPanels = projectList ? projectList->getViewedComponent() : nullptr;
    if (!projectPanels) return false;
    const auto* history = findSettingsControl<SettingsPanel>(*projectPanels, "Edit history");
    auto* keyPanel = findSettingsControl<SettingsPanel>(*projectPanels, "Project key and scale");
    if (!keyPanel) return false;
    auto* projectKey = findSettingsControl<juce::ComboBox>(*keyPanel, "Project key");
    auto* projectScale = findSettingsControl<juce::ComboBox>(*keyPanel, "Scale");
    if (!projectKey || !projectScale || projectKey->getSelectedId() != 1 || projectScale->isEnabled() ||
        projectScale->getX() - projectKey->getRight() != padding) return false;
    projectKey->setSelectedId(12, juce::sendNotificationSync);
    if (!projectScale->isEnabled()) return false;
    projectKey->setSelectedId(2, juce::sendNotificationSync);
    if (projectScale->isEnabled()) return false;
    if (!history || history->getTitle() != "Edit history" || history->getBottom() != projectList->getHeight() ||
        projectPage->getHeight() - projectList->getBottom() != padding || projectList->getVerticalScrollBar().isVisible())
        return false;
    projectSettings.setSize(projectSettings.getWidth(), projectSettings.getHeight() - 48);
    projectList->setViewPosition(0, history->getBottom());
    if (!projectList->getVerticalScrollBar().isVisible() ||
        projectList->getViewPositionY() + projectList->getHeight() != history->getBottom())
        return false;
    auto* apply = dynamic_cast<juce::Button*>(view->getComponentAt(view->getWidth() - 45, view->getHeight() - 29));
    auto* cancel = apply ? dynamic_cast<juce::Button*>(view->getComponentAt(apply->getX() - padding - 4, apply->getY() + 4)) : nullptr;
    if (!apply || !cancel || apply->getRight() != tabs->getRight() || apply->getY() - tabs->getBottom() != padding ||
        view->getHeight() - apply->getBottom() != padding || apply->getX() - cancel->getRight() != padding ||
        apply->getY() != cancel->getY() || apply->getLocalBounds() != cancel->getLocalBounds() ||
        apply->getWidth() != settingsButtonWidth || apply->getHeight() != settingsFooterHeight ||
        !apply->getWantsKeyboardFocus() || !cancel->getWantsKeyboardFocus())
        return false;
    // Use the same traversal as Tab and Shift+Tab without invoking a device action.
    juce::KeyboardFocusTraverser traversal;
    if (traversal.getNextComponent(cancel) != apply || traversal.getPreviousComponent(apply) != cancel)
        return false;
    if (startup == nullptr || !startup->getToggleState() || position == nullptr || position->getSelectedId() != 2 ||
        !notification || notification->getSelectedId() != 1 || notification->getNumItems() != 4 ||
        scheme == nullptr || scheme->getSelectedId() != 1 ||
        scheme->getNumItems() != static_cast<int>(AppPreferences::colourSchemeNames.size()) ||
        masterMove == nullptr || !masterMove->getToggleState() ||
        checkedCommand(viewBarTimes) || checkedCommand(viewTimeBar) || !checkedCommand(viewGridOverTracks) ||
        songTimeBar.isVisible() ||
        performanceSetting == nullptr || !performanceSetting->getToggleState() || !performance.isVisible() ||
        !timeline.gridOverTracks || apply == nullptr || !apply->onClick)
        return false;
    if (!palette || !effect || palette->getNumItems() != 6 || effect->getNumItems() != 6 ||
        palette->getSelectedId() != 1 || effect->getSelectedId() != 1 || meterAppearance != MeterAppearance{}) return false;
    palette->setSelectedId(2, juce::sendNotificationSync);
    effect->setSelectedId(4, juce::sendNotificationSync);
    if (meterAppearance != MeterAppearance{}) return false; // The preview must not commit a draft.
    if (!playhead || playhead->getNumItems() != 6 || playhead->getSelectedId() != 1) return false;
    if (!cursorColour || cursorColour->getNumItems() != 10 || cursorColour->getSelectedId() != 1) return false;
    playhead->setSelectedId(6, juce::sendNotificationSync);
    cursorColour->setSelectedId(3, juce::sendNotificationSync);
    if (appPreferences.playheadColour != PlayheadColour::theme) return false;
    PlayheadFade fade;
    if (fade.update(true, 1000) != 0.0f || fade.update(true, 1250) != 0.5f || fade.update(true, 1500) != 1.0f ||
        fade.update(false, 1600) != 1.0f || fade.update(false, 1850) != 0.5f || fade.update(false, 2100) != 0.0f ||
        fade.update(true, 2200) != 0.0f || fade.update(false, 2450) != 0.5f || fade.update(true, 2700) != 0.25f)
        return false;
    if (appPreferences.playheadStyle != PlayheadStyle::standard || palette->getSelectedId() != 2 ||
        effect->getSelectedId() != 4) return false;
    for (int i = 0; i < playhead->getNumItems(); ++i)
    {
        const auto style = static_cast<PlayheadStyle>(i);
        const auto idle = visiblePlayheadStyle(style, false);
        if (visiblePlayheadStyle(style, true) != style || idle != (i < 3 ? style : PlayheadStyle::standard))
            return false;
        juce::Image line(juce::Image::ARGB, 128, 12, true);
        {
            juce::Graphics canvas(line);
            paintPlayhead(canvas, 90, 12, {style});
        }
        if (i >= 3)
        {
            juce::Image fading(juce::Image::ARGB, 128, 12, true);
            {
                juce::Graphics canvas(fading);
                paintPlayhead(canvas, 90, 12, {style, PlayheadColour::orange, 0.5f});
            }
            const auto alpha = fading.getPixelAt(80, 5).getAlpha();
            if (alpha == 0 || alpha >= line.getPixelAt(80, 5).getAlpha() || fading.getPixelAt(90, 5).getAlpha() != 255)
                return false;
        }
        const auto dirty = playheadBounds(90, 12, style);
        if (line.getPixelAt(90, 5).getAlpha() != 255 || (i >= 3 && !line.getPixelAt(80, 5).getAlpha()))
            return false;
        // Clear only the old dirty region, then jump back and stop.
        line.clear(dirty);
        {
            juce::Graphics canvas(line);
            paintPlayhead(canvas, 3, 12, {idle});
        }
        for (int x = 0; x < line.getWidth(); ++x)
            if (!playheadBounds(3, 12, idle).contains(x, 5) && line.getPixelAt(x, 5).getAlpha()) return false;
    }
    MeterTrail meterHistory;
    meterHistory.advance({0.85f, 0.2f}, MeterEffect::lightTrail, 1000);
    if (!meterHistory.advance({0.25f, 0.8f}, MeterEffect::lightTrail, 1033) ||
        meterHistory.positions[0] <= 0.25f || meterHistory.positions[0] >= 0.85f ||
        meterHistory.positions[1] <= 0.2f || meterHistory.positions[1] >= 0.8f) return false;
    for (int frame = 1; frame <= 100; ++frame)
        meterHistory.advance({}, MeterEffect::lightTrail, 1033 + frame * 33);
    if (meterHistory.positions != std::array<float, 2>{}) return false;
    view->showPage(AppSettingsView::Page::ui);
    const auto settingsCapture = juce::SystemStats::getEnvironmentVariable("UDAW_MASTER_SETTINGS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(settingsCapture))
    {
        juce::Image image(juce::Image::RGB, 560, 264, true);
        {
            juce::Graphics canvas(image);
            canvas.fillAll(panel);
            for (int i = 0; i < 6; ++i)
            {
                const MeterAppearance style {static_cast<MeterPalette>(i), static_cast<MeterEffect>(i)};
                canvas.setColour(text);
                canvas.setFont(juce::FontOptions(14.0f));
                canvas.drawText(juce::String(MeterAppearance::palettes[i]) + " / " + MeterAppearance::effects[i],
                                12, i * 44, 174, 44, juce::Justification::centredLeft);
                paintLevelGauge(canvas, {190, i * 44 + 10, 358, 24}, {{0.81f, 0.19f}, true},
                                LevelGaugeStyle::horizontal, 1.0f, {}, {0.69f, 0.48f}, style);
            }
        }
        auto examples = juce::File(settingsCapture).getSiblingFile("meter-options.png").createOutputStream();
        if (!examples || !examples->setPosition(0) || examples->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(image, *examples)) return false;
        {
            juce::Graphics canvas(image);
            canvas.fillAll(panel);
            for (int i = 0; i < 6; ++i)
            {
                juce::Graphics::ScopedSaveState guard(canvas);
                canvas.setColour(text);
                canvas.setFont(juce::FontOptions(14.0f));
                canvas.drawText(playheadStyleNames[i], 12, i * 44, 130, 44, juce::Justification::centredLeft);
                canvas.setOrigin(150, i * 44 + 6);
                canvas.reduceClipRegion(0, 0, 398, 32);
                PlayheadPreview::draw(canvas, 398, 32, 252, {static_cast<PlayheadStyle>(i)});
            }
        }
        auto cursors = juce::File(settingsCapture).getSiblingFile("playhead-options.png").createOutputStream();
        if (!cursors || !cursors->setPosition(0) || cursors->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(image, *cursors)) return false;
        juce::Image colours(juce::Image::RGB, 480, 340, true);
        {
            juce::Graphics canvas(colours);
            canvas.fillAll(panel);
            canvas.setFont(juce::FontOptions(14.0f));
            for (int i = 0; i < cursorColour->getNumItems(); ++i)
            {
                juce::Graphics::ScopedSaveState guard(canvas);
                canvas.setColour(text);
                canvas.drawText(playheadColourNames[i], 12, i * 34, 110, 34, juce::Justification::centredLeft);
                canvas.setOrigin(132, i * 34 + 5);
                canvas.reduceClipRegion(0, 0, 336, 24);
                PlayheadPreview::draw(canvas, 336, 24, 208, {PlayheadStyle::lightTrail, static_cast<PlayheadColour>(i)});
            }
        }
        auto colors = juce::File(settingsCapture).getSiblingFile("playhead-colors.png").createOutputStream();
        if (!colors || !colors->setPosition(0) || colors->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(colours, *colors)) return false;
        auto output = juce::File(settingsCapture).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return false;
    }
    runCommand(appShortcuts);
    auto& shortcutPage = *tabs->getCurrentContentComponent();
    auto* shortcutView = findSettingsControl<ShortcutsSettingsView>(shortcutPage);
    auto* shortcutPreset = findSettingsControl<juce::ComboBox>(shortcutPage, "Shortcut preset");
    auto* shortcutSearch = findSettingsControl<juce::TextEditor>(shortcutPage, "Search commands");
    auto* shortcutList = findSettingsControl<juce::ListBox>(shortcutPage, "Keyboard shortcuts");
    auto* changeKey = findSettingsControl<juce::TextButton>(shortcutPage, "Change");
    auto* clearKey = findSettingsControl<juce::TextButton>(shortcutPage, "Clear");
    auto* resetKey = findSettingsControl<juce::TextButton>(shortcutPage, "Reset key");
    auto* resetKeys = findSettingsControl<juce::TextButton>(shortcutPage, "Reset all");
    if (!shortcutView || !shortcutPreset || shortcutPreset->getNumItems() != 3 ||
        !shortcutSearch || !shortcutList || !changeKey || !clearKey || !resetKey || !resetKeys)
        return false;
    shortcutPreset->setSelectedId(2, juce::dontSendNotification);
    shortcutPreset->onChange();
    if (shortcutView->value().match({'R'}) != shortcuts::find(editRangeTool)) return false;
    shortcutPreset->setSelectedId(3, juce::dontSendNotification);
    shortcutPreset->onChange();
    if (shortcutView->value().match({'R'}) != shortcuts::find(transportRecord)) return false;
    shortcutPreset->setSelectedId(1, juce::dontSendNotification);
    shortcutPreset->onChange();

    const auto filterShortcut = [&](const juce::String& name) {
        shortcutSearch->setText(name, false);
        shortcutSearch->onTextChange();
        shortcutList->selectRow(0);
        return shortcutList->getModel()->getNumRows() == 1;
    };
    if (!filterShortcut(shortcuts::Key{'Z', shortcuts::ctrl | shortcuts::shift}.description()) ||
        shortcutList->getModel()->getNameForRow(0) != "Redo")
        return false;
    if (!filterShortcut("Split at playhead") || !clearKey->isEnabled()) return false;
    clearKey->onClick();
    if (shortcutView->value().match({'S'}) != nullptr || !resetKey->isEnabled()) return false;
    resetKey->onClick();
    if (shortcutView->value().match({'S'}) != shortcuts::find(editSplit)) return false;
    clearKey->onClick();
    resetKeys->onClick();
    if (shortcutView->value() != shortcuts::Profile{}) return false;

    if (!filterShortcut("Follow playhead") || !changeKey->isEnabled()) return false;
    changeKey->onClick();
    if (!shortcutView->keyPressed(juce::KeyPress('S', shortcuts::ctrl, 0)) ||
        shortcutView->value().match({'S', shortcuts::ctrl}) != shortcuts::find(fileSave) ||
        !shortcutView->keyPressed(juce::KeyPress(juce::KeyPress::F7Key)) ||
        shortcutView->value().match({juce::KeyPress::F7Key}) != shortcuts::find(viewFollow))
        return false;
    shortcutSearch->setText({}, false);
    shortcutSearch->onTextChange();
    shortcutList->getViewport()->setViewPosition(0, 0);
    const auto shortcutCapture = juce::SystemStats::getEnvironmentVariable("UDAW_SHORTCUTS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(shortcutCapture))
    {
        auto output = juce::File(shortcutCapture).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *output))
            return false;
    }
    view->showPage(AppSettingsView::Page::metadata);
    auto* titleDefault = findSettingsControl<juce::TextEditor>(*tabs->getCurrentContentComponent(), "Song title");
    auto* artistDefault = findSettingsControl<juce::TextEditor>(*tabs->getCurrentContentComponent(), "Artist / author");
    if (!titleDefault || !artistDefault || artistDefault->getHeight() != SettingsPanel::rowHeight) return false;
    titleDefault->setText("Default title", false);
    artistDefault->setText("Default artist", false);
    const auto projectMetadata = session.projectSongMetadata();
    startup->setToggleState(false, juce::dontSendNotification);
    constexpr auto byTransport = AppPreferences::NotificationPosition::transport;
    notification->setSelectedId(static_cast<int>(byTransport) + 1, juce::dontSendNotification);
    scheme->setSelectedId(2, juce::dontSendNotification);
    runCommand(viewBarTimes);
    runCommand(viewTimeBar);
    runCommand(viewGridOverTracks);
    masterMove->setToggleState(false, juce::dontSendNotification);
    performanceSetting->setToggleState(false, juce::dontSendNotification);
    const auto greenBefore = paletteColour(3);
    const auto previousRemote = preferences.read().settings.remote;
    oscMode->setSelectedId(2, juce::dontSendNotification);
    oscPort->setText("1023", false);
   #if JUCE_WINDOWS
    if (!static_cast<juce::Component&>(*apply).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)) ||
        !dispatchWindowMessagesUntil([tabs] { return tabs->getCurrentTabName() == "Remote"; }))
        return false;
   #else
    apply->onClick();
   #endif
    if (tabs->getCurrentTabName() != "Remote" || preferences.read().settings.remote != previousRemote)
        return false;
    juce::DatagramSocket probe;
    if (!probe.bindToPort(0, "127.0.0.1"))
        return false;
    const auto loopbackPort = probe.getBoundPort();
    probe.shutdown();
    oscPort->setText(juce::String(loopbackPort), false);
    apply->onClick();
    const auto settings = preferences.read().settings;
    if (settings.deckButtons || play.deckStyle || !settings.digitalDisplay || !outputFace.digital) return false;
    if (!settings.useDefaultRecordingInput || !appPreferences.useDefaultRecordingInput) return false;
    {
        const RecordingInput fixture{"Disconnected test interface", 3, true, true};
        const juce::ScopedValueSetter preferred(appPreferences.defaultRecordingInput, fixture);
        if (newAudioTrackInput() != fixture) return false;
        const juce::ScopedValueSetter disabled(appPreferences.useDefaultRecordingInput, false);
        if (newAudioTrackInput() == fixture) return false;
    }
    const auto followed = followButton.getToggleState();
    if (settings.keyBindings.match({juce::KeyPress::F7Key}) != shortcuts::find(viewFollow) ||
        settings.keyBindings != appPreferences.keyBindings ||
        !keyPressed(juce::KeyPress(juce::KeyPress::F7Key)) || followButton.getToggleState() == followed)
        return false;
    runCommand(viewFollow);
    DawMenu shortcutMenu{keyBindings()};
    shortcutMenu.addItem(viewFollow, "Follow playhead");
    juce::PopupMenu::MenuItemIterator item(shortcutMenu);
    if (!item.next() || !item.getItem().image ||
        item.getItem().shortcutKeyDescription != shortcuts::Key{juce::KeyPress::F7Key}.description())
        return false;
    if (settings.remote.mode != 1 || settings.remote.port != loopbackPort || settings.remote != appPreferences.remote ||
        settings.defaultMetadata[SongField::title] != "Default title" ||
        settings.defaultMetadata[SongField::artist] != "Default artist" ||
        appPreferences.defaultMetadata != settings.defaultMetadata || session.projectSongMetadata() != projectMetadata)
        return false;
    if (!settings.showTransportTimeBar || !songTimeBar.isVisible() || songTimeBar.getX() != clock.getX() ||
        songTimeBar.getWidth() != clock.getWidth() || songTimeBar.getY() <= clock.getBottom() ||
        getHeight() - songTimeBar.getBottom() != leftPanelPadding ||
        outputFace.getY() - transportEdge - 1 != leftPanelPadding)
        return false;
    SongTimeBar progressSample;
    progressSample.setSize(100, SongTimeBar::height);
    const juce::Rectangle<int> midpoint(50, SongTimeBar::height / 2, 1, 1);
    progressSample.update(2.5, 10.0);
    const auto empty = progressSample.createComponentSnapshot(midpoint).getPixelAt(0, 0);
    progressSample.update(7.5, 10.0);
    if (progressSample.createComponentSnapshot(midpoint).getPixelAt(0, 0) == empty ||
        progressSample.getTooltip() != "00:07.50 / 00:10.00")
        return false;
    const auto gridVisible = [](juce::Component& lane) {
        const auto image = lane.createComponentSnapshot({0, 0, 60, 30});
        return image.getPixelAt(50, 20) != image.getPixelAt(49, 20);
    };
    const auto statusBottom = notificationArea.getBottom();
    const auto statusPlaced = toast.isVisible() && toast.lastMessage() == "Settings saved." &&
        notificationArea.contains(toast.getBounds()) && toast.getBottom() == statusBottom;
    if (!statusPlaced || settings.notificationPosition != byTransport || appPreferences.notificationPosition != byTransport)
    {
        std::fprintf(stderr, "Settings notification: %s, displayed %d, bottom %d (expected %d), stored position %d.\n",
                     toast.lastMessage().toRawUTF8(), toast.isVisible(), toast.getBottom(), statusBottom,
                     static_cast<int>(settings.notificationPosition));
        return false;
    }
    return !settings.autoOpenLastProject && settings.transportAtBottom && settings.showTimeInBars && bar.showTime && bar.getY() == 0 &&
           settings.colourScheme == AppPreferences::ColourScheme::oceanBlue && panel == colourPalettes[1].panel &&
           settings.meters == MeterAppearance{MeterPalette::ocean, MeterEffect::lightTrail} &&
           meterAppearance == settings.meters && preferences.read().settings.meters == settings.meters &&
           settings.playheadColour == PlayheadColour::orange && preferences.read().settings.playheadColour == settings.playheadColour &&
           settings.playheadStyle == PlayheadStyle::comet && preferences.read().settings.playheadStyle == settings.playheadStyle &&
           paletteColour(3).getBrightness() > greenBefore.getBrightness() &&
           !settings.gridOverTracks && !timeline.gridOverTracks && gridVisible(timeline) && gridVisible(masterOutput) &&
           !settings.showPerformanceStats && !performance.isVisible() &&
           !settings.allowMasterLaneMove && !appPreferences.allowMasterLaneMove;
}
}
