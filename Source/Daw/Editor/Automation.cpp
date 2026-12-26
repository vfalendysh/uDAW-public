#include "Editor.h"
#include "../ContextMenu.h"
#include "../AutomationTargets.h"

namespace studio::app
{
int Editor::automationTrack(const juce::Uuid& id) const
{
    return id.isNull() ? Session::masterAutomationRow : trackIndex(id);
}

void Editor::layoutMasterAutomation()
{
    auto* plotParent = masterOutput.getParentComponent();
    auto* headerParent = masterHeader.getParentComponent();
    if (!plotParent || !headerParent) return;
    auto offset = shownMasterHeight + shownMasterAnalysisHeight;
    for (size_t position = 0; position < masterPlots.size(); ++position)
    {
        const auto i = reverseMasterAutomation ? masterPlots.size() - 1 - position : position;
        auto& plot = masterPlots[i];
        const auto lane = automationHeaders.find({juce::Uuid::null(), static_cast<AutomationParameter>(i)});
        const auto height = timeline.shownMasterLanes[i];
        plot.setVisible(lane != automationHeaders.end() && height > 0);
        if (lane == automationHeaders.end()) continue;
        auto& header = *lane->second;
        header.setVisible(height > 0);
        if (!height) continue;
        if (header.getParentComponent() != headerParent)
        {
            // Scrolling headers already forward mouse events through their parent.
            if (headerParent == this) header.addMouseListener(this, false);
            else header.removeMouseListener(this);
            headerParent->addAndMakeVisible(header, headerParent->getIndexOfChildComponent(&trackSidebarDivider));
        }
        header.setContinues(offset + height < shownMasterHeight + shownMasterAnalysisHeight + shownMasterAutomationHeight);
        if (plot.getParentComponent() != plotParent)
        {
            plotParent->addAndMakeVisible(plot, plotParent->getIndexOfChildComponent(&trackSidebarDivider));
            plot.selectMaster = [this] { if (!masterSelected) selectMixerChannel(-1); };
        }
        header.setSmallTrackIcon(appPreferences.smallTrackIcons);
        header.setControlStart(masterHeader.automationControlStart());
        header.setBounds(masterHeader.getBounds().translated(0, offset).withHeight(height));
        plot.setBounds(masterOutput.getBounds().translated(0, offset).withHeight(height));
        plot.scrollX = viewport.getViewPositionX();
        plot.repaint();
        offset += height;
    }
}

bool Editor::automationLaneCommandEnabled(int command, int track) const
{
    if (session.hasRecording()) return false;
    if (track != Session::masterAutomationRow && !juce::isPositiveAndBelow(track, timeline.trackCount())) return false;
    const auto [action, parameter] = decodeAutomationLaneCommand(command);
    const auto bit = automationLaneBit(parameter);
    const bool exists = (timeline.existingAutomationLanes(track) & bit) != 0;
    const bool shown = (timeline.automationVisibility(track) & bit) != 0;
    switch (action)
    {
        case AutomationLaneAction::add: return !exists && timeline.automationEditable(track, parameter);
        case AutomationLaneAction::show: return exists && !shown;
        case AutomationLaneAction::hide: return shown;
        case AutomationLaneAction::remove: return exists && !confirming && timeline.automationEditable(track, parameter);
    }
    return false;
}

void Editor::runAutomationLaneCommand(int command)
{
    const auto track = masterSelected ? Session::masterAutomationRow : timeline.selectedTrack;
    if (!automationLaneCommandEnabled(command, track)) return;
    const auto [action, parameter] = decodeAutomationLaneCommand(command);
    if (action == AutomationLaneAction::remove)
    {
        confirmRemoveAutomation(masterSelected ? juce::Uuid::null() : timeline.trackId(track), parameter);
        return;
    }
    const auto visible = timeline.automationVisibility(track);
    const auto bit = automationLaneBit(parameter);
    const auto changed = action == AutomationLaneAction::add ? session.addAutomationLane(track, parameter, visible) :
        session.setAutomationVisibility(track, action == AutomationLaneAction::show ? visible | bit : visible & ~bit, visible);
    if (!changed) return;
    midiEdited();
    if (action != AutomationLaneAction::hide)
    {
        if (track == Session::masterAutomationRow)
        {
            const auto& plot = masterPlots[static_cast<size_t>(parameter)];
            if (masterIsInline()) scrollTimelineRowsIntoView(plot.getY(), plot.getBottom());
            return;
        }
        const auto lane = timeline.automationBounds(track, parameter);
        if (!lane.isEmpty()) scrollTimelineRowsIntoView(lane.getY(), lane.getBottom());
    }
}

void Editor::confirmRemoveAutomation(const juce::Uuid& id, AutomationParameter parameter)
{
    if (confirming || session.hasRecording())
        return;
    const auto project = session.arrangement();
    const auto track = automationTrack(id);
    if ((track != Session::masterAutomationRow && !juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size()))) ||
        (timeline.existingAutomationLanes(track) & automationLaneBit(parameter)) == 0 ||
        !timeline.automationEditable(track, parameter))
        return;
    const auto lane = static_cast<size_t>(parameter);
    const auto& channel = id.isNull() ? project.master : project.tracks[static_cast<size_t>(track)];
    if (channel.automation[lane].empty())
    {
        if (session.removeAutomationLane(track, parameter, timeline.automationVisibility(track))) midiEdited();
        return;
    }
    confirming = true;
    const auto label = automationLaneTitle(parameter);
    const auto message = channel.name + " / " + label + "\n\n" +
        tr("This removes all points in the lane. You can undo this edit.");
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Delete automation lane?"),
        message, tr("Delete"), tr("Cancel"), this, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<Editor>(this), id, parameter, revision = project.revision](int result) {
                if (auto* editor = safe.getComponent())
                {
                    editor->confirming = false;
                    const auto row = editor->automationTrack(id);
                    if (result != 0 && editor->session.revision() == revision &&
                        editor->session.removeAutomationLane(row, parameter, editor->timeline.automationVisibility(row)))
                        editor->midiEdited();
                }
            }));
}

void Editor::showPluginLane(const PluginLaneKey& key, const PluginTimelineLane& lane, uint64_t revision)
{
    const auto snapshot = session.arrangement();
    if (snapshot.revision != revision) return;
    auto visible = lane;
    if (!key.slot.isNull())
    {
        const auto target = AutomationTargetRegistry(snapshot).resolve(deviceTarget(key));
        if (target.available())
        {
            visible.name = target.label;
            visible.baseline = target.range.normalize(target.base);
        }
    }
    if (!session.setPluginTimelineLane(key, &visible, revision)) return;
    midiEdited();
    const auto address = locatePluginAutomation(session.arrangement(), key);
    const auto bounds = timeline.pluginLaneBounds(address.track, address.insert, key.parameter, key.slot);
    if (!bounds.isEmpty()) scrollTimelineRowsIntoView(bounds.getY(), bounds.getBottom());
}

void Editor::armPluginLaneTouch(const juce::Uuid& trackId)
{
    const auto project = session.arrangement();
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& item) { return item.id == trackId; });
    if (track == project.tracks.end() || session.hasRecording()) return;
    for (int insert = -1; insert < static_cast<int>(track->plugins.size()); ++insert)
        if (const auto* slot = pluginAutomationSlot(*track, insert); slot && slot->live)
            slot->live->clearParameterTouch();
    pluginLaneTouchTrack = trackId;
    setStatus("Touch a plug-in control to show its automation lane.");
}

void Editor::revealTouchedPluginLane()
{
    if (!pluginLaneTouchTrack || session.hasRecording() || session.deviceTouchWriteEnabled()) return;
    const auto project = session.arrangement();
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& item) { return item.id == *pluginLaneTouchTrack; });
    if (track == project.tracks.end())
    {
        pluginLaneTouchTrack.reset();
        return;
    }
    for (int insert = -1; insert < static_cast<int>(track->plugins.size()); ++insert)
        if (const auto* slot = pluginAutomationSlot(*track, insert); slot && slot->live)
            if (const auto parameter = slot->live->takeParameterTouch())
            {
                pluginLaneTouchTrack.reset();
                showPluginLane(makePluginLaneKey(*track, insert, parameter->id),
                               {parameter->id, parameter->name, parameter->value}, project.revision);
                return;
            }
}

const PluginSlot* Editor::findPluginLaneSlot(const Arrangement& project, const PluginLaneKey& key) const
{
    return resolvePluginAutomation(project, key);
}

void Editor::editPluginLaneCurve(const PluginLaneKey& key, const std::function<void(PluginAutomation&)>& change)
{
    const auto project = session.arrangement();
    const auto* slot = findPluginLaneSlot(project, key);
    if (!slot || AutomationTargetRegistry(project).status(key) != AutomationTargetStatus::available) return;
    const auto curve = std::find_if(slot->automation.begin(), slot->automation.end(),
        [&](const auto& item) { return item.id == key.parameter; });
    if (curve == slot->automation.end()) return;
    auto updated = *curve;
    change(updated);
    if (session.setPluginEnvelope(key, updated.points.empty() ? std::nullopt : std::optional{std::move(updated)}, project.revision))
        midiEdited();
}

void Editor::showPluginLaneMenu(const PluginLaneKey& key, std::optional<double> point)
{
    const auto project = session.arrangement();
    const auto* slot = findPluginLaneSlot(project, key);
    if (!slot) return;
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.primary();
    menu.addItem(1, "Hide lane", !session.hasRecording());
    groups.destructive().addItem(2, "Remove automation point", point.has_value() && !session.hasRecording() &&
        AutomationTargetRegistry(project).status(key) == AutomationTargetStatus::available);
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), key, point, revision = project.revision](int result) {
        auto* editor = safe.getComponent();
        if (!editor || result == 0 || editor->runGlobalTrackMenuCommand(result) || editor->session.revision() != revision) return;
        if (result == 1 && editor->session.setPluginTimelineLane(key, nullptr, revision)) editor->midiEdited();
        if (result == 2 && point)
            editor->editPluginLaneCurve(key, [&](auto& curve) {
                std::erase_if(curve.points, [&](const auto& entry) { return entry.time == *point; });
            });
    });
}

void Editor::syncPluginLaneHeaders(const Arrangement& project, bool taking)
{
    std::erase_if(pluginLaneHeaders, [this, &project](const auto& entry) {
        const auto& key = entry.first;
        return !findPluginLaneSlot(project, key) ||
            timeline.pluginLaneBounds(trackIndex(key.track), key.insert, key.parameter, key.slot).isEmpty();
    });
    const AutomationTargetRegistry registry(project);
    for (size_t row = 0; row < project.tracks.size(); ++row)
    {
        const auto& track = project.tracks[row];
        const auto index = static_cast<int>(row);
        if (!timeline.hasPluginLanes(index)) continue;
        auto continues = timeline.showsTakes(index) || !timeline.analysisBounds(index).isEmpty();
        for (int insert = static_cast<int>(track.plugins.size()) - 1; insert >= -1; --insert)
        {
            const auto* slot = pluginAutomationSlot(track, insert);
            if (!slot) continue;
            for (auto lane = slot->timelineLanes.rbegin(); lane != slot->timelineLanes.rend(); ++lane)
            {
                if (!lane->visible) continue;
                const auto key = makePluginLaneKey(track, insert, lane->id);
                const auto unavailable = registry.status(key) != AutomationTargetStatus::available;
                const auto title = slot->name.equalsIgnoreCase(lane->name) ? slot->name :
                    slot->name + juce::String::fromUTF8(" \xc2\xb7 ") + lane->name;
                auto& header = pluginLaneHeaders[key];
                if (!header)
                {
                    header = std::make_unique<AutomationLaneHeader>(AutomationParameter::tone, title);
                    header->selectOwner = [this, id = track.id, laneHeader = header.get()] { selectTrack(trackIndex(id)); focusChildLane(laneHeader); };
                    header->menuRequested = [this, key] { showPluginLaneMenu(key); };
                    header->hideLane = [safe = juce::Component::SafePointer<Editor>(this), key] {
                        if (auto* editor = safe.getComponent();
                            editor && editor->session.setPluginTimelineLane(key, nullptr, editor->session.revision()))
                            editor->midiEdited();
                    };
                    header->confirmRemove = [safe = juce::Component::SafePointer<Editor>(this), key] {
                        auto* editor = safe.getComponent();
                        if (!editor || editor->confirming || editor->session.hasRecording()) return;
                        const auto project = editor->session.arrangement();
                        const auto* slot = editor->findPluginLaneSlot(project, key);
                        if (!slot) return;
                        const auto hasPoints = std::any_of(slot->automation.begin(), slot->automation.end(),
                            [&](const auto& curve) { return curve.id == key.parameter && !curve.points.empty(); });
                        if (!hasPoints)
                        {
                            if (editor->session.removePluginTimelineLane(key, project.revision)) editor->midiEdited();
                            return;
                        }
                        editor->confirming = true;
                        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon,
                            tr("Delete automation lane?"), tr("This removes all points in the lane. You can undo this edit."),
                            tr("Delete"), tr("Cancel"), editor,
                            juce::ModalCallbackFunction::create([safe, key, revision = project.revision](int choice) {
                                if (auto* owner = safe.getComponent())
                                {
                                    owner->confirming = false;
                                    if (choice && owner->session.removePluginTimelineLane(key, revision)) owner->midiEdited();
                                }
                            }));
                    };
                    header->updateSettings = [this, key](AutomationLaneSettings settings, bool) {
                        editPluginLaneCurve(key, [&](auto& curve) {
                            curve.enabled = !settings.bypassed;
                            curve.shape = settings.shape;
                        });
                        return true;
                    };
                    header->scroll = [this](const auto& wheel) {
                        viewport.setViewPosition(viewport.getViewPositionX(),
                            viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
                    };
                    headers.addAndMakeVisible(*header);
                }
                header->setPluginTitle(title, unavailable);
                AutomationLaneSettings settings;
                settings.compact = lane->compact;
                const auto curve = std::find_if(slot->automation.begin(), slot->automation.end(),
                    [&](const auto& item) { return item.id == lane->id; });
                if (curve != slot->automation.end())
                {
                    settings.bypassed = !curve->enabled;
                    settings.shape = curve->shape;
                }
                else settings.bypassed = true;
                const auto editable = !taking && !track.frozen && !preventsEdit(track.editLock, false);
                header->update(settings, trackColour(track), false, editable && !unavailable && curve != slot->automation.end(),
                               !taking, editable, continues);
                continues = true;
            }
        }
    }
}

void Editor::syncAutomationHeaders(const Arrangement& project, bool taking)
{
    syncPluginLaneHeaders(project, taking);
    std::erase_if(automationHeaders, [this](const auto& entry) {
        return !timeline.showsAutomation(automationTrack(entry.first.first), entry.first.second);
    });
    for (size_t i = 0; i <= project.tracks.size(); ++i)
    {
        const auto master = i == project.tracks.size();
        const auto& track = master ? project.master : project.tracks[i];
        const auto id = master ? juce::Uuid::null() : track.id;
        const auto index = master ? Session::masterAutomationRow : static_cast<int>(i);
        const auto visible = timeline.automationVisibility(index);
        bool hasNext = !master && (timeline.showsTakes(index) || timeline.hasPluginLanes(index) || !timeline.analysisBounds(index).isEmpty());
        for (auto it = automationLaneOrder.rbegin(); it != automationLaneOrder.rend(); ++it)
        {
            const auto parameter = *it;
            const auto lane = static_cast<size_t>(parameter);
            if ((visible & automationLaneBit(parameter)) == 0) continue;
            auto& header = automationHeaders[{id, parameter}];
            if (!header)
            {
                header = std::make_unique<AutomationLaneHeader>(parameter);
                header->selectOwner = [this, id, laneHeader = header.get()] {
                    if (id.isNull()) selectMixerChannel(-1);
                    else selectTrack(trackIndex(id));
                    focusChildLane(laneHeader);
                };
                header->menuRequested = [this, id, parameter] { showAutomationMenu(id, parameter); };
                header->hideLane = [safe = juce::Component::SafePointer<Editor>(this), id, parameter] {
                    if (auto* editor = safe.getComponent())
                        editor->runAutomationMenuCommand(automationHide, id, parameter, {}, editor->session.revision());
                };
                header->confirmRemove = [safe = juce::Component::SafePointer<Editor>(this), id, parameter] {
                    if (auto* editor = safe.getComponent()) editor->confirmRemoveAutomation(id, parameter);
                };
                header->updateSettings = [this, id, parameter](AutomationLaneSettings settings, bool undoable) {
                    if (!session.setAutomationLaneSettings(automationTrack(id), parameter, settings, undoable)) return false;
                    midiEdited();
                    return true;
                };
                header->scroll = [this](const juce::MouseWheelDetails& wheel) {
                    viewport.setViewPosition(viewport.getViewPositionX(),
                        viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
                };
                headers.addAndMakeVisible(*header);
            }
            const auto editable = !taking && (!track.frozen || parameter < AutomationParameter::tone);
            header->update(track.automationLanes[lane], trackColour(track), !taking, editable, !taking,
                           editable, hasNext);
            hasNext = true;
        }
    }
}

void Editor::showAutomationMenu(const juce::Uuid& id, AutomationParameter parameter, std::optional<double> point)
{
    const auto track = automationTrack(id);
    if (session.hasRecording() || !timeline.showsAutomation(track, parameter))
        return;
    const auto project = session.arrangement();
    const auto& channel = id.isNull() ? project.master : project.tracks[static_cast<size_t>(track)];
    const auto& lane = channel.automationLanes[static_cast<size_t>(parameter)];
    const auto curveEditable = !channel.frozen || parameter < AutomationParameter::tone;
    if (id.isNull()) selectMixerChannel(-1);
    else timeline.select(-1, track);

    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.primary();
    DawMenu shapes{appPreferences.keyBindings};
    menu.addItem(automationPower, lane.bypassed ? "Enable automation" : "Bypass automation", curveEditable);
    shapes.addItem(automationLinear, "Linear", curveEditable, lane.shape == AutomationShape::linear);
    shapes.addItem(automationStepped, "Stepped", curveEditable, lane.shape == AutomationShape::stepped);
    shapes.addItem(automationSmooth, "Smooth", curveEditable, lane.shape == AutomationShape::smooth);
    menu.addSubMenu("Automation curve shape", shapes, curveEditable);
    menu.addItem(automationSize, lane.compact ? "Expand automation lane" : "Compact automation lane");
    if (point)
    {
        groups.destructive().addItem(automationRemovePoint, "Remove automation point", curveEditable);
    }
    groups.visibility().addItem(automationHide, "Hide automation lane");
    groups.destructive().addItem(automationRemoveLane, "Delete automation lane", curveEditable);
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), id, parameter, point, revision = project.revision](int command) {
        if (auto* editor = safe.getComponent(); editor && command != 0 && !editor->runGlobalTrackMenuCommand(command))
            editor->runAutomationMenuCommand(command, id, parameter, point, revision);
    });
}

void Editor::runAutomationMenuCommand(int command, const juce::Uuid& id, AutomationParameter parameter,
                              std::optional<double> point, uint64_t revision)
{
    const auto track = automationTrack(id);
    if (session.hasRecording() || !timeline.showsAutomation(track, parameter) || session.revision() != revision)
        return;

    switch (command)
    {
        case automationRemoveLane:
            confirmRemoveAutomation(id, parameter);
            return;
        case automationRemovePoint:
            if (point && session.removeAutomation(track, parameter, *point)) midiEdited();
            return;
        case automationHide:
            if (const auto visible = timeline.automationVisibility(track);
                session.setAutomationVisibility(track, visible & ~automationLaneBit(parameter), visible))
                midiEdited();
            return;
        default: break;
    }

    const auto project = session.arrangement();
    const auto& channel = id.isNull() ? project.master : project.tracks[static_cast<size_t>(track)];
    auto lane = channel.automationLanes[static_cast<size_t>(parameter)];
    switch (command)
    {
        case automationPower: lane.bypassed = !lane.bypassed; break;
        case automationSize: lane.compact = !lane.compact; break;
        case automationLinear: lane.shape = AutomationShape::linear; break;
        case automationStepped: lane.shape = AutomationShape::stepped; break;
        case automationSmooth: lane.shape = AutomationShape::smooth; break;
        default: return;
    }
    if (session.setAutomationLaneSettings(track, parameter, lane, true))
        midiEdited();
}
}
