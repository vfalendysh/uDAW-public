#include "../../Editor/Editor.h"
#include "FindSettingsControl.h"
#include <cstdio>

namespace studio::app
{
bool Editor::testArrangerAutomationMixer(const Arrangement& project, juce::Time eventTime)
{
    const auto beforeAutomation = session.editHistorySince(std::numeric_limits<uint64_t>::max(), 0)->current;
    {
        const auto failed = [](const char* step) {
            std::fprintf(stderr, "Master automation failed: %s\n", step);
            return false;
        };
        const auto anchor = masterBefore;
        const auto movable = appPreferences.allowMasterLaneMove;
        const auto position = viewport.getViewPosition();
        const juce::ScopeGuard restore{[&] {
            masterBefore = anchor;
            appPreferences.allowMasterLaneMove = movable;
            resized();
            viewport.setViewPosition(position);
        }};
        appPreferences.allowMasterLaneMove = true;
        masterBefore = juce::Uuid::null();
        resized();
        selectMixerChannel(-1);
        constexpr auto gain = AutomationParameter::gain, balance = AutomationParameter::balance;
        if (!masterSelected) return failed("select Master");
        if (enabledCommand(automationLaneCommand(AutomationLaneAction::add, AutomationParameter::tone)))
            return failed("unsupported Tone enabled");
        runCommand(automationLaneCommand(AutomationLaneAction::add, gain));
        runCommand(automationLaneCommand(AutomationLaneAction::add, balance));
        const auto gainHeader = automationHeaders.find({juce::Uuid::null(), gain});
        if (gainHeader == automationHeaders.end() || !automationHeaders.contains({juce::Uuid::null(), balance}))
            return failed("add Gain and Balance");
        auto& plot = masterPlots[0];
        if (!plot.isVisible() || !masterPlots[1].isVisible() || plot.getParentComponent() != this ||
            plot.getBottom() != masterPlots[1].getY() || plot.getHeight() <= 0 ||
            gainHeader->second->getY() != plot.getY()) return failed("pinned lane bounds");
        gainHeader->second->selectOwner();
        const auto strip = createComponentSnapshot({0, 0, 6, getHeight()});
        if (strip.getPixelAt(3, plot.getBounds().getCentreY()) != masterHeader.childLaneTint())
            return failed("selected Gain strip missing its tint");
        if (strip.getPixelAt(3, masterHeader.getBounds().getCentreY()) != juce::Colour(0xff303236))
            return failed("owner strip still selected");
        selectMixerChannel(-1);
        const auto point = plot.getLocalBounds().getCentre().toFloat();
        const juce::MouseEvent edit(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &plot, &plot, eventTime, point, eventTime, 1, false);
        plot.mouseDown(edit);
        plot.mouseDrag(edit.withNewPosition(point.translated(36, 12)));
        plot.mouseUp(edit);
        const auto points = session.masterAutomationPoints(gain);
        if (points.size() != 1) return failed("insert and drag one Gain point");
        if (!session.undo() || !session.masterAutomationPoints(gain).empty()) return failed("undo Gain drag");
        if (!session.redo() || session.masterAutomationPoints(gain) != points) return failed("redo Gain drag");
        midiEdited();
        runCommand(automationLaneCommand(AutomationLaneAction::hide, gain));
        if (plot.isVisible() || session.masterAutomationPoints(gain) != points || !masterPlots[1].isVisible())
            return failed("hide Gain while preserving points and Balance");
        masterBefore = project.tracks.front().id;
        resized();
        runCommand(automationLaneCommand(AutomationLaneAction::show, gain));
        if (!plot.isVisible() || plot.getParentComponent() != &timeline ||
            plot.getY() != masterOutput.getBottom() + shownMasterAnalysisHeight ||
            !automationHeaders.contains({juce::Uuid::null(), gain}) ||
            automationHeaders.at({juce::Uuid::null(), gain})->getParentComponent() != &headers)
            return failed("show Gain inline");
        runCommand(automationLaneCommand(AutomationLaneAction::remove, balance));
        if (masterPlots[1].isVisible() || !plot.isVisible() || session.masterAutomationPoints(gain) != points)
            return failed("delete Balance while retaining Gain");
        if (!session.jumpToEdit(beforeAutomation, session.revision(), session.projectSettingsRevision()))
            return failed("restore pre-automation history");
        midiEdited();
    }
    selectTrack(0);
    const auto gain = AutomationParameter::gain;
    const auto balance = AutomationParameter::balance;
    const auto gainShown = [&] { return timeline.showsAutomation(0, gain); };
    const auto balanceShown = [&] { return timeline.showsAutomation(0, balance); };
    runCommand(automationLaneCommand(AutomationLaneAction::add, gain));
    runCommand(automationLaneCommand(AutomationLaneAction::add, balance));
    const auto gainLane = timeline.automationBounds(0, AutomationParameter::gain);
    const auto panLane = timeline.automationBounds(0, AutomationParameter::balance);
    if (gainLane.isEmpty() || panLane.isEmpty() || gainLane.getBottom() != panLane.getY() ||
        panLane.getBottom() != timeline.trackTop(1) || !gainShown() || !balanceShown() ||
        automationHeaders.size() != 2 ||
        automationHeaders.at({project.tracks.front().id, AutomationParameter::gain})->getHeight() != gainLane.getHeight() ||
        !automationHeaders.at({project.tracks.front().id, AutomationParameter::gain})->hasAlignedControls(trackHeaders.front()->automationControlStart()) ||
        !automationHeaders.at({project.tracks.front().id, AutomationParameter::balance})->hasAlignedControls(trackHeaders.front()->automationControlStart()))
        return false;
    const auto addPoint = [&](const juce::Rectangle<int>& lane) {
        const juce::Point<float> position(48.0f, static_cast<float>(lane.getCentreY()));
        const juce::MouseEvent edit(juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &timeline, &timeline,
            eventTime, position, eventTime, 1, false);
        timeline.mouseDown(edit);
        timeline.mouseUp(edit);
    };
    addPoint(gainLane);
    if (const auto edited = session.arrangement(); edited.tracks.front().automation[0].size() != 1 ||
        !edited.tracks.front().automation[1].empty())
        return false;
    addPoint(panLane);
    const auto both = session.arrangement();
    if (both.tracks.front().automation[1].size() != 1)
        return false;

    const auto& owner = project.tracks.front().id;
    const auto parameter = AutomationParameter::gain;
    const auto& selectedPoint = both.tracks.front().automation[0].front();
    const auto rightClick = [&](juce::Component& component, juce::Point<float> position) {
        const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys::rightButtonModifier, 0, 0, 0, 0, 0, &component, &component,
            eventTime, position, eventTime, 1, false);
        component.mouseDown(event);
        return juce::PopupMenu::dismissAllActiveMenus();
    };
    if (!rightClick(timeline, {static_cast<float>(timeline.xAt(selectedPoint.time)), static_cast<float>(gainLane.getCentreY())}) ||
        !rightClick(*automationHeaders.at({owner, parameter}), {45.0f, 16.0f}) || session.revision() != both.revision)
        return false;
    runAutomationMenuCommand(automationStepped, owner, parameter, {}, session.revision());
    if (session.arrangement().tracks.front().automationLanes[0].shape != AutomationShape::stepped)
        return false;
    runAutomationMenuCommand(automationRemovePoint, owner, parameter, selectedPoint.time, both.revision);
    if (session.arrangement().tracks.front().automation != both.tracks.front().automation)
        return false;
    runAutomationMenuCommand(automationRemovePoint, owner, parameter, selectedPoint.time, session.revision());
    if (!session.arrangement().tracks.front().automation[0].empty() ||
        session.arrangement().tracks.front().automation[1] != both.tracks.front().automation[1] || !session.undo())
        return false;
    const auto& gainHeader = automationHeaders.at({owner, parameter});
    auto* bypass = dynamic_cast<juce::Button*>(gainHeader->findChildWithID("automation-bypass"));
    auto* hide = gainHeader->findChildWithID("automation-hide");
    auto* remove = gainHeader->findChildWithID("automation-delete");
    if (!bypass || !hide || !remove || !bypass->getToggleState() ||
        bypass->getRight() > remove->getX() || remove->getRight() + 1 != hide->getX() ||
        gainHeader->getWidth() - hide->getRight() != hide->getY())
        return false;
    bypass->onClick();
    if (bypass->getToggleState() || !session.arrangement().tracks.front().automationLanes[0].bypassed || !session.undo())
        return false;
    midiEdited();
    const juce::Point<float> badgeCentre(static_cast<float>(trackBadgeCentreX), 18.0f);
    gainHeader->mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), badgeCentre,
        juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, gainHeader.get(), gainHeader.get(),
        eventTime, badgeCentre, eventTime, 2, false));
    if (const auto compactLane = timeline.automationBounds(0, parameter); compactLane.getHeight() != 50 ||
        !rightClick(timeline, {48.0f, static_cast<float>(compactLane.getCentreY())}))
        return false;
    runAutomationMenuCommand(automationHide, owner, parameter, {}, session.revision());
    if (timeline.showsAutomation(0, parameter) || !timeline.showsAutomation(0, AutomationParameter::balance) ||
        session.arrangement().tracks.front().automation != both.tracks.front().automation)
        return false;
    runCommand(editUndo);
    runCommand(editUndo);
    runCommand(editUndo);
    if (!timeline.showsAutomation(0, parameter) || session.arrangement().tracks.front().automationLanes[0] != AutomationLaneSettings{})
        return false;

    runCommand(automationLaneCommand(AutomationLaneAction::hide, gain));
    if (gainShown() || !balanceShown() ||
        session.arrangement().tracks.front().automation != both.tracks.front().automation)
        return false;
    runCommand(editUndo);
    if (!gainShown() || !balanceShown())
        return false;
    runCommand(editRedo);
    if (gainShown() || !balanceShown())
        return false;
    runCommand(editUndo);
    const auto& laneHeader = automationHeaders.at({project.tracks.front().id, AutomationParameter::gain});
    const AutomationLaneSettings laneSettings {126, true, true, AutomationShape::smooth};
    if (!laneHeader->updateSettings(laneSettings, true) || laneHeader->getHeight() != 50 ||
        !laneHeader->hasAlignedControls(trackHeaders.front()->automationControlStart()))
        return false;
    const auto doubleClickLane = [&](juce::Component& target, juce::Point<int> point) {
        const auto position = point.toFloat();
        target.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), position,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &target, &target, eventTime, position, eventTime, 2, false));
    };
    const auto pointsBeforeExpand = session.arrangement().tracks.front().automation;
    {
        const auto previousSize = viewport.getBounds();
        const auto previousPosition = viewport.getViewPosition();
        const juce::ScopeGuard restore{[this, previousSize, previousPosition] {
            viewport.setBounds(previousSize);
            fitTimeline();
            viewport.setViewPosition(previousPosition);
        }};
        viewport.setSize(viewport.getWidth(), std::min(viewport.getHeight(), 144));
        fitTimeline();
        const auto compact = timeline.automationBounds(0, gain);
        const auto canvasHeight = timeline.getHeight();
        doubleClickLane(timeline, {48, compact.getCentreY()});
        const auto expanded = timeline.automationBounds(0, gain);
        if (laneHeader->getHeight() != laneSettings.height || expanded.getHeight() != laneSettings.height ||
            expanded.getBottom() != timeline.automationBounds(0, balance).getY() ||
            timeline.getHeight() != canvasHeight + laneSettings.height - compact.getHeight() ||
            session.arrangement().tracks.front().automation != pointsBeforeExpand) return false;
        runCommand(editUndo);
        if (laneHeader->getHeight() != compact.getHeight() || timeline.automationBounds(0, gain) != compact ||
            timeline.getHeight() != canvasHeight) return false;
    }
    const auto gripPosition = juce::Point<int>{laneHeader->getWidth() / 2, laneHeader->getHeight() - 2};
    auto* grip = laneHeader->getComponentAt(gripPosition);
    if (grip == nullptr || grip == laneHeader.get()) return false;
    doubleClickLane(*grip, grip->getLocalPoint(laneHeader.get(), gripPosition));
    if (laneHeader->getHeight() != laneSettings.height) return false;
    runCommand(editUndo);
    if (laneHeader->getHeight() != 50) return false;
    {
        const juce::ScopeGuard restoreLanguage{[&] {
            setUiLanguage(appPreferences.language);
            refreshUiTranslations(*laneHeader);
        }};
        setUiLanguage("fr");
        refreshUiTranslations(*laneHeader);
        std::array<TrackIcon*, 3> shapes {};
        const std::array shapeNames {tr("Linear"), tr("Stepped"), tr("Smooth")};
        for (auto* child : laneHeader->getChildren())
            if (auto* button = dynamic_cast<TrackIcon*>(child))
                if (const auto match = std::find(shapeNames.begin(), shapeNames.end(), button->getTitle()); match != shapeNames.end())
                    shapes[static_cast<size_t>(match - shapeNames.begin())] = button;
        if (std::any_of(shapes.begin(), shapes.end(), [](auto* button) { return !button || !button->isVisible(); }) ||
            shapes[0]->getToggleState() || shapes[1]->getToggleState() || !shapes[2]->getToggleState() ||
            shapes[2]->getTooltip() != tr("Smooth") || shapes[2]->getTooltip() == "Smooth" ||
            session.arrangement().tracks.front().automationLanes.front() != laneSettings)
            return false;
        shapes[0]->onClick();
        if (!shapes[0]->getToggleState() || shapes[1]->getToggleState() || shapes[2]->getToggleState())
            return false;
        shapes[2]->onClick();
    }
    const auto layoutFile = recoveryRoot.getParentDirectory().getChildFile("Automation test").getChildFile("Project.mydaw");
    Session restoredAutomation;
    if (session.saveProject(layoutFile, true, projectView()).isNotEmpty() || restoredAutomation.openProject(layoutFile).isNotEmpty())
        return false;
    const auto restored = restoredAutomation.arrangement().tracks.front();
    if (restored.automationLanes.front() != laneSettings || restored.automation != both.tracks.front().automation ||
        restored.automationVisibility != both.tracks.front().automationVisibility)
        return false;
    if (!session.removeAutomationLane(0, AutomationParameter::gain, timeline.automationVisibility(0)))
        return false;
    updateControls();
    if (gainShown() || !balanceShown() || !session.arrangement().tracks.front().automation[0].empty())
        return false;
    runCommand(editUndo);
    if (!gainShown() || session.arrangement().tracks.front().automation[0].size() != 1)
        return false;
    const auto tone = AutomationParameter::tone;
    const auto toneBit = automationLaneBit(tone);
    const auto addTone = automationLaneCommand(AutomationLaneAction::add, tone);
    const auto showTone = automationLaneCommand(AutomationLaneAction::show, tone);
    const auto deleteTone = automationLaneCommand(AutomationLaneAction::remove, tone);
    if (!enabledCommand(addTone) || enabledCommand(showTone) || enabledCommand(deleteTone)) return false;
    runCommand(addTone);
    runCommand(trackAutoHide);
    if (gainShown() || balanceShown() || timeline.automationVisibility(0) != 0 || enabledCommand(addTone) ||
        !enabledCommand(showTone) || !enabledCommand(deleteTone) ||
        session.arrangement().tracks.front().activeAutomation(balance) != both.tracks.front().automation[1])
        return false;
    const auto hiddenFile = layoutFile.getSiblingFile("Hidden.udaw");
    Session reopenedHidden;
    if (session.saveProject(hiddenFile, true, projectView()).isNotEmpty() || reopenedHidden.openProject(hiddenFile).isNotEmpty() ||
        (reopenedHidden.arrangement().tracks.front().hiddenAutomationLanes & toneBit) == 0 ||
        reopenedHidden.arrangement().tracks.front().automationVisibility != 0)
        return false;
    runCommand(deleteTone);
    if (!enabledCommand(addTone) || enabledCommand(deleteTone) || enabledCommand(showTone)) return false;
    runCommand(editUndo);
    if (!enabledCommand(showTone) || timeline.automationVisibility(0) != 0) return false;
    runCommand(trackAutoShow);
    if (!gainShown() || !balanceShown() || !timeline.showsAutomation(0, tone) ||
        !session.arrangement().tracks.front().automationLanes[0].bypassed ||
        !session.jumpToEdit(beforeAutomation, session.revision(), session.projectSettingsRevision()))
        return false;
    updateControls();
    timeline.select(-1, 0);
    for (const auto lane : {AutomationParameter::preGain, AutomationParameter::postGain, AutomationParameter::gain})
        runCommand(automationLaneCommand(AutomationLaneAction::add, lane));
    const auto pre = timeline.automationBounds(0, AutomationParameter::preGain);
    const auto post = timeline.automationBounds(0, AutomationParameter::postGain);
    if (pre.isEmpty() || pre.getBottom() != post.getY() || post.getBottom() != timeline.automationBounds(0, gain).getY()) return false;
    runCommand(automationLaneCommand(AutomationLaneAction::hide, AutomationParameter::postGain));
    if (timeline.showsAutomation(0, AutomationParameter::postGain) || !gainShown() ||
        !timeline.showsAutomation(0, AutomationParameter::preGain) ||
        !session.jumpToEdit(beforeAutomation, session.revision(), session.projectSettingsRevision())) return false;
    timeline.select(-1, -1);
    updateControls();
    const auto* backAccess = back.getAccessibilityHandler();
    if (!back.getWantsKeyboardFocus() || !backAccess || backAccess->getRole() != juce::AccessibilityRole::button ||
        backAccess->getTitle().isEmpty())
        return false;
    juce::Slider* accessibleGain = nullptr;
    juce::Button* accessibleArm = nullptr;
    for (auto* child : trackHeaders.front()->getChildren())
    {
        if (child->getTitle() == "Gain") accessibleGain = dynamic_cast<juce::Slider*>(child);
        if (child->getTitle() == "Record arm") accessibleArm = dynamic_cast<juce::Button*>(child);
    }
    auto* gainAccess = accessibleGain ? accessibleGain->getAccessibilityHandler() : nullptr;
    const auto* armAccess = accessibleArm ? accessibleArm->getAccessibilityHandler() : nullptr;
    if (!gainAccess || gainAccess->getRole() != juce::AccessibilityRole::slider || !gainAccess->getValueInterface() ||
        !accessibleGain->getWantsKeyboardFocus() || accessibleGain->getDescription() != project.tracks.front().name ||
        !armAccess || !armAccess->getCurrentState().isCheckable() || accessibleArm->getWantsKeyboardFocus() ||
        accessibleArm->isEnabled() || record.isEnabled())
        return false;
    const auto allHeightsMatch = [&](int trackHeight, int masterTrackHeight) {
        return masterHeader.getHeight() == masterTrackHeight && masterOutput.getHeight() == masterTrackHeight &&
               std::all_of(trackHeaders.begin(), trackHeaders.end(),
                           [trackHeight](const auto& row) { return row->getHeight() == trackHeight; });
    };
    if (!session.addAutomationLane(0, gain) || !session.addAutomationLane(0, balance)) return false;
    midiEdited();
    runCommand(viewCompactTracks);
    if (!allHeightsMatch(compactTrackHeight, compactTrackHeight) || !checkedCommand(viewCompactTracks) ||
        timeline.automationBounds(0, AutomationParameter::gain).getHeight() != 50 ||
        automationHeaders.at({owner, AutomationParameter::balance})->getHeight() != 50)
        return false;
    runCommand(editUndo);
    if (checkedCommand(viewCompactTracks) ||
        timeline.automationBounds(0, AutomationParameter::gain).getHeight() != AutomationLaneSettings::defaultHeight ||
        timeline.automationBounds(0, AutomationParameter::balance).getHeight() != AutomationLaneSettings::defaultHeight)
        return false;
    const auto smaller = [&] { trackQuickActions[smallerAction].onClick(); };
    const auto larger = [&] { trackQuickActions[largerAction].onClick(); };
    smaller();
    if (!allHeightsMatch(superCompactTrackHeight, superCompactTrackHeight) ||
        timeline.automationBounds(0, gain).getHeight() != AutomationLaneSettings::defaultHeight) return false;
    runCommand(viewCompactTracks);
    if (!checkedCommand(viewCompactTracks)) return false;
    runCommand(editUndo);
    runCommand(editUndo);
    runCommand(editUndo);
    runCommand(viewExpandTracks);
    if (!allHeightsMatch(defaultExpandedTrackHeight, minimumExpandedTrackHeight))
        return false;
    runCommand(viewSuperCompactTracks);
    if (!allHeightsMatch(superCompactTrackHeight, superCompactTrackHeight) || !checkedCommand(viewSuperCompactTracks) ||
        checkedCommand(viewCompactTracks) || !masterHeader.hasSuperCompactLayout()) return false;
    smaller();
    if (!allHeightsMatch(superCompactTrackHeight, superCompactTrackHeight)) return false;
    larger();
    if (!allHeightsMatch(compactTrackHeight, compactTrackHeight)) return false;
    larger();
    if (!allHeightsMatch(collapsedTrackHeight, collapsedTrackHeight)) return false;
    larger();
    larger();
    if (!allHeightsMatch(defaultExpandedTrackHeight, minimumExpandedTrackHeight)) return false;
    smaller();
    if (!allHeightsMatch(collapsedTrackHeight, collapsedTrackHeight)) return false;
    smaller();
    if (!allHeightsMatch(compactTrackHeight, compactTrackHeight)) return false;
    smaller();
    if (!allHeightsMatch(superCompactTrackHeight, superCompactTrackHeight)) return false;
    setTrackViewHeight(0, collapsedTrackHeight);
    setTrackViewHeight(1, maximumTrackHeight);
    larger();
    if (timeline.targetTrackHeight(0) != defaultExpandedTrackHeight || timeline.targetTrackHeight(1) != maximumTrackHeight ||
        timeline.targetTrackHeight(2) != compactTrackHeight || masterHeight != compactTrackHeight) return false;
    smaller();
    if (timeline.targetTrackHeight(0) != collapsedTrackHeight || timeline.targetTrackHeight(1) != collapsedTrackHeight ||
        timeline.targetTrackHeight(2) != superCompactTrackHeight || masterHeight != superCompactTrackHeight) return false;
    {
        const juce::ScopedValueSetter smooth(appPreferences.smoothAnimation, true);
        larger();
        larger();
        smaller();
        finishLayoutAnimation();
        if (timeline.trackHeight(0) != collapsedTrackHeight || timeline.trackHeight(2) != compactTrackHeight ||
            masterHeader.getHeight() != compactTrackHeight) return false;
    }
    runCommand(viewOptimalTrackHeights);
    if (!allHeightsMatch(collapsedTrackHeight, collapsedTrackHeight))
        return false;
    runCommand(viewMixer);
    auto* mixerViewport = dynamic_cast<juce::Viewport*>(mixerView.getChildComponent(0));
    auto* strips = mixerViewport != nullptr ? mixerViewport->getViewedComponent() : nullptr;
    if (strips == nullptr || strips->getNumChildComponents() != 6)
        return false;
    auto* mixerGain = findSlider(*strips->getChildComponent(0), "Gain");
    if (!mixerGain || !session.editAutomation(0, AutomationParameter::gain, 0, 0.65f))
        return false;
    const auto loopWasEnabled = session.loopEnabled();
    session.setRange({0, 2});
    session.setLoopEnabled(true);
    session.togglePlayback();
    updateControls();
    if (!session.isPlaying() || !mixerGain->isEnabled() || !accessibleGain->isEnabled())
        return false;
    mixerGain->setValue(-3, juce::sendNotificationSync);
    const auto gainTrack = session.arrangement().tracks.front();
    if (accessibleGain->getValue() != -3 || std::abs(gainTrack.mix.gain - juce::Decibels::decibelsToGain(-3.0f)) > 1.0e-6f ||
        gainTrack.activeAutomation(AutomationParameter::gain) != Envelope{{0, 0.65f}})
        return false;
    session.stop();
    session.setLoopEnabled(loopWasEnabled);
    session.undo();
    session.undo();
    session.undo();
    updateControls();
    // Paint at the real channel diameters without sending changes to the audio engine.
    constexpr std::array panSteps { -100, -50, -3, -2, -1, 0, 1, 2, 3, 50, 100 };
    juce::Image arcs(juce::Image::RGB, static_cast<int>(panSteps.size()) * 40, 160, true, juce::SoftwareImageType{});
    const auto checkPan = [&](juce::Component& parent, int row, int size) {
        juce::Slider* dial = nullptr;
        for (auto* child : parent.getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*>(child); slider && slider->isRotary() &&
                slider->getMinimum() == -100 && slider->getMaximum() == 100) dial = slider;
        if (!dial) return false;
        const auto sweep = dial->getRotaryParameters();
        for (int col = 0; col < static_cast<int>(panSteps.size()); ++col)
        {
            const auto pan = panSteps[static_cast<size_t>(col)];
            const auto x = col * 40 + (40 - size) / 2;
            const auto y = row * 40 + (40 - size) / 2;
            {
                juce::Graphics g(arcs);
                dial->getLookAndFeel().drawRotarySlider(g, x, y, size, size, static_cast<float>(dial->valueToProportionOfLength(pan)),
                                                         sweep.startAngleRadians, sweep.endAngleRadians, *dial);
            }
            int left = 0, right = 0;
            for (int a = 0; a < size; ++a)
                for (int b = 0; b < size; ++b)
                {
                    const auto c = arcs.getPixelAt(x + a, y + b);
                    if (c.getBlue() - c.getRed() > 35)
                        ++(a < size / 2 ? left : right);
                }
            if ((left > 0) != (pan < 0) || (right > 0) != (pan > 0))
            {
                std::fprintf(stderr, "Pan arc row %d column %d left %d right %d\n", row, col, left, right);
                return false;
            }
        }
        return true;
    };
    if (!checkPan(*trackHeaders.front(), 0, 36) || !checkPan(masterHeader, 1, 36) ||
        !checkPan(*strips->getChildComponent(0), 2, 28) || !checkPan(*strips->getChildComponent(5), 3, 28))
        return false;
    const auto arcPath = juce::SystemStats::getEnvironmentVariable("UDAW_PAN_ARCS", {});
    if (juce::File::isAbsolutePath(arcPath))
    {
        auto output = juce::File(arcPath).createOutputStream();
        if (!output || !juce::PNGImageFormat().writeImageToStream(arcs, *output)) return false;
    }
    const auto adjustEffects = [&](juce::Component& strip, const juce::String& panLabel) {
        auto* balance = findSlider(strip, panLabel);
        const std::array knobs {findSlider(strip, "Tone"), findSlider(strip, "Reverb"), findSlider(strip, "Comp.")};
        constexpr std::array values {4.0, 25.0, 50.0};
        if (balance == nullptr || !balance->isRotary() || balance->getWidth() != 28 || balance->getHeight() != 28 ||
            strip.getWidth() - 1 - balance->getRight() != 12)
            return false;
        auto labelBottom = balance->getY() + 26 + 13;
        int previousY = balance->getY();
        int shortest = strip.getHeight(), longest = 0;
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            auto* knob = knobs[i];
            if (knob == nullptr || !knob->isRotary() || knob->getBounds().getCentreX() != balance->getBounds().getCentreX() ||
                knob->getWidth() != 28 || knob->getHeight() != 28 || strip.getWidth() - 1 - knob->getRight() != 12 ||
                knob->getY() - labelBottom <= MixerView::effectKnobGap)
                return false;
            const int pitch = knob->getY() - previousY;
            shortest = std::min(shortest, pitch);
            longest = std::max(longest, pitch);
            previousY = knob->getY();
            const auto captionSpan = strip.getHeight() - 13 - balance->getY() - 26 - 11;
            labelBottom = balance->getY() + 26 + ((static_cast<int>(i) + 1) * captionSpan + 1) / 3 + 11;
            knob->setValue(values[i], juce::sendNotificationSync);
        }
        return longest - shortest <= 1 && strip.getHeight() - 1 - labelBottom == 12;
    };
    if (!adjustEffects(*strips->getChildComponent(0), "Pan") || !adjustEffects(*strips->getChildComponent(5), "Balance"))
        return false;
    const auto adjusted = session.arrangement();
    for (const auto& mix : {adjusted.tracks.front().mix, adjusted.master.mix})
        if (mix.eq != 4 || mix.reverb != 0.25f || mix.compression != 0.5f)
            return false;
    const auto* mixerReverb = findSlider(*strips->getChildComponent(0), "Reverb");
    const auto* headerReverb = findSlider(*trackHeaders.front(), "Reverb");
    if (!mixerReverb || !headerReverb || !session.editAutomation(0, AutomationParameter::reverb, 0, 0.5f))
        return false;
    updateControls();
    if (mixerReverb->isEnabled() || headerReverb->isEnabled())
        return false;
    auto lane = session.arrangement().tracks.front().automationLanes[static_cast<size_t>(AutomationParameter::reverb)];
    lane.bypassed = true;
    if (!session.setAutomationLaneSettings(0, AutomationParameter::reverb, lane))
        return false;
    updateControls();
    if (!mixerReverb->isEnabled() || !headerReverb->isEnabled() || !session.undo() || !session.undo())
        return false;
    updateControls();
    selectTrack(3);
    if (!mixerView.isChannelSelected(3) || mixerView.isChannelSelected(0))
        return false;
    mixerView.channelSelected(1);
    if (timeline.selectedTrack != 1 || !mixerView.isChannelSelected(1))
        return false;
    mixerView.channelSelected(-1);
    if (!masterSelected || !mixerView.isChannelSelected(-1))
        return false;
    timeline.select(-1, -1);
    if (mixerView.isChannelSelected(-1))
        return false;
    runCommand(viewMixer);
    if (trackHeaders[0]->hasExpandedControls() || !trackHeaders[0]->hasHeaderLayout() ||
        timeline.trackHeight(1) != collapsedTrackHeight)
        return false;

    return testArrangerTrackHeaders();
}
}
