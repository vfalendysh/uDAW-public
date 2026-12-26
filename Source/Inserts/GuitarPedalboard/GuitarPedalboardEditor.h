#pragma once

#include "GuitarPedalboard.h"

namespace studio
{
class GuitarPedalboardEditor final : public juce::AudioProcessorEditor, public juce::DragAndDropContainer,
                                    public juce::DragAndDropTarget, private juce::Timer, private juce::ComponentListener,
                                    private juce::AudioProcessorListener, private juce::ScrollBar::Listener
{
public:
    explicit GuitarPedalboardEditor(GuitarPedalboard& effect,
        juce::File favoritesFile = userWorkspace::root().getChildFile("Pedalboard Favorites.json"), bool ivoryStyle = false)
        : AudioProcessorEditor(effect), pedalboard(effect), ivory(ivoryStyle),
          performance(effect, [this](const std::function<void()>& change) {
              editBoard([&] { change(); return true; });
          }, ivory),
          header(ivory ? "Sound Meadow" : "Guitar Pedalboard", "Hover over a pedal for its sound and inspiration.", TrackBadge::electricGuitar, 0),
          library(std::move(favoritesFile), ivory)
    {
        setWantsKeyboardFocus(true);
        if (ivory) initialiseIvoryActions();
        addAndMakeVisible(header);
        addAndMakeVisible(performance);
        setUiCaption(openPatchButton, ivory ? "Open..." : "Open patch...");
        setUiCaption(savePatchButton, ivory ? "Save..." : "Save patch...");
        setUiCaption(patchesButton, "Patches...");
        setUiTooltip(openPatchButton, "Open a saved pedalboard patch.");
        setUiTooltip(savePatchButton, "Save the current pedalboard as a patch.");
        setUiTooltip(patchesButton, "Browse factory and saved pedalboard patches.");
        setUiTitle(patchesButton, "Patches...");
        patchesButton.setComponentID("pedal-factory-patches");
        for (auto* button : {&openPatchButton, &savePatchButton, &patchesButton})
        {
            styleButton(*button);
            if (!ivory || button != &patchesButton) addAndMakeVisible(*button);
        }
        setUiTitle(openPatchButton, ivory ? "Open..." : "Open patch...");
        setUiTitle(savePatchButton, ivory ? "Save..." : "Save patch...");
        if (ivory)
        {
            instrumentPanel::useFooterIcon(openPatchButton, instrumentPanel::FooterAction::open);
            instrumentPanel::useFooterIcon(savePatchButton, instrumentPanel::FooterAction::save);
        }
        openPatchButton.onClick = [this] { choosePatch(false); };
        savePatchButton.onClick = [this] { choosePatch(true); };
        patchesButton.onClick = [this] { browsePatches(); };
        patchStatus.setColour(juce::Label::textColourId, ivory ? juce::Colour(0xffdbd4bd) : secondary);
        patchStatus.setJustificationType(juce::Justification::centredRight);
        patchStatus.setBorderSize({});
        addAndMakeVisible(patchStatus);
        addAndMakeVisible(library);
        library.onFilterChange = [this] {
            picked = GuitarPedalboard::emptySlot;
            for (auto& miniature : palette) miniature->repaint();
        };
        for (size_t i = 0; i < palette.size(); ++i)
        {
            const auto type = static_cast<int>(i);
            auto tile = std::make_unique<PalettePedal>(*this, type, createThumbnail(type));
            tile->setComponentID("pedal-palette-" + juce::String(type));
            library.addPedal(static_cast<PedalType>(i), *tile);
            palette[i] = std::move(tile);
        }
        auto& deck = pedalDeck();
        for (size_t i = 0; i < slotTargets.size(); ++i)
        {
            auto& target = slotTargets[i];
            target.setComponentID("pedal-slot-" + juce::String(static_cast<int>(i)));
            target.onClick = [this, i] { chooseSlot(i); };
            deck.addAndMakeVisible(target);
        }
        flow.setColour(juce::Label::textColourId, ivory ? reverbLab::mint : text);
        flow.setJustificationType(juce::Justification::centred);
        flow.setText(tr("Output") + "  ←   " + tr("Drag pedals into slots. Signal flows from right to left.") + "   ←  " + tr("Input"),
                     juce::dontSendNotification);
        addAndMakeVisible(flow);
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint(juce::Desktop::getMousePosition());
        const auto available = display ? display->userArea.getWidth() - 2 * SettingsPanel::padding : editorWidth;
        const auto width = std::min(editorWidth, available);
        ivoryFullWidth = width;
        ivorySlotPitch = std::max(1, (width - 2 * deckSideInset) / static_cast<int>(columns));
        setSize(width, editorHeight(false));
        refreshBoard();
        zoomPreview.setComponentID("pedal-zoom-preview");
        zoomPreview.setInterceptsMouseClicks(false, false);
        zoomPreview.setAlwaysOnTop(true);
        addChildComponent(zoomPreview);
        addMouseListener(this, true);
        pedalboard.addListener(this);
        startTimerHz(18);
    }

    ~GuitarPedalboardEditor() override
    {
        stopTimer();
        removeMouseListener(this);
        pedalboard.removeListener(this);
        for (auto* button : {&openPatchButton, &savePatchButton, &patchesButton}) button->setLookAndFeel(nullptr);
        if (patchBrowser) patchBrowser->removeComponentListener(this);
        if (ivory)
        {
            ivoryScroll.removeListener(this);
            settleIvoryEdit(false);
        }
        else pedalboard.finishPatchPreview(originalPatch, false);
    }

    void mouseDown(const juce::MouseEvent&) override { hidePedalZoom(); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        const auto z = key.isKeyCode('Z') || key.isKeyCode('z');
        const auto y = key.isKeyCode('Y') || key.isKeyCode('y');
        if (!mods.isCommandDown() || mods.isAltDown() || (!z && !y) ||
            (patchBrowser && patchBrowser->isVisible())) return false;

        if (gestureDepth > 0) return true;
        const auto redo = y || mods.isShiftDown();
        auto& from = redo ? redoStates : undoStates;
        auto& to = redo ? undoStates : redoStates;
        if (from.empty()) return true;

        auto current = pedalboard.capturePatch();
        const juce::ScopedValueSetter applying(applyingEdit, true);
        if (pedalboard.restoreHistoryState(from.back()))
        {
            from.pop_back();
            to.push_back(std::move(current));
            refreshPatchBoard();
        }
        return true;
    }

    void paint(juce::Graphics& g) override
    {
        if (ivory)
        {
            instrumentPanel::paint(g, getLocalBounds());
            reverbLab::screen(g, ivoryScreenBounds().toFloat());
        }
        else
        {
            g.fillAll(panel);
            const auto deck = boardBounds().expanded(8).toFloat();
            juce::ColourGradient gradient(juce::Colour(0xff202a30), deck.getTopLeft(),
                                          juce::Colour(0xff0b0e13), deck.getBottomLeft(), false);
            g.setGradientFill(gradient);
            g.fillRoundedRectangle(deck, 12);
            for (float y = deck.getY() + 4; y < deck.getBottom() - 4; y += 4)
            {
                g.setColour(juce::Colours::black.withAlpha(0.17f));
                g.drawHorizontalLine(static_cast<int>(y), deck.getX() + 6, deck.getRight() - 6);
            }
            g.setColour(juce::Colours::white.withAlpha(0.13f));
            g.drawRoundedRectangle(deck.reduced(0.5f), 12, 1);
        }
        {
            const juce::Graphics::ScopedSaveState clip(g);
            if (ivory) g.reduceClipRegion(slotViewportBounds());
            for (size_t i = 0; i < slotTargets.size(); ++i)
            {
                const auto bounds = slotArea(i);
                if (bounds.isEmpty()) continue;
                if (placed[i].type >= 0 && highlighted != i) continue;
                const auto area = slotEnclosure(bounds);
                const auto border = layoutRoute.isCompact(i) ? pathColour(i >= GuitarPedalboard::slotCount).withAlpha(0.5f) : grid;
                g.setColour(highlighted == i ? accent : border);
                g.drawRoundedRectangle(area, enclosureRadius * pedalScale, highlighted == i ? 2.0f : 1.0f);
            }
        }
        drawCables(g);
    }

    void resized() override
    {
        if (ivory)
        {
            layoutIvory();
            placePedals();
            return;
        }
        auto heading = getLocalBounds().removeFromTop(boardHeaderHeight);
        auto actions = heading.removeFromRight(634).reduced(SettingsPanel::padding, 0);
        header.setBounds(heading);
        constexpr int patchButtonWidth = 112;
        savePatchButton.setBounds(actions.removeFromRight(patchButtonWidth).withSizeKeepingCentre(patchButtonWidth, settingsFooterHeight));
        actions.removeFromRight(SettingsPanel::padding);
        openPatchButton.setBounds(actions.removeFromRight(patchButtonWidth).withSizeKeepingCentre(patchButtonWidth, settingsFooterHeight));
        actions.removeFromRight(SettingsPanel::padding);
        patchesButton.setBounds(actions.removeFromRight(patchButtonWidth).withSizeKeepingCentre(patchButtonWidth, settingsFooterHeight));
        patchStatus.setBounds(actions.withTrimmedRight(SettingsPanel::padding));
        auto strip = getLocalBounds().withTrimmedTop(boardHeaderHeight).reduced(SettingsPanel::padding, 0);
        performance.setBounds(strip.removeFromTop(PedalboardPerformancePanel<GuitarPedalboard>::height));
        strip.removeFromTop(SettingsPanel::padding);
        library.setBounds(strip.removeFromTop(PedalboardLibrary::height));
        strip.removeFromTop(6);
        flow.setBounds(strip.removeFromTop(22));
        placePedals();
    }

private:
    friend struct PedalboardZoomTest;

    static constexpr int boardHeaderHeight = SettingsPage::headerHeight + SettingsPanel::padding;
    static constexpr int pedalAreaTop = boardHeaderHeight + PedalboardPerformancePanel<GuitarPedalboard>::height + SettingsPanel::padding + PedalboardLibrary::height + 28 + SettingsPanel::padding;
    static constexpr int ivoryHeaderHeight = settingsFooterHeight + 2 * SettingsPanel::padding;
    static constexpr int flowHeight = 22;
    static constexpr int ivoryPedalAreaTop = ivoryHeaderHeight + flowHeight + 2 * SettingsPanel::padding;
    static constexpr int ivoryLowerGutters = 4 * SettingsPanel::padding + PedalboardLibrary::ivoryHeight + instrumentPanel::footerHeight;
    static constexpr float pedalScale = 1.25f;
    static constexpr int deckSideInset = 22;
    static constexpr int editorWidth = 2 * deckSideInset + 142 * static_cast<int>(GuitarPedalboard::slotCount);
    static constexpr int deckBottomInset = 22;
    static constexpr int pedalBodyHeight = 208, thumbnailWidth = 107;
    static constexpr float enclosureRadius = 8.f;
    static constexpr int pedalHeight = static_cast<int>(pedalBodyHeight * pedalScale);
    static constexpr int slotInset = static_cast<int>(3 * pedalScale + 0.5f);
    static constexpr int splitDeckHeight = 2 * pedalHeight + SettingsPanel::padding;
    static constexpr int placedDragStart = static_cast<int>(GuitarPedalboard::pedalCount);
    static constexpr size_t columns = GuitarPedalboard::slotCount;
    using Slot = GuitarPedalboard::Slot;

    int ivoryWidthForPedals(int pedals) const
    {
        return ivoryFullWidth - (static_cast<int>(columns) - pedals) * ivorySlotPitch;
    }

    int ivoryBoardWidth() const { return ivoryWidthForPedals(ivoryVisiblePedals); }

    int ivoryControlWidth() const { return ivoryWidthForPedals(6) - 2 * SettingsPanel::padding; }

    int ivoryPerformanceHeight() const { return performance.ivoryHeightForWidth(ivoryControlWidth()); }

    int editorHeight(bool split) const
    {
        const auto deckHeight = split ? splitDeckHeight : pedalHeight;
        return ivory ? ivoryPedalAreaTop + deckHeight + ivoryLowerGutters + ivoryPerformanceHeight()
                     : pedalAreaTop + deckHeight + deckBottomInset;
    }

    juce::Rectangle<int> boardArea() const { return getLocalBounds().withTrimmedRight(ivoryDrawerExtension); }

    juce::Rectangle<int> ivoryScreenBounds() const
    {
        constexpr auto padding = SettingsPanel::padding;
        return boardArea().reduced(padding, 0).withTop(ivoryHeaderHeight).withBottom(boardBounds().getBottom() + padding);
    }

    void layoutIvory()
    {
        constexpr auto padding = SettingsPanel::padding;
        header.setBounds(getLocalBounds().withHeight(ivoryHeaderHeight));
        const auto screen = ivoryScreenBounds();
        flow.setBounds(screen.reduced(padding, 0).withTrimmedTop(padding).withHeight(flowHeight));
        auto controls = boardArea().reduced(padding, 0).withTop(screen.getBottom() + padding);
        library.setBounds(controls.removeFromTop(PedalboardLibrary::ivoryHeight));
        controls.removeFromTop(padding);
        performance.setBounds(controls.removeFromTop(ivoryPerformanceHeight()).withWidth(ivoryControlWidth()));
        auto footer = instrumentPanel::footerButtons(getLocalBounds());
        instrumentPanel::layoutFileButtons(getLocalBounds(), openPatchButton, savePatchButton);
        footer.removeFromLeft(2 * (reverbLab::selectorSize + padding));
        patchStatus.setBounds(instrumentPanel::layoutFooterActions(footer, cancelButton, okButton));
        if (ivoryBrowser && ivoryDrawerExtension > 0)
            ivoryBrowser->setBounds(getLocalBounds().withTrimmedTop(ivoryHeaderHeight)
                .withTrimmedBottom(instrumentPanel::footerHeight + padding)
                .withLeft(screen.getRight() + padding).withTrimmedRight(padding));
    }

    void initialiseIvoryActions()
    {
        openingPatch = pedalboard.capturePatch();
        if (pedalboard.projectTempo() > 0 && pedalboard.tempoSource->getIndex() != 0)
        {
            pedalboard.tempoSource->setValueNotifyingHost(0);
            performance.refresh();
        }
        ivoryDeck.setInterceptsMouseClicks(false, true);
        addAndMakeVisible(ivoryDeck);
        ivoryScroll.setComponentID("ivory-pedal-scroll");
        ivoryScroll.setTitle(tr("Scroll pedalboard"));
        ivoryScroll.setAutoHide(false);
        ivoryScroll.setColour(juce::ScrollBar::backgroundColourId, juce::Colour(0xff2c4037));
        ivoryScroll.setColour(juce::ScrollBar::thumbColourId, reverbLab::mint.withAlpha(0.65f));
        ivoryScroll.addListener(this);
        addChildComponent(ivoryScroll);
        performance.onVisiblePedalsChanged = [this](int count) {
            ivoryVisiblePedals = count;
            resizeIvory();
        };
        header.useInstrumentHeader();
        auto button = std::make_unique<juce::TextButton>();
        setUiTitle(*button, "Patches");
        setUiTooltip(*button, "Patches");
        button->setComponentID("ivory-coast-patches");
        button->setToggleable(true);
        button->onClick = [this] { toggleIvoryPatches(); };
        ivoryPatchesButton = button.get();
        header.addHeaderAction(std::move(button));

        setUiCaption(cancelButton, "Cancel");
        setUiCaption(okButton, "OK");
        cancelButton.setComponentID("ivory-coast-cancel");
        okButton.setComponentID("ivory-coast-ok");
        for (auto* action : {&cancelButton, &okButton})
        {
            styleButton(*action);
            setUiTitle(*action, action->getButtonText());
            addAndMakeVisible(*action);
        }
        instrumentPanel::useFooterIcon(cancelButton, instrumentPanel::FooterAction::cancel);
        instrumentPanel::useFooterIcon(okButton, instrumentPanel::FooterAction::accept);
        cancelButton.onClick = [this] { finishIvoryEdit(false); };
        okButton.onClick = [this] { finishIvoryEdit(true); };
    }

    void settleIvoryEdit(bool keep)
    {
        if (openingPatch.isEmpty()) return;
        auto saved = std::exchange(openingPatch, juce::MemoryBlock{});
        if (pedalboard.finishPatchPreview(saved, keep)) return;
        if (!keep && pedalboard.capturePatch() != saved) pedalboard.restoreHistoryState(saved);
    }

    void finishIvoryEdit(bool keep)
    {
        settleIvoryEdit(keep);
        closePluginEditorWindow(*this);
    }

    juce::MemoryBlock historyState()
    {
        // The serialized board reads atomic parameters and copies the layout and scenes under their own locks.
        // A gesture listener must avoid taking the audio callback lock while JUCE is notifying listeners.
        juce::MemoryBlock state;
        pedalboard.getStateInformation(state);
        return state;
    }

    void rememberEdit(juce::MemoryBlock before)
    {
        if (before == historyState()) return;
        if (undoStates.size() == 64) undoStates.pop_front();
        undoStates.push_back(std::move(before));
        redoStates.clear();
    }

    template <typename Edit>
    bool editBoard(Edit&& edit)
    {
        const juce::ScopedValueSetter applying(applyingEdit, true);
        auto before = pedalboard.capturePatch();
        if (!edit()) return false;
        rememberEdit(std::move(before));
        return true;
    }

    bool tracksGesture(int index) const
    {
        return juce::MessageManager::existsAndIsCurrentThread() && !applyingEdit &&
               !pedalboard.isLooperTransportParameter(index) && !(patchBrowser && patchBrowser->isVisible()) &&
               !(ivoryBrowser && ivoryBrowser->isVisible());
    }

    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}

    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override
    {
        if (tracksGesture(index) && gestureDepth++ == 0) gestureState = historyState();
    }

    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override
    {
        if (tracksGesture(index) && gestureDepth > 0 && --gestureDepth == 0)
            rememberEdit(std::exchange(gestureState, {}));
    }

    juce::String previewPatch(const PedalboardPatchBrowser::Patch& patch)
    {
        const auto mode = GuitarPedalboard::PatchLoad::preview;
        if (patch.isFactory())
        {
            if (!pedalboard.loadFactoryPatch(patch.style, patch.preset, mode)) return "Could not load the patch.";
        }
        else if (const auto error = pedalboard.openPatch(patch.file, mode); error.isNotEmpty())
            return error;
        refreshPatchBoard();
        return {};
    }

    void resizeIvory()
    {
        const auto fullWidth = ivoryBoardWidth() + ivoryDrawerExtension;
        const auto height = editorHeight(layoutRoute.isSplit());
        if (getWidth() == fullWidth && getHeight() == height) resized();
        else setSize(fullWidth, height);
        if (ivoryDrawerExtension > 0)
            if (auto* window = dynamic_cast<juce::DialogWindow*>(getTopLevelComponent());
                window && window->isOnDesktop())
            {
                const auto* peer = window->getPeer();
                const auto frame = peer ? peer->getFrameSizeIfPresent() : juce::ComponentPeer::OptionalBorderSize{};
                const auto right = window->getScreenBounds().getRight() + (frame ? frame->getRight() : 0);
                const auto overflow = right - window->getParentMonitorArea().getRight();
                if (overflow > 0) window->setTopLeftPosition(window->getX() - overflow, window->getY());
            }
    }

    void toggleIvoryPatches()
    {
        hidePedalZoom();
        const auto firstOpen = ivoryBrowser == nullptr;
        if (firstOpen)
        {
            ivoryBrowser = std::make_unique<PedalboardPatchBrowser>(pedalboard.patchScanner(), pedalboard.patchBrowserState(), true);
            ivoryBrowser->setComponentID("ivory-coast-patch-panel");
            ivoryBrowser->setAlwaysOnTop(true);
            ivoryBrowser->onPreview = [this](const auto& patch) { return previewPatch(patch); };
            ivoryBrowser->onClose = cancelButton.onClick;
            addChildComponent(*ivoryBrowser);
        }
        const auto show = !ivoryBrowser->isVisible();
        ivoryDrawerExtension = show ? PluginPresetPanel::width : 0;
        ivoryBrowser->setVisible(show);
        ivoryPatchesButton->setToggleState(show, juce::dontSendNotification);
        resizeIvory();
        if (show)
        {
            ivoryBrowser->toFront(false);
            ivoryBrowser->refreshSaved(patchLocations());
            if (firstOpen) ivoryBrowser->startBrowsing();
        }
    }

    void browsePatches()
    {
        if (patchBrowser && patchBrowser->isVisible())
        {
            if (patchBrowser->isCurrentlyBlockedByAnotherModalComponent())
                patchBrowser->enterModalState(true);
            patchBrowser->toFront(true);
            return;
        }
        if (patchBrowser) patchBrowser->removeComponentListener(this);
        originalPatch = pedalboard.capturePatch();
        auto browser = std::make_unique<PedalboardPatchBrowser>(pedalboard.patchScanner(), pedalboard.patchBrowserState());
        auto* view = browser.get();
        view->onPreview = [this](const auto& patch) { return previewPatch(patch); };
        view->onUse = [this](const PedalboardPatchBrowser::Patch& patch) {
            if (pedalboard.finishPatchPreview(originalPatch, true)) rememberEdit(originalPatch);
            if (!patch.isFactory()) lastPatch = patch.file;
            showPatchResult(trf(patch.isFactory() ? "Loaded factory patch {0}." : "Opened patch {0}.", {patch.name}), false);
        };
        patchBrowser.reset(createSettingsDialog(std::move(browser), *this, tr("Pedalboard patches")));
        patchBrowser->addComponentListener(this);
        if (patchBrowser->isCurrentlyBlockedByAnotherModalComponent())
            patchBrowser->enterModalState(true);
        else
            patchBrowser->setVisible(true);
        patchBrowser->toFront(true);
        view->refreshSaved(patchLocations());
        view->startBrowsing();
    }

    void componentVisibilityChanged(juce::Component& component) override
    {
        if (&component != patchBrowser.get() || component.isVisible()) return;
        if (pedalboard.finishPatchPreview(originalPatch, false)) refreshPatchBoard();
        originalPatch.reset();
    }

    PedalboardPatchScanner::Locations patchLocations() const
    {
        return {userWorkspace::root().getChildFile(userWorkspace::pedalboardPresets),
                userWorkspace::documents().getChildFile("Pedalboard Patches"),
                lastPatch == juce::File{} ? juce::File{} : lastPatch.getParentDirectory(),
                GuitarPedalboard::patchExtension};
    }

    void choosePatch(bool saving)
    {
        if (patchChooser) return;
        auto directory = lastPatch == juce::File{} ? userWorkspace::folder(userWorkspace::pedalboardPresets)
                                                  : lastPatch.getParentDirectory();
        const auto previous = userWorkspace::documents().getChildFile("Pedalboard Patches");
        if (!saving && lastPatch == juce::File{} && previous.isDirectory() &&
            directory.getNumberOfChildFiles(juce::File::findFiles, "*.udawpedalboard") == 0)
            directory = previous;
        const auto extension = juce::String(GuitarPedalboard::patchExtension);
        const auto initial = saving ? (lastPatch == juce::File{} ? directory.getChildFile(juce::String(ivory ? "Sound Meadow" : "Guitar Pedalboard") + extension) : lastPatch)
                                    : directory;
        patchChooser = std::make_unique<juce::FileChooser>(tr(saving ? "Save pedalboard patch" : "Open pedalboard patch"),
                                                           initial, "*" + extension, true, false, this);
        openPatchButton.setEnabled(false);
        savePatchButton.setEnabled(false);
        using Browser = juce::FileBrowserComponent;
        patchChooser->launchAsync((saving ? Browser::saveMode | Browser::warnAboutOverwriting : Browser::openMode) | Browser::canSelectFiles,
            [safe = juce::Component::SafePointer<GuitarPedalboardEditor>(this), saving](const juce::FileChooser& chooser) {
                const auto file = chooser.getResult();
                juce::MessageManager::callAsync([safe, file, saving] {
                    if (auto* editor = safe.getComponent()) editor->finishPatchChoice(file, saving);
                });
            });
    }

    void finishPatchChoice(const juce::File& file, bool saving)
    {
        patchChooser.reset();
        openPatchButton.setEnabled(true);
        savePatchButton.setEnabled(true);
        if (file == juce::File{}) return;

        juce::String error;
        if (saving) error = pedalboard.savePatch(file);
        else editBoard([&] {
            error = pedalboard.openPatch(file, ivory ? GuitarPedalboard::PatchLoad::preview : GuitarPedalboard::PatchLoad::apply);
            return error.isEmpty();
        });
        if (error.isNotEmpty())
        {
            const auto message = tr(error);
            patchStatus.setText(message, juce::dontSendNotification);
            patchStatus.setTooltip(message);
            return;
        }
        lastPatch = file;
        showPatchResult(trf(saving ? "Saved patch {0}." : "Opened patch {0}.", {file.getFileNameWithoutExtension()}), !saving);
        if (patchBrowser && patchBrowser->isVisible())
            static_cast<PedalboardPatchBrowser*>(patchBrowser->getContentComponent())->refreshSaved(patchLocations());
    }

    void refreshPatchBoard()
    {
        picked = GuitarPedalboard::emptySlot;
        for (auto& miniature : palette) miniature->repaint();
        refreshBoard();
        routeFeedback(true);
    }

    void showPatchResult(const juce::String& message, bool reload)
    {
        if (reload) refreshPatchBoard();
        patchStatus.setText(message, juce::dontSendNotification);
        patchStatus.setTooltip(message);
    }

    juce::Rectangle<int> boardBounds() const
    {
        return boardArea().withTrimmedTop(ivory ? ivoryPedalAreaTop : pedalAreaTop).reduced(deckSideInset, 0)
            .withTrimmedBottom(ivory ? ivoryLowerGutters + ivoryPerformanceHeight() : deckBottomInset);
    }

    juce::Rectangle<int> slotViewportBounds() const
    {
        const auto area = boardBounds();
        if (!ivory) return area;
        return area.withSizeKeepingCentre(std::min(area.getWidth(), ivoryVisiblePedals * ivorySlotPitch), area.getHeight());
    }

    juce::Rectangle<int> slotArea(size_t i) const
    {
        const auto area = slotViewportBounds();
        const auto count = static_cast<int>(columns);
        const auto column = static_cast<int>(i % columns);
        const auto pitch = ivory ? ivorySlotPitch : area.getWidth() / count;
        const auto inputEdge = ivory ? area.getRight() + ivoryScrollFromInput : area.getCentreX() + pitch * count / 2;
        const auto right = inputEdge - column * pitch;
        const juce::Rectangle<int> cell(right - pitch + slotInset, area.getY(), pitch - 2 * slotInset, area.getHeight());
        if (layoutRoute.isCompact(i)) return pathRow(cell, i >= columns);
        if (i >= columns) return {};
        return cell.withSizeKeepingCentre(cell.getWidth(), std::min(pedalHeight, cell.getHeight()));
    }

    static int unscaledPedalWidth(juce::Rectangle<int> area)
    {
        return juce::roundToInt(area.getWidth() / pedalScale);
    }

    static juce::AffineTransform pedalTransform(juce::Rectangle<int> area)
    {
        return juce::AffineTransform::scale(static_cast<float>(area.getWidth()) / unscaledPedalWidth(area), pedalScale)
            .translated(static_cast<float>(area.getX()), static_cast<float>(area.getY()));
    }

    static juce::Rectangle<float> pedalEnclosure(juce::Rectangle<int> bounds)
    {
        return bounds.toFloat().reduced(2).withTrimmedBottom(3);
    }

    static juce::Rectangle<float> slotEnclosure(juce::Rectangle<int> area)
    {
        return pedalEnclosure({0, 0, unscaledPedalWidth(area), pedalBodyHeight}).transformedBy(pedalTransform(area));
    }

    static juce::Rectangle<int> pathRow(juce::Rectangle<int> cell, bool lower)
    {
        const auto height = std::max(0, (cell.getHeight() - SettingsPanel::padding) / 2);
        return cell.withY(lower ? cell.getBottom() - height : cell.getY()).withHeight(height);
    }

    static juce::Colour pathColour(bool lower)
    {
        return juce::Colour(lower ? 0xffd6a067 : 0xff7bc3ba);
    }

    static juce::Point<float> cableEnd(juce::Rectangle<int> bounds, bool input)
    {
        const auto body = bounds.toFloat();
        const auto inset = 2.0f * body.getHeight() / pedalBodyHeight;
        return {input ? body.getRight() - inset : body.getX() + inset, body.getCentreY()};
    }

    static juce::Point<float> branchCableEnd(juce::Rectangle<int> bounds, bool input, bool lower)
    {
        const auto body = bounds.toFloat();
        const auto inset = 20.0f * body.getHeight() / pedalBodyHeight;
        return cableEnd(bounds, input).withY(lower ? body.getBottom() - inset : body.getY() + inset);
    }

    static void drawPatchCable(juce::Graphics& g, juce::Point<float> from, juce::Point<float> to,
                               juce::Colour thread)
    {
        constexpr float cableScale = 3.f;
        juce::Path cable;
        cable.startNewSubPath(from);
        const auto rise = std::abs(to.y - from.y);
        const auto run = from.x - to.x;
        if (rise > 0 && run > rise)
        {
            const auto middle = (from.x + to.x) * 0.5f;
            cable.lineTo(middle + rise * 0.5f, from.y);
            cable.lineTo(middle - rise * 0.5f, to.y);
        }
        else if (run > 0 && rise > run)
        {
            const auto x = (from.x + to.x) * 0.5f;
            const auto bend = std::copysign(run * 0.5f, to.y - from.y);
            cable.lineTo(x, from.y + bend);
            cable.lineTo(x, to.y - bend);
        }
        cable.lineTo(to);
        g.setColour(juce::Colour(0xff141b23));
        g.strokePath(cable, juce::PathStrokeType(6.0f * cableScale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path sheath;
        juce::PathStrokeType(4.0f * cableScale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
            .createStrokedPath(sheath, cable);
        const juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(sheath);
        g.setColour(thread.darker(0.9f));
        g.fillPath(sheath);
        const auto length = cable.getLength();
        for (float along = 1.5f; along < length; along += 3.1f * cableScale)
        {
            const auto centre = cable.getPointAlongPath(along);
            const auto direction = cable.getPointAlongPath(std::min(along + 0.5f, length)) - cable.getPointAlongPath(along - 0.5f);
            const auto tangent = direction / direction.getDistanceFromOrigin();
            const juce::Point<float> normal{-tangent.y, tangent.x};
            g.setColour(thread);
            const auto stitch = (tangent + normal) * (1.5f * cableScale);
            g.drawLine({centre - stitch, centre + stitch}, 1.15f * cableScale);
            g.setColour(thread.darker(0.3f));
            g.drawLine({centre + normal * (0.25f * cableScale), centre + (normal - tangent) * (1.6f * cableScale)}, 0.8f * cableScale);
        }
    }

    void drawCables(juce::Graphics& g) const
    {
        const juce::Graphics::ScopedSaveState clip(g);
        constexpr juce::uint32 serialInk = 0xff9ca6af;
        const auto serialColour = juce::Colour(serialInk);
        const auto viewport = slotViewportBounds();
        const auto inputX = viewport.getRight() + ivoryScrollFromInput + SettingsPanel::padding;
        const auto outputX = viewport.getRight() + ivoryScrollFromInput - static_cast<int>(columns) * ivorySlotPitch - SettingsPanel::padding;
        if (ivory)
        {
            const auto glass = ivoryScreenBounds().reduced(reverbLab::screenGlassInset);
            g.reduceClipRegion(viewport.withLeft(std::max(glass.getX(), outputX))
                                      .withRight(std::min(glass.getRight(), inputX)));
        }
        const auto connect = [&](size_t first, size_t end, std::optional<juce::Point<float>> source, juce::Colour colour,
                                 bool startsAtInput = false) {
            for (size_t i = first; i < end; ++i)
            {
                if (placed[i].type < 0) continue;
                const auto bounds = slotArea(i);
                const auto target = cableEnd(bounds, true);
                if (!source && startsAtInput) source = target.withX(static_cast<float>(inputX));
                if (source) drawPatchCable(g, *source, target, colour);
                startsAtInput = false;
                source = cableEnd(bounds, false);
            }
            return source;
        };
        const auto drawOutput = [&](std::optional<juce::Point<float>> source) {
            if (ivory && source) drawPatchCable(g, *source, source->withX(static_cast<float>(outputX)), serialColour);
        };
        const auto beforeSplit = connect(0, layoutRoute.isSplit() ? layoutRoute.split + 1 : columns, {}, serialColour, ivory);
        if (!layoutRoute.isSplit()) drawOutput(beforeSplit);
        if (!layoutRoute.isSplit()) return;
        for (bool lower : {false, true})
        {
            const auto offset = lower ? columns : 0;
            const auto source = branchCableEnd(slotArea(layoutRoute.split), false, lower);
            const auto last = connect(layoutRoute.split + 1 + offset, layoutRoute.mix + offset, source, pathColour(lower));
            const auto sink = layoutRoute.hasMixer() ? branchCableEnd(slotArea(layoutRoute.mix), true, lower)
                                                     : last->withX(static_cast<float>(ivory ? outputX : boardBounds().getX() - 4));
            drawPatchCable(g, *last, sink, pathColour(lower));
        }
        if (layoutRoute.hasMixer()) drawOutput(connect(layoutRoute.mix, columns, {}, serialColour));
    }

    juce::Component& pedalDeck() { return ivory ? ivoryDeck : static_cast<juce::Component&>(*this); }

    int maxIvoryScroll() const
    {
        return std::max(0, static_cast<int>(columns) * ivorySlotPitch - slotViewportBounds().getWidth());
    }

    void scrollBarMoved(juce::ScrollBar*, double start) override
    {
        ivoryScrollFromInput = maxIvoryScroll() - juce::roundToInt(start);
        placePedals();
        repaint();
    }

    void placePedals()
    {
        hidePedalZoom();
        if (ivory)
        {
            const auto view = slotViewportBounds();
            const auto maxOffset = maxIvoryScroll();
            ivoryScrollFromInput = juce::jlimit(0, maxOffset, ivoryScrollFromInput);
            ivoryDeck.setBounds(view);
            ivoryScroll.setVisible(maxOffset > 0);
            ivoryScroll.setBounds(view.getX(), view.getBottom() + 1, view.getWidth(), 6);
            ivoryScroll.setRangeLimits(0, view.getWidth() + maxOffset, juce::dontSendNotification);
            ivoryScroll.setCurrentRange(maxOffset - ivoryScrollFromInput, view.getWidth(), juce::dontSendNotification);
            ivoryScroll.setSingleStepSize(ivorySlotPitch);
        }
        for (size_t i = 0; i < slotTargets.size(); ++i)
        {
            const auto area = slotArea(i) - ivoryDeck.getPosition();
            slotTargets[i].setBounds(area);
            slotTargets[i].setVisible(!area.isEmpty());
            if (auto* pedal = pedals[i].get())
            {
                pedal->setVisible(!area.isEmpty());
                if (area.isEmpty()) continue;
                // Lay out each face at its original size, then scale its artwork and child controls together.
                pedal->setBounds(0, 0, unscaledPedalWidth(area), pedalBodyHeight);
                pedal->setTransform(pedalTransform(area));
            }
        }
    }

    void refreshBoard()
    {
        const auto requested = pedalboard.layout();
        if (placed != requested)
        {
            // Keep the attachment instances when a pedal moves to a new position.
            auto previous = std::move(pedals);
            for (size_t i = 0; i < requested.size(); ++i)
            {
                const auto& entry = requested[i];
                if (entry.type < 0) continue;
                const auto found = std::find(placed.begin(), placed.end(), entry);
                if (found != placed.end())
                    pedals[i] = std::move(previous[static_cast<size_t>(found - placed.begin())]);
                if (!pedals[i])
                {
                    pedals[i] = std::make_unique<PedalView>(*this, entry, knobLook);
                    pedalDeck().addAndMakeVisible(*pedals[i]);
                }
                pedals[i]->slot = i;
            }
            placed = requested;
            layoutRoute = GuitarPedalboard::routing(placed);
        }
        for (size_t i = 0; i < slotTargets.size(); ++i)
        {
            const auto type = placed[i].type;
            const auto name = type < 0 ? tr("Empty") : tr(GuitarPedalboard::names[static_cast<size_t>(type)]);
            const auto path = layoutRoute.isCompact(i) ? tr(i >= columns ? "Path B" : "Path A") + "  ·  " : juce::String{};
            const auto title = path + trf("Pedal slot {0}", {juce::String(static_cast<int>(i % columns + 1))}) + "  " + name;
            slotTargets[i].setTitle(title);
            slotTargets[i].setTooltip(title);
        }
        const auto height = editorHeight(layoutRoute.isSplit());
        if (getHeight() != height) setSize(getWidth(), height);
        else placePedals();
        const auto assignments = pedalboard.expressions();
        for (const auto& pedal : pedals)
            if (pedal) pedal->showAssignments(assignments);
        repaint();
    }

    void pickPedal(int type)
    {
        picked = picked == type ? GuitarPedalboard::emptySlot : type;
        for (auto& miniature : palette) miniature->repaint();
    }

    void chooseSlot(size_t i)
    {
        if (picked >= 0)
        {
            routeFeedback(editBoard([&] { return pedalboard.setPedal(i, std::exchange(picked, GuitarPedalboard::emptySlot)); }));
            for (auto& miniature : palette) miniature->repaint();
            refreshBoard();
        }
    }

    std::optional<size_t> slotAt(juce::Point<int> point) const
    {
        if (ivory && !slotViewportBounds().contains(point)) return {};
        for (size_t i = 0; i < slotTargets.size(); ++i)
        {
            const auto area = slotArea(i);
            if (!area.isEmpty() && area.expanded(3, 0).contains(point)) return i;
        }
        return {};
    }

    bool isInterestedInDragSource(const SourceDetails& source) override
    {
        return source.description.isInt() && source.sourceComponent != nullptr && isParentOf(source.sourceComponent.get());
    }

    bool isFavoriteDrop(juce::Point<int> point) const
    {
        return library.isFavoriteDropPoint(library.getLocalPoint(this, point));
    }

    void itemDragMove(const SourceDetails& source) override
    {
        highlighted = slotAt(source.localPosition);
        library.highlightFavoriteDrop(isFavoriteDrop(source.localPosition));
        repaint();
    }

    void itemDragExit(const SourceDetails&) override
    {
        highlighted.reset();
        library.highlightFavoriteDrop(false);
        repaint();
    }

    void setFavorite(int item, bool add, bool reveal = false)
    {
        if (!juce::isPositiveAndBelow(item, static_cast<int>(GuitarPedalboard::pedalCount))) return;
        if (library.setFavorite(static_cast<PedalType>(item), add, reveal))
            routeFeedback(true);
        else routeFeedback(false, "Could not save pedal favorites.");
    }

    void itemDropped(const SourceDetails& source) override
    {
        const auto item = static_cast<int>(source.description);
        if (isFavoriteDrop(source.localPosition))
        {
            const auto slot = item - placedDragStart;
            if (item < placedDragStart) setFavorite(item, true, true);
            else if (juce::isPositiveAndBelow(slot, static_cast<int>(GuitarPedalboard::boardCellCount)))
                setFavorite(pedalboard.layout()[static_cast<size_t>(slot)].type, true, true);
        }
        else if (const auto target = slotAt(source.localPosition))
        {
            const auto moved = editBoard([&] {
                return item < placedDragStart ? pedalboard.insertPedal(*target, item)
                                              : pedalboard.insertMovedPedal(static_cast<size_t>(item - placedDragStart), *target);
            });
            routeFeedback(moved, "No room to insert a pedal here.");
            picked = GuitarPedalboard::emptySlot;
            for (auto& miniature : palette) miniature->repaint();
        }
        itemDragExit(source);
    }

    void finishPlacedDrag(size_t slot, const Slot& dragged, const juce::MouseEvent& event)
    {
        // The source receives mouse-up even when the pointer leaves the editor.
        const auto point = getLocalPoint(nullptr, event.getScreenPosition());
        if (isDragAndDropActive() && !isFavoriteDrop(point) && !slotAt(point))
        {
            if (pedalboard.layout()[slot] == dragged)
            {
                const auto removed = editBoard([&] { return pedalboard.setPedal(slot, GuitarPedalboard::emptySlot); });
                routeFeedback(removed, removed ? nullptr : "Free space on the main row before removing Split.");
            }
        }
    }

    void routeFeedback(bool accepted, const char* error = nullptr)
    {
        if (accepted)
            flow.setText(tr("Output") + "  ←   " + tr("Drag pedals into slots. Signal flows from right to left.") + "   ←  " + tr("Input"),
                         juce::dontSendNotification);
        else
            flow.setText(tr(error ? error : "Keep Mixer to the left of Split and Path B between them."), juce::dontSendNotification);
    }

    struct SlotTarget final : juce::Button
    {
        SlotTarget() : juce::Button(juce::String{}) { setWantsKeyboardFocus(true); }
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            if (!over && !hasKeyboardFocus(true)) return;
            g.setColour(accent.withAlpha(0.6f));
            g.drawRoundedRectangle(slotEnclosure(getLocalBounds()), enclosureRadius * pedalScale, 1.5f);
        }
    };

    static void setPedalDescription(juce::Component& component, juce::SettableTooltipClient& tooltip, size_t id)
    {
        const auto type = static_cast<PedalType>(id);
        const auto info = describePedal(type);
        const auto reference = pedalReference(type);
        const auto inspiration = reference.model ? juce::String(reference.model) : tr(info.inspiration);
        const auto title = tr(GuitarPedalboard::names[id]);
        const auto detail = tr(info.sound) + "\n" + trf("Inspired by {0}", {inspiration});
        component.setTitle(title);
        component.setDescription(detail);
        tooltip.setTooltip(title + "\n" + detail);
    }

    struct PalettePedal final : juce::Button
    {
        PalettePedal(GuitarPedalboardEditor& board, int type, juce::Image thumbnail)
            : juce::Button(tr(GuitarPedalboard::names[static_cast<size_t>(type)])), owner(board), image(std::move(thumbnail)), id(type)
        {
            setPedalDescription(*this, *this, static_cast<size_t>(type));
            setWantsKeyboardFocus(true);
            onClick = [this] { owner.pickPedal(id); };
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (!event.mods.isPopupMenu())
            {
                juce::Button::mouseDown(event);
                return;
            }
            const auto favorited = owner.library.isFavorite(static_cast<PedalType>(id));
            juce::PopupMenu menu;
            menu.addItem(1, tr(favorited ? "Remove from Favorites" : "Add to Favorites"));
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this),
                [safe = juce::Component::SafePointer<PalettePedal>(this), favorited](int choice) {
                    if (safe != nullptr && choice == 1) safe->owner.setFavorite(safe->id, !favorited);
                });
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::deleteKey && owner.library.showingFavorites())
            {
                owner.setFavorite(id, false);
                return true;
            }
            return juce::Button::keyPressed(key);
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!event.mods.isPopupMenu() && event.getDistanceFromDragStart() > 5 && !owner.isDragAndDropActive())
                owner.startDragging(id, this);
            juce::Button::mouseDrag(event);
        }

        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            const auto box = juce::RectanglePlacement(juce::RectanglePlacement::centred)
                                 .appliedTo(image.getBounds().toFloat(), getLocalBounds().reduced(5, 2).toFloat());
            g.drawImage(image, box);
            if (over || owner.picked == id || hasKeyboardFocus(true))
            {
                g.setColour(accent);
                g.drawRoundedRectangle(box.expanded(1, 0), 4, 1);
            }
        }

        GuitarPedalboardEditor& owner;
        juce::Image image;
        int id;
    };

    struct KnobLook final : juce::LookAndFeel_V4
    {
        void drawLinearSlider(juce::Graphics& g, int, int startY, int, int height, float position, float, float,
                              juce::Slider::SliderStyle, juce::Slider& slider) override
        {
            if (slider.getProperties().contains("graphic-eq-fader"))
            {
                const auto x = slider.getWidth() * 0.5f;
                const juce::Rectangle<float> rail(x - 2.2f, startY - 3.f, 4.4f, height + 6.f);
                g.setColour(juce::Colour(0xff211d26));
                g.fillRoundedRectangle(rail, 2.f);
                g.setColour(slider.hasKeyboardFocus(true) ? accent : juce::Colour(0xff8c8493));
                g.drawRoundedRectangle(rail, 2.f, .65f);
                const auto neutral = slider.getPositionOfValue(0.0);
                g.setColour(juce::Colour(0xffb7b1b4).withAlpha(.7f));
                g.drawLine(x - 2.8f, neutral, x + 2.8f, neutral, .65f);
                const auto cap = juce::Rectangle<float>(std::min(10.f, slider.getWidth() - 1.f), 11.f).withCentre({x, position});
                if (slider.getProperties().getWithDefault("expression-assigned", false))
                {
                    g.setColour(juce::Colour(0xffffbc75));
                    g.fillRoundedRectangle(cap.expanded(.6f), 2.f);
                }
                paintPedalSlideThumb(g, cap, true);
                return;
            }
            auto box = slider.getLocalBounds().toFloat().reduced(2);
            const auto readout = box.removeFromRight(16);
            const auto pedal = box.reduced(2, 1);
            g.setColour(slider.hasKeyboardFocus(true) ? accent : juce::Colour(0xff252129));
            g.fillRoundedRectangle(pedal, 4);
            const auto manual = static_cast<float>(slider.getValue() / 100.0);
            const auto remote = static_cast<float>(slider.getProperties().getWithDefault("expression-position", -1.0));
            const auto level = !slider.isMouseButtonDown() && remote >= 0 ? remote : manual;
            const auto surface = pedal.reduced(4, 3).withTrimmedTop(14 * (1 - level)).withTrimmedBottom(12 * level);
            g.setGradientFill({juce::Colour(0xff51545b), surface.getTopLeft(), juce::Colour(0xff24252c), surface.getBottomRight(), false});
            g.fillRoundedRectangle(surface, 3);
            for (int rib = 1; rib < 9; ++rib)
            {
                const auto y = surface.getY() + rib * surface.getHeight() / 9;
                g.setColour(juce::Colour(0xff1c1d24));
                g.drawHorizontalLine(juce::roundToInt(y), surface.getX() + 2, surface.getRight() - 2);
            }
            for (int dot = 0; dot < 5; ++dot)
            {
                const auto y = readout.getBottom() - 8 - dot * (readout.getHeight() - 16) / 4;
                g.setColour(dot <= level * 4 ? juce::Colour(0xfffac480) : juce::Colour(0xff5e3c3e));
                g.fillEllipse(readout.getCentreX() - 2, y - 2, 4, 4);
            }
        }

        void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float position, float start, float end,
                              juce::Slider& slider) override
        {
            const auto centre = juce::Point<float>(x + w * 0.5f, y + h * 0.5f);
            const auto compact = static_cast<bool>(slider.getProperties().getWithDefault("compact-pedal-knob", false));
            const auto radius = compact ? 8.5f : 12.5f;
            const auto indicatorInset = compact ? 3.0f : 4.0f;
            const auto circle = juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(centre);
            g.setColour(juce::Colours::black.withAlpha(0.50f));
            g.fillEllipse(circle.expanded(2).translated(0, 2));
            const bool assigned = slider.getProperties().getWithDefault("expression-assigned", false);
            const auto track = assigned ? juce::Colour(0xffffbc75) : juce::Colours::white.withAlpha(0.68f);
            paintRotaryValueArc(g, centre, radius + indicatorInset, start, end, position,
                                slider.isEnabled() ? 1.f : .48f, track, assigned ? 2.f : 1.5f, /*glow=*/false);
            g.setGradientFill({juce::Colour(0xff646970), circle.getTopLeft(), juce::Colour(0xff11171c), circle.getBottomRight(), false});
            g.fillEllipse(circle);
            g.setColour(juce::Colour(0xff0a0d10));
            g.drawEllipse(circle, 1.2f);
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.drawEllipse(circle.reduced(3), 0.8f);
            const auto angle = start + position * (end - start);
            const juce::Point<float> direction {std::sin(angle), -std::cos(angle)};
            g.setColour(juce::Colour(0xffeee7c8));
            g.drawLine({centre + direction * (radius * 0.48f), centre + direction * (radius * 0.86f)}, 1.75f);
        }
    };

    struct Footswitch final : juce::Button
    {
        Footswitch(const juce::String& name, bool compactStyle) : juce::Button(name), compact(compactStyle)
        {
            setToggleable(true);
            setClickingTogglesState(true);
            setTitle(name);
            setTooltip(tr("Click the footswitch to turn this pedal on or off."));
        }

        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            auto area = getLocalBounds().toFloat();
            if (compact) area = area.withSizeKeepingCentre(area.getWidth(), 23.f);
            drawPedalFootswitch(g, area, over, down, hasKeyboardFocus(true));
        }

        const bool compact;
    };

    struct Control final : juce::MouseListener
    {
        struct Caption final : juce::Label
        {
            void paint(juce::Graphics& g) override
            {
                if (!vertical) { juce::Label::paint(g); return; }
                const auto bounds = getLocalBounds();
                const auto centre = bounds.getCentre().toFloat();
                juce::Graphics::ScopedSaveState state(g);
                g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, centre.x, centre.y));
                g.setFont(getFont());
                g.setColour(findColour(juce::Label::textColourId));
                g.drawFittedText(getText(), bounds.withSizeKeepingCentre(bounds.getHeight(), bounds.getWidth()),
                                 juce::Justification::centred, 1);
            }

            bool vertical = false;
        };

        void attachMenu(size_t knobIndex, bool timed, std::function<void(juce::Component&)> open)
        {
            index = knobIndex;
            onMenu = std::move(open);
            knob.reservePopupClicks();
            knob.addMouseListener(this, false);
            knob.setTooltip(knob.getTooltip() + "\n" + tr(timed ? "Right-click for tempo sync and the expression pedal."
                                                               : "Right-click to assign the expression pedal."));
            if (!timed) return;
            caption = label.getText();
            label.setInterceptsMouseClicks(true, false);
            label.setMouseCursor(juce::MouseCursor::PointingHandCursor);
            label.setTooltip(tr("Click to choose a tempo sync division."));
            label.addMouseListener(this, false);
        }

        void mouseUp(const juce::MouseEvent& event) override
        {
            const auto fromLabel = event.eventComponent == &label;
            if (onMenu && !event.mouseWasDraggedSinceMouseDown() && (fromLabel || event.mods.isPopupMenu())) onMenu(*event.eventComponent);
        }

        Control(juce::RangedAudioParameter* parameter, juce::RangedAudioParameter& prototype, KnobLook& look,
                bool treadleControl = false)
        {
            const auto name = prototype.getName(64);
            knob.setLookAndFeel(&look);
            knob.setSliderStyle(treadleControl ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
            if (treadleControl)
                knob.setTooltip(tr("Drag to bend between heel and toe. MIDI CC 11 also controls the treadle."));
            knob.setRotaryParameters(3.93f, 8.63f, true);
            knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob.setTitle(name);
            if (!treadleControl) knob.setTooltip(name);
            knob.setPopupDisplayEnabled(true, true, nullptr);
            const auto range = prototype.getNormalisableRange();
            knob.setNormalisableRange({range.start, range.end, range.interval, range.skew, range.symmetricSkew});
            knob.setDoubleClickReturnValue(true, prototype.convertFrom0to1(prototype.getDefaultValue()));
            knob.textFromValueFunction = [&prototype](double natural) {
                return prototype.getText(prototype.convertTo0to1(static_cast<float>(natural)), 0);
            };
            if (parameter)
            {
                attachment = std::make_unique<juce::ParameterAttachment>(*parameter, [this, parameter, &prototype](float natural) {
                    knob.setValue(prototype.convertFrom0to1(parameter->convertTo0to1(natural)), juce::dontSendNotification);
                });
                knob.onValueChange = [this, parameter, &prototype] {
                    const auto natural = parameter->convertFrom0to1(prototype.convertTo0to1(static_cast<float>(knob.getValue())));
                    if (dragging) attachment->setValueAsPartOfGesture(natural);
                    else attachment->setValueAsCompleteGesture(natural);
                };
                knob.onDragStart = [this] { dragging = true; attachment->beginGesture(); };
                knob.onDragEnd = [this] { dragging = false; attachment->endGesture(); };
                attachment->sendInitialUpdate();
            }
            else knob.setValue(prototype.convertFrom0to1(prototype.getDefaultValue()), juce::dontSendNotification);

            label.setText(name == tr("Effect Level") ? tr("Level") : name, juce::dontSendNotification);
            label.setFont(juce::FontOptions(9.25f));
            label.setJustificationType(juce::Justification::centred);
            label.setMinimumHorizontalScale(0.58f);
            label.setBorderSize({});
            label.setInterceptsMouseClicks(false, false);
            label.setColour(juce::Label::textColourId, juce::Colour(0xfff5f0e1));
        }

        ~Control() { knob.setLookAndFeel(nullptr); }

        ValueHintSlider knob;
        Caption label;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        bool dragging = false;
        size_t index = 0;
        juce::String caption;
        std::function<void(juce::Component&)> onMenu;
    };

    class ModeSwitch final : public juce::Slider
    {
    public:
        ModeSwitch(juce::RangedAudioParameter* parameter, const juce::AudioParameterChoice& prototype, PedalType type)
            : ModeSwitch(parameter, prototype, type == PedalType::compressor ? tr("Compressor mode") : prototype.getName(64),
                         prototype.choices, shortNames(type, prototype), false)
        {
            if (type == PedalType::synth) look.heading = getTitle();
            if (type == PedalType::bucketEcho || type == PedalType::vintageFuzz || type == PedalType::vintageBoost ||
                type == PedalType::envelopeFilter || type == PedalType::fetComp) look.showValue = true;
            if (type == PedalType::twinDrive || type == PedalType::glassforgeDrive || type == PedalType::relayDrive ||
                type == PedalType::twinCabinet || type == PedalType::centerlineBoost ||
                type == PedalType::tailguardGate || type == PedalType::clearpathGate ||
                 type == PedalType::cabinetSpin || type == PedalType::breakwaterReverb || type == PedalType::midnightMotion)
                look.readoutLabel = prototype.getName(64);
            if (type == PedalType::crimsonOverdrive)
                look.readoutLabel = prototype.getParameterID().endsWith("-boost-target") ? tr("Boost") : tr("Voice");
            if (type == PedalType::goldCascade)
                look.readoutLabel = prototype.getParameterID().endsWith("-bass") ? tr("Bass") : tr("Path");
            if (type == PedalType::looper && prototype.getParameterID().endsWith("-playback")) look.showValue = true;
            if (type == PedalType::contourComp || type == PedalType::graniteDrive || type == PedalType::tideChorus ||
                type == PedalType::prismFlange || type == PedalType::cascadePhase || type == PedalType::signalDelay ||
                type == PedalType::glimmerReverb || type == PedalType::envelopeTremolo)
                look.readoutLabel = prototype.getName(64);
        }

        ModeSwitch(juce::RangedAudioParameter* parameter, const juce::AudioParameterFloat& prototype)
            : ModeSwitch(parameter, prototype, prototype.getName(64), numberStops(prototype), {}, false)
        {
            look.readoutLabel = getTitle();
        }

        ModeSwitch(juce::RangedAudioParameter* parameter, const juce::RangedAudioParameter& prototype)
            : ModeSwitch(parameter, prototype, prototype.getName(64), {tr("Muted"), tr("Open")}, {}, true) {}

        ~ModeSwitch() override { setLookAndFeel(nullptr); }

        void mouseDown(const juce::MouseEvent& event) override
        {
            const auto binary = look.names.size() == 2;
            directClick = binary || (!look.usesReadout() && event.y >= look.headingHeight() + PedalSliderSwitchLook::captionTop);
            if (!directClick)
            {
                juce::Slider::mouseDown(event);
                return;
            }
            if (isShowing()) grabKeyboardFocus();
            const auto stop = binary ? 1 - juce::roundToInt(getValue())
                                     : juce::jlimit(0, look.names.size() - 1, event.x * look.names.size() / getWidth());
            setValue(stop, juce::sendNotificationSync);
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (!directClick) juce::Slider::mouseDrag(event);
        }

        void mouseUp(const juce::MouseEvent& event) override
        {
            if (!std::exchange(directClick, false)) juce::Slider::mouseUp(event);
        }

    private:
        ModeSwitch(juce::RangedAudioParameter* parameter, const juce::RangedAudioParameter& prototype,
                   const juce::String& title, juce::StringArray names, juce::StringArray captions, bool mute)
        {
            look.names = captions.size() == names.size() ? std::move(captions) : names;
            look.mute = mute;
            setLookAndFeel(&look);
            setTitle(title);
            setSliderStyle(LinearHorizontal);
            setTextBoxStyle(NoTextBox, false, 0, 0);
            setRange(0, names.size() - 1, 1);
            setScrollWheelEnabled(false);
            setWantsKeyboardFocus(true);
            textFromValueFunction = [names = std::move(names)](double value) { return names[juce::roundToInt(value)]; };
            const auto firstStop = prototype.getNormalisableRange().start;
            // Mixer parameters store true for muted, while the faceplate reads Muted to Open.
            if (!parameter)
            {
                const auto value = prototype.convertFrom0to1(prototype.getDefaultValue());
                setValue(mute ? 1.0f - value : value - firstStop, juce::dontSendNotification);
                return;
            }
            attachment = std::make_unique<juce::ParameterAttachment>(*parameter, [this, parameter, &prototype, mute, firstStop](float value) {
                const auto natural = prototype.convertFrom0to1(parameter->convertTo0to1(value));
                const auto selected = mute ? 1.0f - natural : natural - firstStop;
                setValue(selected, juce::dontSendNotification);
                setTooltip(getTitle() + "  ·  " + getTextFromValue(selected));
            });
            onValueChange = [this, parameter, &prototype, mute, firstStop] {
                const auto selected = static_cast<float>(getValue());
                const auto value = parameter->convertFrom0to1(prototype.convertTo0to1(mute ? 1.0f - selected : firstStop + selected));
                if (dragging) attachment->setValueAsPartOfGesture(value);
                else attachment->setValueAsCompleteGesture(value);
            };
            onDragStart = [this] { dragging = true; attachment->beginGesture(); };
            onDragEnd = [this] { dragging = false; attachment->endGesture(); };
            attachment->sendInitialUpdate();
        }

        static juce::StringArray numberStops(const juce::AudioParameterFloat& prototype)
        {
            juce::StringArray stops;
            const auto range = prototype.getNormalisableRange();
            for (auto value = juce::roundToInt(range.start); value <= juce::roundToInt(range.end); ++value)
                stops.add(juce::String(value));
            return stops;
        }

        static juce::StringArray shortNames(PedalType type, const juce::AudioParameterChoice& prototype)
        {
            switch (type)
            {
                case PedalType::compressor: return {"Dyna", "Kly", "CS-2", tr("Opt")};
                case PedalType::wah:
                    if (prototype.getParameterID().endsWith("-mode")) return {tr("Manual"), tr("Up"), tr("Down")};
                    return {};
                case PedalType::booster: return {tr("Clean"), tr("Treble"), tr("Warm")};
                case PedalType::polyPitch: return {tr("Shift"), "-8ve", "+8ve"};
                case PedalType::swell: return {tr("Swell"), tr("Volume")};
                case PedalType::transparentDrive: return {tr("Open"), "Sym", "Asym"};
                case PedalType::split:
                    if (prototype.getParameterID().endsWith("-bands")) return {tr("Full"), tr("Cross")};
                    return {tr("Parallel"), "L / R"};
                case PedalType::routeMix: return {"+", "-"};
                case PedalType::looper:
                    if (prototype.getParameterID().endsWith("-transport")) return {tr("Stop"), tr("Rec"), tr("Play"), tr("Dub")};
                    return {};
                case PedalType::chordHold: return {tr("Latch"), tr("Momentary")};
                case PedalType::acousticSim: return {tr("Small"), tr("Jumbo"), tr("Piezo")};
                case PedalType::slicer: return {tr("Even"), tr("Skip"), tr("Sync"), tr("Burst")};
                case PedalType::feedback: return {"1x", "2x", "3x"};
                case PedalType::keyHarmony:
                    if (prototype.getParameterID().endsWith("-scale")) return {tr("Maj"), tr("Min")};
                    if (prototype.getParameterID().endsWith("-interval")) return {"3rd", "5th", "-3rd"};
                    if (prototype.getParameterID().endsWith("-mode")) return {tr("Key"), tr("Bend")};
                    return {};
                case PedalType::synth:
                    if (prototype.getParameterID().endsWith("-octave")) return {"-1", "0", "+1"};
                    return {};
                default: return {};
            }
        }

        PedalSliderSwitchLook look;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        bool dragging = false, directClick = false;
    };

    struct PedalView final : juce::Component, juce::SettableTooltipClient
    {
        PedalView(GuitarPedalboardEditor& board, Slot entry, KnobLook& look, bool preview = false)
            : owner(board), model(entry), id(static_cast<size_t>(entry.type)), colour(colourFor(id)),
              foot(tr(GuitarPedalboard::names[id]), owner.ivory),
              secondaryFoot(id == static_cast<size_t>(PedalType::amberSustain) ? tr("Feedback") :
                            id == static_cast<size_t>(PedalType::crimsonOverdrive) ? tr("Boost") : tr("Octave up"), owner.ivory),
              isPreview(preview)
        {
            addAndMakeVisible(foot);
            const auto type = static_cast<PedalType>(id);
            const auto expression = type == PedalType::expressionPitch;
            const auto& prototype = owner.pedalboard.pedals[id];
            const auto* bank = preview ? nullptr : &owner.pedalboard.controls(model);
            if (bank) toggle = std::make_unique<juce::ButtonParameterAttachment>(*bank->on, foot, nullptr);
            if (type == PedalType::octaveFuzz)
            {
                addAndMakeVisible(secondaryFoot);
                foot.setTitle(tr("Fuzz"));
                foot.setTooltip(tr("Turn fuzz on or off independently of the upper octave."));
                secondaryFoot.setTooltip(tr("Turn the upper octave on or off independently of fuzz."));
                if (bank)
                    secondaryToggle = std::make_unique<juce::ButtonParameterAttachment>(*bank->knobs[4], secondaryFoot, nullptr);
                secondaryFoot.onStateChange = [this] { repaint(); };
            }
            if (type == PedalType::crimsonOverdrive)
            {
                addAndMakeVisible(secondaryFoot);
                foot.setTitle(tr("Bypass"));
                secondaryFoot.setTooltip(tr("Switch the selected level or drive boost on or off."));
                if (bank)
                    secondaryToggle = std::make_unique<juce::ButtonParameterAttachment>(*bank->knobs[8], secondaryFoot, nullptr);
                secondaryFoot.onStateChange = [this] { repaint(); };
            }
            if (type == PedalType::amberSustain)
            {
                addAndMakeVisible(secondaryFoot);
                foot.setTitle(tr("Drive"));
                secondaryFoot.setToggleable(false);
                secondaryFoot.setClickingTogglesState(false);
                secondaryFoot.setTooltip(tr("Hold to sustain a note. MIDI CC 83 also holds and releases feedback."));
                if (!preview)
                    secondaryFoot.onStateChange = [this] {
                        owner.pedalboard.setFeedbackPressed(model, secondaryFoot.isDown());
                        repaint();
                    };
            }
            if (type == PedalType::phaser || type == PedalType::booster)
            {
                addAndMakeVisible(details);
                details.setClickingTogglesState(true);
                details.setTitle(tr("Details"));
                details.setTooltip(tr("Show or hide the additional pedal controls."));
                details.onClick = [this] { resized(); repaint(); };
            }
            for (size_t i = 0; i < prototype.knobs.size(); ++i)
            {
                auto* parameter = bank ? bank->knobs[i] : nullptr;
                auto& control = *prototype.knobs[i];
                if ((type == PedalType::octaveFuzz && i == 4) ||
                    (type == PedalType::crimsonOverdrive && i == 8)) continue;
                std::unique_ptr<ModeSwitch> selector;
                if (const auto* choice = dynamic_cast<const juce::AudioParameterChoice*>(&control))
                    selector = std::make_unique<ModeSwitch>(parameter, *choice, type);
                else if ((type == PedalType::tuner && i == 2) || (type == PedalType::slicer && i == 0))
                    selector = std::make_unique<ModeSwitch>(parameter, static_cast<juce::AudioParameterFloat&>(control));
                if (selector)
                {
                    addAndMakeVisible(*selector);
                    modeSwitches.push_back(std::move(selector));
                    continue;
                }
                if (id == static_cast<size_t>(PedalType::routeMix) && (i == 2 || i == 3))
                {
                    mixerMutes[i - 2] = std::make_unique<ModeSwitch>(parameter, *prototype.knobs[i]);
                    addAndMakeVisible(*mixerMutes[i - 2]);
                    continue;
                }
                auto field = std::make_unique<Control>(parameter, control, look, expression && i == 0);
                field->label.setColour(juce::Label::textColourId, faceInk());
                if (usesThreeColumnControls()) field->knob.getProperties().set("compact-pedal-knob", true);
                if (type == PedalType::graphicEq)
                {
                    constexpr std::array bandLabels {"100", "200", "400", "800", "1.6k", "3.2k", "6.4k", "Level"};
                    field->knob.setSliderStyle(juce::Slider::LinearVertical);
                    field->knob.setScrollWheelEnabled(false);
                    field->knob.setComponentID("pedal-graphic-eq-" + juce::String(static_cast<int>(i)));
                    field->knob.getProperties().set("graphic-eq-fader", true);
                    field->label.setText(tr(bandLabels[i]), juce::dontSendNotification);
                    field->label.setFont(juce::FontOptions(8.5f, juce::Font::bold));
                    field->label.vertical = true;
                }
                if (type == PedalType::tuner && i == 0) field->label.setText("A4", juce::dontSendNotification);
                if (type == PedalType::octaveOrgan && i >= 1 && i <= 4)
                    field->label.setText(std::array{"-2 oct", "-1 oct", "+1 oct", "+2 oct"}[i - 1], juce::dontSendNotification);
                if (!preview && !(expression && i == 0) && type != PedalType::tuner)
                    field->attachMenu(i, GuitarPedalboard::timing(model).knob == static_cast<int>(i),
                        [this, i](juce::Component& target) { owner.showControlMenu(model, i, target); });
                addAndMakeVisible(field->knob);
                addAndMakeVisible(field->label);
                controls.push_back(std::move(field));
            }
            if (preview) return;
            setPedalDescription(*this, *this, id);
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            foot.onStateChange = [this] {
                if (id == static_cast<size_t>(PedalType::chordHold))
                {
                    const auto momentary = modeSwitches.front()->getValue() == 1;
                    foot.setClickingTogglesState(!momentary);
                    foot.setTriggeredOnMouseDown(momentary);
                    const auto pressed = momentary && foot.isDown();
                    if (std::exchange(holdPressed, pressed) != pressed)
                        foot.setToggleState(pressed, juce::sendNotificationSync);
                }
                repaint();
            };
            if (type == PedalType::looper) foot.setTooltip(tr("Switch the looper on or off. MIDI CC 81 records, plays, and overdubs. CC 82 stops."));
            if (id == static_cast<size_t>(PedalType::split)) foot.setTooltip(tr("Switch off to play through Path A only."));
            if (id == static_cast<size_t>(PedalType::keyedGate))
                foot.setTooltip(tr("Place after your drives. The gate listens to the clean board input."));
            if (id == static_cast<size_t>(PedalType::chordHold))
                foot.setTooltip(tr("Play a chord, then click to hold it. In Momentary mode, hold the switch down."));
        }

        ~PedalView() override
        {
            if (!isPreview && id == static_cast<size_t>(PedalType::amberSustain))
                owner.pedalboard.setFeedbackPressed(model, false);
            if (holdPressed && owner.pedalboard.layout()[slot] == model)
            {
                foot.onStateChange = nullptr;
                foot.setToggleState(false, juce::sendNotificationSync);
            }
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (event.getDistanceFromDragStart() > 5 && !owner.isDragAndDropActive())
                owner.startDragging(placedDragStart + static_cast<int>(slot), this);
        }

        void mouseUp(const juce::MouseEvent& event) override
        {
            if (event.mouseWasDraggedSinceMouseDown()) owner.finishPlacedDrag(slot, model, event);
            else owner.chooseSlot(slot);
        }

        void showAssignments(const GuitarPedalboard::Expressions& assignments)
        {
            const auto timed = GuitarPedalboard::timing(model).knob;
            for (auto& control : controls)
            {
                if (!control->onMenu) continue;
                const auto assigned = std::any_of(assignments.begin(), assignments.end(), [&](const auto& item) {
                    return item.bank == model.bank && item.knob == static_cast<int>(control->index);
                });
                if (control->knob.getProperties().set("expression-assigned", assigned)) control->knob.repaint();
                if (timed != static_cast<int>(control->index)) continue;
                const auto* sync = owner.pedalboard.controls(model).sync;
                const auto division = sync->getIndex();
                control->label.setText(division > 0 ? sync->choices[division] : control->caption, juce::dontSendNotification);
                const auto synced = lightFace() ? juce::Colour(0xff71340e) : juce::Colour(0xffffbc75);
                control->label.setColour(juce::Label::textColourId, division > 0 ? synced : faceInk());
            }
        }

        static juce::Colour colourFor(size_t id)
        {
            const auto reference = pedalReference(static_cast<PedalType>(id));
            return reference.model ? juce::Colour(reference.enclosure) : colours[id];
        }

        bool lightFace() const
        {
            return id == static_cast<size_t>(PedalType::amberSustain) || colour.darker(0.4f).getPerceivedBrightness() > 0.52f;
        }
        juce::Colour faceInk() const { return lightFace() ? juce::Colour(0xff171815) : juce::Colour(0xfff5f0e1); }
        bool usesThreeColumnControls() const
        {
            return id == static_cast<size_t>(PedalType::crimsonOverdrive) || id == static_cast<size_t>(PedalType::goldCascade) ||
                   id == static_cast<size_t>(PedalType::glimmerReverb);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced(8, 7);
            constexpr int footerLift = 2;
            const auto pair = secondaryFoot.isVisible();
            if (owner.ivory)
            {
                constexpr int panelHeight = 27, switchWidth = 25, spacing = SettingsPanel::padding;
                const auto panelWidth = pair ? 88 : 55;
                treadBounds = area.removeFromBottom(panelHeight).withSizeKeepingCentre(panelWidth, panelHeight).translated(0, -footerLift);
                auto switches = treadBounds.withSizeKeepingCentre(pair ? 2 * switchWidth + spacing : switchWidth, panelHeight);
                foot.setBounds(switches.removeFromLeft(switchWidth));
                if (pair) secondaryFoot.setBounds(switches.withTrimmedLeft(spacing));
            }
            else
            {
                treadBounds = area.removeFromBottom(36).withSizeKeepingCentre(64, 36).translated(0, -footerLift);
                foot.setBounds(treadBounds.withSizeKeepingCentre(42, 36));
                if (pair)
                {
                    auto switches = treadBounds.withSizeKeepingCentre(92, 36);
                    foot.setBounds(switches.removeFromLeft(46).translated(-2, 0));
                    secondaryFoot.setBounds(switches.translated(2, 0));
                }
            }
            titleBounds = area.removeFromBottom(20).translated(0, -footerLift);
            faceBounds = area;

            // Anchor the rows to the Phaser's upper controls on every pedal face.
            const auto controlGrid = faceBounds.reduced(3, 0).withTrimmedTop(5);
            constexpr int labelHeight = 10;
            if (id == static_cast<size_t>(PedalType::graphicEq))
            {
                auto row = controlGrid.withTrimmedTop(9).withTrimmedBottom(4);
                row = row.withSizeKeepingCentre(row.getWidth(), std::min(96, row.getHeight()));
                for (size_t i = 0; i < controls.size(); ++i)
                {
                    auto column = row.removeFromLeft(row.getWidth() / static_cast<int>(controls.size() - i));
                    controls[i]->label.setBounds(column.removeFromBottom(24));
                    column.removeFromBottom(4);
                    controls[i]->knob.setBounds(column);
                }
                return;
            }
            constexpr int rowPitch = 43;
            constexpr int knobHeight = 34;
            constexpr int accessoryHeight = 26;
            const auto count = static_cast<int>(controls.size());
            const auto threeColumns = usesThreeColumnControls();
            const auto columns = threeColumns ? 3 : 2;
            const auto width = controlGrid.getWidth() / columns;
            const auto goldCascade = id == static_cast<size_t>(PedalType::goldCascade);
            const auto expressionPitch = id == static_cast<size_t>(PedalType::expressionPitch);
            constexpr std::array<size_t, 6> goldCascadeOrder {0, 1, 4, 2, 3, 5};
            auto controlsBottom = controlGrid.getY();
            for (int i = 0; i < count; ++i)
            {
                const auto field = controlGrid.withSize(width, knobHeight).translated(i % columns * width, i / columns * rowPitch);
                const auto caption = field.withY(field.getBottom() - 2).withHeight(labelHeight).reduced(1, 0);
                const auto position = static_cast<size_t>(i);
                auto& control = *controls[goldCascade ? goldCascadeOrder[position] : position];
                control.knob.setBounds(field);
                control.label.setBounds(caption);
                controlsBottom = caption.getBottom();
            }
            if (id == static_cast<size_t>(PedalType::phaser) || id == static_cast<size_t>(PedalType::booster))
            {
                const auto expanded = details.getToggleState();
                for (size_t index = 1; index < controls.size(); ++index)
                {
                    controls[index]->knob.setVisible(expanded);
                    controls[index]->label.setVisible(expanded);
                }
                for (auto& selector : modeSwitches) selector->setVisible(expanded);
                if (!expanded && !owner.ivory)
                {
                    controls[0]->knob.setBounds(controlGrid.withSizeKeepingCentre(64, 53).withY(controlGrid.getY() + 6));
                    controls[0]->label.setBounds(controls[0]->knob.getBounds().withY(controlGrid.getY() + 56).withHeight(12));
                }
                else if (expanded)
                {
                    auto row = controlGrid.withTrimmedTop(2 * rowPitch + SettingsPanel::padding).withHeight(accessoryHeight);
                    if (modeSwitches.size() == 2)
                    {
                        modeSwitches[0]->setBounds(row.removeFromLeft((row.getWidth() - 3) / 2));
                        row.removeFromLeft(3);
                    }
                    modeSwitches.back()->setBounds(row);
                }
                details.setButtonText(expanded ? "-" : tr("Details"));
                details.setBounds(expanded ? treadBounds.withSizeKeepingCentre(18, 17).withX(7)
                    : controlGrid.withSizeKeepingCentre(54, 17).withY(controlGrid.getBottom() - 19));
            }
            else if (expressionPitch)
            {
                auto left = controlGrid.withWidth(width).reduced(1, 0);
                auto right = controlGrid.withTrimmedLeft(width).reduced(2, 0);
                controls[0]->label.setBounds(left.removeFromTop(12));
                controls[0]->knob.setBounds(left.withTrimmedBottom(6));
                if (!owner.ivory)
                {
                    controls[1]->knob.setBounds(right.removeFromTop(knobHeight));
                    controls[1]->label.setBounds(right.removeFromTop(labelHeight));
                }
                modeSwitches.front()->setBounds(owner.ivory
                    ? right.withY(controlsBottom + SettingsPanel::padding).withHeight(30)
                    : right.withTrimmedTop(16).removeFromTop(30));
            }
            else if (count == 5 && modeSwitches.size() == 1)
                modeSwitches.front()->setBounds(controlGrid.withTrimmedLeft(width).withY(controlGrid.getY() + 2 * rowPitch).withHeight(29));
            else if (id == static_cast<size_t>(PedalType::compactReverb))
            {
                if (owner.ivory)
                    modeSwitches.front()->setBounds(controlGrid.withY(controlsBottom + SettingsPanel::padding).withHeight(27));
                else
                {
                    controls[0]->knob.setBounds(controlGrid.withSizeKeepingCentre(64, 53).withY(controlGrid.getY() + 4));
                    controls[0]->label.setBounds(controls[0]->knob.getBounds().withY(controlGrid.getY() + 55).withHeight(12));
                    modeSwitches.front()->setBounds(controlGrid.withY(controlGrid.getY() + 82).withHeight(27));
                }
            }
            else if (id == static_cast<size_t>(PedalType::tuner))
            {
                const auto tuning = controlGrid.withY(controlsBottom + 2).withHeight(21);
                const auto flat = tuning.translated(0, 22);
                modeSwitches[0]->setBounds(tuning);
                modeSwitches[1]->setBounds(flat);
                modeSwitches[2]->setBounds(controlGrid.withTrimmedLeft(width).withY(controlGrid.getY() + 9).withHeight(26));
                tunerScreen = faceBounds.withTop(flat.getBottom()).reduced(6).toFloat();
            }
            else if (id == static_cast<size_t>(PedalType::tapeHeads))
            {
                auto switches = controlGrid.withY(controlsBottom + 2).withHeight(25);
                modeSwitches[0]->setBounds(switches.removeFromLeft(controlGrid.getWidth() / 2 + 6));
                modeSwitches[1]->setBounds(switches);
                tapeWindow = faceBounds.withTop(controlsBottom + 29).reduced(4, 1).toFloat();
            }
            else if (id == static_cast<size_t>(PedalType::keyHarmony))
            {
                for (size_t i = 0; i < modeSwitches.size(); ++i)
                {
                    const auto column = static_cast<int>(i % 2);
                    const auto row = static_cast<int>(i / 2);
                    modeSwitches[i]->setBounds(controlGrid.withSize(width, 28).translated(column * width,
                        controlsBottom + 6 + 32 * row - controlGrid.getY()));
                }
            }
            else if (id == static_cast<size_t>(PedalType::routeMix))
            {
                for (size_t i = 0; i < modeSwitches.size(); ++i)
                {
                    const auto column = controls[i]->knob.getBounds();
                    mixerMutes[i]->setBounds(column.withY(controlsBottom + 1).withHeight(21).reduced(3, 0));
                    modeSwitches[i]->setBounds(column.withY(controlsBottom + 23).withHeight(22).reduced(3, 0));
                }
            }
            else if (threeColumns)
            {
                auto selectors = controlGrid.withY(controlsBottom + SettingsPanel::padding).withHeight(accessoryHeight);
                modeSwitches[0]->setBounds(selectors.removeFromLeft((selectors.getWidth() - SettingsPanel::padding) / 2));
                selectors.removeFromLeft(SettingsPanel::padding);
                modeSwitches[1]->setBounds(selectors);
            }
            else if (modeSwitches.size() == 1)
            {
                const auto rows = std::max(2, (count + 1) / 2);
                const auto accessory = count == 0 ? faceBounds.withSizeKeepingCentre(controlGrid.getWidth(), accessoryHeight)
                    : controlGrid.withTrimmedTop(rows * rowPitch + SettingsPanel::padding).withHeight(accessoryHeight);
                modeSwitches.front()->setBounds(accessory);
            }
            else if (!modeSwitches.empty())
            {
                const auto top = controlsBottom + (count > 2 ? 3 : SettingsPanel::padding);
                const auto switches = static_cast<int>(modeSwitches.size());
                constexpr int gap = 3;
                const auto height = std::min(32, (faceBounds.getBottom() - top - gap * (switches - 1)) / switches);
                for (int i = 0; i < switches; ++i)
                    modeSwitches[static_cast<size_t>(i)]->setBounds(controlGrid.withY(top + i * (height + gap)).withHeight(height));
            }
        }

        void paint(juce::Graphics& g) override
        {
            const auto box = pedalEnclosure(getLocalBounds());
            g.setColour(juce::Colours::black.withAlpha(0.70f));
            g.fillRoundedRectangle(box.translated(0, 3), enclosureRadius);
            juce::ColourGradient enamel(colour.brighter(0.34f), box.getTopLeft(), colour.darker(0.36f), box.getBottomRight(), false);
            enamel.addColour(0.48, colour);
            g.setGradientFill(enamel);
            g.fillRoundedRectangle(box, enclosureRadius);
            g.setColour(juce::Colours::black.withAlpha(0.6f));
            g.drawRoundedRectangle(box, enclosureRadius, 1.2f);
            g.setColour(juce::Colours::white.withAlpha(0.28f));
            g.drawRoundedRectangle(box.reduced(1.5f), 7, 1.0f);
            const auto face = faceBounds.toFloat();
            g.setGradientFill({colour.darker(0.52f), face.getTopLeft(), colour.darker(0.23f), face.getBottomLeft(), false});
            g.fillRoundedRectangle(face, 5);
            g.setColour(juce::Colours::white.withAlpha(0.16f));
            g.drawRoundedRectangle(face.reduced(0.5f), 5, 1);
            const auto crimson = id == static_cast<size_t>(PedalType::crimsonOverdrive);
            if (crimson)
            {
                const auto brushed = face.reduced(6, 5);
                for (int row = 0; row < juce::roundToInt(brushed.getHeight()); row += 3)
                {
                    const auto y = brushed.getY() + row;
                    g.setColour(juce::Colours::white.withAlpha(row % 9 == 0 ? 0.09f : 0.04f));
                    g.drawLine(brushed.getX() + (row % 7), y, brushed.getRight() - (row % 11), y, 0.65f);
                }
            }
            const auto tread = treadBounds.toFloat();
            g.setGradientFill({colour.darker(0.65f), tread.getTopLeft(), colour.darker(0.36f), tread.getBottomLeft(), false});
            g.fillRoundedRectangle(tread, 5);
            for (const auto x : {box.getX() + 8, box.getRight() - 8})
                for (const auto y : {box.getY() + 8, box.getBottom() - 8})
                {
                    auto screw = juce::Rectangle<float>(6, 6).withCentre({x, y});
                    g.setColour(juce::Colour(0xffb2b9b7));
                    g.fillEllipse(screw);
                    g.setColour(juce::Colour(0xff23292b));
                    g.drawLine(x - 1.7f, y + 1.4f, x + 1.7f, y - 1.4f, 0.8f);
                }
            for (bool input : {false, true})
            {
                const auto twoBranches = input ? id == static_cast<size_t>(PedalType::routeMix) && (isPreview || owner.layoutRoute.isSplit())
                                                : id == static_cast<size_t>(PedalType::split);
                if (twoBranches)
                {
                    for (bool lower : {false, true})
                    {
                        const auto end = branchCableEnd(getLocalBounds(), input, lower);
                        const auto centre = end.translated(input ? -12.0f : 12.0f, 0);
                        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                        g.setColour(pathColour(lower));
                        g.drawText(lower ? "B" : "A", juce::Rectangle<float>(14, 14).withCentre(centre).toNearestInt(),
                                   juce::Justification::centred);
                    }
                }
            }
            const auto lit = foot.getToggleState();
            const auto twoSwitches = secondaryFoot.isVisible();
            const auto amber = id == static_cast<size_t>(PedalType::amberSustain);
            const auto violet = id == static_cast<size_t>(PedalType::violetSweep);
            auto led = twoSwitches && !amber && !crimson ? juce::Colour(0xffa4f698) : juce::Colour(0xffffbc75);
            if (violet)
                led = juce::Colour(0xffa4633d).interpolatedWith(led, sweepGlow);
            if (id == static_cast<size_t>(PedalType::radioCut)) led = juce::Colour(0xffef534b);
            const auto ledOffset = owner.ivory ? (twoSwitches ? -19.f : 19.f) : (twoSwitches ? -19.f : 23.f);
            drawLed(g, foot.getBounds().getCentre().toFloat().translated(ledOffset, 0), lit, led);
            if (twoSwitches)
            {
                drawLed(g, secondaryFoot.getBounds().getCentre().toFloat().translated(20, 0),
                        amber ? lit && feedbackLit : secondaryFoot.getToggleState() && (lit || !crimson),
                        juce::Colour(0xffff8673));
                g.setColour(faceInk());
                g.setFont(juce::FontOptions(8.75f));
                for (const auto* button : {&foot, &secondaryFoot})
                    g.drawFittedText(button->getTitle(), button->getBounds().withSizeKeepingCentre(owner.ivory ? 38 : button->getWidth(), 12)
                                     .withY(faceBounds.getBottom() - 17),
                                     juce::Justification::centred, 1);
            }
            if (id == static_cast<size_t>(PedalType::bucketEcho))
            {
                drawLed(g, {face.getCentreX() + 5, face.getBottom() - 10}, echoOverload, juce::Colour(0xffff5b61));
                g.setColour(faceInk());
                g.setFont(juce::FontOptions(8.0f));
                g.drawFittedText(tr("Overload"), face.withTrimmedLeft(face.getWidth() * 0.5f + 10)
                    .withY(face.getBottom() - 16).withHeight(12).toNearestInt(), juce::Justification::centredLeft, 1);
            }
            auto titleInk = faceInk();
            if (id == static_cast<size_t>(PedalType::parallelDrive)) titleInk = juce::Colour(0xffc6e077);
            if (id == static_cast<size_t>(PedalType::radioCut)) titleInk = juce::Colour(0xff7f2025);
            g.setColour(titleInk);
            g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
            g.drawFittedText(tr(GuitarPedalboard::names[id]), titleBounds,
                             juce::Justification::centred, 2, 0.72f);
            if (id == 0) drawTuner(g, tunerScreen);
            if (id == static_cast<size_t>(PedalType::tapeHeads)) drawTape(g, tapeWindow, lit);
            if (id == static_cast<size_t>(PedalType::touchEcho)) drawTrail(g, face.withTrimmedTop(99).reduced(5, 3));
            if (violet || id == static_cast<size_t>(PedalType::blueRelay))
            {
                const auto centre = juce::Point<float>(face.getCentreX(), face.getBottom() - 19);
                const auto ink = violet ? juce::Colour(0xff633c87) : juce::Colour(0xffddf4ff);
                for (int ring = 0; ring < 3; ++ring)
                {
                    g.setColour(ink.withAlpha(0.78f - 0.19f * ring));
                    g.drawEllipse(juce::Rectangle<float>(12 + 10.0f * ring, 6 + 5.0f * ring).withCentre(centre), 1.0f);
                }
            }
        }

        static void drawLed(juce::Graphics& g, juce::Point<float> position, bool lit, juce::Colour colour)
        {
            const auto led = juce::Rectangle<float>(7, 7).withCentre(position);
            if (lit)
            {
                g.setColour(colour.withAlpha(0.36f));
                g.fillEllipse(led.expanded(3));
            }
            g.setColour(lit ? colour : juce::Colour(0xff382c27));
            g.fillEllipse(led);
        }

        void drawTrail(juce::Graphics& g, juce::Rectangle<float> screen)
        {
            if (screen.getHeight() < 8) return;
            g.setColour(juce::Colour(0xff141728));
            g.fillRoundedRectangle(screen, 4);
            const auto centre = screen.getCentre();
            const auto tint = juce::Colour(0xffbea9ff);
            for (int i = 0; i < 5; ++i)
            {
                const auto ratio = (i + 1) / 5.0f;
                const auto ripple = juce::Rectangle<float>(screen.getWidth() * ratio, screen.getHeight() * ratio).withCentre(centre);
                const auto light = std::max(0.0f, 1.0f - 3.5f * std::abs(ratio - trailPhase)) * trailGlow;
                g.setColour(tint.withAlpha(0.20f + 0.78f * light));
                g.drawEllipse(ripple.reduced(1.6f), 0.75f + 1.25f * light);
            }
        }

        void drawTape(juce::Graphics& g, juce::Rectangle<float> screen, bool lit)
        {
            if (screen.getHeight() < 8) return;
            g.setColour(juce::Colour(0xff131b17));
            g.fillRoundedRectangle(screen, 3);
            g.setColour(juce::Colour(0xff6e7659));
            g.drawRoundedRectangle(screen.reduced(0.5f), 3, 0.8f);
            const auto radius = std::min(7.0f, screen.getHeight() * 0.32f);
            const auto track = screen.reduced(5, 2);
            const auto left = juce::Point<float>(track.getX() + radius, track.getCentreY());
            const auto right = juce::Point<float>(track.getRight() - radius, track.getCentreY());
            g.setColour(juce::Colour(0xff9c7450));
            g.drawLine(left.x, left.y - radius * 0.72f, right.x, right.y - radius * 0.72f, 1.2f);
            for (const auto centre : {left, right})
            {
                g.setColour(juce::Colour(0xff77664b));
                g.fillEllipse(juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(centre));
                g.setColour(juce::Colour(0xffe8cca3));
                g.drawEllipse(juce::Rectangle<float>(2 * radius, 2 * radius).withCentre(centre), 0.75f);
                for (int spoke = 0; spoke < 3; ++spoke)
                {
                    const auto phase = tapePhase + spoke * juce::MathConstants<float>::twoPi / 3;
                    const auto vector = juce::Point<float>(std::cos(phase), std::sin(phase)) * (radius - 1);
                    g.drawLine({centre, centre + vector}, 0.85f);
                }
            }
            const auto mask = PedalboardClassics::headMasks[static_cast<size_t>(modeSwitches.front()->getValue())];
            for (size_t head = 0; head < tapeGlow.size(); ++head)
            {
                const auto x = std::lerp(left.x, right.x, 0.25f * (1 + static_cast<float>(head)));
                const auto y = screen.getCentreY() + 2;
                const auto enabled = (mask & (1 << head)) != 0;
                const auto intensity = lit && enabled ? tapeGlow[head] : 0.0f;
                if (intensity > 0.01f)
                {
                    g.setColour(juce::Colour(0xffffb454).withAlpha(0.56f * intensity));
                    g.fillEllipse(juce::Rectangle<float>(12, 12).withCentre({x, y}));
                }
                g.setColour(enabled ? juce::Colour(0xffb3965d).interpolatedWith(juce::Colour(0xffffdd8b), intensity)
                                    : juce::Colour(0xff4c513e));
                g.fillRoundedRectangle(x - 2.2f, y - 3, 4.4f, 6, 1);
            }
        }

        void drawTuner(juce::Graphics& g, juce::Rectangle<float> screen)
        {
            g.setColour(juce::Colour(0xff111717));
            g.fillRoundedRectangle(screen, 4);
            if (std::count_if(strings.begin(), strings.end(), [](auto c) { return c.has_value(); }) >= 2)
            {
                const auto flat = juce::roundToInt(owner.pedalboard.value(model, 2));
                const auto width = screen.getWidth() / 6;
                g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
                for (size_t i = 0; i < strings.size(); ++i)
                {
                    const auto cell = screen.withX(screen.getX() + i * width).withWidth(width);
                    const auto cents = strings[i];
                    g.setColour(!cents ? juce::Colours::grey : std::abs(*cents) <= 5
                        ? juce::Colour(0xff76ead0) : juce::Colour(0xfff8c779));
                    g.drawFittedText(juce::MidiMessage::getMidiNoteName(PitchTuner::openGuitarNotes[i] - flat, true, false, 4),
                                     cell.toNearestInt().withTrimmedBottom(6), juce::Justification::centred, 1);
                    if (cents)
                    {
                        const auto x = cell.getCentreX() + std::clamp(*cents / 50.0f, -1.0f, 1.0f) * (width * 0.35f);
                        g.fillEllipse(x - 1.5f, screen.getBottom() - 6.0f, 3.0f, 3.0f);
                    }
                }
                return;
            }
            g.setColour(juce::Colour(0xff76ead0).withAlpha(tuningText.isEmpty() ? 0.22f : 0.90f));
            g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
            const auto readout = screen.toNearestInt().reduced(6, 4).withTrimmedBottom(7);
            g.drawFittedText(tuningText.isEmpty() ? juce::String::charToString(0x2014) : tuningText,
                             readout, juce::Justification::centred, 1);
            const auto track = screen.reduced(6, 0).withTop(screen.getBottom() - 7).withHeight(3);
            const auto dot = std::clamp(marker, -1.0f, 1.0f);
            for (int i = 0; i < 13; ++i)
            {
                const auto at = i / 6.0f - 1;
                const auto distance = std::abs(at - dot);
                g.setColour(juce::Colour(0xff76ead0).withAlpha(tuningText.isNotEmpty() && distance < 0.12f ? 0.94f : 0.2f));
                g.fillEllipse(track.getX() + (track.getWidth() - 3) * i / 12, track.getY(), 3, 3);
            }
        }

        static inline const std::array<juce::Colour, GuitarPedalboard::pedalCount> colours {
            juce::Colour(0xff4a5260), juce::Colour(0xff5b6269), juce::Colour(0xff216d73), juce::Colour(0xff8e6321),
            juce::Colour(0xff973c32), juce::Colour(0xff425585), juce::Colour(0xff51406b), juce::Colour(0xff446960),
            juce::Colour(0xff373338), juce::Colour(0xff873851), juce::Colour(0xff906330), juce::Colour(0xff614160),
            juce::Colour(0xff336d8a), juce::Colour(0xff496844), juce::Colour(0xff64515e), juce::Colour(0xff834c35),
            juce::Colour(0xff3b627a), juce::Colour(0xff594e8f), juce::Colour(0xff457365), juce::Colour(0xff89523b),
            juce::Colour(0xff676735), juce::Colour(0xff843b60), juce::Colour(0xff30617c), juce::Colour(0xff6b433a),
            juce::Colour(0xff4e4e7a), juce::Colour(0xff385e85), juce::Colour(0xff764a42), juce::Colour(0xff806331),
            juce::Colour(0xff397350), juce::Colour(0xff945630), juce::Colour(0xff373741), juce::Colour(0xff28545a),
            juce::Colour(0xff53546b), juce::Colour(0xff425b88), juce::Colour(0xff9a662e),
            juce::Colour(0xff566c44), juce::Colour(0xff3b5c67), juce::Colour(0xff4c456e),
            juce::Colour(0xff366957), juce::Colour(0xff7d3d48), juce::Colour(0xff8c6342),
            juce::Colour(0xff813625), juce::Colour(0xff526046), juce::Colour(0xff365365),
            juce::Colour(0xff575d75), juce::Colour(0xff806229), juce::Colour(0xff64436e), juce::Colour(0xff254e61),
            juce::Colour(0xff522b24), juce::Colour(0xff715c8a), juce::Colour(0xff334166), juce::Colour(0xff375b80),
            juce::Colour(0xff5c3f79), juce::Colour(0xff8e483b), juce::Colour(0xff805a34), juce::Colour(0xff8a5549),
            juce::Colour(0xff386c70), juce::Colour(0xff79547c), juce::Colour(0xff515698), juce::Colour(0xff38494b),
            juce::Colour(0xff396559), juce::Colour(0xff626946), juce::Colour(0xff3c506e),
            juce::Colour(0xff8d3246), juce::Colour(0xff666c76), juce::Colour(0xff8e6a26), juce::Colour(0xff304d69),
            juce::Colour(0xff3f6a58), juce::Colour(0xff6d4a7d), juce::Colour(0xff7a5a3a), juce::Colour(0xff7d3540), juce::Colour(0xff45609a),
            juce::Colour(0xffa64686), juce::Colour(0xff6c942b), juce::Colour(0xff894a32),
            juce::Colour(0xff556c69), juce::Colour(0xff3a7aa1), juce::Colour(0xff756193),
            juce::Colour(0xff983746), juce::Colour(0xff66498a), juce::Colour(0xff527739), juce::Colour(0xff76889a),
            juce::Colour(0xff814f29), juce::Colour(0xff72593d), juce::Colour(0xff526671), juce::Colour(0xff644872),
            juce::Colour(0xff24616b), juce::Colour(0xff46607c), juce::Colour(0xff416e46),
            juce::Colour(0xff885438), juce::Colour(0xff5d537f), juce::Colour(0xff58605b),
            juce::Colour(0xff566552), juce::Colour(0xff3c6776), juce::Colour(0xff795a37), juce::Colour(0xff635066),
            juce::Colour(0xff3c6559), juce::Colour(0xff395d85), juce::Colour(0xffeae3d3), juce::Colour(0xffb8bdc5),
            juce::Colour(0xff1266af), juce::Colour(0xfff6a522), juce::Colour(0xff143661),
            juce::Colour(0xff138dc2), juce::Colour(0xff262a27), juce::Colour(0xff941b36),
            juce::Colour(0xffe5ad2d), juce::Colour(0xffbcbec3), juce::Colour(0xff667d76), juce::Colour(0xff287e76),
            juce::Colour(0xff9a4254), juce::Colour(0xff2a5999), juce::Colour(0xff467271), juce::Colour(0xff515b92),
            juce::Colour(0xffa25437), juce::Colour(0xff237986), juce::Colour(0xff527a74)};
        GuitarPedalboardEditor& owner;
        Slot model;
        size_t slot = 0, id;
        juce::Colour colour;
        Footswitch foot;
        Footswitch secondaryFoot;
        juce::TextButton details {tr("Details")};
        std::unique_ptr<juce::ButtonParameterAttachment> toggle, secondaryToggle;
        std::vector<std::unique_ptr<Control>> controls;
        juce::Rectangle<float> tunerScreen, tapeWindow;
        std::array<float, 3> tapeGlow {};
        float tapePhase = 0;
        float trailPhase = 0, trailGlow = 0;
        juce::Rectangle<int> titleBounds, faceBounds, treadBounds;
        std::vector<std::unique_ptr<ModeSwitch>> modeSwitches;
        std::array<std::unique_ptr<ModeSwitch>, 2> mixerMutes;
        PitchTuner::GuitarStrings strings {};
        juce::String tuningText;
        float marker = 0, sweep = 0;
        bool holdPressed = false, isPreview = false, echoOverload = false, feedbackLit = false;
        double sweepPhase = 0;
        float sweepGlow = 0.55f;
    };

    juce::Image createThumbnail(int type)
    {
        PedalView preview(*this, {type, GuitarPedalboard::emptySlot, 0}, knobLook, true);
        preview.setSize(thumbnailWidth, pedalBodyHeight);
        return preview.createComponentSnapshot(preview.getLocalBounds(), true);
    }

    struct ZoomPreview final : juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            g.drawImage(image, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
        }

        juce::Image image;
    };

    void hidePedalZoom()
    {
        zoomPreview.setVisible(false);
        zoomPreview.image = {};
    }

    void refreshPedalZoom(juce::Component* hovered)
    {
        auto* tile = hovered && isParentOf(hovered) ? dynamic_cast<PalettePedal*>(hovered) : nullptr;
        if (!tile || !tile->isVisible())
        {
            hidePedalZoom();
            return;
        }
        const auto anchor = getLocalArea(tile, tile->getLocalBounds()).getCentre();
        constexpr int height = 3 * pedalHeight / 4;
        const auto width = static_cast<int>(std::ceil(static_cast<float>(height) * thumbnailWidth / pedalBodyHeight));
        const auto preview = juce::Rectangle<int>(width, height).withCentre(anchor).constrainedWithin(getLocalBounds());
        if (zoomPreview.image != tile->image)
        {
            zoomPreview.image = tile->image;
            zoomPreview.repaint();
        }
        zoomPreview.setBounds(preview);
        if (!zoomPreview.isVisible())
        {
            zoomPreview.setVisible(true);
            zoomPreview.toFront(false);
        }
    }

    void timerCallback() override
    {
        refreshDisplays();
        const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
        const auto canZoom = isShowing() && !mouse.isDragging() && !isDragAndDropActive() &&
                             !isCurrentlyBlockedByAnotherModalComponent();
        refreshPedalZoom(canZoom ? mouse.getComponentUnderMouse() : nullptr);
    }

public:
    void refreshDisplays()
    {
        performance.refresh();
        const auto assignments = pedalboard.expressions();
        for (const auto& pedal : pedals)
            if (pedal) pedal->showAssignments(assignments);
        if (placed != pedalboard.layout() && !isDragAndDropActive()) refreshBoard();
        std::optional<double> detected;
        std::optional<PitchTuner::Snapshot> tunerInput;
        for (const auto& pedal : pedals)
        {
            if (pedal && pedal->id == static_cast<size_t>(PedalType::amberSustain))
            {
                const auto held = pedalboard.feedbackPressed(pedal->model);
                if (std::exchange(pedal->feedbackLit, held) != held) pedal->repaint();
            }
            if (pedal && pedal->id == static_cast<size_t>(PedalType::violetSweep) &&
                pedalboard.controls(pedal->model).on->get())
            {
                const auto speed = pedalboard.value(pedal->model, 0);
                pedal->sweepPhase = std::fmod(pedal->sweepPhase + speed / 18.0, 1.0);
                pedal->sweepGlow = 0.55f + 0.45f * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * pedal->sweepPhase));
                pedal->repaint();
            }
            if (pedal && pedal->id == static_cast<size_t>(PedalType::expressionPitch))
            {
                const auto active = pedalboard.controls(pedal->model).on->get();
                auto& slider = pedal->controls[0]->knob;
                if (slider.getProperties().set("expression-position", active ? pedalboard.treadlePosition(pedal->model) : -1.0f))
                    slider.repaint();
            }
            if (pedal && pedal->id == static_cast<size_t>(PedalType::bucketEcho))
            {
                const auto overload = pedalboard.controls(pedal->model).on->get() && pedalboard.echoInputLevel(pedal->model) >= 0.8f;
                if (std::exchange(pedal->echoOverload, overload) != overload) pedal->repaint();
            }
            if (pedal && pedal->id == static_cast<size_t>(PedalType::touchEcho))
            {
                const auto active = pedalboard.controls(pedal->model).on->get();
                pedal->trailPhase = std::fmod(pedal->trailPhase + 0.08f, 1.0f);
                pedal->trailGlow = active ? std::max(pedal->trailGlow * 0.88f,
                    std::min(1.0f, 6.0f * pedalboard.trailLevel(pedal->model))) : 0.0f;
                if (active) pedal->repaint();
            }
            if (pedal && pedal->id == static_cast<size_t>(PedalType::tapeHeads))
            {
                const auto active = pedalboard.controls(pedal->model).on->get();
                if (active) pedal->tapePhase = std::fmod(pedal->tapePhase + 0.34f, juce::MathConstants<float>::twoPi);
                for (size_t head = 0; head < pedal->tapeGlow.size(); ++head)
                    pedal->tapeGlow[head] = active ? std::max(pedal->tapeGlow[head] * 0.74f,
                        std::min(1.0f, 8.0f * pedalboard.tapeHeadLevel(pedal->model, head))) : 0.0f;
                if (active) pedal->repaint();
            }
            if (!pedal || pedal->id != 0) continue;
            const auto active = pedalboard.controls(pedal->model).on->get();
            if (active && !tunerInput)
            {
                tunerInput = pedalboard.snapshot();
                detected = PitchTuner::detect(*tunerInput);
            }
            const auto before = pedal->strings;
            pedal->strings = active && static_cast<int>(pedalboard.value(pedal->model, 1)) == 1
                ? PitchTuner::guitarStrings(*tunerInput, pedalboard.value(pedal->model, 0),
                                            juce::roundToInt(pedalboard.value(pedal->model, 2)))
                : PitchTuner::GuitarStrings{};
            if (before != pedal->strings) pedal->repaint();
            updateTuner(*pedal, active ? detected : std::nullopt);
        }
    }

private:
    void updateTuner(PedalView& tuner, std::optional<double> detected)
    {
        if (!detected)
        {
            if (tuner.tuningText.isNotEmpty())
            {
                tuner.tuningText.clear();
                tuner.repaint();
            }
            return;
        }
        const auto midi = 69 + 12 * std::log2(*detected / pedalboard.value(tuner.model, 0));
        const auto mode = static_cast<int>(pedalboard.value(tuner.model, 1));
        const auto flat = std::min(static_cast<int>(pedalboard.value(tuner.model, 2)), mode == 2 ? 3 : 6);
        auto target = juce::roundToInt(midi + flat);
        if (mode != 0)
        {
            constexpr std::array guitar {40, 45, 50, 55, 59, 64};
            constexpr std::array bass {28, 33, 38, 43};
            const std::span<const int> strings = mode == 1 ? std::span<const int>{guitar} : std::span<const int>{bass};
            target = *std::min_element(strings.begin(), strings.end(), [&](int a, int b) {
                return std::abs(midi + flat - a) < std::abs(midi + flat - b);
            });
        }
        target -= flat;
        const auto cents = static_cast<float>((midi - static_cast<double>(target)) * 100);
        tuner.tuningText = juce::MidiMessage::getMidiNoteName(target, true, true, 4) + "  " + juce::String(cents, 0);
        if (static_cast<int>(pedalboard.value(tuner.model, 3)) == 0 || std::abs(cents) <= 2)
        {
            tuner.marker = cents / 50;
            tuner.sweep = 0;
        }
        else
        {
            tuner.sweep = std::fmod(tuner.sweep + 2.0f + std::clamp(cents / 180, -0.40f, 0.40f), 2.0f);
            tuner.marker = tuner.sweep - 1;
        }
        tuner.repaint();
    }

    // Offer sync and expression from the knob itself, so the pedal faces keep their layout.
    void showControlMenu(const Slot& entry, size_t knob, juce::Component& target)
    {
        const auto& bank = pedalboard.controls(entry);
        const auto safe = juce::Component::SafePointer<GuitarPedalboardEditor>(this);
        const auto current = [safe, entry] {
            const auto layout = safe ? safe->pedalboard.layout() : GuitarPedalboard::Board{};
            return std::find(layout.begin(), layout.end(), entry) != layout.end();
        };
        juce::PopupMenu menu;
        if (GuitarPedalboard::timing(entry).knob == static_cast<int>(knob))
        {
            juce::PopupMenu divisions;
            for (int i = 0; i < bank.sync->choices.size(); ++i)
                divisions.addItem(bank.sync->choices[i], true, bank.sync->getIndex() == i, [current, sync = bank.sync, i] {
                    if (!current()) return;
                    sync->beginChangeGesture();
                    sync->setValueNotifyingHost(sync->convertTo0to1(static_cast<float>(i)));
                    sync->endChangeGesture();
                });
            menu.addSubMenu(tr("Tempo sync"), divisions);
            menu.addSeparator();
        }
        const auto assignments = pedalboard.expressions();
        const auto assigned = std::find_if(assignments.begin(), assignments.end(), [&](const auto& item) {
            return item.bank == entry.bank && item.knob == static_cast<int>(knob);
        });
        const auto setRange = [safe, current, entry, knob](std::optional<std::pair<float, float>> range) {
            if (!current() || safe->editBoard([&] { return safe->pedalboard.setExpression(entry, knob, range); })) return;
            safe->flow.setText(tr("The expression pedal can move up to four knobs."), juce::dontSendNotification);
        };
        const auto here = bank.knobs[knob]->getValue();
        if (assigned == assignments.end())
            menu.addItem(tr("Assign to expression pedal"), [setRange] { setRange(std::pair{0.0f, 1.0f}); });
        else
        {
            menu.addItem(tr("Use knob position for heel"), [setRange, here, toe = assigned->toe] { setRange(std::pair{here, toe}); });
            menu.addItem(tr("Use knob position for toe"), [setRange, here, heel = assigned->heel] { setRange(std::pair{heel, here}); });
            menu.addItem(tr("Remove from expression pedal"), [setRange] { setRange({}); });
        }
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(target).withParentComponent(getTopLevelComponent()));
    }

    GuitarPedalboard& pedalboard;
    const bool ivory;
    PedalboardPerformancePanel<GuitarPedalboard> performance;
    SettingsPage header;
    instrumentPanel::SwitchButton openPatchButton, savePatchButton, patchesButton, cancelButton, okButton;
    juce::TextButton* ivoryPatchesButton = nullptr;
    std::unique_ptr<juce::DialogWindow> patchBrowser;
    std::unique_ptr<PedalboardPatchBrowser> ivoryBrowser;
    int ivoryDrawerExtension = 0;
    juce::MemoryBlock openingPatch, originalPatch, gestureState;
    std::deque<juce::MemoryBlock> undoStates, redoStates;
    int gestureDepth = 0;
    bool applyingEdit = false;
    juce::Label patchStatus;
    juce::File lastPatch;
    std::unique_ptr<juce::FileChooser> patchChooser;
    KnobLook knobLook;
    PedalboardLibrary library;
    juce::Component ivoryDeck;
    juce::ScrollBar ivoryScroll {false};
    int ivoryVisiblePedals = static_cast<int>(columns);
    int ivoryFullWidth = 0, ivorySlotPitch = 0, ivoryScrollFromInput = 0;
    std::array<std::unique_ptr<PedalView>, GuitarPedalboard::boardCellCount> pedals;
    std::array<std::unique_ptr<PalettePedal>, GuitarPedalboard::pedalCount> palette;
    std::array<SlotTarget, GuitarPedalboard::boardCellCount> slotTargets;
    juce::Label flow;
    ZoomPreview zoomPreview;
    GuitarPedalboard::Board placed {};
    GuitarPedalboard::Routing layoutRoute;
    std::optional<size_t> highlighted;
    int picked = GuitarPedalboard::emptySlot;
    juce::TooltipWindow tips {this, 600};
};
}
