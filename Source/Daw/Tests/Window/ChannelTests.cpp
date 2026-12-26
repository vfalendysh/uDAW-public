#include "../../Editor/Editor.h"
#include "../../PluginBrowser.h"
#include "../../PluginManagerView.h"
#include "../../DynamicsView.h"
#include "../../SidebarLayout.h"
#include "FindSettingsControl.h"

bool studio::MasterOutputView::testPreviewScheduling()
{
    const auto fail = [](const char* reason) {
        std::fprintf(stderr, "Master preview scheduling: %s.\n", reason);
        return false;
    };
    auto audio = std::make_unique<Session>();
    auto source = std::make_shared<AudioSource>();
    source->name = "Preview";
    source->rate = 48000;
    source->samples.setSize(1, 4800);
    source->samples.clear();
    source->samples.setSample(0, 200, 0.25f);
    int placed = -1;
    if (audio->pasteClip({source, 0, 0, 0.1}, audio->addTrack(), 0, placed).isNotEmpty())
        return fail("audio fixture");
    const auto effects = PluginRuntime::stockEffects();
    const auto found = std::find_if(effects.begin(), effects.end(),
        [](const auto& item) { return item.name == "Studio Clipper"; });
    if (found == effects.end()) return fail("stock effect");
    auto master = audio->arrangement().master;
    for (int i = 0; i < 3; ++i)
    {
        PluginSlot slot {found->name, found->createXml()->toString()};
        juce::String error;
        slot.live = PluginRuntime::load(slot, audio->sampleRate(), false, error);
        if (!slot.live) return fail("load effect");
        master.plugins.push_back(std::move(slot));
    }
    if (!audio->setMasterSettings(master)) return fail("master inserts");

    MasterOutputView preview;
    int published = 0;
    preview.waveformChanged = [&] { ++published; };
    auto changes = audio->pluginChanges();
    const auto tick = [&](uint32_t time, bool dragging = false) {
        preview.refreshAt(*audio, changes, time, dragging);
    };
    tick(1000);
    tick(1300, true);
    if (preview.job || !preview.pending) return fail("drag started work");
    tick(1340);
    if (!preview.job || preview.job->prepared != 1 || preview.worker.joinable()) return fail("first clone");
    const std::weak_ptr<PluginRuntime> first = preview.job->project.master.plugins[0].live;
    if (first.expired() || first.lock() == master.plugins[0].live || preview.job->project.master.plugins[1].live)
        return fail("preview must not own a live device");
    tick(1380, true);
    if (preview.job->prepared != 1) return fail("continued during drag");
    tick(1420);
    if (preview.job->prepared != 2 || audio->addTrack() < 0) return fail("second clone");
    tick(1460, true);
    if (!preview.job->cancelled.load() || preview.job->prepared != 2) return fail("cancel while dragging");
    tick(1500);
    if (!preview.job || preview.job->prepared != 1 || first.expired()) return fail("staged cancellation");
    tick(1540);
    if (preview.job || !first.expired() || published != 0) return fail("stale snapshot retained");

    const auto render = [&](uint32_t time) {
        for (uint32_t step = 0; step < 4; ++step) tick(time + step * 40);
        if (!preview.worker.joinable()) return false;
        const auto start = juce::Time::getMillisecondCounter();
        while (!preview.job->done.load(std::memory_order_acquire))
        {
            if (juce::Time::getMillisecondCounter() - start >= 5000) return false;
            juce::Thread::sleep(1);
        }
        return true;
    };
    if (!render(1800)) return fail("first render");
    ++changes;
    tick(1960);
    if (published != 0 || preview.duration() != 0) return fail("stale plug-in state published");
    for (uint32_t time : {2000u, 2040u, 2080u}) tick(time);
    if (preview.job || !render(2300)) return fail("updated render");
    tick(2460);
    if (published != 1 || preview.failed || preview.incomplete || preview.duration() < 0.099 ||
        std::none_of(preview.waveform.points.begin(), preview.waveform.points.end(),
                     [](const auto& point) { return point.high[0] > 0; }))
        return fail("completed waveform");
    tick(2500);
    if (!preview.job || preview.job->prepared != 2) return fail("staged retirement");
    tick(2540);
    tick(2580);
    return !preview.job && published == 1;
}

namespace studio::app
{
bool Editor::testMovableMaster(const juce::File& file)
{
    if (!MasterOutputView::testPreviewScheduling()) return false;
    for (int i = 0; i < 8; ++i)
        if (session.addTrack() != i) return false;
    updateControls();
    resized();
    const auto tracks = session.arrangement().tracks;
    selectMixerChannel(-1);
    if (!enabledCommand(trackMoveUp) || enabledCommand(trackMoveDown)) return false;

    runCommand(trackMoveUp);
    const auto dragMasterBeforeTrack = [&](int row) {
        scrollTrackIntoView(row);
        const juce::Point<float> from(32.0f, 18.0f);
        const juce::Point<int> drop(headers.getX() + 32,
            headers.getY() + timeline.trackTop(row) + timeline.trackHeight(row) / 4 - viewport.getViewPositionY());
        const auto at = masterHeader.getLocalPoint(this, drop).toFloat();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](juce::Point<float> position, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), position,
                juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &masterHeader, &masterHeader,
                now, from, now, 1, dragged);
        };
        masterHeader.mouseDown(event(from, false));
        masterHeader.mouseDrag(event(at, true));
        const auto before = trackLaneDrag && trackLaneDrag->drop ?
            trackLaneDrag->drop->beforeMaster : std::nullopt;
        masterHeader.mouseUp(event(at, true));
        return before;
    };
    if (dragMasterBeforeTrack(6) != tracks[6].id || trackLaneDrag) return false;
    const auto masterFits = [&] {
        const auto header = getLocalArea(&masterHeader, masterHeader.getLocalBounds());
        const auto wave = getLocalArea(&masterOutput, masterOutput.getLocalBounds());
        return masterHeader.getParentComponent() == &headers && masterOutput.getParentComponent() == &timeline &&
               header.getRight() == wave.getX() && header.getY() == wave.getY() && header.getHeight() == wave.getHeight() &&
               timeline.trackTop(5) + timeline.trackHeight(5) == timeline.masterRowTop() &&
               timeline.trackTop(6) == timeline.masterRowTop() + header.getHeight();
    };
    if (!masterFits() || projectView().masterBefore != tracks[6].id.toString() || timeline.trackAt(timeline.masterRowTop()) >= 0)
        return false;
    viewport.setViewPosition(0, 0);
    if (!masterFits() || !enabledCommand(trackColourCommand)) return false;

    constexpr int colour = 14;
    if (!session.colourTracks({session.arrangement().master.id}, colour)) return false;
    updateControls();
    if (session.saveProject(file, true, projectView()).isNotEmpty() || !openProject(file) || !masterFits())
        return false;
    const auto restored = session.arrangement();
    for (size_t i = 0; i < tracks.size(); ++i)
        if (restored.tracks[i].id != tracks[i].id || restored.tracks[i].colourPreset != tracks[i].colourPreset)
            return false;
    // Reopening can restore the selected Master. Exercise both states explicitly.
    selectMixerChannel(0);
    const auto header = masterHeader.createComponentSnapshot(masterHeader.getLocalBounds());
    const auto waveform = masterOutput.createComponentSnapshot(masterOutput.getLocalBounds());
    const auto hasDividers = [](const juce::Image& image) {
        const auto x = image.getWidth() / 2;
        for (int y = 0; y < masterLaneDividerHeight; ++y)
            if (image.getPixelAt(x, y) != masterDivider ||
                image.getPixelAt(x, image.getHeight() - 1 - y) != masterDivider) return false;
        return true;
    };
    if (restored.master.colourPreset != colour || header.getPixelAt(1, header.getHeight() / 2) != masterPanel ||
        !hasDividers(header) || !hasDividers(waveform))
        return false;

    selectMixerChannel(-1);
    const auto active = masterHeader.createComponentSnapshot(masterHeader.getLocalBounds());
    if (!masterSelected || active.getPixelAt(1, active.getHeight() / 2) != panel.overlaidWith(sidebar::selectionOverlay()) ||
        !hasDividers(active))
        return false;
    viewport.setViewPosition(0, timeline.trackTop(7) + timeline.trackHeight(7) - viewport.getViewHeight());
    if (!masterFits()) return false;
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_MOVABLE_MASTER_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(capture))
    {
        auto output = juce::File(capture).createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *output))
            return false;
    }
    appPreferences.allowMasterLaneMove = false;
    resized();
    if (enabledCommand(trackMoveUp) || enabledCommand(trackMoveDown)) return false;
    const auto previousSlot = masterBefore;
    keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::ctrlModifier, 0));
    runCommand(trackMoveDown);
    if (dragMasterBeforeTrack(5) || trackLaneDrag || masterBefore != previousSlot || masterHeader.getParentComponent() != this ||
        masterOutput.getY() != viewport.getBottom() || timeline.masterRowTop() >= 0)
        return false;
    appPreferences.allowMasterLaneMove = true;
    resized();
    if (!masterFits()) return false;
    runCommand(trackMoveDown);
    runCommand(trackMoveDown);
    return masterBefore.isNull() && masterHeader.getParentComponent() == this &&
           masterOutput.getY() == viewport.getBottom() && !enabledCommand(trackMoveDown);
}

bool Editor::testMasterSettings()
{
    if (!testInternalRecordingWindow()) return false;
    if (!testSelectedRenderWindow()) return false;
    if (!testSidechainWindow()) return false;
    for (const auto height : {minimumExpandedTrackHeight, collapsedTrackHeight, compactTrackHeight,
                             superCompactTrackHeight, compactTrackHeight, collapsedTrackHeight, minimumExpandedTrackHeight})
    {
        masterHeader.cycleView(-1);
        if (masterHeader.getHeight() != height || masterOutput.getHeight() != height ||
            (height == superCompactTrackHeight ? !masterHeader.hasSuperCompactLayout() : !masterHeader.hasMasterLayout()))
            return false;
    }
    if (!masterHeader.hasExpandedControls() || !masterHeader.hasAlignedFxSliders() ||
        masterOutput.getHeight() != minimumExpandedTrackHeight)
        return false;
    auto master = session.arrangement().master;
    master.plugins = {{"First", "<PLUGIN/>", {}, {}, false}, {"Second", "<PLUGIN/>", {}, {}, false}};
    if (!session.setMasterSettings(master))
        return false;
    updateControls();
    auto* inlineRack = masterHeader.inserts();
    if (!inlineRack || !inlineRack->isVisible() || inlineRack->list.getListBoxModel()->getNumRows() != 2 ||
        inlineRack->list.getHeight() < inlineRack->list.getRowHeight() || !inlineRack->add.isEnabled())
        return false;
    inlineRack->add.onClick();
    auto* insertDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!insertDialog || !dynamic_cast<PluginBrowser*>(insertDialog->getContentComponent()) || settingsWindow)
        return false;
    insertDialog->closeButtonPressed();
    inlineRack->list.reordered(0, 1);
    inlineRack->list.requested(1, InsertAction::bypass);
    const auto editedInline = session.arrangement().master.plugins;
    if (editedInline.size() != 2 || editedInline[0].name != "Second" || editedInline[1].name != "First" ||
        !editedInline[1].bypassed || inlineRack->list.getSelectedRow() != 1) return false;
    const auto masterCapture = juce::SystemStats::getEnvironmentVariable("UDAW_MASTER_INSERT_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(masterCapture))
    {
        const juce::File file(masterCapture);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(masterHeader.createComponentSnapshot(masterHeader.getLocalBounds()), *output))
            return false;
    }
    stepHistory(false);
    stepHistory(false);
    if (session.arrangement().master.plugins != master.plugins || inlineRack->list.getListBoxModel()->getNumRows() != 2)
        return false;
    masterHeader.openSettings(-1);
    if (settingsWindow == nullptr || settingsWindow->getName() != "Master Settings")
        return false;
    auto* form = settingsWindow->getContentComponent();
    auto* strip = findSettingsControl<TrackHeader>(*form);
    auto* tabs = findSettingsControl<juce::TabbedComponent>(*form);
    juce::Button* apply = nullptr;
    for (auto* child : form->getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getButtonText() == "OK") apply = button;
    if (!testChannelSettingsLayout(*form, false) || !strip || !strip->hasExpandedControls() || !tabs || !apply)
        return false;
    auto* dynamicsButton = findSettingsControl<TrackIcon>(*strip, "Dynamics");
    if (!dynamicsButton) return false;
    dynamicsButton->onClick();
    auto* dynamicsDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* dynamics = dynamicsDialog ? dynamic_cast<DynamicsView*>(dynamicsDialog->getContentComponent()) : nullptr;
    if (!dynamics) return false;
    auto* compressor = findSettingsControl<juce::TextButton>(*dynamics, "Compressor");
    auto* gate = findSettingsControl<TrackIcon>(*dynamics, "Toggle gate");
    auto* limiter = findSettingsControl<TrackIcon>(*dynamics, "Toggle limiter");
    auto* quick = findSettingsControl<juce::ToggleButton>(*dynamics, "Quick Comp.");
    auto* earlier = findSettingsControl<TrackIcon>(*dynamics, "Move earlier");
    auto* ratio = findSettingsControl<juce::Slider>(*dynamics, "Ratio");
    auto* threshold = findSettingsControl<juce::Slider>(*dynamics, "Threshold");
    if (!compressor || !gate || !limiter || !quick || !earlier || !ratio || !threshold || gate->getTooltip().isEmpty() ||
        ratio->getY() != threshold->getY() || ratio->getX() - threshold->getRight() != SettingsPanel::padding)
        return false;
    gate->onClick();
    limiter->onClick();
    if (!gate->getToggleState() || !limiter->getToggleState() || ratio->isEnabled() || !threshold->isEnabled())
        return false;
    compressor->onClick();
    earlier->onClick();
    quick->setToggleState(false, juce::dontSendNotification);
    quick->onClick();
    const auto editedDynamics = session.arrangement().master.mix.dynamics;
    if (!compressor->getToggleState() || !limiter->getToggleState() || !ratio->isEnabled() ||
        !editedDynamics[DynamicsProcessor::gate].enabled || !editedDynamics[DynamicsProcessor::limiter].enabled ||
        editedDynamics.quick || editedDynamics.order.front() != DynamicsProcessor::compressor)
        return false;
    const auto* quickCompression = findSettingsControl<juce::Slider>(*strip, "Comp.");
    if (!quickCompression || quickCompression->isVisible() || !dynamicsButton->isEnabled()) return false;
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_DYNAMICS_SCREENSHOT", {});
    if (capture.isNotEmpty() && juce::File::isAbsolutePath(capture))
    {
        const juce::File file(capture);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto output = file.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(dynamics->createComponentSnapshot(dynamics->getLocalBounds()), *output))
            return false;
    }
    dynamicsDialog->closeButtonPressed();
    tabs->setCurrentTabIndex(1);
    auto* rack = findSettingsControl<InsertList>(*tabs);
    if (!rack)
        return false;
    const auto invoke = [&](int row, const juce::String& name) {
        if (auto* item = rack->getComponentForRowNumber(row))
            for (auto* child : item->getChildren())
                if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->getButtonText() == name && button->isEnabled())
                {
                    button->onClick();
                    return true;
                }
        return false;
    };
    if (!invoke(0, "Move down") || !invoke(1, "Bypass") || !invoke(0, "Remove"))
        return false;
    const auto inserts = session.arrangement().master.plugins;
    if (inserts.size() != 1 || inserts.front().name != "First" || !inserts.front().bypassed)
        return false;
    apply->onClick();
    if (inlineRack->list.getListBoxModel()->getNumRows() != 1) return false;
    return session.undo() && session.arrangement().master.plugins == master.plugins &&
           session.arrangement().master.mix.dynamics == master.mix.dynamics &&
           session.redo() && session.arrangement().master.plugins == inserts &&
           session.arrangement().master.mix.dynamics == editedDynamics;
}

bool Editor::testInlineInserts(TrackInsertPanel& rack)
{
    if (!rack.getLocalBounds().contains(rack.list.getBounds()) || rack.list.getBounds().intersects(rack.add.getBounds()) ||
        rack.list.getY() - rack.add.getBottom() != 3 || rack.list.getRowHeight() != 21 ||
        rack.getHeight() - rack.list.getBottom() != 1 ||
        rack.list.getWidth() != rack.getWidth() - 2 ||
        rack.getParentHeight() - rack.getBottom() != 13 || rack.add.getWidth() != 20 || rack.add.getHeight() != 20 || rack.list.getHeight() < rack.list.getRowHeight())
        return false;
    rack.add.onClick();
    auto* insertDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* browser = insertDialog ? dynamic_cast<PluginBrowser*>(insertDialog->getContentComponent()) : nullptr;
    if (!browser || settingsWindow)
        return false;
    auto* search = findSettingsControl<juce::TextEditor>(*browser, "Search plug-ins");
    auto* type = findSettingsControl<juce::ComboBox>(*browser, "Plug-in type");
    auto* sort = findSettingsControl<juce::ComboBox>(*browser, "Sort by");
    auto* list = findSettingsControl<juce::ListBox>(*browser, "Plug-ins");
    auto* details = findSettingsControl<juce::TextEditor>(*browser, "Plug-in details");
    auto* refresh = findSettingsControl<juce::TextButton>(*browser, "Manage Plug-ins");
    if (!search || !type || !sort || !list || !details || !refresh || !refresh->onClick || refresh->getTooltip().isEmpty() ||
        refresh->getX() - search->getRight() != SettingsPanel::padding || refresh->getY() != search->getY() ||
        !refresh->isEnabled()) return false;
    refresh->onClick();
    auto* managerDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* manager = managerDialog ? dynamic_cast<PluginManagerView*>(managerDialog->getContentComponent()) : nullptr;
    auto* folderList = manager ? findSettingsControl<juce::ListBox>(*manager, "Plug-ins by folder") : nullptr;
    if (!folderList || !folderList->getListBoxModel() || !pluginCatalog->isScanning()) return false;
    const auto defaultLocations = PluginRuntime::defaultSearchLocations();
    if (folderList->getListBoxModel()->getNumRows() < defaultLocations.getNumPaths()) return false;
    const auto filename = juce::SystemStats::getEnvironmentVariable("UDAW_PLUGIN_MANAGER_SCREENSHOT", {});
    const auto screenshot = juce::File::isAbsolutePath(filename) ? juce::File(filename) : juce::File{};
    const juce::TemporaryFile cache(".xml");
    if (PluginManagerView::testLayout(std::make_shared<PluginCatalog>(cache.getFile()), screenshot) != 0) return false;
    managerDialog->closeButtonPressed();
    juce::PluginDescription compressor, delay;
    compressor.name = "Fixture Compressor";
    compressor.manufacturerName = "Z Audio";
    compressor.category = "Dynamics";
    compressor.pluginFormatName = "VST3";
    compressor.version = "2.0";
    compressor.numInputChannels = compressor.numOutputChannels = 2;
    compressor.uniqueId = 301;
    delay = compressor;
    delay.name = "Fixture Delay";
    delay.manufacturerName = "A Audio";
    delay.category = "Delay";
    delay.uniqueId = 302;
    auto instrument = compressor;
    instrument.name = "Fixture Instrument";
    instrument.uniqueId = 303;
    instrument.isInstrument = true;
    auto entries = PluginRuntime::stockEffects();
    entries.add(compressor);
    entries.add(delay);
    entries.add(instrument);
    browser->replaceCatalog(entries);
    search->setText({}, false);
    search->onTextChange();
    auto* model = list->getListBoxModel();
    if (model->getNumRows() != 2) return false;
    search->setText("Fixture", false);
    search->onTextChange();
    if (model->getNumRows() != 2 || model->getNameForRow(0) != compressor.name)
        return false;
    auto* headers = findSettingsControl<juce::TableHeaderComponent>(*browser);
    if (!headers) return false;
    headers->columnClicked(1, {});
    if (model->getNameForRow(0) != delay.name) return false;
    headers->columnClicked(2, {});
    if (sort->getSelectedId() != 2 || model->getNameForRow(0) != delay.name) return false;
    headers->columnClicked(2, {});
    if (model->getNameForRow(0) != compressor.name) return false;
    type->setText("Dynamics", juce::sendNotificationSync);
    list->selectRow(0);
    if (model->getNumRows() != 1 || !details->getText().contains("Z Audio") ||
        !details->getText().contains("Stereo compatibility"))
        return false;
    browser->addResults({delay});
    search->setText("Fixture", false);
    search->onTextChange();
    browser->replaceCatalog({compressor, instrument});
    if (model->getNumRows() != 1 || model->getNameForRow(0) != compressor.name) return false;
    browser->replaceCatalog({compressor, delay});
    const auto priorView = browser->viewState();
    browser->restoreView({});
    browser->restoreView(priorView);
    if (browser->viewState().search != priorView.search || browser->viewState().sort != priorView.sort ||
        browser->viewState().ascending != priorView.ascending) return false;
    const auto preview = juce::SystemStats::getEnvironmentVariable("UDAW_PLUGIN_BROWSER_SCREENSHOT", {});
    if (preview.isNotEmpty() && juce::File::isAbsolutePath(preview))
    {
        type->setSelectedId(1, juce::sendNotificationSync);
        list->selectRow(1);
        const juce::File imageFile(preview);
        if (imageFile.getParentDirectory().createDirectory().failed()) return false;
        auto output = imageFile.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(browser->createComponentSnapshot(browser->getLocalBounds()), *output))
            return false;
    }
    insertDialog->closeButtonPressed();
    auto track = session.arrangement().tracks.front();
    for (int i = 0; i < PluginRuntime::maxSlots; ++i)
        track.plugins.push_back({"Effect " + juce::String(i + 1), "<PLUGIN/>", {}, {}, false});
    if (!session.setTrackSettings(0, track))
        return false;
    updateControls();
    const auto* scrollbar = &rack.list.getViewport()->getVerticalScrollBar();
    if (rack.add.isEnabled() || !scrollbar->isVisible() ||
        !rack.list.getViewport()->getLocalBounds().contains(scrollbar->getBounds()))
        return false;
    rack.list.scrollToEnsureRowIsOnscreen(PluginRuntime::maxSlots - 1);
    if (rack.list.getViewport()->getViewPositionY() == 0)
        return false;
    rack.list.scrollToEnsureRowIsOnscreen(0);
    const auto click = [&](int row, const juce::String& action) {
        rack.list.scrollToEnsureRowIsOnscreen(row);
        if (auto* part = rack.list.getComponentForRowNumber(row))
            for (auto* child : part->getChildren())
                if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->getButtonText() == action &&
                    button->isVisible() && button->isEnabled())
                {
                    button->onClick();
                    return true;
                }
        return false;
    };
    if (!rack.list.reordered) return false;
    rack.list.reordered(0, 1);
    if (!click(1, "Bypass")) return false;
    rack.list.reordered(2, 1);
    if (!click(0, "Remove")) return false;
    const auto edited = session.arrangement().tracks.front().plugins;
    if (settingsWindow || !rack.add.isEnabled() || edited.size() != PluginRuntime::maxSlots - 1 ||
        edited[0].name != "Effect 3" || edited[1].name != "Effect 1" || !edited[1].bypassed)
        return false;
    stepHistory(false);
    if (session.arrangement().tracks.front().plugins.size() != PluginRuntime::maxSlots || rack.add.isEnabled())
        return false;
    stepHistory(true);
    if (session.arrangement().tracks.front().plugins != edited || !rack.add.isEnabled())
        return false;
    {
        auto& header = *rack.getParentComponent();
        const auto initialHeight = header.getHeight();
        header.setSize(header.getWidth(), maximumTrackHeight);
        const juce::ScopeGuard restore{[&] { header.setSize(header.getWidth(), initialHeight); }};
        rack.list.scrollToEnsureRowIsOnscreen(0);
        auto* source = rack.list.getComponentForRowNumber(0);
        if (!source || rack.list.getRowPosition(2, true).getCentreY() >= rack.list.getHeight()) return false;
        for (int i = 0; i < 3; ++i)
        {
            auto* row = rack.list.getComponentForRowNumber(i);
            if (!row || row->getHeight() != 21 || source->getLocalPoint(row, juce::Point<int>{}).y != 21 * i) return false;
            int count = 0;
            for (auto* child : row->getChildren())
                if (auto* button = dynamic_cast<TrackIcon*>(child); button && button->isVisible())
                {
                    const int x = row->getWidth() - 63 + 21 * count++;
                    if (button->getBounds() != juce::Rectangle<int>(x, 0, 20, 20) ||
                        button->getButtonText() == "Move up" || button->getButtonText() == "Move down") return false;
                }
            if (count != 3) return false;
        }
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_INLINE_INSERT_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(path))
        {
            auto out = juce::File(path).createOutputStream();
            if (!out || !out->setPosition(0) || out->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(header.createComponentSnapshot(header.getLocalBounds()), *out))
                return false;
        }
        const auto position = [&](int row, int offset) {
            return source->getLocalPoint(&rack.list, juce::Point<int>(8, rack.list.getRowPosition(row, true).getY() + offset)).toFloat();
        };
        const auto start = position(0, 4);
        const auto end = position(2, rack.list.getRowHeight() - 3);
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](juce::Point<float> point, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys::leftButtonModifier,
                                    0, 0, 0, 0, 0, source, source, now, start, now, 1, dragged);
        };
        source->mouseDown(event(start, false));
        source->mouseDrag(event(end, true));
        source->mouseUp(event(end, true));
        auto reordered = edited;
        std::rotate(reordered.begin(), reordered.begin() + 1, reordered.begin() + 3);
        if (session.arrangement().tracks.front().plugins != reordered || rack.list.getSelectedRow() != 2) return false;
        stepHistory(false);
        if (session.arrangement().tracks.front().plugins != edited) return false;
        stepHistory(true);
        if (session.arrangement().tracks.front().plugins != reordered) return false;
    }
    {
        const auto description = PluginRuntime::installedUdawPlugin("uDAW Echo Chamber");
        if (!description) return false;
        juce::String error;
        auto slot = loadNewPlugin(*description, session.sampleRate(), false, error);
        if (!slot.live) return false;
        track.plugins = {slot};
        if (!session.setTrackSettings(0, track)) return false;
        updateControls();
        rack.list.scrollToEnsureRowIsOnscreen(0);
        auto* row = rack.list.getComponentForRowNumber(0);
        if (!row) return false;
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> point(8, 8);
        row->mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, row, row, now, point, now, 2, false));
        if (!HostedPluginWindow::raiseExisting(*slot.live)) return false;
        HostedPluginWindow::disposeOwned(*getTopLevelComponent());
    }
    track.plugins.clear();
    if (!session.setTrackSettings(0, track))
        return false;
    updateControls();
    return true;
}

bool Editor::testTrackInsertAheadOfAutomation()
{
    if (session.addTrack() != 0 || session.addTrack() != 1) return false;
    const auto prior = session.arrangement();
    const auto anchor = prior.tracks.back().id;
    const auto last = static_cast<int>(prior.tracks.size()) - 1;
    const auto parameter = AutomationParameter::gain;
    const auto laneKey = std::pair{anchor, parameter};
    if (!session.addAutomationLane(last, parameter)) return false;
    midiEdited();
    if (!automationHeaders.contains(laneKey)) return false;
    Arrangement converted;
    auto& inserted = converted.tracks.emplace_back();
    inserted.name = "MIDI conversion fixture";
    inserted.isMidi = true;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 1;
    pattern->notes.push_back({0, 1, 60, 90});
    converted.midiClips.push_back({juce::Uuid{}, inserted.id, {}, 0, 1, pattern});
    std::vector<juce::Uuid> added;
    if (session.pasteTracks(std::move(converted), anchor, added).isNotEmpty() || added.size() != 1) return false;
    midiEdited();
    const auto row = trackIndex(anchor);
    return row == last + 1 && trackIndex(added.front()) == last &&
        automationHeaders.at(laneKey)->isVisible() &&
        automationHeaders.at(laneKey)->hasAlignedControls(trackHeaders[static_cast<size_t>(row)]->automationControlStart());
}
}
